;;; -- sky -------------------------------------------------------------------

(define-shader sky-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (ndc :vec2 :location 0)))
  (let* ((corner (fullscreen-corner (float vertex-index))))
    (set-output clip-position
                (vec4 (swizzle corner :x) (* -1.0 (swizzle corner :y))
                      0.0 1.0))
    (set-output ndc corner)))

;;; Sky and volumetric clouds: a multi-stop Nordic atmosphere with golden-hour
;;; horizon scatter and Belt of Venus twilight, dual-layer high ice-crystal
;;; cirrus on an 8.5 km curved shell, a curved-Earth 3D Perlin-Worley
;;; volumetric cumulus/storm deck [1.35..3.35 km] with multi-scattering Beer-
;;; Powder sun-marching and dual-lobe Henyey-Greenstein silver linings, the
;;; sun's disc and corona, and at night moonlit clouds passing before the moon
;;; and turning stars.

;;; Seamless trilinear lookup into the 384x288 packed 46x46x48 periodic 3D
;;; Perlin-Worley cloud shape volume (2 hardware bilinear fetches per sample,
;;; 1-texel periodic wrap gutter around every slice prevents any bleed).
(define-shader-abstraction sample-cloud-volume (atlas samp p)
  `(let* ((cv-u (fract (swizzle ,p :x)))
          (cv-v (fract (swizzle ,p :y)))
          (cv-w (* (fract (swizzle ,p :z)) 48.0))
          (cv-z0 (floor cv-w))
          (cv-zf (- cv-w cv-z0))
          (cv-z1 (if (>= (+ cv-z0 1.0) 48.0) 0.0 (+ cv-z0 1.0)))
          (cv-ty0 (floor (* cv-z0 0.125)))
          (cv-tx0 (- cv-z0 (* 8.0 cv-ty0)))
          (cv-ty1 (floor (* cv-z1 0.125)))
          (cv-tx1 (- cv-z1 (* 8.0 cv-ty1)))
          (cv-lx (+ 1.5 (* cv-u 46.0)))
          (cv-ly (+ 1.5 (* cv-v 46.0)))
          (cv-uv0 (vec2 (* (+ (* cv-tx0 48.0) cv-lx) (/ 1.0 384.0))
                        (* (+ (* cv-ty0 48.0) cv-ly) (/ 1.0 288.0))))
          (cv-uv1 (vec2 (* (+ (* cv-tx1 48.0) cv-lx) (/ 1.0 384.0))
                        (* (+ (* cv-ty1 48.0) cv-ly) (/ 1.0 288.0)))))
     (mix (sample-level ,atlas ,samp cv-uv0 0.0)
          (sample-level ,atlas ,samp cv-uv1 0.0)
          cv-zf)))

;;; Cancellation-free curved-Earth ray-sphere distance (kilometres) from eye
;;; altitude Y-KM to an atmospheric shell at altitude H-KM (R_earth = 6371 km).
;;; Works both climbing from below and descending into a shell from above.
(define-shader-function shell-hit-km (y-km ray-y h-km)
  (let* ((r-earth (quantity 6371.0 :quantity :distance :unit :kilometre))
         (eps (quantity 0.0001 :quantity :distance :unit :kilometre))
         (zero (quantity 0.0 :quantity :distance :unit :kilometre))
         (zero2 (* zero zero))
         (cos-zenith (assume-quantity ray-y :unit :one))
         (dh (- h-km y-km))
         (b (* (+ r-earth y-km) cos-zenith))
         (q (* dh (+ (* 2.0 r-earth) h-km y-km)))
         (d2 (+ (* b b) q))
         (disc (interpret (sqrt (max d2 zero2))
                          :quantity :distance :unit :kilometre)))
    (if (>= dh zero)
        (if (>= b zero)
            (interpret (/ (max q zero2) (max (+ disc b) eps))
                       :quantity :distance :unit :kilometre)
            (max (- disc b) zero))
        (if (and (< b zero) (> d2 zero2))
            (interpret (/ (* -1.0 q) (max (- disc b) eps))
                       :quantity :distance :unit :kilometre)
            zero))))

;;; Henyey-Greenstein scattering phase and dual-lobe cloud phase (bright
;;; forward silver-lining peak + soft sunlit back-scatter lobe).
(define-shader-function cloud-hg (mu g)
  (let* ((g2 (* g g))
         (denom (max (- (+ 1.0 g2) (* 2.0 g mu)) 0.001)))
    (/ (- 1.0 g2) (* 12.5663706 (expt denom 1.5)))))

(define-shader-function cloud-phase (mu)
  (+ (* 0.64 (cloud-hg mu 0.78))
     (* 0.36 (cloud-hg mu -0.30))))

(define-shader-function sky-atmosphere (ray sun)
  (let* ((daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.06 0.36 (swizzle sun :y)))))
         (twilight (* (smoothstep -0.12 0.04 (swizzle sun :y))
                      (- 1.0 (smoothstep 0.02 0.22 (swizzle sun :y)))))
         (thickness (- 1.0 (abs (swizzle ray :y))))
         ;; Crisp Scandinavian alpine sky: deep cobalt zenith grading through
         ;; clean cerulean to a luminous glacial-blue horizon.
         (zenith (mix (srgb (vec3 0.014 0.028 0.095))
                      (srgb (vec3 0.022 0.13 0.52)) daylight))
         (middle (mix (srgb (vec3 0.022 0.042 0.12))
                      (srgb (vec3 0.12 0.39 0.83)) daylight))
         (horizon (mix (srgb (vec3 0.032 0.046 0.10))
                       (srgb (vec3 0.58 0.78 0.96)) daylight))
         (t0 (expt thickness 0.72))
         (gradient (if (< t0 0.62) (mix zenith middle (/ t0 0.62))
                       (mix middle horizon (/ (- t0 0.62) 0.38))))
         (band (expt thickness 3.6))
         (toward (max (dot ray sun) 0.0))
         (away (max (* -1.0 (dot ray sun)) 0.0))
         ;; Golden-hour warm peach/coral horizon glow toward the sun and a
         ;; delicate rose-lavender Belt of Venus twilight band opposite it.
         (sun-band (* golden band (+ 0.24 (* 0.44 (expt toward 2.0)))))
         (warmed (mix gradient (srgb (vec3 0.98 0.56 0.28))
                      (clamp sun-band 0.0 0.72)))
         ;; The Earth's shadow climbs the opposite sky as the sun sets.
         ;; Keep a strip of sunlit air above it, clear of the horizon haze.
         ;; The reflected ray sees the same two layers in the lake.
         (edge (- (swizzle ray :y) (* 1.5 (max 0.0 (- 0.0 (swizzle sun :y))))))
         (belt (* twilight away away))
         (shade (mix warmed (srgb (vec3 0.19 0.26 0.52))
                     (* belt 0.68 (- 1.0 (smoothstep 0.01 0.11 edge)))))
         (venus (mix shade (srgb (vec3 0.90 0.48 0.58))
                     (* 0.53 belt (smoothstep 0.015 0.12 edge)
                        (- 1.0 (smoothstep 0.12 0.32 edge)))))
         ;; High air still catches red light as the ground goes dark.
         (afterglow (* twilight (- 1.0 daylight) band thickness toward toward))
         (scatter (mix (srgb (vec3 1.0 0.98 0.90)) (srgb (vec3 1.0 0.60 0.30))
                       golden))
         (above (+ venus
                   (* afterglow (srgb (vec3 0.80 0.34 0.29)))
                   (* scatter
                      (* daylight
                         (+ (* (expt toward 4.0) (+ 0.08 (* 0.18 golden)))
                            (* (expt toward 32.0) (+ 0.16 (* 0.34 golden))
                               (+ 0.4 (* 0.6 band))))))))
         (below (mix (* (srgb (vec3 0.08 0.09 0.13)) (+ 0.2 (* 0.8 daylight)))
                     horizon (expt thickness 8.0))))
    ;; Seen from flight both sides of the horizon can be visible.
    (mix below above (smoothstep -0.035 0.012 (swizzle ray :y)))))

;;; Weather, the billows in its volume, light samples and the shadows
;;; on the ground advect together. Separate velocities used to carry
;;; the smaller features through the deck at over 100 m/s.
(define-shader-function cloud-wind (time)
  (* time (vec2 0.022 0.009)))

;;; Evaluate density in the 1.35..3.35 km shell. The weather field
;;; locates the broad banks. A sharper threshold on the 3D noise opens
;;; gaps inside them and a common condensation level flattens the base.
;;; The light marches use the mean erosion, skipping the detail taps.
(define-shader-abstraction eval-cloud-density (p-km h-frac weather cloudiness
                                               time dist-km cloud-shape
                                               linear-clamp detail)
  `(let* ((cd-cov-map (swizzle ,weather :x))
          (cd-type (swizzle ,weather :y))
          (cd-storm (swizzle ,weather :w))
          (cd-overcast (smoothstep 0.64 0.97 ,cloudiness))
          (cd-top (mix (mix 0.49 0.97 cd-type) 0.92 (* 0.70 cd-overcast)))
          (cd-base (smoothstep 0.021 0.073 ,h-frac))
          (cd-crown (smoothstep (* cd-top 0.32) cd-top ,h-frac))
          (cd-grad (* cd-base (- 1.0 cd-crown)))
          (cd-coverage (+ 0.29 (* 0.36 ,cloudiness)
                          (* 0.79 (- cd-cov-map 0.5))
                          (* -0.5 (- 1.0 (smoothstep 0.0 0.16 ,cloudiness)))))
          (cd-cover (mix cd-coverage
                         (+ 0.81 (* 0.21 cd-cov-map)
                            (* 0.38 (- cd-storm 0.5))) cd-overcast))
          (cd-floor (- 0.634 (* 0.68 (- cd-cover 0.50)))))
     (only-where (and (> cd-grad 0.035) (> cd-cover 0.22)) 0.0
       (let* ((cd-flow (+ (swizzle ,p-km :xz) (cloud-wind ,time)))
              (cd-shear (* ,h-frac (vec2 0.051 0.026)))
              (cd-xz (+ (* cd-flow 0.144) cd-shear))
              (cd-u (vec3 (swizzle cd-xz :x) (+ 0.17 (* ,h-frac 0.311))
                          (swizzle cd-xz :y)))
              (cd-s (sample-cloud-volume ,cloud-shape ,linear-clamp cd-u))
              (cd-shape (+ (* 0.83 (swizzle cd-s :x))
                           (* 0.17 (swizzle cd-s :y))))
              (cd-rim (- cd-shape cd-floor (* 0.35 (- 1.0 cd-grad)))))
         ,(if detail
              `(only-where (> cd-rim -0.112) 0.0
                 (let* ((cd-detail
                          (only-where (< ,dist-km 18.0) 0.0
                            (let* ((cd-ud (+ (* cd-u 3.75)
                                             (vec3 (* ,time 0.001)
                                                   (* ,time -0.004)
                                                   (* ,time -0.002))))
                                   (cd-sd (sample-cloud-volume ,cloud-shape
                                                               ,linear-clamp
                                                               cd-ud))
                                   (cell (+ (* 0.52 (swizzle cd-sd :y))
                                            (* 0.27 (swizzle cd-sd :z))
                                            (* 0.21 (swizzle cd-sd :w)))))
                              (* 0.434 (- cell 0.51)
                                 (- 1.0 (smoothstep 5.0 18.0 ,dist-km))))))
                        ;; Widen the density filter at grazing angles
                        ;; where a single step spans several small lobes.
                        (cd-width (* 0.028 (smoothstep 4.0 16.0 ,dist-km)))
                        (cd-edge (+ cd-rim cd-detail)))
                   (* cd-grad (smoothstep (- -0.032 cd-width)
                                           (+ 0.074 cd-width) cd-edge))))
              `(* cd-grad (smoothstep -0.058 0.085 cd-rim)))))))

