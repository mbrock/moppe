;;; The strand shader uses both fine sediment and proximity to sea level
;;; for sand. Keep some shingle, but leave peat, rock and the swash bare.
(define-shader-function sea-buckthorn-bed (xz above-sea shore n wet canopy
                                          soil sediment)
  (let* ((strand (* (smoothstep 0.16 0.72 above-sea)
                    (- 1.0 (smoothstep 2.8 5.0 above-sea))
                    (smoothstep 0.45 1.5 shore)
                    (- 1.0 (smoothstep 4.0 7.9 shore))))
         (sand (max (smoothstep 0.18 0.55 sediment)
                    (- 1.0 (smoothstep 1.0 3.0 above-sea))))
         (open (* (- 1.0 (smoothstep 0.08 0.36 canopy))
                  (smoothstep -0.52 -0.04 (swizzle n :z))))
         (colony (smoothstep 0.52 0.73
                   (+ (* 0.75 (value-noise (* xz 0.09)))
                      (* 0.25 (value-noise (* xz 0.48)))))))
    (* strand open colony soil (+ 0.54 (* 0.46 sand))
       (smoothstep 0.78 0.94 (swizzle n :y))
       (- 1.0 (smoothstep 0.53 0.83 wet)))))
