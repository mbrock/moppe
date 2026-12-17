(define-shader tonemapping-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((lake (wiki-lake uv 9.0 1.0 1.0))
         (step-index (floor (* 9.0 (swizzle uv :x))))
         (wedge (* (vec3 1.0 1.0 1.0) (expt 2.0 (- step-index 5.0))))
         (scene (if (and (> (swizzle knobs :z) 0.5) (> (swizzle uv :y) 0.88))
                    wedge lake))
         (exposed (* scene (expt 2.0 (swizzle knobs :x))))
         (display (if (> (swizzle knobs :y) 0.5) (aces exposed)
                      (gamma-encode exposed))))
    (set-output color (vec4 display 1.0))))

(define-shader-program tonemapping :vertex present-vertex :fragment tonemapping-fragment)
