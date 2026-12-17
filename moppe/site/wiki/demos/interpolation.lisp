(define-shader interpolation-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((top (/ (- 0.9 (swizzle uv :y)) 0.8))
         (right (- (/ (- (swizzle uv :x) 0.06) 0.88) (* 0.5 top)))
         (left (- 1.0 (+ top right)))
         (weight (if (> (swizzle knobs :z) 0.5) (/ top (swizzle knobs :y)) top))
         (rgb (/ (vec3 weight left right) (+ weight left right)))
         (stripe (fract (* 10.0 (swizzle rgb :x))))
         (paint (if (and (> (swizzle knobs :x) 0.5) (< stripe 0.055))
                    (vec3 1.0 1.0 1.0) rgb)))
    (set-output color (vec4 (if (< (min top (min left right)) 0.0)
                                (vec3 0.055 0.09 0.14) paint) 1.0))))

(define-shader-program interpolation :vertex present-vertex :fragment interpolation-fragment)
