;;; The height in radiance.w is bilinear between texel centres. Store
;;; each patch as h + x*dx + z*dz + x*z*twist in half-metre coordinates.
;;; The last four rows build one pair of parallel planes per 8x8 block.
;;; Fit the mean slope of opposite edges, then move the planes out until
;;; they enclose all 81 vertices. A bilinear patch minus a plane is still
;;; bilinear. Its extrema on a cell are at the corners.
(define-shader-abstraction ground-level (point)
  `(swizzle (texel-load radiance
               (min ,point (uvec2 (uint 255) (uint 255)))) :w))

(define-shader ground-cells-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((radiance :texture-2d :binding 0)
                 (cells :storage-buffer :binding 1 :element :vec4
                        :access :read-write)))
  (let* ((x (swizzle invocation :x))
         (z (swizzle invocation :y))
         (key (+ x (* z (uint 256)))))
    (when (< z (uint 256))
      (let* ((a (ground-level (uvec2 x z)))
             (b (ground-level (uvec2 (+ x (uint 1)) z)))
             (c (ground-level (uvec2 x (+ z (uint 1)))))
             (d (ground-level (uvec2 (+ x (uint 1)) (+ z (uint 1))))))
        (set-buffer-element cells key
          (vec4 a (- b a) (- c a) (- (+ a d) b c)))))
    (when (and (>= z (uint 256)) (< z (uint 260)))
      (let* ((index (- key (uint 65536)))
             (u (* (mod index (uint 32)) (uint 8)))
             (v (* (/ index (uint 32)) (uint 8)))
             (a (ground-level (uvec2 u v)))
             (b (ground-level (uvec2 (+ u (uint 8)) v)))
             (c (ground-level (uvec2 u (+ v (uint 8)))))
             (d (ground-level (uvec2 (+ u (uint 8)) (+ v (uint 8)))))
             (slope (* 0.0625 (vec2 (- (+ b d) a c) (- (+ c d) a b))))
             (span
               (counted-fold (i (uint 81) ends (vec2 a a))
                 (let* ((dx (mod i (uint 9)))
                        (dz (/ i (uint 9)))
                        (h (ground-level (uvec2 (+ u dx) (+ v dz))))
                        (y (- h (dot slope (vec2 (float dx) (float dz))))))
                   (vec2 (min y (swizzle ends :x))
                         (max y (swizzle ends :y)))))))
        (set-buffer-element cells key (vec4 slope span))))))

(define-shader-program ground-cells
  :compute ground-cells-compute)

;;; Coefficients of the signed vertical gap along a ray in this cell.
(define-shader-function ground-gap (h uv velocity y rise)
  (let* ((twist (swizzle h :w))
         (gradient (+ (swizzle h :yz) (* twist (swizzle uv :yx))))
         (a (* -1.0 twist (swizzle velocity :x) (swizzle velocity :y)))
         (b (- rise (dot velocity gradient)))
         (c (- y (swizzle h :x) (dot uv (swizzle h :yz))
               (* twist (swizzle uv :x) (swizzle uv :y)))))
    (vec3 a b c)))

;;; The visible bed can dip under the half-metre grid. A ray that
;;; starts just inside and points further in has no entering root.
;;; For ambient visibility, test the local tangent on that side only.
;;; Keep the true intersections for lamps and reflected radiance.
(define-shader-abstraction ground-interior (start ray offset cell-width)
  `(let* ((pitch ,cell-width)
          (q (- (/ (+ ,offset (swizzle ,start :xz)) pitch)
                (vec2 0.5 0.5)))
          (index (floor q))
          (cell (uvec2 (clamp index (vec2 0.0 0.0) (vec2 254.0 254.0))))
          (h (buffer-element cells (+ (swizzle cell :x)
                                      (* (uint 256) (swizzle cell :y)))))
          (gap (ground-gap h (- q index) (/ (swizzle ,ray :xz) pitch)
                            (+ 0.03 (swizzle ,start :y)) (swizzle ,ray :y)))
          (margin (min q (- (vec2 255.0 255.0) q))))
     (* (smoothstep -0.5 -0.15 (swizzle gap :z))
        (- 1.0 (smoothstep 0.0 0.008 (swizzle gap :z)))
        (smoothstep 0.0 0.06 (- (swizzle gap :y)))
        (smoothstep 0.0 1.0 (min (swizzle margin :x) (swizzle margin :y))))))

;;; Intersect the actual bilinear cell. Along a ray the signed gap is
;;; a*t*t + b*t + c. The entering root has negative derivative. Use
;;; whichever of the two equivalent forms avoids cancellation. This
;;; also gives -c/b on a planar slope without dividing by the twist.
(define-shader-function ground-entry (h uv velocity y rise begin end)
  (let* ((gap (ground-gap h uv velocity y rise))
         (a (swizzle gap :x))
         (b (swizzle gap :y))
         (c (swizzle gap :z))
         (disc (- (* b b) (* 4.0 a c)))
         (root (sqrt (max 0.0 disc)))
         (dt (if (<= b 0.0)
                 (/ (* 2.0 c) (max 0.00000001 (- root b)))
                 (if (< a 0.0) (/ (+ b root) (* -2.0 a)) -1.0)))
         (hit (+ begin dt)))
    ;; At the shared edge, allow the two local polynomials to
    ;; disagree by a few micrometres of travel.
    (if (and (> disc 0.0) (> hit 0.00001)
             (>= dt -0.0000014) (<= hit (+ end 0.0000014)))
        hit 0.0)))

