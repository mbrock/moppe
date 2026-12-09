;;; -- far-field volumetric canopy ------------------------------------------
;;;
;;; Beyond the individual 3D botanical tree register, the forest relaxes into
;;; a terrain-following 3D volumetric canopy prism [H_ground, H_ground + H_peak]
;;; drawn front-to-back over the frustum-culled terrain chunks.
;;;
;;; Two companion pipelines share FAR-CANOPY-VERTEX for seamless borders:
;;;   1. FAR-CANOPY (mid-far band, px-m < 3.0 m): L1-cached 256x256 Matern-II
;;;      3D crown relief atlas ray-marcher (6/4 coarse + 2 binary steps) with a
;;;      3-point Lagrange quadratic ground curve (zero terrain fetches in loop)
;;;      and early-skip above stand height / below ground.
;;;   2. FAR-CANOPY-MACRO (distant band, px-m >= 3.0 m out to 45 km): minimal
;;;      register footprint zero-march analytic canopy continuum (no heights,
;;;      shadow-map, crown-tile-a, or march loops) for high GPU occupancy on
;;;      wide aerial & 80 km vistas.

;;; Single birch sample evaluated identically to forest.lisp's palette,
;;; returned in linear RGB so ensemble averaging preserves vibrant gold.
(define-shader-function birch-linear-sample (green turn reach shade)
  (let* ((turning (clamp turn 0.0 1.0))
         (ripe (* turning reach))
         (leaf (mix green (autumn-leaf ripe) (clamp (/ ripe 0.25) 0.0 1.0))))
    (srgb (* leaf shade))))

;;; Evaluate the 3-point Lagrange parabola through (0, g0), (0.5, g1), (1, g2)
;;; at parameter U in [0, 1].  Captures sloped hills and curved ridge crests
;;; to < 0.3 m across an 80 m march with zero per-step terrain fetches.
(define-shader-function eval-ground-curve (g0 g1 g2 u)
  (let* ((om (- 1.0 u)))
    (+ (* g0 om (- 1.0 (* 2.0 u)))
       (* g1 (* 4.0 u om))
       (* g2 u (- (* 2.0 u) 1.0)))))

;;; World-space UV into the 128 m periodic crown atlas, plus per-128m-tile
;;; decorrelation hash so no two 128 m patches share the same species or
;;; autumn colour assignment across a 160 km world.
(define-shader-function crown-tile-uv (xz)
  (* xz (/ 1.0 128.0)))

;;; Second incommensurate-period, 37-degree rotated UV into the crown normal/AO
;;; atlas so distant mountain slopes never show a 128 m rectangular repeat.
(define-shader-function crown-tile-uv-alt (xz)
  (let* ((x (swizzle xz :x))
         (z (swizzle xz :y))
         (rx (- (* 0.7986355 x) (* 0.6018150 z)))
         (rz (+ (* 0.6018150 x) (* 0.7986355 z))))
    (+ (* (vec2 rx rz) (/ 1.0 175.36)) (vec2 0.37 0.61))))

(define-shader-function crown-tile-hash (xz)
  (hash12 (floor (* xz (/ 1.0 128.0)))))