;;; Three exponentially spaced sun samples + Wrenninge multi-scattering +
;;; Beer-Powder dark-edge sugar effect + height-aware sky/sunset/storm bounce.
(define-shader-abstraction cloud-step-radiance (p-km h-frac weather cloudiness
                                                time light-dir phase daylight
                                                golden moonlight overcast
                                                fog-rgb cloud-shape
                                                cloud-weather linear-clamp
                                                linear-repeat)
  `(let* ((cl-w-scale (/ 1.0 16.0))
          (cl-w-drift (* (cloud-wind ,time) cl-w-scale))
          (cl-tau
            (counted-fold (ls (uint 3) acc 0.0)
              (let* ((cl-step (if (= ls (uint 0)) 0.083
                                  (if (= ls (uint 1)) 0.345 0.935)))
                     (cl-q (+ ,p-km (* ,light-dir cl-step)))
                     (cl-qh (clamp (+ ,h-frac (* 0.5 (swizzle ,light-dir :y)
                                                    cl-step)) 0.0 1.0))
                     (cl-qw (sample-level ,cloud-weather ,linear-repeat
                                          (+ (* (swizzle cl-q :xz) cl-w-scale)
                                             cl-w-drift)
                                          0.0))
                     (cl-qd (eval-cloud-density cl-q cl-qh cl-qw ,cloudiness
                                                ,time 0.0 ,cloud-shape
                                                ,linear-clamp nil)))
                (+ acc (* cl-qd (if (= ls (uint 0)) 0.245
                                    (if (= ls (uint 1)) 0.525 1.12)))))))
          (cl-ext (mix 10.80 3.75 ,overcast))
          ;; Dual-octave multi-scattering approximation (Wrenninge/Frostbite):
          ;; crisp bright sunlit cumulus crowns + deeply sculpted undersides.
          (cl-direct (+ (exp (* -1.0 cl-tau cl-ext))
                        (* 0.45 (exp (* -1.0 cl-tau cl-ext 0.285)))
                        (* 0.166 (exp (* -1.0 cl-tau cl-ext 0.068)))))
          ;; Beer-Powder dark-edge effect brings out cauliflower relief even
          ;; when viewed away from the sun.
          (cl-powder (mix 1.0 (- 1.0 (exp (* -3.2 cl-tau))) 0.18))
          (cl-sun-sc (* cl-direct cl-powder (+ 0.295 (min 1.06 (* 1.51 ,phase)))))
          (cl-sunset (* ,golden ,golden))
          ;; Direct sunlit cloud crowns: crisp HDR white-gold by day, fiery
          ;; apricot-coral-rose at sunset, muted silver under storm overcast.
          (cl-sun-day (mix (* (srgb (vec3 1.0 0.965 0.895)) 4.12)
                           (* (srgb (vec3 1.0 0.52 0.24)) 3.55)
                           (clamp (+ (* 0.55 ,golden) (* 0.45 cl-sunset))
                                  0.0 1.0)))
          (cl-sun-col (mix cl-sun-day (* ,fog-rgb 1.50) (* 0.68 ,overcast)))
          ;; Height-aware ambient: zenith cobalt on tops, sculpted blue-slate
          ;; or brooding storm charcoal on bellies, warm rose-coral under-lit
          ;; bases at golden hour.
          (cl-top-amb (mix (srgb (vec3 0.42 0.64 0.95))
                           (srgb (vec3 0.50 0.40 0.66)) ,golden))
          (cl-bot-fair (mix (srgb (vec3 0.24 0.355 0.565))
                            (srgb (vec3 0.46 0.26 0.28)) ,golden))
          (cl-storm-var (smoothstep 0.20 0.85 (swizzle ,weather :w)))
          (cl-bot-storm (* ,fog-rgb (+ 0.30 (* 0.48 cl-storm-var))))
          (cl-bot-amb (mix cl-bot-fair cl-bot-storm ,overcast))
          (cl-amb (mix cl-bot-amb (mix cl-top-amb (* ,fog-rgb 1.05) ,overcast)
                       (smoothstep 0.04 0.78 ,h-frac)))
          (cl-belly-occ (mix (mix 0.64 1.0 (smoothstep 0.0 0.50 ,h-frac))
                             (mix 0.42 1.0 (smoothstep 0.0 0.64 ,h-frac))
                             ,overcast))
          (cl-day-col (+ (* cl-sun-col cl-sun-sc) (* cl-amb cl-belly-occ)))
          ;; Moonlit night clouds with delicate silver rims.
          (cl-night-col (+ (* (srgb (vec3 0.022 0.032 0.058))
                              (+ 0.60 (* 0.60 ,h-frac)))
                           (* (srgb (vec3 0.52 0.64 0.88))
                              (* ,moonlight cl-sun-sc 0.28)))))
     (mix cl-night-col cl-day-col ,daylight)))

;;; The night sky, after Luv's: a hash of a whole lattice site without a
;;; sine (a collapsed x + 57y + 113z sine hash streaks at the stars'
;;; frequencies), and value noise over it.
(define-shader-function lattice-hash (site)
  (let* ((scattered (fract (* site 0.1031)))
         (shift (dot scattered (+ (swizzle scattered :zyx)
                                  (vec3 31.32 31.32 31.32))))
         (folded (+ scattered (vec3 shift shift shift))))
    (fract (* (+ (swizzle folded :x) (swizzle folded :y))
              (swizzle folded :z)))))

(define-shader-function lattice-noise (p)
  (let* ((i (floor p))
         (f0 (fract p))
         (f (* f0 (* f0 (- (vec3 3.0 3.0 3.0) (* f0 2.0)))))
         (fx (swizzle f :x))
         (fy (swizzle f :y)))
    (mix (mix (mix (lattice-hash i)
                   (lattice-hash (+ i (vec3 1.0 0.0 0.0))) fx)
              (mix (lattice-hash (+ i (vec3 0.0 1.0 0.0)))
                   (lattice-hash (+ i (vec3 1.0 1.0 0.0))) fx) fy)
         (mix (mix (lattice-hash (+ i (vec3 0.0 0.0 1.0)))
                   (lattice-hash (+ i (vec3 1.0 0.0 1.0))) fx)
              (mix (lattice-hash (+ i (vec3 0.0 1.0 1.0)))
                   (lattice-hash (+ i (vec3 1.0 1.0 1.0))) fx) fy)
         (swizzle f :z))))

;;; A direction turned about a unit axis by an angle.
(define-shader-function turned (v axis angle)
  (let* ((c (cos angle))
         (across (vec3 (- (* (swizzle axis :y) (swizzle v :z))
                          (* (swizzle axis :z) (swizzle v :y)))
                       (- (* (swizzle axis :z) (swizzle v :x))
                          (* (swizzle axis :x) (swizzle v :z)))
                       (- (* (swizzle axis :x) (swizzle v :y))
                          (* (swizzle axis :y) (swizzle v :x))))))
    (+ (* v c) (* across (sin angle))
       (* axis (* (dot axis v) (- 1.0 c))))))

;;; One layer of stars: the sky's directions fall into a lattice of cells,
;;; one star in each, kept clear of its cell's walls so its glow is never
;;; cut.  A few are bright and most faint; each twinkles on its own phase.
;;; Returns the light in x and a hash to colour it by in y.
(define-shader-function star-layer (direction cells sharpness time)
  (let* ((point (* direction cells))
         (cell (floor point))
         (local (fract point))
         (place-x (lattice-hash (+ cell (vec3 19.7 5.3 11.1))))
         (place-y (lattice-hash (+ cell (vec3 3.1 23.9 7.7))))
         (place-z (lattice-hash (+ cell (vec3 41.3 13.7 29.5))))
         (bright (lattice-hash (+ cell (vec3 7.9 31.1 17.3))))
         (centre (+ (vec3 0.25 0.25 0.25)
                    (* (vec3 place-x place-y place-z) 0.5)))
         (offset (- local centre))
         (magnitude (expt bright 9.0))
         (twinkle (+ 0.74 (* 0.26 (sin (+ (* time 2.3) (* place-x 43.0)))))))
    (vec2 (* magnitude twinkle (exp (* -1.0 sharpness (dot offset offset))))
          place-y)))

;;; A curtain follows an undulating arc above the horizon. Sample the
;;; folds in bearing rather than on the screen, keeping each fine ray
;;; upright and continuous as the camera turns through north.
(define-shader-function aurora-curtain (bearing rise time phase)
  (let* ((flow (+ (* time 0.13) phase))
         (bend (+ (dot bearing (vec2 4.7 -3.4)) flow))
         (fold (+ (dot bearing (vec2 11.0 8.0)) (* 1.7 (sin bend))
                  (* -1.3 flow)))
         (hem (+ 0.23 (* 0.10 (sin bend)) (* 0.045 (sin fold))
                 (* 0.018 (sin (+ (* 2.8 fold) flow)))))
         (h (- rise hem))
         (drift (+ bearing (* (vec2 0.024 0.032) (sin flow))))
         (rays (value-noise (* drift 170.0)))
         (pleats (value-noise (* drift 38.0)))
         (veil (smoothstep 0.10 0.82
                           (value-noise (+ (* bearing 3.5)
                                           (vec2 flow phase)))))
         (shine (* (smoothstep -0.035 0.018 h)
                   (exp (* -5.8 (max h 0.0)))
                   (+ 0.12 (* pleats 0.67) (* 0.83 rays rays))))
         (tint (mix (vec3 0.016 0.25 0.12) (vec3 0.17 0.048 0.28)
                    (smoothstep 0.04 0.31 h))))
    (* tint veil shine)))

(define-shader-function northern-lights (ray time)
  (let* ((rise (swizzle ray :y))
         (plane (swizzle ray :xz))
         (bearing (/ plane (max 0.01 (sqrt (dot plane plane))))))
    (* (smoothstep 0.035 0.16 rise) (- 1.0 (smoothstep 0.72 0.95 rise))
       (+ (aurora-curtain bearing rise time 0.0)
          (* 0.56 (aurora-curtain bearing (- rise 0.13) time 2.9))))))

;;; The night: stars in two layers, the Milky Way's band with its dust
;;; lane, and the moon, its face lit from wherever the sun is.  `stars-at`
;;; is the view ray carried back to where the stars stood at midnight.
(define-shader-function night-sky (ray stars-at sun moon moonlight daylight
                                   time)
  (let* ((rise (swizzle ray :y))
         (night (- 1.0 (smoothstep 0.0 0.30 daylight)))
         (clear (* night (smoothstep -0.02 0.16 rise)
                   (- 1.0 (* 0.4 moonlight))))
         ;; The moon: a disc drawn larger than life, shaded as the sphere
         ;; it is.
         (radius 0.017)
         (along (dot ray moon))
         (face (/ (- ray (* moon along)) radius))
         (r2 (dot face face))
         (disc (* (- 1.0 (smoothstep 0.86 1.0 r2)) (step 0.0 along)))
         ;; By day, below the horizon, and behind the moon no star shows,
         ;; and none is looked for.
         (starry (> (* clear (- 1.0 disc)) 0.0))
         (starlight
           (counted-fold (once (if starry (uint 1) (uint 0)) unused
                          (vec3 0.0 0.0 0.0))
             (let* ((galaxy-axis (vec3 0.42 0.55 -0.72))
                    (off-band (dot stars-at galaxy-axis))
                    (band (exp (* -20.0 (* off-band off-band))))
                    (structure (+ (* 0.58 (lattice-noise (* stars-at 15.0)))
                                  (* 0.42 (lattice-noise (* stars-at 44.0)))))
                    (galaxy (* band (+ 0.10 (* 1.25 structure))
                               (- 1.0 (* 0.55 (smoothstep
                                               0.42 0.66
                                               (lattice-noise
                                                (* stars-at 7.0)))))))
                    (near (star-layer stars-at 46.0 150.0 time))
                    (far (star-layer stars-at 110.0 190.0 time))
                    (tint (mix (vec3 0.72 0.82 1.0) (vec3 1.0 0.86 0.68)
                               (smoothstep 0.35 0.95 (swizzle near :y)))))
               (+ (* tint (* 2.6 (swizzle near :x)))
                  (* (vec3 0.90 0.93 1.0)
                     (* 1.1 (swizzle far :x) (+ 1.0 (* 1.6 band))))
                  (* (vec3 0.60 0.66 0.94) (* 0.085 galaxy))))))
         (normal (- face (* moon (sqrt (max (- 1.0 r2) 0.0)))))
         (lit (smoothstep -0.05 0.20 (dot normal sun)))
         (maria (counted-fold (once (if (> disc 0.0) (uint 1) (uint 0)) unused
                               0.0)
                  (lattice-noise (+ (* face 1.8) (vec3 13.0 5.0 9.0)))))
         (surface (* (+ 0.66 (* 0.50 maria)) (+ 0.05 (* 0.95 lit))))
         (up (smoothstep -0.03 0.03 (swizzle moon :y)))
         (moon-light (* (vec3 0.94 0.95 1.0) up
                        (+ (* disc surface (mix 0.42 2.4 night))
                           (* moonlight
                              (+ (* 0.30 (expt (max along 0.0) 260.0))
                                 (* 0.05 (expt (max along 0.0) 18.0))))))))
    (+ (* starlight clear (- 1.0 disc)) moon-light)))

;;; A single repeating screen gradient produces visible diagonal
;;; hatching across pale edges. Give each 2x2 quad its own rotation,
;;; spread its four samples out and visit all eight temporal strata.
(define-shader-function cloud-jitter (px temporal)
  (let* ((qh (* px 0.5))
         (r (hash12 (floor qh)))
         (axis (if (< (fract (* r 7.0)) 0.5)
                   (vec2 1.0 0.5) (vec2 0.5 1.0)))
         (lane (dot (fract qh) axis))
         (phase (* 0.5 (swizzle temporal :z) (swizzle temporal :x))))
    (fract (+ r lane phase))))

;;; One volume in two draws. Below the deck the depth test puts its
;;; entire cost on sky pixels. In flight, integrate over covered pixels
;;; too, stopping at the first opaque surface. Both use the same jitter,
;;; light and curved shell, including when the camera is inside a cloud.
(define-shader-abstraction cloud-layer (direction fragment limit)
  `(let* ((ray ,direction)
          (rise (swizzle ray :y))
          (eye-km (* (swizzle camera-position :xyz) 0.001))
          (eye-y-km (swizzle eye-km :y))
          (eye-y-km-q (assume-quantity eye-y-km :quantity :distance
                                       :unit :kilometre))
          (time (swizzle camera-position :w))
          (sun (normalize (swizzle sky-sun :xyz)))
          (moon (normalize (swizzle sky-moon :xyz)))
          (moonlight (swizzle sky-moon :w))
          (cloudiness (swizzle sun-direction :w))
          (daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
          ;; At first light the crowns catch a thin but warm beam. Fade
          ;; its energy in cloud-step-radiance, not its colour as well.
          (golden (- 1.0 (smoothstep 0.06 0.36 (swizzle sun :y))))
          (overcast (smoothstep 0.72 0.98 cloudiness))
          (fog-rgb (swizzle fog-color :xyz))
          (below (< eye-y-km 1.35))
          (above (> eye-y-km 3.35))
          (in-layer (* (smoothstep 1.26 1.65 eye-y-km)
                       (- 1.0 (smoothstep 2.75 3.35 eye-y-km))))
          (low (quantity 1.35 :quantity :distance :unit :kilometre))
          (high (quantity 3.35 :quantity :distance :unit :kilometre))
          (base (representation (shell-hit-km eye-y-km-q rise low)))
          (top (representation (shell-hit-km eye-y-km-q rise high)))
          (t-enter (if below base (if above top 0.0)))
          (descending (and (not below) (< rise 0.0) (> base 0.0)))
          (t-edge (if descending base top))
          (t-end (+ t-enter (mix 44.0 17.0 in-layer)))
          (t-exit (if (and above (<= top 0.0)) 0.0
                      (min t-edge (min ,limit t-end))))
          (t-span (max (- t-exit t-enter) 0.0))
          (steps (if (or (< t-span 0.002) (>= t-enter 68.0)
                         (<= cloudiness 0.0))
                     (uint 0)
                     (if (> t-span 5.0) (uint 28) (uint 22))))
          ;; Concentrate samples where the extinction is greatest.
          (inv (/ 1.0 (max (float steps) 1.0)))
          (dt (* t-span inv))
          (bend (mix (* 0.53 (- 1.0 overcast) (smoothstep 0.01 0.18 rise))
                     0.95 (* in-layer (smoothstep 3.0 16.0 t-span))))
          (jit (cloud-jitter (floor (swizzle ,fragment :xy)) temporal))
          (light-dir (if (> daylight 0.02) sun moon))
          (mu (dot ray light-dir))
          (phase (cloud-phase mu))
          (w-scale (/ 1.0 16.0))
          (w-drift (* (cloud-wind time) w-scale))
          ;; State: rgb = accumulated in-scattered cloud light, a = transmittance.
          (march
            (counted-fold (i steps acc (vec4 0.0 0.0 0.0 1.0)
                           :until (< (swizzle acc :w) 0.015))
              (let* ((t0 (* inv (float i)))
                     (cell-t (* dt (+ 1.0 (* bend (- (+ t0 t0 inv) 1.0)))))
                     (t-cur (+ t-enter (* t-span t0 (- 1.0 (* bend (- 1.0 t0))))
                               (* jit cell-t)))
                     (p-km (+ eye-km (* ray t-cur)))
                     ;; The shell curves away from the tangent plane.
                     (alt (+ (swizzle p-km :y)
                             (* t-cur t-cur (- 1.0 (* rise rise)) 0.00007848)))
                     (h-frac (clamp (/ (- alt 1.35) 2.00) 0.0 1.0))
                     (w-uv (+ (* (swizzle p-km :xz) w-scale) w-drift))
                     (w-tex (sample-level cloud-weather linear-repeat w-uv 0.0))
                     (dens (eval-cloud-density p-km h-frac w-tex cloudiness time
                                               t-cur cloud-shape linear-clamp t)))
                (if (> dens 0.004)
                    (let* ((sigma-t (* dens (mix 12.60 3.45 overcast)))
                           (step-t (exp (* -1.0 sigma-t cell-t)))
                           (rad (cloud-step-radiance p-km h-frac w-tex
                                                     cloudiness time light-dir
                                                     phase daylight golden
                                                     moonlight overcast fog-rgb
                                                     cloud-shape cloud-weather
                                                     linear-clamp linear-repeat))
                           ;; Hillaire exact analytical scattering step integral.
                           (step-in (* rad (- 1.0 step-t)))
                           (cur-t (swizzle acc :w)))
                      (vec4 (+ (swizzle acc :xyz) (* step-in cur-t))
                            (* cur-t step-t)))
                    acc))))
          (cloud-t (swizzle march :w))
          (cloud-cov (- 1.0 cloud-t))
          ;; Distance aerial perspective softens far grazing clouds cleanly into
          ;; the horizon atmosphere without any hard horizon band.
          (cloud-dist (min (+ t-enter (* 0.35 (min t-span 18.0))) 60.0))
          (aerial-keep (exp (* -1.0 (expt (/ cloud-dist 44.0) 1.5))))
          (horizon-fog (warmed-fog fog-rgb ray sun))
          (cloud-rgb (mix (* horizon-fog cloud-cov) (swizzle march :xyz)
                          aerial-keep))
          (edge-fade (* (- 1.0 (smoothstep 35.0 68.0 t-enter))
                        (mix (smoothstep -0.01 0.030 rise) 1.0
                             (smoothstep 1.24 1.55 eye-y-km)))))
     (* (vec4 cloud-rgb cloud-cov) edge-fade)))

(define-shader-function sky-haze (rise eye-y-km)
  (* (expt (- 1.0 (clamp rise 0.0 1.0)) 6.5)
     (- 1.0 (smoothstep 1.14 1.62 eye-y-km))))

(define-shader-abstraction sky-ray (ndc)
  `(let* ((looking (- ,ndc (swizzle temporal :zw))))
     (normalize (+ (swizzle view-forward :xyz)
                   (* (swizzle view-right :xyz) (swizzle looking :x))
                   (* (swizzle view-up :xyz) (swizzle looking :y))))))

(define-overlay-fragment sky-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (cloud-shape :texture-2d :binding 0)
                 (cloud-weather :texture-2d :binding 1)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)))
  (let* (;; The direction this sample looks along is the jittered camera's,
         ;; as the geometry's is: unjittered, the sky would stay on the
         ;; raster's grid while everything before it moved, and slip by
         ;; the jitter against it once resolved.
         (ray (sky-ray ndc))
         (eye (swizzle camera-position :xyz))
         (eye-km (* eye 0.001))
         (eye-y-km-q
           (convert-unit
            (assume-quantity (swizzle eye :y) :quantity :distance :unit :metre)
            :unit :kilometre))
         (eye-y-km (representation eye-y-km-q))
         (space-frac (smoothstep 1.25 3.55 eye-y-km))
         (sun (normalize (swizzle sky-sun :xyz)))
         (moon (normalize (swizzle sky-moon :xyz)))
         (moonlight (swizzle sky-moon :w))
         (time (swizzle camera-position :w))
         (cloudiness (swizzle sun-direction :w))
         (rise (swizzle ray :y))
         (daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.06 0.36 (swizzle sun :y)))))
         (overcast (smoothstep 0.72 0.98 cloudiness))
         (fog-rgb (swizzle fog-color :xyz))
         ;; The stars turn about the pole with the hours; at stratospheric
         ;; altitudes (> 1.25 km) the upper sky darkens toward orbital black
         ;; with a glowing cyan atmospheric limb and daytime stars emerging.
         (stars-at (turned ray (normalize (swizzle sky-pole :xyz))
                           (swizzle sky-sun :w)))
         (atm-day (sky-atmosphere ray sun))
         (limb (expt (max (- 1.0 (abs rise)) 0.0) 14.0))
         (space-void (+ (srgb (vec3 0.0015 0.0030 0.010))
                        (* (srgb (vec3 0.16 0.56 1.02))
                           limb daylight 1.35)))
         (atm-strat (mix atm-day space-void
                         (* space-frac (smoothstep -0.03 0.22 rise))))
         (star-daylight (* daylight
                           (- 1.0 (* space-frac 0.99
                                     (smoothstep -0.01 0.14 rise)))))
         (stars-boost (+ 1.0 (* space-frac 0.95 (smoothstep 0.02 0.18 rise))))
         ;; Play's solar clock turns 15 degrees per hour from noon.
         ;; 19:00 through 19:59 is the sector [105, 120) in radians.
         (hour-angle (swizzle sky-sun :w))
         (aurora (only-where (and (> (swizzle ambient :w) 0.5)
                                  (>= hour-angle 1.8325956)
                                  (< hour-angle 2.0943951)
                                  (< daylight 0.30) (> rise 0.035))
                             (vec3 0.0 0.0 0.0)
                             (* (northern-lights ray time)
                                (- 1.0 (smoothstep 0.0 0.30 daylight))
                                (- 1.0 space-frac))))
         (atmosphere-raw (+ atm-strat aurora
                            (* (night-sky ray stars-at sun moon moonlight
                                          star-daylight time)
                               stars-boost)))
         ;; Dampen blue sky smoothly under overcast/storm so horizon transitions
         ;; cleanly into brooding cloud decks without a bright clear-sky stripe.
         (overcast-bg (* fog-rgb (+ 0.74 (* 0.28 (clamp rise 0.0 1.0)))))
         (atmosphere (mix atmosphere-raw overcast-bg
                          (* overcast 0.82 (- 1.0 (* space-frac 0.95)))))
         ;; High-altitude fibrous ice-crystal cirrus & mountain-wave lenticular
         ;; veil on an 8.5 km curved shell, catching late pink-gold sunset light.
         (cirrus-t
           (representation
            (shell-hit-km eye-y-km-q (max rise 0.015)
                          (quantity 8.5 :quantity :distance :unit :kilometre))))
         (cirrus-xz (+ (swizzle eye-km :xz)
                       (* (swizzle ray :xz) (min cirrus-t 95.0))))
         (c-uv1 (+ (* cirrus-xz (/ 1.0 34.0))
                   (vec2 (* time 0.001) (* time 0.0004))))
         (c-uv2 (+ (* cirrus-xz (/ 1.0 16.0))
                   (vec2 (* time 0.0022) (* time 0.00065))))
         (c-a (swizzle (sample-level cloud-weather linear-repeat c-uv1 0.0) :z))
         (c-b (swizzle (sample-level cloud-weather linear-repeat c-uv2 0.0) :z))
         (cirrus-dens (* (smoothstep 0.395 0.764 (+ (* 0.68 c-a) (* 0.32 c-b)))
                         (smoothstep 0.02 0.22 rise)
                         (- 1.0 space-frac)
                         (- 1.0 (* 0.85 overcast))
                         (+ 0.25 (* 0.22 cloudiness))))
         (toward (max (dot ray sun) 0.0))
         (cirrus-day (mix (srgb (vec3 0.96 0.98 1.04))
                          (srgb (vec3 1.0 0.68 0.44))
                          (clamp (+ (* 0.55 golden)
                                    (* 0.45 (expt toward 3.0) golden))
                                 0.0 1.0)))
         (cirrus-col (* cirrus-day (+ 1.10 (* 0.75 (expt toward 4.0) daylight))
                        (+ 0.06 (* 0.94 daylight))))
         (veiled (mix atmosphere cirrus-col (* cirrus-dens 0.68)))
         ;; Sun disc & atmospheric corona behind the volumetric cumulus deck.
         ;; In near-space vacuum, broad atmospheric Mie glare fades leaving a
         ;; crisp solar disc and tight corona against the black starfield.
         (sun-color (mix (srgb (vec3 1.0 0.96 0.84))
                         (srgb (vec3 1.0 0.56 0.26)) golden))
         (atm-glare (- 1.0 (* space-frac 0.88)))
         (sky-with-sun
           (+ veiled
              (* sun-color
                 (+ (* (expt toward 2400.0) 8.5)
                    (* (expt toward 140.0) (* 0.85 (+ 0.35 (* 0.65 atm-glare))))
                    (* (expt toward 14.0) (+ 0.10 (* 0.14 golden)) daylight
                       atm-glare))
                 (- 1.0 (* 0.88 overcast (- 1.0 space-frac))))))
         (horizon-fog (warmed-fog fog-rgb ray sun))
         (cloud (cloud-layer ray fragment 68.0))
         (cloud-t (- 1.0 (swizzle cloud :w)))
         ;; Beyond the terrain draw radius the view down still ends
         ;; in air. Match the last terrain tiles below the curved limb.
         (limb-rise (+ rise (sqrt (* 0.000314 (max 0.0 eye-y-km)))))
         (behind (mix horizon-fog sky-with-sun
                      (smoothstep -0.035 0.085 limb-rise)))
         (clouded (+ (* behind cloud-t) (swizzle cloud :xyz)))
         ;; Soft solar glare bleeding slightly around bright cloud breaks.
         (sun-halo (+ clouded
                      (* sun-color (* (expt toward 12.0) 0.11 daylight
                                      atm-glare
                                      (+ 0.25 (* 0.75 cloud-t))
                                      (- 1.0 (* 0.75 overcast))))))
         ;; Horizon meets the exact fog colour the ground fades to, then our
         ;; analytical valley mist layer matches hazed() seamlessly.
         (fogged (mix sun-halo horizon-fog (sky-haze rise eye-y-km)))
         (misted (mist-sky-blend fogged ray eye fog-color sun relief))
         ;; Reproject dense puffs with the wind and the camera. The
         ;; distant stars keep only the rotation of the view.
         (wind (cloud-wind (- time (swizzle relief :z))))
         (travel (+ (- eye (swizzle previous-camera-position :xyz))
                    (* 1000.0 (vec3 (swizzle wind :x) 0.0 (swizzle wind :y)))))
         (parallax (* 0.001 (max 0.0 rise)
                      (smoothstep 0.08 0.81 (swizzle cloud :w))
                      (- 1.0 (smoothstep 0.65 1.45 eye-y-km))
                      (/ 1.0 (max 0.75 (- 1.86 eye-y-km)))))
         (previous-ray (+ ray (* travel parallax))))
    (set-output color (vec4 misted 1.0))
    (set-output motion
                (- (clip-uv (* previous-view-proj (vec4 previous-ray 0.0)))
                   (clip-uv (* view-proj (vec4 ray 0.0)))))))

(define-shader-program sky
  :vertex sky-vertex
  :fragment sky-fragment)
(define-shader-program sky-overlay
  :vertex sky-vertex
  :fragment sky-fragment-overlay)

(define-shader flight-clouds-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (cloud-shape :texture-2d :binding 0)
                 (cloud-weather :texture-2d :binding 1)
                 (scene-depth :depth-texture-2d :binding 2)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)))
  (let* ((at (uvec2 (swizzle fragment :xy)))
         (z (swizzle (texel-load scene-depth at) :x))
         (ray (sky-ray ndc))
         ;; Solve clip.z / clip.w = z along the unit ray, in metres.
         (origin (* view-proj (vec4 0.0 0.0 0.0 1.0)))
         (dir (* view-proj (vec4 ray 0.0)))
         (limit-km (/ (* (swizzle origin :z) 0.001)
                      (max 0.0000001 (- (* z (swizzle dir :w))
                                        (swizzle dir :z)))))
         ;; Avoid marching a whole column between the pilot and a
         ;; nearby wing. Blend back in over the next few metres.
         (opacity (* (smoothstep 0.006 0.016 limit-km)
                     (- 1.0 (sky-haze (swizzle ray :y)
                                      (* (swizzle camera-position :y) 0.001)))))
         (clouds (only-where (and (> z 0.0) (> opacity 0.0))
                             (vec4 0.0 0.0 0.0 0.0)
                   (cloud-layer ray fragment limit-km))))
    (set-output color (* clouds opacity))))

(define-shader-program flight-clouds
  :vertex sky-vertex
  :fragment flight-clouds-fragment)

;;; The clouds' shadow (CLOUD-LIT in shared.lisp): from each cell of a
;;; 256x256 grid on the cloud base, march the key light up through the
;;; deck with the sky's own coarse density and keep the light let through,
;;; softened as the sky's clouds soften their own sunlit crowns by light
;;; scattered on through them.
(define-shader cloud-shadow-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (cloud-shape :texture-2d :binding 0)
                 (cloud-weather :texture-2d :binding 1)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (cloud-shade :storage-buffer :binding 1 :element :float
                              :access :read-write)))
  (let* ((x (swizzle invocation :x))
         (y (swizzle invocation :y)))
    (when (and (< x (uint 256)) (< y (uint 256)))
      (let* ((cell (+ (vec2 (float x) (float y)) (vec2 0.5 0.5)))
             (base-km (* (+ (swizzle cloud-shadow :xy)
                            (/ cell (swizzle cloud-shadow :z)))
                         0.001))
             (key (normalize (swizzle sun-direction :xyz)))
             (rise (max (swizzle key :y) 0.05))
             (cloudiness (swizzle sun-direction :w))
             (time (swizzle camera-position :w))
             (overcast (smoothstep 0.72 0.98 cloudiness))
             ;; Through the 2 km deck along the light, no farther than
             ;; 12 km however low the sun.
             (span (min (/ 2.0 rise) 12.0))
             (dt (/ span 10.0))
             (w-scale (/ 1.0 16.0))
             (w-drift (* (cloud-wind time) w-scale))
             (tau
               (counted-fold (i (uint 10) acc 0.0)
                 (let* ((p-km (+ (vec3 (swizzle base-km :x) 1.35
                                       (swizzle base-km :y))
                                 (* key (* (+ (float i) 0.5) dt))))
                        (h-frac (clamp (/ (- (swizzle p-km :y) 1.35) 2.00)
                                       0.0 1.0))
                        (w-tex (sample-level cloud-weather linear-repeat
                                             (+ (* (swizzle p-km :xz) w-scale)
                                                w-drift)
                                             0.0))
                        (dens (eval-cloud-density p-km h-frac w-tex cloudiness
                                                  time 0.0 cloud-shape
                                                  linear-clamp nil)))
                   (+ acc (* dens (mix 12.60 3.45 overcast) dt)))))
             (through (/ (+ (exp (* -1.0 tau))
                            (* 0.46 (exp (* -0.26 tau)))
                            (* 0.13 (exp (* -0.07 tau))))
                         1.59)))
        (set-buffer-element cloud-shade (+ (* y (uint 256)) x) through)))))

(define-shader-program cloud-shadow
  :compute cloud-shadow-compute)

;;; The sky seen in the water: the sky program's atmosphere, haze, overcast,
;;; and valley mist, without the clouds' detail, which ripples would break.
(define-shader-function water-sky (ray sun fog cloudiness mist)
  (let* ((rise (swizzle ray :y))
         (atmosphere (sky-atmosphere ray sun))
         (horizon-fog (warmed-fog fog ray sun))
         (fogged (mix atmosphere horizon-fog
                      (expt (- 1.0 (clamp rise 0.0 1.0)) 6.5)))
         (veiled (mix fogged (* horizon-fog 1.12)
                      (* 0.38 cloudiness (smoothstep 0.04 0.32 rise))))
         (overcast (smoothstep 0.72 0.98 cloudiness))
         (grey (* fog (+ 0.78 (* 0.26 (clamp rise 0.0 1.0)))))
         (closed (mix veiled grey (* overcast 0.76))))
    (mix atmosphere
         (mix closed (* horizon-fog 1.10)
              (* mist (- 1.0 (smoothstep -0.02 0.26 rise))))
         (smoothstep -0.24 0.0 rise))))

;;; GGX's distribution of microfacet normals, for alpha = roughness
;;; squared, and the height-correlated Smith visibility that goes with it.
(define-shader-function ggx (n-dot-h a2)
  (let* ((d (+ (* n-dot-h n-dot-h (- a2 1.0)) 1.0)))
    (/ a2 (* 3.14159265 (* d d)))))

(define-shader-function smith (n-dot-l n-dot-v a2)
  (/ 0.5 (+ (* n-dot-l (sqrt (+ (* n-dot-v n-dot-v (- 1.0 a2)) a2)))
            (* n-dot-v (sqrt (+ (* n-dot-l n-dot-l (- 1.0 a2)) a2)))
            0.00001)))

;;; A material's light, as a Principled BSDF has it: the diffuse body
;;; (none where it is metal) in the same light as everything else, the
;;; sun's highlight from GGX microfacets, the sky reflected in the mirror
;;; direction and blurred toward the light all round as the surface
;;; roughens, and over it all a clear coat, a second sharp and colourless
;;; reflection, as on a car's paint. The sun is not a point, so no
;;; highlight is ever sharper than its disc allows. Returns the light
;;; reflected (rgb) and how much of it is the mirror's (a), so that glass
;;; can let the rest through.  SEEN is how much of the sky the mirror
;;; sees, 0 to 1: the ground's own facets and whatever shades it hide some.
(define-shader-function material-light (albedo made n eye sun diffuse-light
                                        sun-light sky-light sky-dir fog cloud
                                        mist seen body-opacity coat-rough)
  (let* ((metallic (swizzle made :x))
         (rough (max (swizzle made :y) 0.03))
         (coat (swizzle made :z))
         (sheen (clamp (* (- (swizzle made :w) 0.502) 2.008) 0.0 1.0))
         (n-dot-v (max (dot n eye) 0.001))
         (n-dot-l (clamp (dot n sun) 0.0 1.0))
         (half-way (normalize (+ sun eye)))
         (n-dot-h (max (dot n half-way) 0.0))
         (v-dot-h (max (dot eye half-way) 0.0))
         (f0 (mix (vec3 0.04 0.04 0.04) albedo metallic))
         ;; Two unit vectors' dot can round past 1, and a power of the
         ;; tiny negative left is NaN under Metal's fast math: looking
         ;; straight away from the sun, one pixel's NaN would spread
         ;; through the bloom and the temporal history into a black stain.
         (schlick (expt (max (- 1.0 v-dot-h) 0.0) 5.0))
         (grazing (expt (max (- 1.0 n-dot-v) 0.0) 5.0))
         (r-sun (max rough 0.2))
         (a2 (* r-sun r-sun r-sun r-sun))
         (f-sun (+ f0 (* (- (vec3 1.0 1.0 1.0) f0) schlick)))
         ;; Diffuse light here carries no 1/pi, so neither does this.
         (glint (* f-sun (* 3.14159265 (ggx n-dot-h a2)
                            (smith n-dot-l n-dot-v a2) n-dot-l)))
         (reflected (normalize (- (* (* 2.0 n-dot-v) n) eye)))
         (hemi-sky (hemisphere-lobes sky-light reflected
                                     (smoothstep 0.6 0.95 cloud)))
         (need-mirror (or (< rough 0.5)
                          (and (> coat 0.001) (< coat-rough 0.5))))
         (sky-seen (only-where need-mirror hemi-sky
                     ;; Below the horizon a polished panel reflects ground,
                     ;; not a second sky. Preserve the grazing reflection.
                     (mix hemi-sky (water-sky reflected sky-dir fog cloud mist)
                          (smoothstep -0.32 0.02 (swizzle reflected :y)))))
         (blurred (mix sky-seen hemi-sky (smoothstep 0.02 0.5 rough)))
         (smooth (- 1.0 rough))
         (f-env (+ f0 (* (- (max (vec3 smooth smooth smooth) f0) f0)
                         grazing)))
         (body (* (* albedo (- 1.0 metallic)) diffuse-light
                  (- (vec3 1.0 1.0 1.0) f-env)))
         (mirror (* f-env blurred))
         (has-coat (> coat 0.001))
         (fc (if has-coat
                 (* coat (+ 0.04 (* (max 0.0 (- 0.96 coat-rough)) grazing)))
                 0.0))
         (coat-sky (if has-coat
                       (mix sky-seen hemi-sky (smoothstep 0.02 0.5 coat-rough))
                       (vec3 0.0 0.0 0.0)))
         (coat-glint (only-where has-coat 0.0
                       (let* ((rc (max 0.18 coat-rough))
                              (a2c (* rc rc rc rc)))
                         (* coat (+ 0.04 (* 0.96 schlick))
                            3.14159265 (ggx n-dot-h a2c)
                            (smith n-dot-l n-dot-v a2c) n-dot-l))))
         (cloth (only-where (> sheen 0.001) (vec3 0.0 0.0 0.0)
                  (* sheen (* 0.35 (expt (max (- 1.0 n-dot-v) 0.0) 3.0))
                     (mix albedo (vec3 1.0 1.0 1.0) 0.4) diffuse-light)))
         (base-light (+ (* body-opacity body) (* glint sun-light)))
         (reflection (* seen (+ (* mirror (- 1.0 fc)) (* fc coat-sky)))))
    (vec4 (+ (* base-light (- 1.0 fc)) (* coat-glint sun-light) cloth
             reflection)
          (clamp (+ (* (swizzle f-env :y) (- 1.0 fc)) fc) 0.0 1.0))))

;;; A sea-only, periodic travel-time field (game/shore_surf.cc), sampled at
;;; the same lattice sites as the ground but at its own bounded resolution.

;;; -- rain and snow ----------------------------------------------------------------
;;;
;;; A fine rain: streaks in a 44-metre box around the camera, each anchored
;;; to the world (so walking through the rain does not drag it along) and
;;; falling at seven metres a second with a little wind.  The camera-side
;;; streaks are kept faint and thin; the rain reads as a whole.

(eval-when (:compile-toplevel :load-toplevel :execute)
  ;; A roof carries its centre relative to the eye and the unit vector
  ;; across the street. Its span is the two half extents, the crown above
  ;; the eye and the fall from the crown to the eave.
  (defparameter *rain*
    (let ((bond '((:xy :quantity :plan-displacement :unit :metre)))
          (dims '((:x :quantity :distance :unit :metre)
                  (:y :quantity :distance :unit :metre)
                  (:z :quantity :distance :unit :metre)
                  (:w :quantity :distance :unit :metre))))
      ;; Rain strength, any paved spans, how wet the ground lies, and
      ;; whether PUDDLE-MIRROR follows and supplies what puddles reflect.
      `((rain :vec4
         :components ((:x :quantity :proportion :unit :one)
                      (:z :quantity :proportion :unit :one)
                      (:w :quantity :proportion :unit :one)))
      (roof-a :vec4) (span-a :vec4 :components ,dims)
      (roof-b :vec4) (span-b :vec4 :components ,dims)
      (roof-c :vec4) (span-c :vec4 :components ,dims)
      (roof-d :vec4) (span-d :vec4 :components ,dims)
      (roof-e :vec4) (span-e :vec4 :components ,dims)
      (roof-f :vec4) (span-f :vec4 :components ,dims)
      (roof-g :vec4) (span-g :vec4 :components ,dims)
      (roof-h :vec4) (span-h :vec4 :components ,dims)
      (course-a :vec4 :components ,bond)
      (course-b :vec4 :components ,bond)
      (course-c :vec4 :components ,bond)
      (course-d :vec4 :components ,bond)
      (course-e :vec4 :components ,bond)
      (course-f :vec4 :components ,bond)
      (course-g :vec4 :components ,bond)
      (course-h :vec4 :components ,bond)))))

