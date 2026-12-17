(define-shader coordinates-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((cells (vec2 16.0 8.0))
         (p (if (> (swizzle knobs :z) 0.5)
                (/ (+ (floor (* uv cells)) (vec2 0.5 0.5)) cells) uv))
         (delta (abs (- uv (swizzle knobs :xy))))
         (gap (min (* 2.0 (swizzle delta :x)) (swizzle delta :y)))
         (ink (if (< gap 0.002) (vec3 1.0 1.0 1.0) (vec3 0.0 0.0 0.0))))
    (set-output color (vec4 (if (< gap 0.005) ink (vec3 p 0.18)) 1.0))))

(define-shader-program coordinates :vertex present-vertex :fragment coordinates-fragment)