;;; Evaluate 3D crown top height (metres above local ground) at XZ from the
;;; L1-cached mipmapped crown atlas.  Crowns anchor cleanly to the ground so
;;; bright sky never peeks underneath distant forested ridgelines.
(define-shader-abstraction sample-atlas-top (xz crown-tile-a linear-repeat
                                             mean-h dens birch-sh crown-mip
                                             fine-w)
  `(let* ((ac-uv (crown-tile-uv ,xz))
          (ac-t (sample-level ,crown-tile-a ,linear-repeat ac-uv ,crown-mip))
          (ac-h-raw (* (mix (swizzle ac-t :x) (swizzle ac-t :y) ,birch-sh)
                       (* ,mean-h 1.24)))
          (ac-fill (clamp (* ,dens 1.80) 0.0 1.06))
          (ac-alive (smoothstep (- (swizzle ac-t :z) 0.06)
                                (+ (swizzle ac-t :z) 0.06) ac-fill))
          (ac-meso-cov (smoothstep 0.03 0.26 ,dens))
          (ac-cov (mix ac-meso-cov ac-alive ,fine-w)))
     (* ac-h-raw ac-cov)))

;;; Density stores the optical coverage when looking straight down. Account
;;; for the longer path through crowns towards the horizon. The resolved
;;; crown atlas uses the same 1.8 fill scale.
(define-shader-function stand-coverage (density view-cos)
  (- 1.0 (expt (max (- 1.0 density) 0.0) (/ 1.8 (sqrt view-cos)))))

;;; Distant macro canopy albedo: 3-point linear autumn quadrature + 3-octave
;;; band-limited ecological grove tapestry with exact upper-crown brightness
;;; and autumn warmth parity to forest.lisp.
(define-shader-function canopy-macro-albedo (xz moisture autumn-val birch-share
                                             pine-share crown-frac ruska px-m)
  (let* ((spruce-share (clamp (- 1.0 (+ birch-share pine-share)) 0.0 1.0))
         (g-45 (value-noise (+ (* xz 0.022) (vec2 7.3 19.1))))
         (g-120 (value-noise (+ (* xz 0.0085) (vec2 31.4 5.7))))
         (g-260 (value-noise (+ (* xz 0.0038) (vec2 53.1 11.9))))
         (w45 (resolved 0.022 px-m))
         (w120 (resolved 0.0085 px-m))
         (w260 (resolved 0.0038 px-m))
         (grove-var (+ (* (- g-45 0.5) 0.68 w45)
                       (* (- g-120 0.5) 0.60 w120)
                       (* (- g-260 0.5) 0.46 w260)))
         (mix-swing (* grove-var 0.78 birch-share (- 1.0 birch-share)))
         (b-eff (clamp (+ birch-share mix-swing) 0.0 1.0))
         (rem (max (- 1.0 b-eff) 0.0))
         (ev-sum (max (+ spruce-share pine-share) 0.001))
         (p-eff (* rem (/ pine-share ev-sum)))
         (s-eff (* rem (/ spruce-share ev-sum)))
         (shade-m (+ 0.89 (* 0.12 crown-frac)))
         (green-m (vec3 0.40 (+ 0.58 (* 0.05 moisture)) 0.21))
         (turn-m (+ (* 1.15 autumn-val) ruska
                    (* 0.30 (- crown-frac 0.42))
                    (* 0.30 grove-var) -0.04))
         (b-lo (birch-linear-sample green-m (- turn-m 0.20) 0.68 shade-m))
         (b-mid (birch-linear-sample green-m turn-m 0.86 shade-m))
         (b-hi (birch-linear-sample green-m (+ turn-m 0.22) 1.10 shade-m))
         (e-birch (* (+ b-lo b-mid b-hi) 0.3333333))
         (tip-m (* (smoothstep 0.55 0.95 crown-frac) 0.16))
         (sp-base (vec3 0.17 (+ 0.34 (* 0.06 moisture)) 0.19))
         (pn-base (vec3 0.22 0.35 0.26))
         (e-spruce (mix (srgb (* sp-base shade-m))
                        (* (srgb (* sp-base (+ shade-m 0.08)))
                           (vec3 0.96 1.12 0.86))
                        tip-m))
         (e-pine (mix (srgb (* pn-base shade-m))
                      (* (srgb (* pn-base (+ shade-m 0.08)))
                         (vec3 0.96 1.12 0.86))
                      tip-m))
         (tone (+ 1.0 (* 0.28 grove-var))))
    (* (+ (* e-spruce s-eff) (* e-pine p-eff) (* e-birch b-eff)) tone)))

;;; Exact zeroth-moment canopy albedo matching forest.lisp's species palettes:
;;; per-tree stochastic colours when fine crowns resolve, smoothly blending to
;;; CANOPY-MACRO-ALBEDO as crowns shrink below pixel scale.
(define-shader-function canopy-albedo (xz moisture autumn-val birch-share
                                       pine-share raw-seed crown-frac ruska
                                       fine-w px-m)
  (let* ((tile-h (crown-tile-hash xz))
         (seed (fract (+ raw-seed tile-h)))
         (fine-col
           (only-where (> fine-w 0.01) (vec3 0.0 0.0 0.0)
             (let* ((u0 (fract (* seed 13.713)))
                    (u1 (fract (* seed 29.317)))
                    (u2 (fract (* seed 53.191)))
                    (u3 (fract (* seed 89.473)))
                    ;; Subtle sub-clump autumn variety within each wide dome so
                    ;; mid-range birch crowns show warm golden-amber mottling.
                    (clump-n (- (value-noise (* xz 0.24)) 0.5))
                    (hue (- u0 0.5))
                    (shade-base (- 0.92 (* 0.06 u1)))
                    (reach (+ 0.60 (* 0.62 (expt u2 1.75)) (* 0.18 clump-n)))
                    (turn-base (+ (* 1.15 autumn-val) ruska
                                  (* 0.45 (- u3 0.5)) (* 0.26 clump-n) -0.06))
                    (needle (vec3 (+ 0.17 (* 0.05 hue))
                                  (+ 0.34 (* 0.06 moisture))
                                  (+ 0.19 (* 0.02 hue))))
                    (pine-needle (vec3 (+ 0.22 (* 0.04 hue))
                                       (+ 0.35 (* 0.04 hue))
                                       0.26))
                    (green (vec3 (+ 0.40 (* 0.08 hue))
                                 (+ 0.58 (* 0.05 moisture))
                                 0.21))
                    (turning (clamp (+ turn-base (* 0.30 (- crown-frac 0.42)))
                                    0.0 1.0))
                    (ripe (* turning reach))
                    (leaf (mix green (autumn-leaf ripe)
                               (clamp (/ ripe 0.25) 0.0 1.0)))
                    (is-birch (< seed birch-share))
                    (is-pine (and (not is-birch)
                                  (< seed (+ birch-share pine-share))))
                    (base (if is-birch leaf (if is-pine pine-needle needle)))
                    (shade (+ shade-base (* 0.12 crown-frac) (* 0.10 clump-n)))
                    (tip (* (if is-birch 0.0 1.0)
                            (smoothstep 0.55 0.95 crown-frac) 0.18)))
               (mix (srgb (* base shade))
                    (* (srgb (* base (+ shade 0.08))) (vec3 0.96 1.12 0.86))
                    tip))))
         (macro-col
           (only-where (< fine-w 0.99) (vec3 0.0 0.0 0.0)
             (canopy-macro-albedo xz moisture autumn-val birch-share
                                  pine-share crown-frac ruska px-m))))
    (mix macro-col fine-col fine-w)))

;;; Shared outer radius (in metres) where Stand HLOD L3 bricks hand off to
;;; FAR-CANOPY-MACRO via complementary stochastic dissolve.
(define-shader-function stand-l3-outer-radius (focal-scale)
  (min (* 5.3 (max focal-scale 1.0)) 7600.0))

;;; Shared vertex stage for both FAR-CANOPY and FAR-CANOPY-MACRO: lifts
;;; geomorphed terrain chunks vertically to conservative peak canopy height in
;;; the ray-marched mid-far band, relaxing smoothly onto the true raised canopy
;;; roof across px-m 2.3..3.0 m so adjacent tier chunks meet without a seam.
(define-shader far-canopy-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (entry-pos :vec3 :location 0)
               (entry-ground :float :location 1)
               (entry-lift :float :location 2)
               (stand-handoff :float :location 3 :interpolation :flat))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 4)
                 (canopy-species :texture-2d :binding 7)
                 (closure :texture-2d :binding 9)
                 (linear-repeat :sampler :binding 1)))
  (let* ((row-length (uint (swizzle placement :w)))
         (stride (swizzle placement :z))
         (grid (+ (swizzle placement :xy)
                  (* (vec2 (float (mod vertex-index row-length))
                           (float (/ vertex-index row-length)))
                     stride)))
         (extent (swizzle size :xy))
         (own-height (if (< stride 1.0)
                         (ground-height-between heights fine-heights grid extent)
                         (height-at heights grid extent)))
         (parent (swizzle morph :z))
         (cell (* (floor (/ grid parent)) parent))
         (f (clamp (/ (- grid cell) parent) (vec2 0.0 0.0) (vec2 1.0 1.0)))
         (ground-xz (+ (* grid (vec2 (swizzle scale :x) (swizzle scale :z)))
                       (swizzle offset :xz)))
         (from-camera (- ground-xz (swizzle camera-position :xz)))
         (morphing (* (step stride (- parent 0.001))
                      (step (swizzle morph :x) (- (swizzle morph :y) 0.001))))
         (blend (* morphing
                   (smoothstep (swizzle morph :x) (swizzle morph :y)
                               (sqrt (dot from-camera from-camera)))))
         (h-parent (if (> blend 0.0)
                       (on-lattice
                         (height-at heights cell extent)
                         (height-at heights (+ cell (vec2 parent 0.0)) extent)
                         (height-at heights (+ cell (vec2 0.0 parent)) extent)
                         (height-at heights (+ cell (vec2 parent parent)) extent)
                         f)
                       own-height))
         (ground-y (* (mix own-height h-parent blend) (swizzle scale :y)))
         (stand-uv (* ground-xz (swizzle fields :zw)))
         (step-m (* stride (max (swizzle scale :x) (swizzle scale :z))))
         (texels-per-step (* step-m (max (swizzle fields :z) (swizzle fields :w))
                             1024.0))
         (lod-v (clamp (+ (* 1.442695 (log (max texels-per-step 1.0))) 0.65)
                       0.0 6.0))
         (peak-coarse (swizzle (sample-level canopy-species linear-repeat
                                             stand-uv lod-v) :w))
         (peak-fine (swizzle (sample-level canopy-species linear-repeat
                                           stand-uv 0.0) :w))
         (peak-h (* (max peak-coarse peak-fine) 48.0 (swizzle fields :y)))
         (cl-v (sample-level closure linear-repeat stand-uv lod-v))
         (mean-h (* (swizzle cl-v :y) 48.0 (swizzle fields :y)))
         (dens-v (swizzle cl-v :z))
         (eye (swizzle camera-position :xyz))
         (base-pos (vec3 (swizzle ground-xz :x) ground-y
                         (swizzle ground-xz :y)))
         (approx-d (max (sqrt (dot (- base-pos eye) (- base-pos eye))) 1.0))
         (focal-scale (frame-focal-scale view-up temporal))
         (px-m (/ (* 2.0 approx-d) (max focal-scale 1.0)))
         (shell-lift (+ peak-h (* 0.6 (smoothstep 0.0 2.0 peak-h))))
         (macro-lift (* mean-h 0.98 (smoothstep 0.03 0.22 dens-v)))
         (lift (mix shell-lift macro-lift (smoothstep 2.1 3.0 px-m)))
         (world (vec3 (swizzle ground-xz :x) (+ ground-y lift)
                      (swizzle ground-xz :y)))
         (here-clip (* view-proj (vec4 (- world eye) 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output entry-pos world)
    (set-output entry-ground ground-y)
    (set-output entry-lift lift)
    (set-output stand-handoff (swizzle morph :w))))

;;; Mid-far fragment stage: L1-cached crown atlas ray-marcher (6/4 coarse +
;;; 2 binary steps) with quadratic ridge-faithful ground interpolation and
;;; early-skip above stand height / below ground.
(define-shader far-canopy-fragment
    (:stage :fragment
     :inputs ((entry-pos :vec3 :location 0)
              (entry-ground :float :location 1)
              (entry-lift :float :location 2)
              (stand-handoff :float :location 3 :interpolation :flat)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (ground :texture-2d :binding 2)
                 (landscape :texture-2d :binding 3)
                 (crown-tile-a :texture-2d :binding 5)
                 (crown-tile-b :texture-2d :binding 6)
                 (canopy-species :texture-2d :binding 7)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (water-levels :texture-2d :binding 14)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (rel (- entry-pos eye))
         (dist (max (sqrt (dot rel rel)) 1.0))
         (focal-scale (frame-focal-scale view-up temporal))
         (w-far (far-forest-handoff dist focal-scale))
         (px (floor (swizzle fragment :xy)))
         (dither (temporal-ign px temporal)))
    ;; Exact complement of forest-fragment's retire dither.
    (when (or (< entry-lift 0.25)
              (< w-far 0.004)
              (and (< w-far 0.996) (< dither (- 1.0 w-far))))
      (discard))
    (let* ((view (/ rel dist))
           (px-m (/ (* 2.0 dist) (max focal-scale 1.0)))
           (fine-w (- 1.0 (smoothstep 1.4 2.7 px-m)))
           (extent (swizzle size :xy))
           (inv-scale (vec2 (/ 1.0 (swizzle scale :x))
                            (/ 1.0 (swizzle scale :z))))
           (height-scale (swizzle scale :y))
           (inv-period (swizzle fields :zw))
           (stand-mip (clamp (* 1.442695
                                (log (max (* px-m
                                             (max (swizzle inv-period :x)
                                                  (swizzle inv-period :y))
                                             1024.0)
                                          1.0)))
                             0.0 6.0))
           (crown-mip (clamp (* 1.442695 (log (max (* px-m 0.90) 1.0)))
                             0.0 5.0))
           ;; Ray-march only where individual crowns & mid-far silhouettes
           ;; resolve (< 3.0 m/px, ~0.66..2.6 km at 1080p); beyond that,
           ;; FAR-CANOPY-MACRO draws raised mountain canopy at ~11x lower cost.
           (march-w (- 1.0 (smoothstep 2.1 3.0 px-m)))
           (use-march (< (temporal-ign (+ px (vec2 13.0 47.0)) temporal)
                         march-w))
           ;; Allow shallow grazing rays (e.g. -6 deg from a high glider or
           ;; ridge) enough travel to descend all the way from the peak canopy
           ;; shell into the tree crowns and forest floor.
           (down (max (* -1.0 (swizzle view :y)) 0.10))
           (max-travel (clamp (/ (+ entry-lift 5.0) down)
                              (max (+ entry-lift 8.0) 44.0)
                              180.0))
           ;; 3-point Lagrange quadratic terrain curve across [0, max-travel]:
           ;; ONLY 2 terrain height loads total for the entire ray!
           (g0 entry-ground)
           (mid-xz (+ (swizzle entry-pos :xz)
                      (* (swizzle view :xz) (* 0.5 max-travel))))
           (end-xz (+ (swizzle entry-pos :xz)
                      (* (swizzle view :xz) max-travel)))
           (g1 (only-where use-march g0
                 (* (height-between heights (* mid-xz inv-scale) extent)
                    height-scale)))
           (g2 (only-where use-march g0
                 (* (height-between heights (* end-xz inv-scale) extent)
                    height-scale)))
           (march-birch
             (only-where use-march 0.5
               (swizzle (sample-level canopy-species linear-repeat
                                      (* mid-xz inv-period) stand-mip)
                        :x)))
           (steps (if (not use-march) (uint 0)
                      (if (< px-m 1.9) (uint 6) (uint 4))))
           (inv-steps (/ 1.0 (max (float steps) 1.0)))
           (du inv-steps)
           (ray-jit (temporal-ign (+ px (vec2 17.0 31.0)) temporal))
           (u0 (* du (+ 0.15 (* 0.70 ray-jit))))
           ;; Coarse march: check crown intersection BEFORE rejecting ground
           ;; crossings so grazing steps through tall trees still hit cleanly,
           ;; while early-skipping crown-tile-a whenever above stand max height.
           (march
             (counted-fold (k steps state (vec3 0.0 u0 0.0)
                            :until (> (abs (swizzle state :z)) 0.5))
               (let* ((u-cur (+ u0 (* (float k) du)))
                      (u-prev (swizzle state :x))
                      (t-cur (* u-cur max-travel))
                      (p (+ entry-pos (* view t-cur)))
                      (pxz (swizzle p :xz))
                      (g-cur (eval-ground-curve g0 g1 g2 u-cur))
                      (h-rel (- (swizzle p :y) g-cur))
                      (ct (sample-level closure linear-repeat
                                        (* pxz inv-period) stand-mip))
                      (dens (swizzle ct :z))
                      (mean-h (* (swizzle ct :y) 48.0)))
                 (if (and (> dens 0.025)
                          (> mean-h 0.8)
                          (<= h-rel (* mean-h 1.28)))
                     (let* ((c-top (sample-atlas-top pxz crown-tile-a
                                                     linear-repeat mean-h dens
                                                     march-birch crown-mip
                                                     fine-w)))
                       (if (and (> c-top 0.35) (<= h-rel c-top))
                           (vec3 u-prev u-cur 1.0)
                           (if (<= h-rel 0.0)
                               (vec3 u-prev u-cur -1.0)
                               (vec3 u-cur (+ u-cur du) 0.0))))
                     (if (<= h-rel 0.0)
                         (vec3 u-prev u-cur -1.0)
                         (vec3 u-cur (+ u-cur du) 0.0)))))))
      (when (and use-march (< (swizzle march :z) 0.5))
        (discard))
      ;; 2-step binary refinement using the hit stand parameters + quadratic
      ;; ground curve: ONLY 1 L1-cached crown atlas fetch per step!
      (let* ((hit-u-mid (* 0.5 (+ (swizzle march :x) (swizzle march :y))))
             (hit-mid-xz (+ (swizzle entry-pos :xz)
                            (* (swizzle view :xz) (* hit-u-mid max-travel))))
             (hit-ct (only-where use-march (vec4 0.0 0.0 0.0 0.0)
                       (sample-level closure linear-repeat
                                     (* hit-mid-xz inv-period) stand-mip)))
             (ref-mean-h (* (swizzle hit-ct :y) 48.0))
             (ref-dens (swizzle hit-ct :z))
             (refine-steps (if use-march (uint 2) (uint 0)))
             (refined
               (counted-fold (j refine-steps span (swizzle march :xy))
                 (let* ((u-lo (swizzle span :x))
                        (u-hi (swizzle span :y))
                        (u-mid (* 0.5 (+ u-lo u-hi)))
                        (pm (+ entry-pos (* view (* u-mid max-travel))))
                        (pm-xz (swizzle pm :xz))
                        (hm-rel (- (swizzle pm :y)
                                   (eval-ground-curve g0 g1 g2 u-mid)))
                        (c-top-m (sample-atlas-top pm-xz crown-tile-a
                                                   linear-repeat ref-mean-h
                                                   ref-dens march-birch
                                                   crown-mip fine-w)))
                   (if (and (> c-top-m 0.35) (<= hm-rel c-top-m))
                       (vec2 u-lo u-mid)
                       (vec2 u-mid u-hi)))))
             (u-hit (if use-march
                        (* 0.5 (+ (swizzle refined :x) (swizzle refined :y)))
                        0.0))
             (p-hit (+ entry-pos (* view (* u-hit max-travel))))
             (hit-xz (swizzle p-hit :xz))
             (hit-grid (* hit-xz inv-scale))
             (hit-fuv (/ (+ hit-grid (vec2 0.5 0.5)) extent))
             (hit-suv (* hit-xz inv-period))
             (g-hit (if use-march
                        (eval-ground-curve g0 g1 g2 u-hit)
                        entry-ground))
             (w-hit (* (swizzle (sample-level water-levels linear-repeat
                                              hit-fuv 0.0) :x)
                       height-scale))
             (floor-h (max g-hit w-hit))
             (c-tex (sample-level closure linear-repeat hit-suv stand-mip))
             (sp-tex (sample-level canopy-species linear-repeat hit-suv
                                   stand-mip))
             (g-tex (sample-level ground linear-repeat hit-fuv 0.0))
             (g-norm (normal-at normals linear-repeat hit-grid extent))
             (shore-ok (smoothstep 0.35 2.5 (shore-metres (swizzle g-tex :x))))
             (road-w (- 1.0 (smoothstep 7.0 18.0 px-m)))
             (road-ok (* (- 1.0 (* road-w
                                   (smoothstep 0.28 0.62 (swizzle g-tex :z))))
                         (- 1.0 (smoothstep 0.22 0.55 (swizzle g-tex :w)))))
             (slope-ok (smoothstep 0.72 0.82 (swizzle g-norm :y)))
             (local-dens (* (swizzle c-tex :z) shore-ok road-ok slope-ok))
             (mean-h (* (swizzle c-tex :y) 48.0))
             (birch-sh (swizzle sp-tex :x))
             (pine-sh (swizzle sp-tex :y))
             (autumn-val (swizzle sp-tex :z))
             (view-cos (max (abs (dot view g-norm)) 0.18))
             (opt-cov (stand-coverage local-dens view-cos))
             (cov-dither (temporal-ign (+ px (vec2 71.0 113.0)) temporal)))
        (when (or (<= local-dens 0.035)
                  (and use-march (<= (- (swizzle p-hit :y) w-hit) 0.0))
                  (and (not use-march) (< opt-cov cov-dither)))
          (discard))
        (let* ((tile-uv (crown-tile-uv hit-xz))
               (tile-px (uvec2 (wrap (floor (* tile-uv 256.0))
                                     (vec2 256.0 256.0))))
               (raw-seed (swizzle (texel-load crown-tile-a tile-px) :w))
               (tb (sample-level crown-tile-b linear-repeat tile-uv crown-mip))
               (n-boost (+ 1.0 (* 0.45 (min crown-mip 2.5))))
               (nx (clamp (* (- (swizzle tb :x) 0.5) 2.0 n-boost) -0.90 0.90))
               (nz (clamp (* (- (swizzle tb :y) 0.5) 2.0 n-boost) -0.90 0.90))
               (ny (sqrt (max (- 1.0 (+ (* nx nx) (* nz nz))) 0.12)))
               (relief-w (clamp (+ (* 0.86 fine-w)
                                   (* 0.52 (- 1.0 (smoothstep 4.0 24.0 px-m))))
                                0.24 0.92))
               (n (normalize (mix g-norm (vec3 nx ny nz) relief-w)))
               (h-rel-march (max (- (swizzle p-hit :y) floor-h) 0.0))
               (cf-march (clamp (/ h-rel-march (max (* mean-h 1.02) 1.0))
                                0.0 1.0))
               (cf-macro (clamp (+ 0.56 (* 0.42 (swizzle tb :w))) 0.44 0.96))
               (crown-frac (mix cf-macro cf-march march-w))
               ;; Aerial hits on upper domes show the ripest gold/amber crown
               ;; tops rather than olive understory skirts.
               (cf-color (mix 0.44 0.96 (expt crown-frac 0.65)))
               (ruska (foliage-ruska-shift p-hit relief))
               (moisture (swizzle (sample-level landscape linear-repeat
                                                hit-fuv 0.0) :x))
               (surface (canopy-albedo hit-xz moisture autumn-val birch-sh
                                       pine-sh raw-seed cf-color ruska fine-w
                                       px-m))
               (light (swizzle sun-direction :xyz))
               (to-eye (* -1.0 view))
               ;; Fast 1-tap L1-cached 3D volumetric sun self-shadowing (paired
               ;; with deepened 8-azimuth horizon AO in crown-tile-b.z).
               (s-scale (+ 1.0 (* 0.07 px-m)))
               (sh-occ
                 (only-where (and use-march (> (swizzle light :y) 0.02)) 0.0
                   (let* ((d1 (* s-scale 9.5))
                          (q1 (+ p-hit (* light d1)))
                          (q1-h (sample-atlas-top (swizzle q1 :xz) crown-tile-a
                                                  linear-repeat mean-h
                                                  local-dens birch-sh crown-mip
                                                  fine-w))
                          (pen1 (max (- (+ floor-h q1-h) (swizzle q1 :y)) 0.0))
                          (flank (- 1.0 (* 0.62 crown-frac))))
                     (* local-dens flank (* pen1 0.18)))))
               (self-lit (clamp (exp (* -1.0 sh-occ)) 0.36 1.0))
               (cos-phase (dot to-eye light))
               (hotspot (mix 0.84 1.12 (smoothstep -0.35 0.90 cos-phase)))
               (canopy-self (mix hotspot self-lit (* 0.88 march-w)))
               ;; Steep vertical darkening into shaded inter-crown troughs plus
               ;; deepened baked crevice AO eliminates flat vertical streaks.
               (baked-ao (mix 0.46 1.0 (swizzle tb :z)))
               (vert-ao (mix 0.28 1.0 (expt crown-frac 0.78)))
               (ao (clamp (* vert-ao
                             (mix 1.0 baked-ao (+ 0.62 (* 0.38 fine-w))))
                          0.24 1.0))
               (gi-uv (* hit-xz (swizzle world-gi :xy)))
               (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
               (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
               (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
               (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                              0.045))
               (opp-h (horizon-at ha hb (* -1.0 light)))
               (canopy-info (read-canopy-wall closure linear-repeat gi-uv
                                              gi-sample world-gi))
               (cascade-lit (if (< dist 2400.0)
                                (sun-lit-once shadow-map shadow-compare
                                              p-hit 2.0)
                                1.0))
               (lit (* cascade-lit h-lit canopy-self))
               (visibility (mix 0.05 1.0 lit))
               (sun (* (clamp (/ (+ (dot n light) 0.24) 1.24) 0.0 1.0)
                       (mix 0.48 1.0 ao)))
               (occlusion (mix 0.32 1.0 ao))
               (crown-lift (* ao 0.85))
               (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
               (indirect (world-sky-indirect (swizzle ambient :xyz)
                                             (swizzle sun-diffuse :xyz) light
                                             (swizzle sky-sun :xyz) overcast n
                                             gi-sample (swizzle canopy-info :y)
                                             (swizzle canopy-info :z)
                                             (swizzle world-gi :z)
                                             (swizzle world-gi :w) h-lit opp-h
                                             (default-bounce-albedo p-hit relief)
                                             lit crown-lift))
               (sun-light (swizzle sun-diffuse :xyz))
               (frost (crown-frost p-hit n ao relief))
               (surface-lit (mix surface (srgb (vec3 0.93 0.96 0.99)) frost))
               (shaded (* surface-lit (+ (* sun-light (* sun visibility
                                                         (+ 0.98 (* 0.32 frost))))
                                         (* indirect occlusion
                                            (mix (vec3 1.0 1.0 1.0)
                                                 (vec3 0.88 0.96 1.12) frost)))))
               (accent (foliage-accent surface-lit sun-light
                                       (swizzle ambient :xyz) light to-eye n
                                       visibility ao 1.0 frost 0.0))
               (here-clip (* view-proj (vec4 (- p-hit eye) 1.0)))
               (then-clip (* previous-view-proj
                             (vec4 (- p-hit
                                      (swizzle previous-camera-position :xyz))
                                   1.0))))
          (set-output color (vec4 (hazed (+ shaded accent) p-hit eye
                                         fog-color (swizzle sky-sun :xyz)
                                         relief)
                                  1.0))
          (set-output motion (- (clip-uv then-clip) (clip-uv here-clip))))))))

;;; Distant macro fragment stage (px-m >= 3.0 m out to 45 km): zero ray-march
;;; loops, zero heightfield / shadow-map / crown-tile-a fetches, minimal
;;; register pressure, and mathematically identical shading at the tier border.
(define-shader far-canopy-macro-fragment
    (:stage :fragment
     :inputs ((entry-pos :vec3 :location 0)
              (entry-ground :float :location 1)
              (entry-lift :float :location 2)
              (stand-handoff :float :location 3 :interpolation :flat)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (normals :texture-2d :binding 1)
                 (ground :texture-2d :binding 2)
                 (landscape :texture-2d :binding 3)
                 (crown-tile-b :texture-2d :binding 6)
                 (canopy-species :texture-2d :binding 7)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)))
  (let* ((eye (swizzle camera-position :xyz))
         (rel (- entry-pos eye))
         (dist (max (sqrt (dot rel rel)) 1.0))
         (view (/ rel dist))
         (focal-scale (frame-focal-scale view-up temporal))
         (px (floor (swizzle fragment :xy))))
    ;; When Stand HLOD bricks are active, fade FAR-CANOPY-MACRO in across the
    ;; exact stochastic complement of Stand L3's outer dissolve band before
    ;; issuing any texture fetches.
    (when (> stand-handoff 0.5)
      (let* ((r-out (stand-l3-outer-radius focal-scale))
             (w-in (smoothstep (* 0.84 r-out) r-out dist))
             (hd (temporal-ign px temporal)))
        (when (or (< w-in 0.004)
                  (and (< w-in 0.996) (< hd (- 1.0 w-in))))
          (discard))))
    (let* ((px-m (/ (* 2.0 dist) (max focal-scale 1.0)))
           (hit-xz (swizzle entry-pos :xz))
           (extent (swizzle size :xy))
           (inv-scale (vec2 (/ 1.0 (swizzle scale :x))
                            (/ 1.0 (swizzle scale :z))))
           (hit-grid (* hit-xz inv-scale))
           (hit-fuv (/ (+ hit-grid (vec2 0.5 0.5)) extent))
           (inv-period (swizzle fields :zw))
           (hit-suv (* hit-xz inv-period))
           (stand-mip (clamp (* 1.442695
                                (log (max (* px-m
                                             (max (swizzle inv-period :x)
                                                  (swizzle inv-period :y))
                                             1024.0)
                                          1.0)))
                             0.0 6.0))
           (c-tex (sample-level closure linear-repeat hit-suv stand-mip))
           (g-tex (sample-level ground linear-repeat hit-fuv 0.0))
           (g-norm (normal-at normals linear-repeat hit-grid extent))
           (shore-ok (smoothstep 0.35 2.5 (shore-metres (swizzle g-tex :x))))
           (road-w (- 1.0 (smoothstep 7.0 18.0 px-m)))
           (road-ok (* (- 1.0 (* road-w
                                 (smoothstep 0.28 0.62 (swizzle g-tex :z))))
                       (- 1.0 (smoothstep 0.22 0.55 (swizzle g-tex :w)))))
           (slope-ok (smoothstep 0.72 0.82 (swizzle g-norm :y)))
           (local-dens (* (swizzle c-tex :z) shore-ok road-ok slope-ok))
           (view-cos (max (abs (dot view g-norm)) 0.18))
           (opt-cov (stand-coverage local-dens view-cos))
           (cov-dither (temporal-ign (+ px (vec2 71.0 113.0)) temporal)))
      (when (or (< entry-lift 0.25)
                (<= local-dens 0.035)
                (< opt-cov cov-dither))
        (discard))
    (let* ((crown-mip (clamp (* 1.442695 (log (max (* px-m 0.90) 1.0)))
                             0.0 6.5))
           (sp-tex (sample-level canopy-species linear-repeat hit-suv stand-mip))
           (birch-sh (swizzle sp-tex :x))
           (pine-sh (swizzle sp-tex :y))
           (autumn-val (swizzle sp-tex :z))
           (tb-a (sample-level crown-tile-b linear-repeat (crown-tile-uv hit-xz)
                               crown-mip))
           (tb-b (sample-level crown-tile-b linear-repeat
                               (crown-tile-uv-alt hit-xz) crown-mip))
           (decorr (smoothstep 2.8 7.0 px-m))
           (n-boost (+ 1.0 (* 0.38 (min crown-mip 2.2)
                              (- 1.0 (smoothstep 3.0 6.0 crown-mip)))))
           (nxa (* (- (swizzle tb-a :x) 0.5) 2.0 n-boost))
           (nza (* (- (swizzle tb-a :y) 0.5) 2.0 n-boost))
           (nxb-r (* (- (swizzle tb-b :x) 0.5) 2.0 n-boost))
           (nzb-r (* (- (swizzle tb-b :y) 0.5) 2.0 n-boost))
           (nxb (+ (* 0.7986355 nxb-r) (* 0.6018150 nzb-r)))
           (nzb (- (* 0.7986355 nzb-r) (* 0.6018150 nxb-r)))
           (nx (clamp (mix nxa (* 0.72 (+ nxa nxb)) decorr) -0.85 0.85))
           (nz (clamp (mix nza (* 0.72 (+ nza nzb)) decorr) -0.85 0.85))
           (ny (sqrt (max (- 1.0 (+ (* nx nx) (* nz nz))) 0.16)))
           (relief-w (mix 0.50 0.08 (smoothstep 3.5 28.0 px-m)))
           (n (normalize (mix g-norm (vec3 nx ny nz) relief-w)))
           (tb-w (mix (swizzle tb-a :w)
                      (* 0.5 (+ (swizzle tb-a :w) (swizzle tb-b :w)))
                      decorr))
           (tb-z (mix (swizzle tb-a :z)
                      (* 0.5 (+ (swizzle tb-a :z) (swizzle tb-b :z)))
                      decorr))
           (crown-frac (clamp (+ 0.56 (* 0.42 tb-w)) 0.44 0.96))
           (cf-color (mix 0.44 0.96 (expt crown-frac 0.65)))
           (ruska (foliage-ruska-shift entry-pos relief))
           (moisture (swizzle (sample-level landscape linear-repeat hit-fuv 0.0)
                              :x))
           (surface (canopy-macro-albedo hit-xz moisture autumn-val birch-sh
                                         pine-sh cf-color ruska px-m))
           (light (swizzle sun-direction :xyz))
           (to-eye (* -1.0 view))
           (cos-phase (dot to-eye light))
           (hotspot (mix 0.84 1.12 (smoothstep -0.35 0.90 cos-phase)))
           (baked-ao (mix 0.46 1.0 tb-z))
           (ao (clamp (* (mix 0.28 1.0 (expt crown-frac 0.78))
                         (mix 1.0 baked-ao 0.62))
                      0.24 1.0))
           (gi-uv (* hit-xz (swizzle world-gi :xy)))
           (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
           (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
           (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
           (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                          0.045))
           (opp-h (horizon-at ha hb (* -1.0 light)))
           (canopy-info (read-canopy-wall closure linear-repeat gi-uv
                                          gi-sample world-gi))
           (lit (* h-lit hotspot))
           (visibility (mix 0.05 1.0 lit))
           (sun (* (clamp (/ (+ (dot n light) 0.24) 1.24) 0.0 1.0)
                   (mix 0.48 1.0 ao)))
           (occlusion (mix 0.32 1.0 ao))
           (crown-lift (* ao 0.85))
           (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
           (indirect (world-sky-indirect (swizzle ambient :xyz)
                                         (swizzle sun-diffuse :xyz) light
                                         (swizzle sky-sun :xyz) overcast n
                                         gi-sample (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         (default-bounce-albedo entry-pos relief)
                                         lit crown-lift))
           (sun-light (swizzle sun-diffuse :xyz))
           (frost (crown-frost entry-pos n ao relief))
           (surface-lit (mix surface (srgb (vec3 0.93 0.96 0.99)) frost))
           (shaded (* surface-lit (+ (* sun-light (* sun visibility
                                                     (+ 0.98 (* 0.32 frost))))
                                     (* indirect occlusion
                                        (mix (vec3 1.0 1.0 1.0)
                                             (vec3 0.88 0.96 1.12) frost)))))
           (accent (foliage-accent surface-lit sun-light (swizzle ambient :xyz)
                                   light to-eye n visibility ao 1.0 frost 0.0))
           (here-clip (* view-proj (vec4 (- entry-pos eye) 1.0)))
           (then-clip (* previous-view-proj
                         (vec4 (- entry-pos
                                  (swizzle previous-camera-position :xyz))
                               1.0))))
      (set-output color (vec4 (hazed (+ shaded accent) entry-pos eye
                                     fog-color (swizzle sky-sun :xyz) relief)
                              1.0))
      (set-output motion (- (clip-uv then-clip) (clip-uv here-clip)))))))

(define-shader-program far-canopy
  :vertex far-canopy-vertex
  :fragment far-canopy-fragment)

(define-shader-program far-canopy-macro
  :vertex far-canopy-vertex
  :fragment far-canopy-macro-fragment)
