(define-shader swell-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))
                 (trace :storage-buffer :binding 1 :element :vec4)))
  (let* ((x (* (swizzle uv :x) 256.0))
         (y (* (- 0.5 (swizzle uv :y)) 2.4))
         (a (buffer-element trace (uint (floor x))))
         (b (buffer-element trace (uint (+ (floor x) 1.0))))
         (h (swizzle (mix a b (fract x)) :x))
         (sky (mix (vec3 0.32 0.57 0.73) (vec3 1.0 0.83 0.57)
                   (swizzle uv :y)))
         (sea (mix (vec3 0.02 0.16 0.27) (vec3 0.11 0.56 0.61)
                   (smoothstep -1.2 0.1 y)))
         (slice (mix sea sky (smoothstep -0.006 0.006 (- y h))))
         (rule (abs (- (fract (+ (* y 2.0) 0.5)) 0.5)))
         (grid (mix slice (vec3 1.0 1.0 0.9)
                    (* 0.36 (- 1.0 (smoothstep 0.006 0.014 rule))))))
    (set-output color (vec4 (mix (vec3 1.0 1.0 1.0) grid
                                 (smoothstep 0.008 0.014 (abs (- y h)))) 1.0))))

(define-shader-program swell :vertex present-vertex :fragment swell-fragment)
