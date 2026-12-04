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

;;; A provisional sky: the haze at the horizon deepening to blue overhead,
;;; and the sun.  Behind everything, at the reversed-Z far plane.
;;; As in sky.metal: a three-stop atmosphere with Mie lobes about the sun,
;;; high cirrus veils, a cumulus deck of value-noise fBm, the sun's disc,
;;; corona, and bloom, and at night the moon and the turning stars.

(define-shader-function sky-hash (n)
  (fract (* (sin n) 43758.5453)))

(define-shader-function sky-noise (p)
  (let* ((i (floor p))
         (f0 (fract p))
         (f (* f0 (* f0 (- (vec3 3.0 3.0 3.0) (* f0 2.0)))))
         (n (+ (swizzle i :x) (* (swizzle i :y) 57.0) (* (swizzle i :z) 113.0)))
         (fx (swizzle f :x))
         (fy (swizzle f :y)))
    (mix (mix (mix (sky-hash n) (sky-hash (+ n 1.0)) fx)
              (mix (sky-hash (+ n 57.0)) (sky-hash (+ n 58.0)) fx) fy)
         (mix (mix (sky-hash (+ n 113.0)) (sky-hash (+ n 114.0)) fx)
              (mix (sky-hash (+ n 170.0)) (sky-hash (+ n 171.0)) fx) fy)
         (swizzle f :z))))

;;; The fBm's domain turns between octaves to break the lattice's grain.
(define-shader-function sky-octave (p)
  (* 2.03 (vec3 (+ (* 0.8 (swizzle p :x)) (* 0.6 (swizzle p :z)))
                (+ (swizzle p :y) 7.31)
                (+ (* -0.6 (swizzle p :x)) (* 0.8 (swizzle p :z))))))

(define-shader-function sky-fbm (p0)
  (let* ((p1 (sky-octave p0))
         (p2 (sky-octave p1))
         (p3 (sky-octave p2)))
    (+ (* 0.5 (sky-noise p0)) (* 0.25 (sky-noise p1))
       (* 0.125 (sky-noise p2)) (* 0.0625 (sky-noise p3)))))

(define-shader-function sky-atmosphere (ray sun)
  (let* ((daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.08 0.34 (swizzle sun :y)))))
         (thickness (- 1.0 (abs (swizzle ray :y))))
         ;; Crisp Scandinavian alpine sky: deep cobalt zenith grading through
         ;; clean cerulean to a luminous glacial-blue horizon.
         (zenith (mix (srgb (vec3 0.015 0.030 0.10)) (srgb (vec3 0.024 0.14 0.54))
                      daylight))
         (middle (mix (srgb (vec3 0.022 0.042 0.12)) (srgb (vec3 0.13 0.40 0.84))
                      daylight))
         (horizon (mix (srgb (vec3 0.032 0.046 0.10))
                       (srgb (vec3 0.58 0.78 0.96)) daylight))
         (t0 (expt thickness 0.72))
         (gradient (if (< t0 0.62) (mix zenith middle (/ t0 0.62))
                       (mix middle horizon (/ (- t0 0.62) 0.38))))
         (band (expt thickness 4.0))
         (warmed (mix gradient (srgb (vec3 0.94 0.52 0.26))
                      (* 0.14 golden band)))
         (toward (max (dot ray sun) 0.0))
         (scatter (mix (srgb (vec3 1.0 0.98 0.90)) (srgb (vec3 1.0 0.62 0.32))
                       golden))
         (above (+ warmed
                   (* scatter
                      (* daylight
                         (+ (* (expt toward 4.0) (+ 0.08 (* 0.12 golden)))
                            (* (expt toward 32.0) (+ 0.14 (* 0.24 golden))
                               (+ 0.4 (* 0.6 band))))))))
         (below (mix (* (srgb (vec3 0.08 0.09 0.13)) (+ 0.2 (* 0.8 daylight)))
                     horizon (expt thickness 8.0))))
    (if (>= (swizzle ray :y) 0.0) above below)))

