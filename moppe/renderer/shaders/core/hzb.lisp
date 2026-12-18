;;; -- hierarchical Z-buffer (HZB) occlusion pyramid --------------------------
;;;
;;; A flat 512x256 reversed-Z min-depth pyramid (mips 0..8 down to 2x1,
;;; 174,762 floats = 699 KB) built from the opaque scene depth buffer.
;;; Water queries it immediately, forest and boulders on the next frame.
;;; Because reversed-Z stores 1 at the near plane and 0 at the far plane,
;;; conservative min-reduction keeps the farthest occluder in each footprint;
;;; anything whose padded near-depth is strictly farther than that value (and
;;; safely inside the previous frame's viewport) was occluded in that frame.
(defparameter *hzb-build*
  '((dims :vec4)))                  ; scene_w, scene_h, hzb_w (512), hzb_h (256)

(defparameter *hzb-reduce*
  '((params :vec4)))                ; dst_w, dst_h, src_offset, dst_offset

(defparameter *hzb-cull*
  '((hzb-view :mat4)                ; jittered view-proj of this pyramid
    (hzb-eye :vec4)                 ; corresponding eye xyz, w = 1 when valid
    (hzb-cull :vec4)))              ; squared xy bounds, z and w norms

(define-shader-function hzb-mip-offset (m)
  ;; Contiguous levels. Each level has a quarter of its predecessor's
  ;; cells. Shifting the whole pyramid by 2m gives the suffix length.
  (- (uint 174762) (shift-right (uint 174762) (* (uint 2) m))))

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

(define-shader-abstraction hzb-min-block (depth sx0 sx1 sy0 sy1)
  ;; Fractional boundaries include both edge texels. A block 4.5
  ;; pixels wide can cover six texels even though ceil(4.5) is five.
  `(let* ((nx (+ (- ,sx1 ,sx0) (uint 1)))
          (ny (+ (- ,sy1 ,sy0) (uint 1))))
     (if (and (<= nx (uint 5)) (<= ny (uint 5)))
         (hzb-min-fixed ,depth ,sx0 ,sx1 ,sy0 ,sy1 5 5)
         (if (and (<= nx (uint 8)) (<= ny (uint 5)))
             (hzb-min-fixed ,depth ,sx0 ,sx1 ,sy0 ,sy1 8 5)
             (counted-fold (oy ny row-min 1.0)
               (let* ((y (+ ,sy0 oy)))
                 (counted-fold (ox nx cur-min row-min)
                   (min cur-min
                        (swizzle (texel-load ,depth (uvec2 (+ ,sx0 ox) y))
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
             (d (hzb-min-block scene-depth sx0 sx1 sy0 sy1)))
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

(define-shader-abstraction hzb-farthest (u0 u1 v0 v1 hzb finer)
  `(let* ((hzb-span (max (* (- ,u1 ,u0) 512.0)
                        (* (- ,v1 ,v0) 256.0)))
         ;; A finer level reduces false visibility from gaps outside
         ;; the footprint. With one extra level for trees the longer
         ;; side spans under four cells, at most five with both edges.
         (hzb-m (uint (clamp (- (floor (* 1.442695
                                          (log (max hzb-span 1.0))))
                                ,finer)
                             0.0 8.0)))
         (hzb-mw (shift-right (uint 512) hzb-m))
         (hzb-mh (shift-right (uint 256) hzb-m))
         (hzb-off (hzb-mip-offset hzb-m))
         (hzb-fw (float hzb-mw))
         (hzb-fh (float hzb-mh))
         (hzb-x0 (min (- hzb-mw (uint 1))
                      (uint (max 0.0 (floor (* ,u0 hzb-fw))))))
         (hzb-x1 (min (- hzb-mw (uint 1))
                      (uint (max 0.0 (floor (* ,u1 hzb-fw))))))
         (hzb-y0 (min (- hzb-mh (uint 1))
                      (uint (max 0.0 (floor (* ,v0 hzb-fh))))))
         (hzb-y1 (min (- hzb-mh (uint 1))
                      (uint (max 0.0 (floor (* ,v1 hzb-fh))))))
         (hzb-cols (+ (- hzb-x1 hzb-x0) (uint 1)))
         (hzb-rows (+ (- hzb-y1 hzb-y0) (uint 1)))
         (hzb-far
           (counted-fold (oy hzb-rows rows-min 1.0)
             (let* ((row (+ hzb-off (* (+ hzb-y0 oy) hzb-mw))))
               (counted-fold (ox hzb-cols cell-min rows-min)
                 (min cell-min (buffer-element ,hzb
                                 (+ row hzb-x0 ox))))))))
     hzb-far))

;;; True only when the padded bounding sphere (CENTRE, RADIUS) was strictly
;;; inside the previous frame's viewport and strictly behind the farthest
;;; occluder depth across its screen-space footprint (reversed-Z: near=1).
(define-shader-abstraction hzb-occluded (centre radius hzb-view hzb-eye
                                         hzb-cull hzb)
  `(let* ((hzb-on (> (swizzle ,hzb-eye :w) 0.5))
          (hzb-r ,radius)
          (hzb-to (- ,centre (swizzle ,hzb-eye :xyz)))
          (hzb-pclip (* ,hzb-view (vec4 hzb-to 1.0)))
          (hzb-pw (swizzle hzb-pclip :w))
          (hzb-inv-w (/ 1.0 (max hzb-pw 0.001)))
          (hzb-rw (* hzb-r (swizzle ,hzb-cull :w)))
          (hzb-near (- hzb-pw hzb-rw))
          (hzb-inv-near (/ 1.0 (max hzb-near 0.5)))
          (hzb-nx (* (swizzle hzb-pclip :x) hzb-inv-w))
          (hzb-ny (* (swizzle hzb-pclip :y) hzb-inv-w))
          ;; Perspective divides by a different w at each point on the
          ;; sphere. See hzb_cull_lanes for the numerator bound.
          (hzb-bx (* hzb-nx (swizzle ,hzb-cull :w)))
          (hzb-by (* hzb-ny (swizzle ,hzb-cull :w)))
          (hzb-rx (* hzb-r hzb-inv-near
                     (sqrt (+ (swizzle ,hzb-cull :x) (* hzb-bx hzb-bx)))))
          (hzb-ry (* hzb-r hzb-inv-near
                     (sqrt (+ (swizzle ,hzb-cull :y) (* hzb-by hzb-by)))))
          (hzb-u0 (+ (* (- hzb-nx hzb-rx) 0.5) 0.5))
          (hzb-u1 (+ (* (+ hzb-nx hzb-rx) 0.5) 0.5))
          (hzb-v0 (- 0.5 (* (+ hzb-ny hzb-ry) 0.5)))
          (hzb-v1 (- 0.5 (* (- hzb-ny hzb-ry) 0.5)))
          ;; In reversed Z the largest z / w is the nearest depth.
          ;; Moving along the eye ray underestimates it off axis.
          (hzb-z-near (* (+ (swizzle hzb-pclip :z)
                            (* hzb-r (swizzle ,hzb-cull :z)))
                         hzb-inv-near))
          (hzb-valid (and hzb-on (> hzb-near 1.5)
                          (> hzb-u0 0.02) (< hzb-u1 0.98)
                          (> hzb-v0 0.02) (< hzb-v1 0.98)))
          ;; Branch before any unsigned conversion or pyramid read.
          (hzb-far (only-where hzb-valid 0.0
                     (hzb-farthest hzb-u0 hzb-u1 hzb-v0 hzb-v1 ,hzb 1.0))))
     (and hzb-valid (< hzb-z-near (* hzb-far 0.992)))))
