;;; Terrain snow, from its climatic coverage to displaced tracks, drift
;;; normals and lighting. WORLD composes it with ground, roads and rain.
;;; The terrain vertices and road ribbons use the same snow model.

;;; Compact active fires at the front. Skip the distance tests entirely
;;; when no camp is warm. Overlapping pools use the warmer one.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *thaw-slots*
    '(thaw-a thaw-b thaw-c thaw-d thaw-e thaw-f thaw-g thaw-h)))

(define-shader-abstraction thaw-range (point)
  (labels ((nearest (slots)
             (if (endp slots) 1.0
                 (let ((slot (first slots)))
                   `(only-where (> (representation (swizzle ,slot :z)) 0.0) 1.0
                      (let* ((d (representation
                                  (interpret
                                    (* (- ,point (swizzle ,slot :xy))
                                       (swizzle ,slot :z))
                                    :unit :one))))
                        (min (dot d d) ,(nearest (rest slots)))))))))
    (nearest *thaw-slots*)))

;;; Powder height and colour retreat together. Break up just the visible
;;; fringe with world-fixed clumps and the ground's fine grain.
(define-shader-abstraction snow-remaining (xz &optional micro)
  `(let* ((p (assume-quantity ,xz :quantity :plan-position :unit :metre))
          (r2 (thaw-range p)))
     (only-where (< r2 1.0) 1.0
       (let* ((r (sqrt r2))
              (rag ,(if micro
                        `(+ (* 0.22 (- (value-noise (* ,xz 2.4)) 0.5))
                            (* 0.14 (- (swizzle ,micro :x) 0.5)))
                        0.0)))
         (smoothstep 0.72 1.0 (+ r (* rag (smoothstep 0.55 0.76 r)
                                      (- 1.0 (smoothstep 0.9 1.0 r)))))))))

(define-shader-function thawed-soil (xz micro)
  (let* ((peat (value-noise (* xz 1.7)))
         (grain (- (swizzle micro :x) 0.5))
         (bed (mix (vec3 0.22 0.16 0.12) (vec3 0.45 0.38 0.25)
                   (smoothstep 0.15 0.87 (+ peat (* 0.55 grain))))))
    (* bed (+ 1.0 (* 0.45 grain)))))

;;; How much snow the broad plane holds; patch noise only breaks its edge.
;;; Prevailing maritime westerlies pack extra drift onto cool NNE-E leeward
;;; slopes and into wind-sheltered concave basins (cirque bowls and glacial
;;; snow valleys).
(define-shader-function snow-reach (rise support lee shelter wander)
  (* (smoothstep 0.63 0.79 (+ rise (* 0.06 lee) (* 0.13 shelter) wander))
     (smoothstep 0.55 0.78 support)))

(define-shader-function settled-powder (winter rise normal sheet)
  (let* ((lee (+ (* -0.80 (swizzle normal :z))
                 (* 0.60 (swizzle normal :x)))))
    (* (max winter (snow-reach rise (swizzle sheet :y) lee 0.0 0.0))
       (smoothstep 0.48 0.53 (swizzle sheet :x))
       (- 1.0 (smoothstep 0.74 0.87 (swizzle sheet :z)))
       (smoothstep 0.55 0.83 (swizzle normal :y)))))

;;; Low lenticular pillows stretched downwind. Height in metres and its
;;; two slopes: the same surface for the silhouette and the lighting.
(define-shader-function drift-profile (xz)
  (let* ((a (dot xz (vec2 0.86 0.32)))
         (b (dot xz (vec2 -0.14 0.31)))
         (c (dot xz (vec2 0.18 -0.09)))
         (phase (+ a (* 1.65 (sin b))))
         (crest (+ 0.50 (* 0.34 (sin phase)) (* 0.16 (sin c))))
         (slope (+ (* 0.34 (cos phase)
                      (+ (vec2 0.86 0.32) (* 1.65 (cos b) (vec2 -0.14 0.31))))
                   (* 0.16 (cos c) (vec2 0.18 -0.09)))))
    (vec3 (+ 0.035 (* 0.14 crest crest)) (* 0.28 crest slope))))

(define-shader-abstraction powder-height (xz)
  `(let* ((inv-span (swizzle snow-window :z))
          (uv (representation
               (interpret
                (* (- (assume-quantity ,xz :quantity :plan-position :unit :metre)
                      (swizzle snow-window :xy))
                   inv-span)
                :unit :one)))
          (edge (abs (- uv (vec2 0.5 0.5))))
          (span (max (swizzle edge :x) (swizzle edge :y)))
          ;; Feather smoothly to zero across the outer 8% of the window so
          ;; tracks fade naturally instead of snapping off or spiking normals.
          (fade (- 1.0 (smoothstep 0.415 0.492 span))))
     (only-where (and (> inv-span
                         (quantity 0.0 :quantity :inverse-length
                                       :unit ((:metre -1))))
                      (> fade 0.0))
         0.0
       (* (- (* (swizzle (sample-level snow-pack linear-repeat uv 0.0) :x)
                 2.007874) 1.007874)
          (representation (swizzle snow-window :w)) fade))))

;;; The valley floor and the rolled lip move in opposite directions
;;; against the view. Take a secant step along the view ray through the
;;; snow height field. Limit the travel at grazing angles: the steep
;;; near wall hides the bottom long before a ray can cross both tracks.
;;; Only displaced texels need the two additional reads.
(define-shader-abstraction powder-contact (xz normal eye-dir footprint)
  `(let* ((p ,xz)
          (h (powder-height p)))
     (only-where (and (> (abs h) 0.0007) (< ,footprint 0.17))
         (vec3 p h)
       (let* ((ratio (/ (swizzle ,normal :y)
                        (max 0.14 (dot ,normal ,eye-dir))))
              (along (* (swizzle ,eye-dir :xz) (min 1.68 ratio)
                        (- 1.0 (smoothstep 0.062 0.17 ,footprint))))
              (trial (powder-height (+ p (* along h))))
              (divisor (max 0.76 (- 2.0 (/ trial h))))
              (hit (+ p (* along (/ h divisor)))))
         (vec3 hit (powder-height hit))))))

;;; Coverage before cliffs, water and trails cut into the snowfield.
(define-shader-function snow-coverage (winter normal rise support shelter
                                        drift edge)
  (let* ((lee (+ (* -0.80 (swizzle normal :z)) (* 0.60 (swizzle normal :x))))
         (reach (max winter (snow-reach rise support lee shelter
                                        (* 0.10 (- drift 0.5))))))
    (smoothstep 0.29 0.68 (+ reach (* 0.52 edge)))))

(define-shader-function snow-tone (world patch fleck)
  (let* ((phase (+ (* 1.35 (swizzle world :x)) (* 0.48 (swizzle world :z))
                   (* 6.0 patch) (* 0.8 fleck)))
         (tone (+ 0.48 (* 0.26 patch) (* 0.14 (sin phase))
                  (* 0.12 (- fleck 0.5)))))
    (vec2 (clamp tone 0.0 1.0) (* 0.045 (cos phase)))))

;;; World-fixed micro-crystals of ice flash like pinpoint diamonds in direct
;;; sun. Filter their radius in cell units and fade cleanly with pixel
;;; footprint so distant snow never blooms into stretched white dots.
(define-shader-function crystal-glint (space pixel normal halfway)
  (let* ((cell (floor space))
         (jitter (vec2 (hash12 cell) (hash12 (+ cell (vec2 23.0 41.0)))))
         (offset (- (fract space) (+ (vec2 0.25 0.25) (* jitter 0.50))))
         (width (min 0.14 (+ 0.045 (* 0.45 pixel))))
         (facet-distance (+ (abs (swizzle offset :x)) (abs (swizzle offset :y))))
         (spot (- 1.0 (smoothstep 0.0 width facet-distance)))
         (tilt (- (* 2.0 jitter) (vec2 1.0 1.0)))
         (facet (normalize (+ (* normal (max 0.08 (- 1.0 (dot tilt tilt))))
                              (vec3 (swizzle tilt :x) 0.0 (swizzle tilt :y))))))
    (* spot (/ 0.0064 (* width width)) (- 1.0 (smoothstep 0.14 0.42 pixel))
       (smoothstep 0.94 0.997 (dot facet halfway)))))

;;; One field for the wind-packed bed and its flutes. Return height
;;; and both slopes. The flutes meander with the longer pillows, so
;;; their gradient must include the change of the warp, too.
(define-shader-function wind-bed (xz footprint)
  (let* ((wx (vec2 0.86 0.51))
         (wz (vec2 -0.51 0.86))
         (u (dot xz wx))
         (v (dot xz wz))
         (long-wave (value-noise-gradient (vec2 (* u 0.087) (* v 0.27))))
         (a (swizzle long-wave :x))
         (da (* (swizzle long-wave :yz) (vec2 0.087 0.27)))
         (big (- 1.0 (smoothstep 1.6 4.4 footprint)))
         (flute (value-noise-gradient
                  (vec2 (+ (* u 0.235) (* a 0.52))
                        (+ (* v 0.84) (* a 1.28) 7.3))))
         (b (swizzle flute :x))
         (db (+ (* (swizzle flute :yz) (vec2 0.235 0.84))
                (* da (dot (swizzle flute :yz) (vec2 0.52 1.28)))))
         (mid (- 1.0 (smoothstep 0.35 1.20 footprint)))
         ;; Rounded windward ramps and a sharper cut near the crest.
         (height (+ (* big a (+ 0.37 (* 0.22 a)))
                    (* mid b (+ 0.065 (* 0.15 b)))))
         (local (+ (* big da (+ 0.37 (* 0.44 a)))
                   (* mid db (+ 0.065 (* 0.30 b))))))
    (vec3 height (+ (* wx (swizzle local :x)) (* wz (swizzle local :y))))))

;;; Broken rims of refrozen crust, then an irregular grain close up.
;;; Filter each scale separately before the ridges become a shimmer.
(define-shader-function snow-crust (xz footprint)
  (only-where (< footprint 0.28) (vec2 0.0 0.0)
    (let* ((wx (vec2 0.92 0.39))
           (wz (vec2 -0.39 0.92))
           (ripples (value-noise-gradient
                      (vec2 (+ (* (dot xz wx) 1.05) 13.7)
                            (+ (* (dot xz wz) 3.40) 4.1))))
           (fine (* (- 1.0 (smoothstep 0.08 0.28 footprint))
                    (+ 0.018 (* 0.094 (smoothstep 0.38 0.76
                                             (swizzle ripples :x))))))
           (grain (value-noise-gradient (* xz 14.8)))
           (crunch (- 1.0 (smoothstep 0.018 0.075 footprint))))
      (+ (* fine (+ (* wx 1.05 (swizzle ripples :y))
                    (* wz 3.40 (swizzle ripples :z))))
         (* (swizzle grain :yz) 0.153 crunch)))))

(define-shader-function sastrugi-slope (xz footprint)
  (+ (swizzle (wind-bed xz footprint) :yz) (snow-crust xz footprint)))

;;; The cut is lit at its displaced position. Sample high enough up the
;;; sidewall to see the far bank shade the floor across the ski groove.
(define-shader-abstraction snow-cut (at sun normal footprint)
  `(let* ((p (swizzle ,at :xy))
          (h (swizzle ,at :z))
          (east (powder-height (+ p (vec2 0.056 0.0))))
          (west (powder-height (- p (vec2 0.056 0.0))))
          (north (powder-height (+ p (vec2 0.0 0.056))))
          (south (powder-height (- p (vec2 0.0 0.056))))
          (slope (* 9.40 (vec2 (- east west) (- north south))))
          (pocket (smoothstep 0.001 0.025
                    (- (* 0.25 (+ east west north south)) h)))
          (blocked
            (only-where (and (< h -0.001) (> (swizzle ,sun :y) 0.0)) 0.0
              (let* ((edge (powder-height (+ p (* (swizzle ,sun :xz) 0.133))))
                     (rise (* 0.133 (/ (max (dot ,sun ,normal) 0.0)
                                       (max 0.5 (swizzle ,normal :y))))))
                (smoothstep -0.017 0.035 (- edge h rise))))))
     (* (vec4 slope pocket blocked)
        (- 1.0 (smoothstep 0.09 0.34 ,footprint)))))

;;; Evaluate the same field up-sun to find the height above the ray
;;; from this fluted surface. In high sun the bed cannot occlude itself.
(define-shader-function snow-self-shadow (xz bed footprint normal sun packed)
  (let* ((slope (/ (max 0.0 (dot sun normal)) (max 0.50 (swizzle normal :y)))))
    (only-where (and (< footprint 1.7) (> (swizzle sun :y) 0.035)
                     (< slope 0.73)) 0.0
      (let* ((there (+ xz (* (swizzle sun :xz) 0.68)))
             (other (swizzle (wind-bed there footprint) :x))
             (rise (- other (swizzle bed :x) (* slope 0.68))))
        (* (smoothstep -0.032 0.155 rise) (- 1.0 (* 0.72 packed))
           (- 1.0 (smoothstep 0.55 1.7 footprint))
           (- 1.0 (smoothstep 0.53 0.73 slope)))))))

;;; XY is the shading slope, Z direct visibility and W the fraction of
;;; sky still visible from inside a boot print or a cleated belt mark.
(define-shader-abstraction snow-relief (xz footprint share powder packed
                                       hit sun normal)
  `(only-where (and (> ,share 0.01) (< ,footprint 4.4)) (vec4 0.0 0.0 1.0 1.0)
     (let* ((bed (wind-bed ,xz ,footprint))
            (drifts (+ (swizzle bed :yz) (snow-crust ,xz ,footprint)))
            (cut (snow-cut ,hit ,sun ,normal ,footprint))
            (slope (+ (* (swizzle (drift-profile ,xz) :yz)
                         (- 1.0 (smoothstep 1.6 4.4 ,footprint)))
                      (* drifts (- 1.0 (* 0.78 ,packed)))
                      (* (vec2 1.0 0.36) (swizzle ,powder :y)
                         (- 1.0 (smoothstep 0.15 1.0 ,footprint))
                         (- 1.0 ,packed))
                      (swizzle cut :xy)))
            ;; Subtle cool fill in wind hollows survives even under
            ;; overcast and grades out with the wind surface itself.
            (hollow (* (- 1.0 (smoothstep 0.060 0.38 (swizzle bed :x)))
                       (- 1.0 (smoothstep 0.70 2.8 ,footprint))))
            (occluded (snow-self-shadow ,xz bed ,footprint ,normal ,sun ,packed))
            (shadow (max (* 0.66 occluded) (* 0.79 (swizzle cut :w)))))
       (vec4 (* ,share slope)
             (- 1.0 (* ,share shadow))
             (- 1.0 (* ,share (+ (* 0.38 (swizzle cut :z))
                                 (* 0.22 hollow))))))))

;;; A knee of powder against the sheltered face, a scoured trench on
;;; the exposed side. Work in a vertical section through the nearest
;;; foot. Both receivers find the same surface when the height and
;;; gap vanish, even when the camera is low enough to see the drift
;;; standing up in front of the stone.
(define-shader-struct bank-hit
  (slope :vec2)
  (travel :float)
  (gap :float)
  (cover :float))

(define-shader-function snow-bank
    (xz outward gap height weight normal view pixel)
  (counted-fold (once (if (and (> weight 0.005) (< gap 0.50) (< height 0.18))
                          (uint 1) (uint 0)) unused
                       (make-bank-hit :slope (vec2 0.0 0.0) :travel 0.0
                                      :gap gap :cover 0.0))
    (let* ((lee (smoothstep -0.63 0.92 (dot outward (vec2 0.86 0.51))))
           (reach (mix 0.23 0.48 lee))
           (toe (- xz (* gap outward)))
           (ruffle (value-noise-gradient (* toe 2.6)))
           (load (* weight lee 0.091))
           (depth (* load (+ 0.41 (* 1.17 (swizzle ruffle :x)))))
           ;; The ray rises at s metres per metre. The remaining
           ;; fraction of the bank runs down at rate v. Solve
           ;; height + s t = depth (u - v t)^2 for the first hit.
           (u (clamp (- 1.0 (/ gap reach)) 0.0 1.0))
           (s (max 0.055 (dot normal view)))
           (q (max 0.0 (dot (swizzle view :xz) outward)))
           (v (/ q reach))
           (y (max 0.0 height))
           (c (- (* depth u u) y))
           (root (sqrt (+ (* s s) (* 4.0 depth v (+ (* s u) (* v y))))))
           (travel (clamp (/ (* 2.0 c) (+ s (* 2.0 depth u v) root)) 0.0 0.46))
           (at (+ gap (* travel q)))
           (f (max 0.0 (- u (* v travel))))
           (crosswind (swizzle ruffle :yz))
           (along (- crosswind (* outward (dot outward crosswind))))
           (tilt (* load 1.17 2.6 f f along))
           (rim (clamp (/ at 0.15) 0.0 1.0))
           (scour (* weight (- 1.0 lee) 1.66 rim (- 1.0 rim)))
           (fall (/ (* 2.0 depth f) reach))
           (aa (+ 0.003 (* 1.13 pixel))))
      (make-bank-hit :slope (+ tilt (* (- scour fall) outward))
                     :travel travel :gap at
                     :cover (* (smoothstep 0.0 0.017 depth)
                               (smoothstep (- 0.0 aa) aa c))))))

;;; A cool hollow survives on both receivers. Keep the reach short
;;; enough for the sunlit bank to merge into the broad snowfield.
(define-shader-function bank-tint (gap)
  (mix (vec3 0.62 0.78 0.91) (vec3 1.0 1.0 1.0)
       (smoothstep -0.024 0.091 gap)))

;;; The contribution of individual facets vanishes as the footprint grows.
(define-shader-function snow-flash (xz footprint snow-share packed direct
                                    overcast shaded sun to-eye)
  (let* ((crystals (* snow-share (- 1.0 packed) direct
                      (- 1.0 overcast)
                      (smoothstep 0.0 0.3 (dot shaded sun)))))
    (only-where (and (> crystals 0.01) (< footprint 0.07)) 0.0
      (let* ((halfway (normalize (+ sun to-eye))))
        (* crystals (+ 0.85 (* 1.6 (- 1.0 (smoothstep 0.1 0.7
                                             (dot shaded to-eye)))))
           (+ (crystal-glint (* xz 26.0) (* footprint 26.0)
                             shaded halfway)
              (* 1.12 (crystal-glint (* xz 9.40) (* footprint 9.40)
                                     shaded halfway))))))))

;;; Ambient tint and direct diffuse response of sunlit powder and ski berms.
(define-shader-function snow-light (snow-share packed press shaded sun to-eye
                                   lambert-base direct overcast)
  (let* ((snow-wrap (clamp (/ (+ (dot shaded sun) 0.14) 1.14) 0.0 1.0))
         (lambert (mix lambert-base (max (* 0.85 lambert-base) (* 0.95 snow-wrap))
                       (* 0.35 snow-share)))
         (snow-shadow (* snow-share (- 1.0 (min 1.0 (* 0.85 lambert direct)))
                         (- 1.0 (* 0.75 overcast))))
         (snow-sky-tint (mix (vec3 1.0 1.0 1.0) (vec3 1.08 1.038 0.965)
                             snow-shadow))
         (snow-bounce (+ 1.0 (* 0.13 snow-share)))
         (snow-sun-gain (+ 0.95 (* 0.48 snow-share)))
         (berm-lift (* snow-share (smoothstep 0.004 0.041 press) 0.255 direct))
         (powder-sheen (* snow-share (- 1.0 packed) direct
                          (expt (max (- 1.0 (max (dot shaded to-eye) 0.0)) 0.0)
                                3.0)
                          (+ 0.30 (* 0.70 (max (dot (- (vec3 0.0 0.0 0.0) to-eye)
                                                    sun) 0.0)))
                          0.265)))
    (vec4 (* snow-sky-tint snow-bounce)
          (+ (* snow-sun-gain lambert direct) powder-sheen berm-lift))))

;;; Both terrain rings spend most of the ride on bare ground. At zero
;;; cover the powder tint is white and the direct gain is exactly 0.95.
(define-shader-abstraction ground-snow-light
    (cover packed press shaded sun to-eye lambert direct overcast)
  `(only-where (> ,cover 0.0)
       (vec4 1.0 1.0 1.0 (* 0.95 ,lambert ,direct))
     (snow-light ,cover ,packed ,press ,shaded ,sun ,to-eye
                 ,lambert ,direct ,overcast)))