;;; The detail only moves a cloud's edge: it adds less than a fifth, so
;;; where the base alone falls that far short of the edge, or already past
;;; it, the answer is clear sky or solid cloud without it.
(define-shader-function cloud-shape (p coverage time)
  (let* ((base (sky-fbm (* p 0.3)))
         (edge (mix 0.68 0.38 (clamp coverage 0.0 1.0)))
         (near-edge (and (> base (- edge 0.22)) (< base (+ edge 0.16))))
         (detail (counted-fold (once (if near-edge (uint 1) (uint 0)) unused
                                0.0)
                   (sky-fbm (+ (* p 1.35)
                               (vec3 (* time 0.05) 0.0 (* time 0.03)))))))
    (smoothstep edge (+ edge 0.14) (+ base (* detail 0.22)))))

(define-shader-function cloud-light (density ray sun)
  (let* ((daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.08 0.34 (swizzle sun :y)))))
         (sunset (* golden golden))
         ;; True HDR sunlit cumulus crowns with crisp blue-slate undersides
         ;; and a bright forward-scattered silver lining toward the sun.
         (lit (mix (* (srgb (vec3 1.0 1.0 1.0)) 2.15)
                   (* (srgb (vec3 1.0 0.84 0.62)) 1.70)
                   sunset))
         (shade (mix (srgb (vec3 0.36 0.48 0.68)) (srgb (vec3 0.40 0.42 0.60))
                     sunset))
         (core (expt (clamp density 0.0 1.0) 0.78))
         (toward (expt (max (dot ray sun) 0.0) 12.0))
         (cloud (+ (mix lit shade (* 0.65 core))
                   (* lit (* toward (+ 0.35 (* 0.65 (- 1.0 core)))
                             (+ 0.60 (* 0.70 golden))
                             daylight)))))
    (mix (* cloud (vec3 0.030 0.038 0.060)) cloud daylight)))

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

(define-shader sky-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)))
  (let* (;; The direction this sample looks along is the jittered camera's,
         ;; as the geometry's is: unjittered, the sky would stay on the
         ;; raster's grid while everything before it moved, and slip by
         ;; the jitter against it once resolved.
         (looking (- ndc (swizzle temporal :zw)))
         (ray (normalize (+ (swizzle view-forward :xyz)
                            (* (swizzle view-right :xyz) (swizzle looking :x))
                            (* (swizzle view-up :xyz) (swizzle looking :y)))))
         (sun (normalize (swizzle sky-sun :xyz)))
         (moon (normalize (swizzle sky-moon :xyz)))
         (time (swizzle camera-position :w))
         (cloudiness (swizzle sun-direction :w))
         (rise (swizzle ray :y))
         (lifted (max rise 0.05))
         (daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.08 0.34 (swizzle sun :y)))))
         ;; The stars turn about the pole with the hours; the clouds pass
         ;; in front of them and of the moon.
         (stars-at (turned ray (normalize (swizzle sky-pole :xyz))
                           (swizzle sky-sun :w)))
         (atmosphere (+ (sky-atmosphere ray sun)
                        (night-sky ray stars-at sun moon (swizzle sky-moon :w)
                                   daylight time)))
         ;; High cirrus: soft wind-sheared veils far above the deck.
         (cirrus-at (+ (* ray (/ 900.0 lifted))
                       (vec3 (* time 0.6) 0.0 (* time 0.25))))
         (streak (* (smoothstep 0.48 0.85
                                (sky-fbm (* cirrus-at
                                            (vec3 0.0035 0.008 0.0065))))
                    (smoothstep 0.08 0.25 rise)
                    (+ 0.10 (* 0.08 cloudiness))))
         (cirrus (mix (srgb (vec3 0.9 0.95 1.05)) (srgb (vec3 1.0 0.9 0.8))
                      (expt (max (dot ray sun) 0.0) 4.0)))
         (veiled (mix atmosphere (* cirrus (+ 0.05 (* 0.95 daylight)))
                      (* streak (+ 0.25 (* 0.75 daylight)))))
         ;; The cumulus deck, projected onto a dome.
         (deck-at (+ (* ray (/ 200.0 lifted))
                     (vec3 (* time 2.0) 0.0 (* time 1.0))))
         (clouds (* (cloud-shape (* deck-at 0.01) cloudiness time)
                    (smoothstep 0.05 0.1 rise)))
         (clouded (mix veiled (cloud-light clouds ray sun) (* clouds 0.9)))
         ;; The horizon meets the exact fog colour the ground fades to.
         (fogged (mix clouded (swizzle fog-color :xyz)
                      (expt (- 1.0 (clamp rise 0.0 1.0)) 6.0)))
         (toward (max (dot ray sun) 0.0))
         (sun-color (mix (srgb (vec3 1.0 0.96 0.84)) (srgb (vec3 1.0 0.58 0.28))
                         golden))
         (occlude (- 1.0 (* (clamp clouds 0.0 1.0) 0.92)))
         (sunlit (+ fogged
                    (* sun-color
                       (+ (* occlude (+ (* (expt toward 2400.0) 7.5)
                                        (* (expt toward 140.0) 0.75)))
                          (* (expt toward 12.0) 0.11 daylight)))))
         ;; A heavy overcast closes into a soft grey, its brightness falling
         ;; toward the horizon, and hides the sun.
         (overcast (smoothstep 0.70 1.0 cloudiness))
         (grey (* (swizzle fog-color :xyz)
                  (+ 0.92 (* 0.14 (clamp rise 0.0 1.0)))))
         (closed (mix sunlit grey (* overcast 0.9)))
         (misted (mix closed (* (swizzle fog-color :xyz) 1.06)
                      (* (swizzle relief :w)
                         (- 1.0 (smoothstep -0.02 0.22 rise)))))
         (far (vec4 ray 0.0)))
    (set-output color (vec4 misted 1.0))
    (set-output motion (- (clip-uv (* previous-view-proj far))
                          (clip-uv (* view-proj far))))))

