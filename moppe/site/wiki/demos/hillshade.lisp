;;; Slopes of a synthetic landscape: a dome and two crossing waves.
(define-shader hillshade-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((p (- uv (vec2 0.5 0.5)))
         (x (swizzle p :x))
         (z (swizzle p :y))
         (hill (* p 8.0 (exp (* -12.0 (dot p p)))))
         (ridge (cos (+ (* 39.0 x) (* 24.0 z))))
         (wave (cos (- (* 25.0 x) (* 95.0 z))))
         (tilt (* (swizzle knobs :x)
                  (+ hill (* ridge (vec2 0.39 0.24))
                     (* wave (vec2 0.1 -0.38)))))
         (unit (normalize (vec3 (swizzle tilt :x) 1.0 (swizzle tilt :y))))
         (xz (swizzle unit :xz))
         (n (unpack-normal xz))
         (az (* 0.017453293 (swizzle knobs :y)))
         (light (normalize (vec3 (cos az) 0.6 (sin az))))
         (lit (max 0.0 (dot n light)))
         (shade (mix (vec3 0.09 0.17 0.24) (vec3 1.0 0.87 0.62) lit))
         (packed (vec3 (+ 0.5 (* 0.5 (swizzle xz :x))) 0.18
                       (+ 0.5 (* 0.5 (swizzle xz :y)))))
         (up (* (swizzle n :y) (vec3 1.0 1.0 1.0)))
         (result (mix shade up (swizzle knobs :z))))
    (set-output color (vec4 (mix packed result (swizzle knobs :w)) 1.0))))

(define-shader-program hillshade :vertex present-vertex :fragment hillshade-fragment)
