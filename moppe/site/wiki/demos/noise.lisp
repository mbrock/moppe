(define-shader noise-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((xz (* uv (swizzle knobs :x)))
         (time (swizzle knobs :y))
         (pool (* (+ xz (* (vec2 1.1 0.45) time)) 0.0019))
         (coarse (if (> (swizzle knobs :z) 0.5) (mist-noise2 pool)
                     (mist-hash2 (floor pool))))
         (banks (/ (- (mist-banks xz time) 0.22) 1.56))
         (density (if (> (swizzle knobs :w) 0.5) banks coarse)))
    (set-output color (vec4 (mix (vec3 0.035 0.105 0.19)
                                 (vec3 1.0 0.93 0.78) density) 1.0))))

(define-shader-program noise :vertex present-vertex :fragment noise-fragment)
