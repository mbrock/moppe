(define-shader frame-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((size (swizzle knobs :x))
         (sample-uv (/ (+ (floor (* uv size)) (vec2 0.5 0.5)) size))
         (scene (wiki-lake sample-uv (swizzle knobs :y) 1.0 1.0))
         (display (aces (* scene (expt 2.0 (swizzle knobs :z)))))
         (d (- uv (vec2 0.5 0.5)))
         (ring (abs (- (sqrt (dot d d)) 0.09)))
         (ink (if (< ring 0.003) (vec3 1.0 1.0 1.0) (vec3 0.0 0.0 0.0)))
         (hud (if (< ring 0.006) ink display)))
    (set-output color (vec4 (if (> (swizzle knobs :w) 0.5) hud
                                (gamma-encode scene)) 1.0))))

(define-shader-program frame :vertex present-vertex :fragment frame-fragment)
