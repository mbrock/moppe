;;; Four cutouts. Assign the pixels on each a world position so HAZED
;;; sees both ends of the sight line, even when the camera climbs.
(define-shader valleys-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((x (- (swizzle uv :x) 0.5))
         (y (- 1.0 (swizzle uv :y)))
         (a (* (swizzle knobs :z) 0.01745329252))
         (sun (vec3 (* 0.96 (sin a)) 0.28 (* 0.96 (cos a))))
         (eye (vec3 0.0 (swizzle knobs :y) 0.0))
         (fog (vec4 0.46 0.59 0.76 (* 0.0001 (swizzle knobs :x))))
         (relief (vec4 0.0 600.0 0.0 (swizzle knobs :w)))
         (sky (water-sky (normalize (vec3 x (- y 0.42) 1.0)) sun
                         (swizzle fog :xyz) 0.0 0.0))
         (scene
           (counted-fold (i (uint 4) acc sky)
             (let* ((k (float i))
                    (d (* 500.0 (expt 2.0 (- 3.0 k))))
                    (ridge (wiki-ridge (vec2 (* 5.0 x) (+ 1.2 (* 4.4 k)))))
                    (base (- 0.49 (* 0.16 k)))
                    (h (+ base (* 1.9 ridge)))
                    (world (vec3 (* x d) (* 700.0 (max 0.0 (- y base))) d))
                    (land (hazed (vec3 0.018 0.055 0.053) world eye fog sun relief)))
               (if (< y h) land acc)))))
    (set-output color (vec4 (aces scene) 1.0))))

(define-shader-program valleys :vertex present-vertex :fragment valleys-fragment)
