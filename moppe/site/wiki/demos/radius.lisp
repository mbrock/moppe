;;; Two hemispheres on a plane. Sample this height field in metres in
;;; place of a perspective depth texture, looking straight down.
(define-shader-function radius-stones (p)
  (let* ((a (+ p (vec2 0.56 0.18)))
         (b (- p (vec2 0.55 0.27))))
    (max (- 0.36 (dot a a)) (- 0.16 (dot b b)))))

(define-shader-function radius-slice (p dir radius start)
  (let* ((horizon
           (counted-fold (j (uint 3) h 0.0)
             (let* ((u (/ (+ (float j) start) 3.0))
                    (step (+ 0.008 (* u u radius)))
                    (z (sqrt (max 0.0 (radius-stones (+ p (* dir step))))))
                    (r2 (+ (* step step) (* z z)))
                    (d (/ z (sqrt r2)))
                    (weight (* (max 0.0 (- 1.0 (/ r2 (* radius radius))))
                               (smoothstep 0.02 0.14 d))))
               (max h (* d weight))))))
    (ao-arc 1.0 0.0 0.0 horizon)))

(define-shader radius-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((p (* 3.6 (- uv (vec2 0.5 0.5))))
         (stone (radius-stones p))
         (noise (interleaved-noise (floor (* uv 720.0))))
         (count (if (> (swizzle knobs :z) 0.5) 6.0 48.0))
         (shade
           (only-where (and (< stone 0.0) (> (swizzle knobs :y) 0.5)) 0.0
             (counted-fold (i (uint count) sum 0.0)
               (let* ((angle (* (/ 6.2831853 count) (+ noise (float i))))
                      (dir (vec2 (cos angle) (sin angle)))
                      (shift (fract (+ (* (float i) 0.618034) (* noise 6.0))))
                      (start (+ 0.15 (* 0.8 shift))))
                 (+ sum (radius-slice p dir (swizzle knobs :x) start))))))
         (sand (* (vec3 0.94 0.85 0.69) (- 1.0 (/ shade count))))
         (large (< (swizzle p :x) 0.04))
         (local (if large (+ p (vec2 0.56 0.18)) (- p (vec2 0.55 0.27))))
         (normal (normalize (vec3 local (sqrt (max 0.0 stone)))))
         (light (dot normal (vec3 -0.48 -0.64 0.6)))
         (clay (if large (vec3 0.32 0.56 0.59) (vec3 0.83 0.41 0.24)))
         (surface (* clay (+ 0.76 (* 0.36 light))))
         (scene (mix sand surface (smoothstep -0.004 0.004 stone))))
    (set-output color (vec4 scene 1.0))))

(define-shader-program radius :vertex present-vertex :fragment radius-fragment)
