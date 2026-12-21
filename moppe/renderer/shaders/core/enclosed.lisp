;;; Retained masonry, pavement and hardware under a roof. The visibility
;;; byte measures the aperture at this point on the lining. Weather and
;;; skylight enter through the ends, while the sources in the light grid
;;; reach deep into the rock. Use the same BRDF, depth, motion and guides
;;; as the open-air meshes. No discard or additional render pass.

;;; Local lights must be reflected in their own colour. In particular a
;;; grazing highlight on black bitumen is not modulated by the pigment.
;;; Give each extended lens a finite angular width. Broad indirect fill
;;; represents light scattered back from the surrounding pale concrete.
(define-shader-function enclosed-beam (beam axis n eye damp finish)
  (let* ((power (swizzle beam :w))
         (to-light (* -1.0 (swizzle beam :xyz)))
         (cosine (dot n to-light))
         (nl (max 0.0 cosine))
         (fixture (< (swizzle axis :w) -2.5))
         (albedo (swizzle finish :xyz))
         (diffuse (* albedo power
                     (+ (* 0.88 nl) (if fixture 0.19 0.055)))))
    (only-where (and (> nl 0.0) (> power 0.0001)) diffuse
      (let* ((h (+ eye to-light))
             (mid (/ h (sqrt (max (dot h h) 0.000001))))
             (nh (clamp (dot n mid) 0.0 1.0))
             (vh (clamp (dot eye mid) 0.0 1.0))
             (nv (max 0.001 (dot n eye)))
             (r (swizzle finish :w))
             (a2 (+ (* r r r r) (if fixture 0.0025 0.004)))
             (f (mix (mix 0.04 0.024 damp) 1.0 (expt (- 1.0 vh) 5.0)))
             (glint (* f power nl 3.14159265 (ggx nh a2) (smith nl nv a2))))
        (+ diffuse (vec3 glint glint glint))))))

(define-scene-fragment enclosed-fragment (:surface)
    (:stage :fragment
     :inputs #.*mesh-varyings*
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (picture :texture-2d :binding 0)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((camera (swizzle camera-position :xyz))
         (world (+ relative camera))
         (eye (normalize (* -1.0 relative)))
         (face (normalize (+ surface-normal (vec3 0.0 0.00001 0.0))))
         (px (derivative-x relative))
         (py (derivative-y relative))
         (tx (derivative-x uv))
         (ty (derivative-y uv))
         (texel (sample picture linear-repeat uv))
         (tile (< (swizzle shading :z) -0.998))
         (aperture (swizzle finish-extra :y))
         (sun (swizzle sun-direction :xyz))
         (sky (swizzle sky-sun :xyz))
         ;; Clear coat is the local fraction of polished or damp
         ;; aggregate. Rain carried in by tyres darkens the first metres.
         (water (* aperture (swizzle light-grid :w)))
         (damp (clamp (+ (swizzle made :z) (* water 0.68)) 0.0 1.0))
         (slopes (* (- 1.0 (* damp 0.63))
                    (* 3.0 (- (swizzle texel :yz) (vec2 0.5 0.5)))))
         (n (if tile (relief-normal face slopes px py tx ty) face))
         (dx (derivative-x n))
         (dy (derivative-y n))
         (variance (min 0.16 (* 0.21 (+ (dot dx dx) (dot dy dy)))))
         (micro (if tile (swizzle texel :x) 1.0))
         (albedo (* (swizzle tint :xyz) micro (- 1.0 (* water 0.22))))
         (base (mix (swizzle made :y) 0.195 damp))
         (rough (clamp (sqrt (+ (* base base) variance)) 0.18 1.0))
         (finish (vec4 (swizzle made :x) rough 0.0 0.502))
         (lamps (lamp-grid (* -1.0 relative) n damp (vec4 albedo rough)
                            enclosed-beam))
         (incidence (clamp (dot face sun) 0.0 1.0))
         (receiver (+ relative (* face 0.017)))
         (direct (only-where (> aperture 0.02) 0.0
                   (* (smoothstep 0.02 0.48 aperture)
                      (sun-lit-relative shadow-map shadow-compare
                                        receiver world
                                        (mix 0.18 0.045 incidence) 0.5))))
         (daylight (* (swizzle ambient :xyz) aperture
                      (+ 0.78 (* 0.19 (swizzle n :y)))))
         (sunlight (* (swizzle sun-diffuse :xyz)
                      (* direct (max (dot n sun) 0.0))))
         (fire (fire-light lamp lamp-color world n))
         (lit (material-light albedo finish n eye sun
                              (+ daylight sunlight fire)
                              (* (swizzle sun-specular :xyz) direct)
                              (swizzle ambient :xyz) sky
                              (swizzle fog-color :xyz)
                              (swizzle sun-direction :w) (swizzle relief :w)
                              (* aperture 0.75) 1.0 1.0))
         (light (mix (* 2.45 albedo) (+ (swizzle lit :xyz) lamps)
                     (swizzle shading :x)))
         (fogged (hazed light world camera fog-color sky relief)))
    (set-output color (vec4 fogged 1.0))
    (surface-motion (- (clip-uv then) (clip-uv here))
                    albedo n rough (swizzle made :x))))

(define-shader-program enclosed
  :vertex uber-vertex
  :fragment enclosed-fragment)
(define-shader-program enclosed-guided
  :vertex uber-vertex
  :fragment enclosed-fragment-guided)