;;; Signed gap to the space beneath a roof. Each pair of bays has a
;;; short overhang so their union stays closed at the bend. An absent
;;; span is empty, even right underneath the camera.
(define-shader-function roof-gap (p frame span)
  (let* ((d (- (swizzle p :xz) (swizzle frame :xy)))
         (x (dot d (swizzle frame :zw)))
         (z (- (* (swizzle d :x) (swizzle frame :w))
               (* (swizzle d :y) (swizzle frame :z))))
         (half (representation (swizzle span :x)))
         (taper (/ x (max half 0.01)))
         (cap (- (representation (swizzle span :z))
                 (* taper taper (representation (swizzle span :w)))))
         (edge (max (- (abs x) half)
                    (- (abs z) (representation (swizzle span :y))))))
    (if (> half 0.0) (max edge (- (swizzle p :y) cap)) 1.0)))

(define-shader-function roof-four (p a sa b sb c sc d sd)
  (only-where (> (representation (swizzle sa :x)) 0.0) 1.0
    (min (min (roof-gap p a sa) (roof-gap p b sb))
         (min (roof-gap p c sc) (roof-gap p d sd)))))

(define-shader-abstraction roof-distance (p)
  `(min (roof-four ,p roof-a span-a roof-b span-b roof-c span-c roof-d span-d)
        (roof-four ,p roof-e span-e roof-f span-f roof-g span-g roof-h span-h)))

(define-shader-function drop-position (seed eye time)
  (let* ((reach (quantity 22.0 :unit :metre))
         (span (quantity 18.0 :unit :metre))
         (fall-speed (quantity 7.0 :unit ((:metre 1) (:second -1))))
         (two-reach (* 2.0 reach))
         (anchor (vec2 (* (assume-quantity (tree-hash seed (uint 1)) :unit :one)
                          two-reach)
                       (* (assume-quantity (tree-hash seed (uint 2)) :unit :one)
                          two-reach)))
         (eye-xz (swizzle eye :xz))
         (wrapped (- (fract (/ (- anchor eye-xz) two-reach))
                     (vec2 (quantity 0.5 :unit :one)
                           (quantity 0.5 :unit :one))))
         (fall (fract (+ (/ (* time fall-speed) span)
                         (assume-quantity (tree-hash seed (uint 3)) :unit :one))))
         (drift (* fall span 0.17)))
    (vec3 (representation (+ (swizzle eye :x)
                             (* (swizzle wrapped :x) two-reach) drift))
          (representation (- (+ (swizzle eye :y) (* 0.45 span)) (* fall span)))
          (representation (+ (swizzle eye :z)
                             (* (swizzle wrapped :y) two-reach)
                             (* drift 0.4))))))


;;; Slow flakes at altitude. Wrap a moving lattice on all three axes,
;;; then fade before any face of the box can come into view. A common
;;; gust bends the field and the smaller eddies act on individual flakes.
;;; The result is a camera-relative centre and a fluttering cross section.
(define-shader-function flurry (seed eye time speed size)
  (let* ((seconds (representation time))
         (phase (* 6.2831853 (tree-hash seed (uint 5))))
         (tilt (+ phase (* seconds (+ 1.47 (* size 1.88)))))
         (wind (+ (* 0.73 (sin (* seconds 0.65))) (* 0.24 (sin tilt))))
         (flutter (+ (* 0.18 (cos (* tilt 1.33))) (* 0.43 (sin (* seconds 0.93)))))
         (travel (interpret (* speed time)
                            :quantity :world-position :unit :metre
                            :character :difference))
         (move (+ (representation travel) (vec3 wind (* 0.093 (sin tilt)) flutter)))
         (span (vec3 40.0 28.0 40.0))
         (anchor (vec3 (tree-hash seed (uint 1)) (tree-hash seed (uint 3))
                       (tree-hash seed (uint 2))))
         (wrapped (fract (+ anchor (/ (- move (representation eye)) span))))
         (local (* span (- wrapped (vec3 0.50 0.50 0.50)))))
    (vec4 local (+ 0.65 (* 0.35 (cos tilt))))))

(define-shader rain-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (shade :vec4 :location 0)
               (here :vec4 :location 1)
               (then :vec4 :location 2)
               (flake-uv :vec2 :location 3))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (weather :uniform-block :binding 1 :members #.*rain*)))
  (let* ((seed (+ (* instance-index (uint 2654435761)) (uint 977)))
         (eye (swizzle camera-position :xyz))
         (eye-m (assume-quantity eye :unit :metre))
         (time-s (assume-quantity (swizzle camera-position :w)
                                  :quantity :duration :unit :second))
         (prev-s (assume-quantity (swizzle relief :z)
                                  :quantity :duration :unit :second))
         ;; Mixed precipitation at the alpine freeze line. Stagger the
         ;; crossover by seed instead of switching an entire cloud at once.
         (rise (/ (- (swizzle eye :y) (swizzle relief :x))
                  (max 1.0 (swizzle relief :y))))
         (limit (+ 0.534 (* 0.076 (tree-hash seed (uint 7)))))
         (ice (max (swizzle ambient :w)
                   (smoothstep limit (+ limit 0.012) rise)))
         (snow (> ice 0.5))
         (size (tree-hash seed (uint 4)))
         (gust (+ 1.54 (* 0.43 (tree-hash seed (uint 6)))))
         (velocity (assume-quantity
                     (if snow
                         (vec3 (+ gust (* size 0.30))
                               (- -0.78 (* size 0.78)) (* gust 0.44))
                         (vec3 1.19 -7.0 0.48))
                     :quantity :velocity :unit ((:metre 1) (:second -1))))
         (flake (only-where snow (vec4 0.0 0.0 0.0 0.0)
                  (flurry seed eye-m time-s velocity size)))
         (local (if snow (swizzle flake :xyz)
                    (- (drop-position seed eye-m time-s) eye)))
         (head (assume-quantity (+ eye local) :quantity :world-position
                                :unit :metre))
         (streak-dt (quantity 0.055 :quantity :duration :unit :second))
         (tail (- head
                  (interpret (* velocity streak-dt)
                             :quantity :world-position
                             :unit :metre :character :difference)))
         (corner (mod vertex-index (uint 6)))
         (at-tail (or (= corner (uint 1)) (= corner (uint 2))
                      (= corner (uint 4))))
         (side (if (or (= corner (uint 2)) (= corner (uint 3))
                       (= corner (uint 4)))
                   1.0 -1.0))
         (vertical (if at-tail 1.0 -1.0))
         (to-eye (* -1.0 local))
         (distance (assume-quantity (sqrt (dot to-eye to-eye))
                                    :quantity :distance :unit :metre))
         (perp (cross3 (representation velocity) to-eye))
         (across (/ perp (max 0.0001 (sqrt (dot perp perp)))))
         (width (max (quantity 0.0011 :quantity :distance :unit :metre)
                     (* distance 0.00046)))
         (point-p (+ (if at-tail tail head)
                     (assume-quantity (* across (* (representation width) side))
                                      :quantity :world-position
                                      :unit :metre :character :difference)))
         (previous (representation
                    (- point-p
                       (interpret (* velocity (- time-s prev-s))
                                  :quantity :world-position
                                  :unit :metre :character :difference))))
         ;; Filter the smallest flakes to about one pixel. Use a
         ;; camera-facing plane so the shape survives looking skyward.
         (dist (representation distance))
         (radius (+ 0.007 (* size size 0.021) (* 0.0016 dist)))
         (sprite (+ local
                    (* radius
                       (+ (* side (normalize (swizzle view-right :xyz)))
                          (* vertical (+ 0.52 (* 0.67 (swizzle flake :w)))
                             (normalize (swizzle view-up :xyz)))))))
         (point (if snow sprite (- (representation point-p) eye)))
         (here-clip (* view-proj (vec4 point 1.0)))
         (prev-eye (swizzle previous-camera-position :xyz))
         (before (if snow
                     (+ (- eye prev-eye) (- sprite (* (representation velocity)
                                  (representation (- time-s prev-s)))))
                     (- previous prev-eye)))
         (near-fade (representation
                     (smoothstep (quantity 0.6 :quantity :distance :unit :metre)
                                 (quantity 3.0 :quantity :distance :unit :metre)
                                 distance)))
         (far-fade (- 1.0
                      (representation
                       (smoothstep
                        (quantity 14.0 :quantity :distance :unit :metre)
                        (quantity 22.0 :quantity :distance :unit :metre)
                        distance))))
         ;; A flake passes most light onward, so the air blazes toward
         ;; the sun (Henyey and Greenstein's phase function). Each one
         ;; is flat, and flashes as it turns its face.
         (toward (/ (dot local (swizzle sun-direction :xyz))
                    (max dist 0.0001)))
         (onward (min 1.1 (/ 0.0506 (expt (- 1.5184 (* 1.44 toward)) 1.5))))
         (flash (* onward
                   (expt (abs (sin (+ (* 6.28 size)
                                      (* (representation time-s)
                                         (+ 1.5 (* 4.0 size))))))
                         24.0)))
         (light (+ (* (swizzle ambient :xyz) (if snow 2.2 1.4))
                   (* (swizzle sun-diffuse :xyz)
                      (if snow (+ 0.40 (* 1.5 onward) (* 5.0 flash))
                          0.25))))
         (vertical-fade (- 1.0 (smoothstep 10.0 13.95
                                             (abs (swizzle local :y)))))
         (flake-alpha (* (+ 0.43 (* 0.54 size)) vertical-fade
                         (+ 0.58 (* 0.42 (swizzle flake :w)))
                         (- 1.0 (smoothstep 11.0 19.8 dist))))
         (drop-alpha (* 0.22 far-fade (if at-tail 0.15 1.0)))
         (open-air (smoothstep -0.035 0.0 (roof-distance local)))
         (alpha (* (representation (swizzle rain :x)) near-fade open-air
                   (if snow flake-alpha drop-alpha)
                   (abs (- (* 2.0 ice) 1.0)))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output shade (vec4 light alpha))
    (set-output flake-uv (if snow (vec2 side vertical) (vec2 0.0 0.0)))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 before 1.0)))))

(define-overlay-fragment rain-fragment
    (:stage :fragment
     :inputs ((shade :vec4 :location 0)
              (here :vec4 :location 1)
              (then :vec4 :location 2)
              (flake-uv :vec2 :location 3))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1)))
  (let* ((motion-uv (- (clip-uv then) (clip-uv here)))
         (shape (- 1.0 (smoothstep 0.024 1.0 (dot flake-uv flake-uv))))
         (alpha (* (swizzle shade :w) shape)))
    ;; Transparent corners must not overwrite the mountain's motion.
    (when (< alpha 0.006) (discard))
    (set-output color (vec4 (swizzle shade :xyz) alpha))
    (set-output motion motion-uv)))

(define-shader-program rain
  :vertex rain-vertex
  :fragment rain-fragment)
(define-shader-program rain-overlay
  :vertex rain-vertex
  :fragment rain-fragment-overlay)