(define-shader-program sky
  :vertex sky-vertex
  :fragment sky-fragment)

;;; The sky seen in the water: the sky program's atmosphere, haze, overcast,
;;; and valley mist, without the clouds' detail, which ripples would break.
(define-shader-function water-sky (ray sun fog cloudiness mist)
  (let* ((rise (swizzle ray :y))
         (atmosphere (sky-atmosphere ray sun))
         (fogged (mix atmosphere fog
                      (expt (- 1.0 (clamp rise 0.0 1.0)) 6.0)))
         (veiled (mix fogged (* fog 1.08)
                      (* 0.35 cloudiness (smoothstep 0.05 0.3 rise))))
         (overcast (smoothstep 0.70 1.0 cloudiness))
         (grey (* fog (+ 0.92 (* 0.14 (clamp rise 0.0 1.0)))))
         (closed (mix veiled grey (* overcast 0.9))))
    (mix atmosphere
         (mix closed (* fog 1.06)
              (* mist (- 1.0 (smoothstep -0.02 0.22 rise))))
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
         (sky-seen (water-sky reflected sky-dir fog cloud mist))
         (blurred (mix sky-seen (hemisphere-lobes sky-light reflected
                                                 (smoothstep 0.6 0.95 cloud))
                       (smoothstep 0.02 0.5 rough)))
         (smooth (- 1.0 rough))
         (f-env (+ f0 (* (- (max (vec3 smooth smooth smooth) f0) f0)
                         grazing)))
         (body (* (* albedo (- 1.0 metallic)) diffuse-light
                  (- (vec3 1.0 1.0 1.0) f-env)))
         (mirror (* f-env blurred))
         (fc (* coat (+ 0.04 (* (max 0.0 (- 0.96 coat-rough)) grazing))))
         (rc (max 0.18 coat-rough))
         (a2c (* rc rc rc rc))
         (coat-sky (mix sky-seen (hemisphere-lobes sky-light reflected
                                                   (smoothstep 0.6 0.95 cloud))
                        (smoothstep 0.02 0.5 coat-rough)))
         (coat-glint (* coat (* (+ 0.04 (* 0.96 schlick))
                                (* 3.14159265 (ggx n-dot-h a2c)
                                   (smith n-dot-l n-dot-v a2c) n-dot-l))))
         (cloth (* sheen (* 0.35 (expt (max (- 1.0 n-dot-v) 0.0) 3.0))
                   (mix albedo (vec3 1.0 1.0 1.0) 0.4) diffuse-light))
         (base-light (+ (* body-opacity body) (* glint sun-light)))
         (reflection (* seen (+ (* mirror (- 1.0 fc)) (* fc coat-sky)))))
    (vec4 (+ (* base-light (- 1.0 fc)) (* coat-glint sun-light) cloth
             reflection)
          (clamp (+ (* (swizzle f-env :y) (- 1.0 fc)) fc) 0.0 1.0))))

