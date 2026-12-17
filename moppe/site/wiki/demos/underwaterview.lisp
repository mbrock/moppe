(define-shader underwaterview-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((p (* uv 8.0))
         (tile (* 2.0 (fract (dot (floor p) (vec2 0.5 0.5)))))
         (card (mix (vec3 0.025 0.025 0.025) (vec3 0.9 0.9 0.9) tile))
         (running (swizzle knobs :w))
         (k (water-extinction running (* running (rapid (swizzle knobs :y)))))
         (through (exp (* k (- 0.0 (swizzle knobs :x)))))
         (haze (* (swizzle knobs :z) (vec3 0.015 0.055 0.035)))
         (seen (+ (* card through) (* haze (- (vec3 1.0 1.0 1.0) through)))))
    (set-output color (vec4 (gamma-encode seen) 1.0))))

(define-shader-program underwaterview :vertex present-vertex :fragment underwaterview-fragment)