;;; Advance all tied axes at a grid corner. Compute times relative to
;;; the start of the ray even after many crossings. A ray almost
;;; parallel to a grid line may round its entry back onto that line.
;;; Always move forward, even through a zero-length interval.
(define-shader-function ground-step
    (q inverse sign-v face index size begin limit)
  (let* ((edge (* size (+ index face)))
         (next (* (- edge q) inverse))
         (tx (swizzle next :x))
         (tz (swizzle next :y))
         (step (vec2 (if (<= tx tz) 1.0 0.0) (if (<= tz tx) 1.0 0.0))))
    (vec3 (+ index (* step sign-v)) (clamp (min tx tz) begin limit))))

;;; Only cells between the two enclosing planes can contain a root.
(define-shader-abstraction cross-ground-block (lo hi)
  `(let* ((uv-start (clamp (+ origin (* velocity ,lo))
                           (vec2 0.0 0.0) (vec2 254.99998 254.99998)))
          (span (max 0.0 (- ,hi ,lo)))
          (count (uint (+ 3.0 (* speed span))))
          (walk
            (counted-fold (k count cursor (vec4 (floor uv-start) ,lo 0.0))
              (let* ((at (swizzle cursor :z)))
                (if (or (> (swizzle cursor :w) 0.0) (>= at ,hi))
                    cursor
                    (let* ((cell (swizzle cursor :xy))
                           (step (ground-step origin inverse sign-v face
                                              cell 1.0 at ,hi))
                           (end (swizzle step :z))
                           (coord (uvec2 (clamp cell (vec2 0.0 0.0)
                                               (vec2 254.0 254.0))))
                           (key (+ (swizzle coord :x)
                                   (* (uint 256) (swizzle coord :y))))
                           (h (buffer-element cells key))
                           (uv (- (+ origin (* velocity at)) cell))
                           (hit (ground-entry h uv velocity
                                    (+ height (* rise at)) rise at end)))
                      (vec4 step hit)))))))
     (swizzle walk :w)))

;;; Clip to the actual patch domain, from the first to the last texel
;;; centre. A walk crosses at most one more cell than the sum of the
;;; two rounded-up axis spans. The extra two steps cover both partial
;;; cells at the ends. A nearer mesh truncates both walks.
(define-shader-abstraction ground-crossing (start ray bound offset cell-width)
  `(let* ((pitch ,cell-width)
          (delta ,offset)
          (origin (- (/ (+ delta (swizzle ,start :xz)) pitch)
                     (vec2 0.5 0.5)))
          (height (+ 0.03 (swizzle ,start :y)))
          (rise (swizzle ,ray :y))
          (velocity (/ (swizzle ,ray :xz) pitch))
          (speed (+ (abs (swizzle velocity :x)) (abs (swizzle velocity :y))))
          (sign-v (vec2 (if (< (swizzle velocity :x) 0.0) -1.0 1.0)
                        (if (< (swizzle velocity :y) 0.0) -1.0 1.0)))
          (face (+ (vec2 0.5 0.5) (* 0.5 sign-v)))
          (inverse (/ sign-v (max (abs velocity)
                                  (vec2 0.0000001 0.0000001))))
          (a (* (- (* 255.0 (- (vec2 1.0 1.0) face)) origin) inverse))
          (b (* (- (* 255.0 face) origin) inverse))
          (begin (max 0.0 (max (swizzle a :x) (swizzle a :y))))
          (end (min ,bound (min (swizzle b :x) (swizzle b :y))))
          (first (clamp (floor (* 0.125 (+ origin (* velocity begin))))
                        (vec2 0.0 0.0) (vec2 31.0 31.0)))
          (count (uint (+ 3.0 (* 0.125 speed (max 0.0 (- end begin))))))
          (walk
            (counted-fold (k count state (vec4 first begin 0.0))
              (let* ((at (swizzle state :z)))
                (if (or (> (swizzle state :w) 0.0) (>= at end))
                    state
                    (let* ((tile (swizzle state :xy))
                           (step (ground-step origin inverse sign-v face
                                              tile 8.0 at end))
                           (exit (swizzle step :z))
                           (coord (uvec2 (clamp tile (vec2 0.0 0.0)
                                               (vec2 31.0 31.0))))
                           (key (+ (uint 65536) (swizzle coord :x)
                                   (* (uint 32) (swizzle coord :y))))
                           (bounds (buffer-element cells key))
                           (slope (swizzle bounds :xy))
                           (offset (- height
                                      (dot slope (- origin (* tile 8.0)))))
                           (rate (- rise (dot slope velocity)))
                           (inv (/ (if (< rate 0.0) -1.0 1.0)
                                   (max 0.0000001 (abs rate))))
                           (times (* inv (- (+ (swizzle bounds :zw)
                                               (vec2 -0.0001 0.0001))
                                            (vec2 offset offset))))
                           (t1 (swizzle times :x))
                           (t2 (swizzle times :y))
                           (lo (max at (min t1 t2)))
                           (hi (min exit (max t1 t2)))
                           (hit (if (< lo hi)
                                    (cross-ground-block lo hi) 0.0)))
                      (vec4 step hit)))))))
     (swizzle walk :w)))