;;; A sea-only, periodic travel-time field (game/shore_surf.cc), sampled at
;;; the same lattice sites as the ground but at its own bounded resolution.

;;; -- drizzle ----------------------------------------------------------------
;;;
;;; A fine rain: streaks in a 44-metre box around the camera, each anchored
;;; to the world (so walking through the rain does not drag it along) and
;;; falling at seven metres a second with a little wind.  The camera-side
;;; streaks are kept faint and thin; the rain reads as a whole.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *rain*
    '((rain :vec4))))              ; amount, drops, 0, 0

(define-shader-function drop-position (seed eye time)
  (let* ((reach 22.0)
         (span 18.0)
         (anchor (vec2 (* (tree-hash seed (uint 1)) 2.0 reach)
                       (* (tree-hash seed (uint 2)) 2.0 reach)))
         (wrapped (- (fract (/ (- anchor (swizzle eye :xz)) (* 2.0 reach)))
                     (vec2 0.5 0.5)))
         (fall (fract (+ (/ (* time 7.0) span) (tree-hash seed (uint 3)))))
         (drift (* fall span 0.17)))
    (vec3 (+ (swizzle eye :x) (* (swizzle wrapped :x) 2.0 reach) drift)
          (- (+ (swizzle eye :y) (* 0.45 span)) (* fall span))
          (+ (swizzle eye :z) (* (swizzle wrapped :y) 2.0 reach)
             (* drift 0.4)))))

(define-shader rain-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (shade :vec4 :location 0)
               (here :vec4 :location 1)
               (then :vec4 :location 2))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (weather :uniform-block :binding 1 :members #.*rain*)))
  (let* ((seed (+ (* instance-index (uint 2654435761)) (uint 977)))
         (eye (swizzle camera-position :xyz))
         (time (swizzle camera-position :w))
         (head (drop-position seed eye time))
         (velocity (vec3 1.19 -7.0 0.48))
         (tail (- head (* velocity 0.055)))
         (corner (mod vertex-index (uint 6)))
         (at-tail (or (= corner (uint 1)) (= corner (uint 2))
                      (= corner (uint 4))))
         (side (if (or (= corner (uint 2)) (= corner (uint 3))
                       (= corner (uint 4)))
                   1.0 -1.0))
         (to-eye (- eye head))
         (distance (sqrt (dot to-eye to-eye)))
         (across (normalize (cross3 velocity to-eye)))
         (width (max 0.004 (* distance 0.0011)))
         (point (+ (if at-tail tail head) (* across (* width side))))
         (previous (- point (* velocity (- time (swizzle relief :z)))))
         (here-clip (* view-proj (vec4 (- point eye) 1.0)))
         (near-fade (smoothstep 0.6 3.0 distance))
         (far-fade (- 1.0 (smoothstep 14.0 22.0 distance)))
         (light (+ (* (swizzle ambient :xyz) 1.4)
                   (* (swizzle sun-diffuse :xyz) 0.25))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output shade (vec4 light (* (swizzle rain :x) 0.22 near-fade far-fade
                                     (if at-tail 0.15 1.0))))
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (- previous (swizzle previous-camera-position :xyz))
                         1.0)))))

(define-shader rain-fragment
    (:stage :fragment
     :inputs ((shade :vec4 :location 0)
              (here :vec4 :location 1)
              (then :vec4 :location 2))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1)))
  (let* ((motion-uv (- (clip-uv then) (clip-uv here))))
    (set-output color shade)
    (set-output motion motion-uv)))

(define-shader-program rain
  :vertex rain-vertex
  :fragment rain-fragment)

