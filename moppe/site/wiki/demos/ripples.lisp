(define-shader ripples-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((foot (* (swizzle knobs :y) (swizzle knobs :w)))
         (r (ripple-octave (* uv 5.0) (swizzle knobs :x) 0.8 0.6 (uint 11) foot))
         (shade (+ 0.5 (* 0.48 (swizzle r :x))))
         (water (mix (vec3 0.02 0.14 0.23) (vec3 0.95 0.92 0.78) shade))
         (bar (if (< (swizzle uv :x) (/ (swizzle r :z) 0.373119))
                  (vec3 1.0 0.72 0.25) (vec3 0.06 0.17 0.21))))
    (set-output color (vec4 (if (> (swizzle uv :y) 0.94) bar water) 1.0))))

(define-shader-program ripples :vertex present-vertex :fragment ripples-fragment)
