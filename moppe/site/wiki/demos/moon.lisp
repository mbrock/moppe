;;; A telescope fixed on the moon. Vary the light and the star field
;;; independently instead of advancing the game's clock.
(define-shader moon-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((p (* (- uv (vec2 0.5 0.5)) (vec2 2.0 -1.0)))
         (axis (vec3 1.0 0.0 0.0))
         (centre (vec3 0.0 0.6 0.8))
         (ray (normalize (+ centre (* axis (swizzle p :x) (swizzle knobs :z))
                            (* (vec3 0.0 0.8 -0.6) (swizzle p :y) (swizzle knobs :z)))))
         (angle (* (swizzle knobs :x) 0.01745329252))
         (sun (+ (* axis (sin angle)) (* centre (cos angle))))
         (stars (turned ray (vec3 0.0 1.0 0.0) (* 0.01745329252 (swizzle knobs :y))))
         (glow (* 0.5 (- 1.0 (cos angle)) (swizzle knobs :w)))
         (scene (night-sky ray stars sun centre glow 0.0 0.0)))
    (set-output color (vec4 (aces (+ scene (vec3 0.003 0.006 0.018))) 1.0))))

(define-shader-program moon :vertex present-vertex :fragment moon-fragment)
