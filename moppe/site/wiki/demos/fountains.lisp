(define-shader fountains-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((p (- (* uv (vec2 2.0 1.0)) (vec2 1.0 0.5)))
         (spacing (swizzle knobs :y))
         (jet (* spacing (floor (+ 0.5 (/ (swizzle p :x) spacing)))))
         (local (- p (vec2 jet 0.0)))
         (angle (* 0.017453293 (swizzle knobs :z)))
         (view (vec3 0.0 (sin angle) (- 0.0 (cos angle))))
         (sun (vec3 0.0 0.5 0.8660254))
         (pool (fountain-pool local (swizzle knobs :x) view sun
                              (vec3 1.0 0.87 0.63) (vec3 0.27 0.35 0.44)
                              sun (vec3 0.64 0.68 0.75) 1.0 0.1)))
    (set-output color (vec4 (aces (swizzle pool :xyz)) 1.0))))

(define-shader-program fountains :vertex present-vertex :fragment fountains-fragment)
