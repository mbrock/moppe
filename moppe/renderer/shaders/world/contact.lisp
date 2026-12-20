;;; A camera-local index over real feet, sections and trunks. See
;;; contact_grid.hh. Relative coordinates keep the joints legible at 80 km.
;;; The grid accelerates the search. It does not quantize the answer.

(define-shader-function contact-distance (offset shape axes)
  (let* ((d (- offset (swizzle shape :xy)))
         (w (swizzle shape :z))
         (l (swizzle axes :z)))
    (if (> l 0.0)
        (let* ((axis (swizzle axes :xy))
               (across (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
               (q (- (abs (vec2 (dot axis d) (dot across d))) (vec2 l w)))
               (outside (max q (vec2 0.0 0.0))))
          (+ (sqrt (dot outside outside))
             (min 0.0 (max (swizzle q :x) (swizzle q :y)))))
        (- (sqrt (dot d d)) w))))

;;; x signed metres to the closest solid, y material, z view, w fade.
;;; An empty view binds just row zero. Keep it a valid address even on a
;;; backend that speculates both branches of a selection.
(define-shader-abstraction contact-at (relative)
  `(let* ((at (buffer-element contacts (uint 0)))
          (p ,relative)
          (radius2 (dot p p))
          (side (swizzle at :y))
          (on (and (> side 0.0) (< radius2 576.0))))
     (only-where on (vec4 1.0 0.0 0.0 0.0)
       (let* ((cell (+ (* p (swizzle at :z)) (* side (vec2 0.5 0.5))))
              (last (max 0.0 (- side 1.0)))
              (ix (clamp (floor (swizzle cell :x)) 0.0 last))
              (iz (clamp (floor (swizzle cell :y)) 0.0 last))
              (i (+ ix (* side iz)))
              (row (if on (uint (+ 1.0 i)) (uint 0)))
              (span (buffer-element contacts row))
              (near (counted-fold (k (uint (swizzle span :y))
                                     best (vec2 (swizzle at :w) 0.0))
                      (let* ((j (+ (uint (swizzle span :x)) (* k (uint 2))))
                             (shape (buffer-element contacts j))
                             (axes (buffer-element contacts (+ j (uint 1))))
                             (d (contact-distance p shape axes)))
                        (if (< d (swizzle best :x))
                            (vec2 d (swizzle shape :w)) best)))))
         (vec4 near (swizzle at :x)
               (- 1.0 (smoothstep 324.0 576.0 radius2)))))))

;;; The individual shoot and the distant sward read the same opening.
;;; Don't reject a whole 44 cm patch because one foot crosses it.
(define-shader-function contact-cover (hit)
  (let* ((d (swizzle hit :x))
         (edge (if (< (swizzle hit :y) 1.5) 0.115 0.036)))
    (mix 1.0 (smoothstep edge (+ edge 0.056) d) (swizzle hit :w))))

;;; A narrow competition between litter and turf. Resolve the edge with
;;; the existing grain and the footprint of this pixel. Leave the snow.
(define-shader-function contact-soil (base hit xz micro pixel snow)
  (only-where (< (swizzle hit :x) 0.5) base
    (let* ((d (swizzle hit :x))
           (bark (< (swizzle hit :y) 1.5))
           (h (value-noise (* xz 9.0)))
           (grain (swizzle micro :w))
           (fray (+ (* 0.17 (- h 0.5)) (* 0.21 (- grain 0.5))))
           (width (if bark 0.21 0.082))
           (signed (- d (+ width fray)))
           (aa (clamp pixel 0.007 0.065))
           (soil (* (- 1.0 (smoothstep (- 0.0 aa) aa signed))
                    (- 1.0 snow) (swizzle hit :w)))
           (tint (if bark (vec3 0.080 0.040 0.016)
                          (vec3 0.056 0.045 0.028)))
           (fleck (+ 0.42 (* 0.48 h) (* 0.88 grain))))
      (mix base (* (+ (* 0.28 base) (* 0.72 tint)) fleck) soil))))

(define-shader-function contact-ao (hit)
  (let* ((range (if (< (swizzle hit :y) 1.5) 0.19 0.088))
         (crease (- 1.0 (smoothstep -0.024 range (swizzle hit :x)))))
    (- 1.0 (* 0.86 crease crease (swizzle hit :w)))))

;;; A diagnostic every ten centimetres. Same contour across wet and dry.
(define-shader-function contact-view (hit lit footprint)
  (only-where (and (> (swizzle hit :z) 1.5) (< (swizzle hit :x) 0.55))
      lit
    (let* ((d (swizzle hit :x))
           (width (max 0.04 (* 7.0 footprint)))
           (period (abs (- (fract (+ (* 10.0 d) 0.5)) 0.5)))
           (line (* (- 1.0 (smoothstep 0.0 width period))
                    (- 1.0 (smoothstep 0.02 0.06 footprint))))
           (tint (if (< (swizzle hit :y) 1.5)
                     (vec3 0.025 0.56 0.47) (vec3 0.99 0.27 0.039)))
           (fill (mix (* tint (if (< d 0.0) 0.23 1.0))
                      (vec3 1.0 1.0 0.82) line)))
      (mix lit fill (* 0.87 (swizzle hit :w)
                       (- 1.0 (smoothstep 0.4 0.55 d)))))))
