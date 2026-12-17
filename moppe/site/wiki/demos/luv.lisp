(define-shader luv-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((x (swizzle uv :x))
         (y (swizzle uv :y))
         (near (+ 0.81 (* 0.09 (sin (* x 8.0)))
                  (* -1.5 (wiki-ridge (vec2 (* 5.0 x) 4.2)))))
         (far (- 0.67 (* 2.7 (wiki-ridge (vec2 (* 4.0 x) 2.1)))))
         (metres (if (> y near) 200.0 (if (> y far) 1200.0 0.0)))
         (veil (distance-fog metres (swizzle knobs :x)))
         (air (vec3 1.0 0.79 0.57))
         (rock (mix (vec3 0.055 0.16 0.24) air veil)))
    (set-output color (vec4 (if (= metres 0.0) air rock) 1.0))))

(define-shader-program luv :vertex present-vertex :fragment luv-fragment)
