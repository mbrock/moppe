;;; Relative densities before the flower pass clears roads, yards and snow.
;;; Keep each scrub patch together as the camera moves between grass cells.
(define-shader-function shrub-beds (xz n wet canopy heather rise soil)
  (let* ((sun (smoothstep -0.42 0.06 (swizzle n :z)))
         (roots (* soil (smoothstep 0.70 0.94 (swizzle n :y))))
         (lowland (- 1.0 (smoothstep 0.23 0.47 rise)))
         (light (- 1.0 (smoothstep 0.12 0.51 canopy)))
         (fresh (* (smoothstep 0.06 0.24 wet)
                   (- 1.0 (smoothstep 0.43 0.69 wet)) (- 1.0 heather)))
         (juniper (* light (- 1.0 (smoothstep 0.25 0.49 wet))
                     (+ 0.28 (* 0.72 heather))
                     (- 1.0 (smoothstep 0.47 0.70 rise))
                     (smoothstep 0.58 0.81 (value-noise (* xz 0.11)))))
         (hazel (* lowland fresh (smoothstep 0.09 0.33 canopy)
                   (- 1.0 (smoothstep 0.62 0.87 canopy))
                   (smoothstep 0.56 0.79
                     (value-noise (+ (* xz 0.15) (vec2 7.3 12.0))))))
         (rose (* lowland fresh light sun
                  (smoothstep 0.64 0.87
                    (value-noise (+ (* xz 0.22) (vec2 31.0 8.5)))))))
    (* roots (vec3 juniper hazel rose))))
