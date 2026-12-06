;;; -- hierarchical Z-buffer (HZB) occlusion pyramid --------------------------
;;;
;;; A flat 512x256 reversed-Z min-depth pyramid (mips 0..8 down to 2x1,
;;; 174,762 floats = 699 KB) built from the completed scene depth buffer and
;;; queried in the next frame's visibility culling passes (forest, boulders).
;;; Because reversed-Z stores 1 at the near plane and 0 at the far plane,
;;; conservative min-reduction keeps the farthest occluder in each footprint;
;;; anything whose padded near-depth is strictly farther than that value (and
;;; safely inside the previous frame's viewport) is occluded with zero pop-in.
(defparameter *hzb-build*
  '((dims :vec4)))                  ; scene_w, scene_h, hzb_w (512), hzb_h (256)

(defparameter *hzb-reduce*
  '((params :vec4)))                ; dst_w, dst_h, src_offset, dst_offset

(defparameter *hzb-cull*
  '((hzb-view :mat4)                ; previous frame unjittered view-proj
    (hzb-eye :vec4)                 ; prev eye xyz, w = 1 when valid
    (hzb-cull :vec4)))              ; row0, row1, row3 lengths of hzb-view

(define-shader-function hzb-mip-offset (m)
  (if (= m (uint 0)) (uint 0)
      (if (= m (uint 1)) (uint 131072)
          (if (= m (uint 2)) (uint 163840)
              (if (= m (uint 3)) (uint 172032)
                  (if (= m (uint 4)) (uint 174080)
                      (if (= m (uint 5)) (uint 174592)
                          (if (= m (uint 6)) (uint 174720)
                              (if (= m (uint 7)) (uint 174752)
                                  (uint 174760))))))))))

(define-shader-function hzb-mip-w (m)
  (if (= m (uint 0)) (uint 512)
      (if (= m (uint 1)) (uint 256)
          (if (= m (uint 2)) (uint 128)
              (if (= m (uint 3)) (uint 64)
                  (if (= m (uint 4)) (uint 32)
                      (if (= m (uint 5)) (uint 16)
                          (if (= m (uint 6)) (uint 8)
                              (if (= m (uint 7)) (uint 4)
                                  (uint 2))))))))))

(define-shader-function hzb-mip-h (m)
  (if (= m (uint 0)) (uint 256)
      (if (= m (uint 1)) (uint 128)
          (if (= m (uint 2)) (uint 64)
              (if (= m (uint 3)) (uint 32)
                  (if (= m (uint 4)) (uint 16)
                      (if (= m (uint 5)) (uint 8)
                          (if (= m (uint 6)) (uint 4)
                              (if (= m (uint 7)) (uint 2)
                                  (uint 1))))))))))

(define-shader-abstraction hzb-min-fixed (depth sx0 sx1 sy0 sy1 nx ny)
  (let ((acc '1.0))
    (dotimes (oy ny)
      (dotimes (ox nx)
        (setf acc `(min ,acc
                        (swizzle
                         (texel-load ,depth
                                     (uvec2 (min (+ ,sx0 (uint ,ox)) ,sx1)
                                            (min (+ ,sy0 (uint ,oy)) ,sy1)))
                         :x)))))
    acc))

(define-shader-abstraction hzb-min-block (depth sx0 sx1 sy0 sy1 sw sh)
  `(if (and (<= ,sw (uint 2560)) (<= ,sh (uint 1280)))
       (hzb-min-fixed ,depth ,sx0 ,sx1 ,sy0 ,sy1 5 5)
       (if (and (<= ,sw (uint 4096)) (<= ,sh (uint 1280)))
           (hzb-min-fixed ,depth ,sx0 ,sx1 ,sy0 ,sy1 8 5)
           (let* ((nx (min (+ (- ,sx1 ,sx0) (uint 1)) (uint 10)))
                  (ny (min (+ (- ,sy1 ,sy0) (uint 1)) (uint 10))))
             (counted-fold (oy ny row-min 1.0)
               (let* ((y (min (+ ,sy0 oy) ,sy1)))
                 (counted-fold (ox nx cur-min row-min)
                   (min cur-min
                        (swizzle
                         (texel-load ,depth (uvec2 (min (+ ,sx0 ox) ,sx1) y))
                         :x)))))))))

(define-shader hzb-build-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((build :uniform-block :binding 0 :members #.*hzb-build*)
                 (scene-depth :depth-texture-2d :binding 0)
                 (hzb :storage-buffer :binding 1 :element :float
                      :access :read-write)))
  (let* ((x (swizzle invocation :x))
         (y (swizzle invocation :y)))
    (when (and (< x (uint 512)) (< y (uint 256)))
      (let* ((sw (uint (swizzle dims :x)))
             (sh (uint (swizzle dims :y)))
             (sx0 (/ (* x sw) (uint 512)))
             (sy0 (/ (* y sh) (uint 256)))
             (rx1 (/ (+ (* (+ x (uint 1)) sw) (uint 511)) (uint 512)))
             (ry1 (/ (+ (* (+ y (uint 1)) sh) (uint 255)) (uint 256)))
             (sx1 (min (- sw (uint 1))
                       (max sx0 (if (> rx1 (uint 0)) (- rx1 (uint 1)) (uint 0)))))
             (sy1 (min (- sh (uint 1))
                       (max sy0 (if (> ry1 (uint 0)) (- ry1 (uint 1)) (uint 0)))))
             (d (hzb-min-block scene-depth sx0 sx1 sy0 sy1 sw sh)))
        (set-buffer-element hzb (+ (* y (uint 512)) x) d)))))

(define-shader-program hzb-build
  :compute hzb-build-compute)

(define-shader hzb-reduce-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((reduce :uniform-block :binding 0 :members #.*hzb-reduce*)
                 (hzb :storage-buffer :binding 1 :element :float
                      :access :read-write)))
  (let* ((x (swizzle invocation :x))
         (y (swizzle invocation :y))
         (dw (uint (swizzle params :x)))
         (dh (uint (swizzle params :y))))
    (when (and (< x dw) (< y dh))
      (let* ((sw (* dw (uint 2)))
             (soff (uint (swizzle params :z)))
             (doff (uint (swizzle params :w)))
             (sx (* x (uint 2)))
             (sy (* y (uint 2)))
             (r0 (+ soff (* sy sw)))
             (r1 (+ soff (* (+ sy (uint 1)) sw)))
             (d00 (buffer-element hzb (+ r0 sx)))
             (d10 (buffer-element hzb (+ r0 (+ sx (uint 1)))))
             (d01 (buffer-element hzb (+ r1 sx)))
             (d11 (buffer-element hzb (+ r1 (+ sx (uint 1)))))
             (d (min (min d00 d10) (min d01 d11))))
        (set-buffer-element hzb (+ doff (+ (* y dw) x)) d)))))

(define-shader-program hzb-reduce
  :compute hzb-reduce-compute)

;;; True only when the padded bounding sphere (CENTRE, RADIUS) was strictly
;;; inside the previous frame's viewport and strictly behind the farthest
;;; occluder depth across its screen-space footprint (reversed-Z: near=1).
(define-shader-abstraction hzb-occluded (centre radius hzb-view hzb-eye
                                         hzb-cull hzb)
  `(let* ((hzb-on (> (swizzle ,hzb-eye :w) 0.5))
          (hzb-r ,radius)
          (hzb-to (- ,centre (swizzle ,hzb-eye :xyz)))
          (hzb-dist (sqrt (dot hzb-to hzb-to)))
          (hzb-pclip (* ,hzb-view (vec4 hzb-to 1.0)))
          (hzb-pw (swizzle hzb-pclip :w))
          (hzb-inv-w (/ 1.0 (max hzb-pw 0.001)))
          (hzb-inv-near (/ 1.0 (max (- hzb-pw hzb-r) 0.5)))
          (hzb-nx (* (swizzle hzb-pclip :x) hzb-inv-w))
          (hzb-ny (* (swizzle hzb-pclip :y) hzb-inv-w))
          (hzb-rx (* (* hzb-r (swizzle ,hzb-cull :x)) hzb-inv-near))
          (hzb-ry (* (* hzb-r (swizzle ,hzb-cull :y)) hzb-inv-near))
          (hzb-u0 (+ (* (- hzb-nx hzb-rx) 0.5) 0.5))
          (hzb-u1 (+ (* (+ hzb-nx hzb-rx) 0.5) 0.5))
          (hzb-v0 (- 0.5 (* (+ hzb-ny hzb-ry) 0.5)))
          (hzb-v1 (- 0.5 (* (- hzb-ny hzb-ry) 0.5)))
          (hzb-near-rel (- hzb-to (* hzb-to (/ hzb-r (max hzb-dist 0.001)))))
          (hzb-nclip (* ,hzb-view (vec4 hzb-near-rel 1.0)))
          (hzb-nw (swizzle hzb-nclip :w))
          (hzb-valid (and hzb-on
                          (> hzb-dist (+ hzb-r 1.5))
                          (> hzb-pw (+ hzb-r 1.0))
                          (> hzb-nw 0.1)
                          (> hzb-u0 0.02) (< hzb-u1 0.98)
                          (> hzb-v0 0.02) (< hzb-v1 0.98))))
     (and hzb-valid
          (let* ((hzb-span (max (* (- hzb-u1 hzb-u0) 512.0)
                                (* (- hzb-v1 hzb-v0) 256.0)))
                 (hzb-m (uint (clamp (floor (+ (* 1.442695
                                                  (log (max hzb-span 1.0)))
                                               0.999))
                                     0.0 8.0)))
                 (hzb-mw (hzb-mip-w hzb-m))
                 (hzb-mh (hzb-mip-h hzb-m))
                 (hzb-off (hzb-mip-offset hzb-m))
                 (hzb-fw (float hzb-mw))
                 (hzb-fh (float hzb-mh))
                 (hzb-x0 (min (- hzb-mw (uint 1))
                              (uint (max 0.0 (floor (* hzb-u0 hzb-fw))))))
                 (hzb-x1 (min (- hzb-mw (uint 1))
                              (uint (max 0.0 (floor (* hzb-u1 hzb-fw))))))
                 (hzb-y0 (min (- hzb-mh (uint 1))
                              (uint (max 0.0 (floor (* hzb-v0 hzb-fh))))))
                 (hzb-y1 (min (- hzb-mh (uint 1))
                              (uint (max 0.0 (floor (* hzb-v1 hzb-fh))))))
                 (hzb-r0 (+ hzb-off (* hzb-y0 hzb-mw)))
                 (hzb-r1 (+ hzb-off (* hzb-y1 hzb-mw)))
                 (hzb-far (min (min (buffer-element ,hzb (+ hzb-r0 hzb-x0))
                                    (buffer-element ,hzb (+ hzb-r0 hzb-x1)))
                               (min (buffer-element ,hzb (+ hzb-r1 hzb-x0))
                                    (buffer-element ,hzb (+ hzb-r1 hzb-x1)))))
                 (hzb-z-near (/ (swizzle hzb-nclip :z) hzb-nw)))
            (< hzb-z-near (* hzb-far 0.992))))))

