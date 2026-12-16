;;; The ordinary scene remains forward shaded. Materials can leave two
;;; extra guides at the winning depth. Keep them packed for the bounce pass
;;; and split them into individual textures only for a denoising scaler.

(define-shader material-guides-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((diffuse :vec4 :location 0)
               (specular :vec4 :location 1)
               (roughness :vec4 :location 2)
               (change :vec4 :location 3))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (base-metal :texture-2d :binding 0)
                 (normal-rough :texture-2d :binding 1)
                 (scene :texture-2d :binding 2)
                 (motion :texture-2d :binding 3)
                 (history :texture-2d :binding 4)
                 (linear-clamp :sampler :binding 0)))
  (let* ((coord (uvec2 (swizzle pixel :xy)))
         (surface (texel-load base-metal coord))
         (base (swizzle surface :rgb))
         (metal (swizzle surface :w))
         (rough (swizzle (texel-load normal-rough coord) :w))
         ;; A moving lamp lights stationary ground. Following the surface
         ;; motion alone leaves a glowing trail where the light used to be.
         ;; Remove this frame's jitter before following the motion into the
         ;; same scene-linear history that the scaler already produced.
         (uv (ndc-uv (- ndc (swizzle temporal :zw))))
         (flow (swizzle (texel-load motion coord) :xy))
         (then-uv (+ uv flow))
         (was (swizzle (sample-level history linear-clamp then-uv 0.0) :rgb))
         (now (swizzle (texel-load scene coord) :rgb))
         ;; Subtract disagreement within the quad. This rejects isolated
         ;; changes in coverage (grass, spokes) but keeps changes in light
         ;; shared by the whole surface. Demand stronger agreement at rest
         ;; so the scaler can settle on a fine texture during a pause.
         (delta (- now was))
         (sum (+ now was))
         (dx (derivative-x delta))
         (dy (derivative-y delta))
         (variation (+ (dot dx dx) (dot dy dy)))
         (pixels (* flow (swizzle temporal :xy)))
         (moving (smoothstep 0.04 1.0 (dot pixels pixels)))
         (change-energy (- (dot delta delta)
                           (* (mix 8.0 0.5 moving) variation)))
         (error2 (/ change-energy (+ 0.000016 (dot sum sum))))
         (fresh (smoothstep 0.005 0.045 error2)))
    (set-output diffuse (vec4 (* base (- 1.0 metal)) 1.0))
    (set-output specular (vec4 (mix (vec3 0.04 0.04 0.04) base metal) 1.0))
    (set-output roughness (vec4 rough 0.0 0.0 1.0))
    (set-output change (vec4 fresh 0.0 0.0 1.0))))

(define-shader-program material-guides
  :vertex resolve-vertex
  :fragment material-guides-fragment)
