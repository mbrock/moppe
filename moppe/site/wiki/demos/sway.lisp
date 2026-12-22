;;; A side elevation in horizontal slices. Sample the trunk separately
;;; so flutter can move a branch tip without tearing it off at the stem.
(define-shader sway-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((x (- (swizzle uv :x) 0.5))
         (h (/ (- 0.91 (swizzle uv :y)) 0.83))
         (rise (clamp h 0.0 1.0))
         (root (vec3 0.0 0.0 0.0))
         (fade (wind-weight root (vec3 0.0 0.0 (swizzle knobs :y))))
         (point (vec3 0.0 (* 12.0 rise) 0.0))
         (bend (* 0.28 rise rise))
         (time (swizzle knobs :x))
         (scale (* fade (/ 0.83 12.0) (swizzle knobs :z)))
         (stem (- x (* scale (swizzle
                              (wind-offset root point bend 0.0 time) :x))))
         (tip (smoothstep 0.01 0.16 (abs stem)))
         (flutter (* 0.28 tip (swizzle knobs :w)))
         (bough (- x (* scale (swizzle
                               (wind-offset root point bend flutter time) :x))))
         (row (* (- 1.0 h) 10.0))
         (layer (fract row))
         (width (+ 0.008 (* 0.035 (- 1.0 h))
                   (* 0.32 (- 1.0 h) (sqrt layer))))
         (needles (mix (vec3 0.06 0.24 0.23) (vec3 0.39 0.64 0.38)
                       (+ (* 0.5 layer) (* 0.4 rise))))
         (sky (mix (vec3 0.69 0.83 0.86) (vec3 1.0 0.93 0.77) (swizzle uv :y)))
         (ground (if (< h 0.0) (vec3 0.28 0.35 0.24) sky))
         (wood (if (and (>= h 0.0) (< h 1.0) (< (abs stem) 0.016))
                   (vec3 0.29 0.18 0.13) ground))
         (tree (if (and (>= h 0.2) (< h 1.0) (< (abs bough) width))
                   needles wood))
         (guide (and (< (abs x) 0.006) (> h 0.0) (< (fract (* h 24.0)) 0.52))))
    (set-output color (vec4 (if guide (vec3 1.0 0.63 0.21) tree) 1.0))))

(define-shader-program sway :vertex present-vertex :fragment sway-fragment)
