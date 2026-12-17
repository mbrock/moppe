;;; Two plan views of a 6 km square. Stand in for the cloud shadow
;;; buffer with one drifting patch, sampled in cloud-base coordinates.
(define-shader shadows-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((p (* (- uv (vec2 0.5 0.5)) 6000.0))
         (a (* (swizzle knobs :x) 0.01745329252))
         (sun (vec3 (cos a) (sin a) 0.0))
         (world (vec3 (swizzle p :x) (swizzle knobs :y) (swizzle p :y)))
         (entry (cloud-base-entry world sun))
         (ground (swizzle knobs :w))
         (q (+ (* (mix p entry ground) 0.001) (cloud-wind (swizzle knobs :z))))
         (billows (wiki-ridge (+ (* q 1.6) (vec2 3.2 8.1))))
         (cloud (smoothstep 0.0 0.55
                            (- (+ 0.47 (* billows 10.0)) (sqrt (dot q q)))))
         (deck (mix (vec3 0.052 0.22 0.47) (* (vec3 1.0 1.0 1.0)
                     (+ 0.31 (* 9.0 billows))) cloud))
         (land (* (vec3 0.36 0.53 0.13) (- 1.0 (* 0.87 cloud))))
         (cell (abs (- (fract (* p 0.001)) (vec2 0.5 0.5))))
         (grid (smoothstep 0.486 0.498 (max (swizzle cell :x) (swizzle cell :y))))
         (scene (mix (mix deck land ground) (vec3 1.0 1.0 1.0) (* 0.12 grid))))
    (set-output color (vec4 (aces scene) 1.0))))

(define-shader-program shadows :vertex present-vertex :fragment shadows-fragment)
