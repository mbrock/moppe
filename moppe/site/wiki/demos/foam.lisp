(define-shader foam-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((p (* uv 3.0))
         (field (mix (swizzle (foam-pattern p 0.005) :x)
                     (streaks p 0.42) (swizzle knobs :z)))
         (cover (foam-cover (swizzle knobs :x) field (swizzle knobs :y)))
         (ink (if (> (swizzle knobs :w) 0.5) cover field)))
    (set-output color (vec4 (mix (vec3 0.025 0.19 0.22) (vec3 1.0 1.0 0.94)
                                 ink) 1.0))))

(define-shader-program foam :vertex present-vertex :fragment foam-fragment)
