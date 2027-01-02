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

;;; Two independent numbers in [0, 1) for a lattice cell, from one hash.
;;; MASK wraps the lattice, for one that rides on GRAIN-PHASE.
(define-shader-function lattice-pair (cell mask)
  (let* ((h (tree-mix (logxor (* (logand (uint (int (swizzle cell :x))) mask)
                                 (uint #x9e3779b9))
                              (* (logand (uint (int (swizzle cell :y))) mask)
                                 (uint #x85ebca6b))))))
    (/ (vec2 (float (logand h (uint 4095)))
             (float (logand (shift-right h (uint 12)) (uint 4095))))
       4096.0)))

;;; A gradient for one corner of a noise cell. X and Y arrive multiplied,
;;; so a cell's four corners share that work. The high bits of a single
;;; round are random enough for a slope.
(define-shader-function lattice-lean (x y)
  (let* ((a (logxor x y))
         (h (* (logxor a (shift-right a (uint 15))) (uint #x7feb352d))))
    (- (/ (vec2 (float (shift-right h (uint 20)))
                (float (logand (shift-right h (uint 8)) (uint 4095))))
          4096.0)
       (vec2 0.5 0.5))))

;;; Gradient noise, about -1 to 1, with its slope. Value noise piles up
;;; in round lumps on its lattice. Drifts need long edges instead.
(define-shader-function wind-wave (p mask)
  (let* ((i (floor p))
         (f (fract p))
         (u (* f f f (+ (* f (- (* f 6.0) (vec2 15.0 15.0)))
                        (vec2 10.0 10.0))))
         (du (* f f (+ (* f (- f (vec2 2.0 2.0))) (vec2 1.0 1.0)) 30.0))
         (ix (uint (int (swizzle i :x))))
         (iy (uint (int (swizzle i :y))))
         (x0 (* (logand ix mask) (uint #x9e3779b9)))
         (x1 (* (logand (+ ix (uint 1)) mask) (uint #x9e3779b9)))
         (y0 (* (logand iy mask) (uint #x85ebca6b)))
         (y1 (* (logand (+ iy (uint 1)) mask) (uint #x85ebca6b)))
         (ga (lattice-lean x0 y0))
         (gb (lattice-lean x1 y0))
         (gc (lattice-lean x0 y1))
         (gd (lattice-lean x1 y1))
         (a (dot ga f))
         (b (dot gb (- f (vec2 1.0 0.0))))
         (c (dot gc (- f (vec2 0.0 1.0))))
         (d (dot gd (- f (vec2 1.0 1.0))))
         (ux (swizzle u :x))
         (uy (swizzle u :y))
         (k (+ (- a b c) d))
         (slope (+ (mix (mix ga gb ux) (mix gc gd ux) uy)
                   (* du (vec2 (+ (- b a) (* k uy)) (+ (- c a) (* k ux)))))))
    (* 3.2 (vec3 (mix (mix a b ux) (mix c d ux) uy) slope))))

;;; Metres to the wind's own frame: along it, then across.
(define-shader-function windward (xz)
  (vec2 (dot xz (vec2 0.86 0.51)) (dot xz (vec2 -0.51 0.86))))

;;; Two sizes of drift, each a height in metres about its mean with the
;;; slope along and across the wind. The small ones slide downwind by the
;;; height of the big one, so they crowd its crests with a long windward
;;; ramp and a steep lee.
(define-shader-function long-drift (q)
  (* 0.36 (vec3 1.0 0.095 0.150)
     (wind-wave (* q (vec2 0.095 0.150)) (uint #xffffffff))))

(define-shader-function short-drift (q rise)
  (* 0.048 (vec3 1.0 0.29 0.50)
     (wind-wave (+ (* q (vec2 0.29 0.50)) (vec2 (- 20.0 (* 3.4 rise)) 3.7))
                (uint #xffffffff))))

;;; The wind-packed bed: height in metres about its mean and both
;;; slopes. On the drifts, worn sheets of hard snow end in rounded steps
;;; that face the wind. Fade each scale before its shape falls below a
;;; pixel.
(define-shader-function wind-bed (xz footprint)
  (let* ((q (windward xz))
         (mid (- 1.0 (smoothstep 0.35 1.20 footprint)))
         (fine (- 1.0 (smoothstep 0.05 0.24 footprint)))
         (long (* (- 1.0 (smoothstep 1.6 4.4 footprint)) (long-drift q)))
         (short (only-where (> mid 0.0) (vec3 0.0 0.0 0.0)
                  (let* ((wave (short-drift q (swizzle long :x)))
                         (slid (* -11.7 (swizzle wave :y))))
                    ;; The chain rule through the slide.
                    (* mid (+ wave (vec3 0.0 (* slid (swizzle long :yz))))))))
         (drift (+ long short))
         (step
           (only-where (> fine 0.0) (vec3 0.0 0.0 0.0)
             (let* ((ruffle (wind-wave (+ (* q (vec2 0.34 1.18))
                                          (vec2 (* 3.1 (swizzle drift :x)) 9.0))
                                       (uint #xffffffff)))
                    (level (+ (* 7.0 (swizzle drift :x))
                              (* 1.18 (swizzle ruffle :x))))
                    (rate (+ (* 7.0 (swizzle drift :yz))
                             (* 1.18 (vec2 0.34 1.18) (swizzle ruffle :yz))))
                    (f (fract level))
                    ;; Down slowly over two thirds, then up again.
                    (fall (clamp (/ f 0.68) 0.0 1.0))
                    (rise (clamp (/ (- f 0.62) 0.38) 0.0 1.0))
                    (shape (- (* rise rise (- 3.0 (* 2.0 rise)))
                              (* fall fall (- 3.0 (* 2.0 fall)))))
                    (pitch (- (/ (* 6.0 rise (- 1.0 rise)) 0.38)
                              (/ (* 6.0 fall (- 1.0 fall)) 0.68)))
                    ;; Only some places are worn this way, and only where
                    ;; the sheet climbs downwind. The steps then end in
                    ;; crescents and never close into rings.
                    (worn (* fine 0.040
                             (smoothstep 0.15 0.75
                               (/ (swizzle rate :x)
                                  (+ 0.05 (sqrt (dot rate rate)))))
                             (smoothstep -0.16 0.34
                               (+ (swizzle ruffle :x)
                                  (* 2.2 (swizzle long :x)))))))
               (* worn (vec3 shape (* pitch rate))))))
         (bed (+ drift step)))
    (vec3 (swizzle bed :x)
          (+ (* (vec2 0.86 0.51) (swizzle bed :y))
             (* (vec2 -0.51 0.86) (swizzle bed :z))))))

;;; Whole cells per metre, the nearest power of two that gives a cell at
;;; least WIDTH metres wide, and how far on it is to cells twice as wide.
;;; Powers of two divide the eight metres of GRAIN-PHASE exactly.
(define-shader-function crystal-lattice (width)
  (let* ((octave (min 0.0 (* 1.442695 (log width))))
         (level (floor octave)))
    (vec2 (floor (+ 0.5 (exp (* -0.6931472 level)))) (- octave level))))

;;; Snow is a heap of flat crystals. Halve each cell of a lattice along
;;; one diagonal or the other and give either half its own tilt.
(define-shader-function crystal-tilt (phase density)
  (let* ((q (* phase density))
         (f (fract q))
         (mask (uint (- (* 8.0 density) 1.0)))
         (cell (lattice-pair (floor q) mask))
         (across (if (> (swizzle cell :x) 0.5) (swizzle f :x)
                     (- 1.0 (swizzle f :x))))
         (tilt (if (> across (swizzle f :y))
                   (lattice-pair (+ (floor q) (vec2 19.0 7.0)) mask) cell)))
    (- (fract (* 7.0 tilt)) (vec2 0.5 0.5))))

;;; The halves stay a few pixels wide at any distance, so the crust
;;; remains grainy instead of blurring into felt. Two sizes trade places
;;; without a seam. Returns the slope and how open the gaps are.
(define-shader-function snow-grain (phase footprint)
  (only-where (< footprint 0.12) (vec3 0.0 0.0 1.0)
    (let* ((lattice (crystal-lattice (max 0.0045 (* 2.3 footprint))))
           (density (swizzle lattice :x))
           (tilt (mix (crystal-tilt phase density)
                      (crystal-tilt phase (max 1.0 (* 0.5 density)))
                      (swizzle lattice :y)))
           (keep (- 1.0 (smoothstep 0.035 0.12 footprint))))
      (vec3 (* 0.74 keep tilt)
            (- 1.0 (* 0.42 keep (dot tilt tilt)))))))

;;; Clods of loose snow under the grain, up to a hand wide.
(define-shader-function snow-crust (phase footprint)
  (only-where (< footprint 0.09) (vec2 0.0 0.0)
    (let* ((clods (wind-wave (* phase 8.0) (uint 63))))
      (* 0.058 (- 1.0 (smoothstep 0.022 0.09 footprint))
         (+ 0.55 (* 0.45 (smoothstep -0.2 0.4 (swizzle clods :x))))
         (swizzle clods :yz)))))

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

;;; Look toward a low sun and see what stands in its way: a small drift
;;; close by, which draws a sharp edge, and the big one beyond it with a
;;; soft edge. Over the short step the big drift is as good as straight.
;;; In high sun the bed cannot occlude itself.
(define-shader-function snow-self-shadow (xz bed footprint normal sun packed)
  (let* ((slope (/ (max 0.0 (dot sun normal)) (max 0.50 (swizzle normal :y)))))
    (only-where (and (< footprint 1.7) (> (swizzle sun :y) 0.015)
                     (< slope 0.42)) 0.0
      (let* ((way (windward (normalize (swizzle sun :xz))))
             (q (windward xz))
             (here (long-drift q))
             (height (swizzle here :x))
             (step 0.5)
             (climb (* step (dot way (swizzle here :yz))))
             (near (- (+ height climb
                         (swizzle (short-drift (+ q (* way step))
                                               (+ height climb)) :x))
                      (swizzle bed :x) (* slope step)))
             (far (- (swizzle (long-drift (+ q (* way 1.7))) :x)
                     (swizzle bed :x) (* slope 1.7))))
        (* (max (smoothstep -0.004 0.030 near) (smoothstep -0.016 0.085 far))
           (- 1.0 (* 0.72 packed))
           (- 1.0 (smoothstep 0.55 1.7 footprint))
           (- 1.0 (smoothstep 0.27 0.42 slope)))))))

;;; XY is the shading slope, Z direct visibility and W the fraction of
;;; sky still visible from inside a boot print or a cleated belt mark.
(define-shader-abstraction snow-relief (xz phase footprint share powder packed
                                       hit sun normal)
  `(only-where (and (> ,share 0.01) (< ,footprint 4.4)) (vec4 0.0 0.0 1.0 1.0)
     (let* ((bed (wind-bed ,xz ,footprint))
            (grain (snow-grain ,phase ,footprint))
            (drifts (+ (swizzle bed :yz) (snow-crust ,phase ,footprint)
                       (swizzle grain :xy)))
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
            (hollow (* (- 1.0 (smoothstep -0.150 0.045 (swizzle bed :x)))
                       (- 1.0 (smoothstep 0.70 2.8 ,footprint))))
            (occluded (snow-self-shadow ,xz bed ,footprint ,normal ,sun ,packed))
            (shadow (max (* 0.84 occluded) (* 0.79 (swizzle cut :w)))))
       (vec4 (* ,share slope)
             (- 1.0 (* ,share shadow))
             (* (- 1.0 (* ,share (+ (* 0.38 (swizzle cut :z))
                                    (* 0.22 hollow))))
                (mix 1.0 (swizzle grain :z) ,share))))))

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

;;; Every flash is one crystal face that mirrors the sun into the lens.
;;; Each cell of a lattice holds one crystal with its own place, tilt and
;;; luck. Cells keep about the same width on the screen near and far, so
;;; the sparkle neither crowds the foreground nor stops at a line. A few
;;; blaze, most barely show, and some split the light into colours.
;;; DX and DY turn the offset into pixels, so a flash is round at any slant.
(define-shader-function snow-crystal (phase density dx dy normal halfway)
  (let* ((q (* phase density))
         (cell (floor q))
         (mask (uint (- (* 8.0 density) 1.0)))
         (place (lattice-pair cell mask))
         (off (/ (- (fract q) (+ (vec2 0.22 0.22) (* 0.56 place))) density))
         (area (- (* (swizzle dx :x) (swizzle dy :y))
                  (* (swizzle dx :y) (swizzle dy :x))))
         (turn (/ area (max 1.0e-14 (* area area))))
         (px (* turn (vec2 (- (* (swizzle dy :y) (swizzle off :x))
                              (* (swizzle dy :x) (swizzle off :y)))
                           (- (* (swizzle dx :x) (swizzle off :y))
                              (* (swizzle dx :y) (swizzle off :x))))))
         (r2 (dot px px)))
    ;; Only a few pixels lie under a crystal. The rest stop here.
    (only-where (< r2 6.0) (vec3 0.0 0.0 0.0)
      (let* ((lean (lattice-pair (+ cell (vec2 37.0 113.0)) mask))
             (tilt (* 1.55 (- lean (vec2 0.5 0.5))))
             (facet (normalize (+ normal (vec3 (swizzle tilt :x) 0.0
                                               (swizzle tilt :y)))))
             (lined (smoothstep 0.965 0.998 (dot facet halfway))))
        (only-where (> lined 0.0) (vec3 0.0 0.0 0.0)
          (let* ((luck (lattice-pair (+ cell (vec2 71.0 59.0)) mask))
                 (l (swizzle luck :x))
                 (l2 (* l l))
                 (l6 (* l2 l2 l2))
                 (power (+ 0.05 (* 0.16 l) l6 (* 5.0 l6 l6 l6)))
                 (hue (* 4.0 (fract (+ (* 3.0 (swizzle luck :y))
                                       (* 2.0 lined)))))
                 (split (clamp (- (vec3 1.6 1.6 1.6)
                                  (abs (- (vec3 hue hue hue)
                                          (vec3 1.0 2.0 3.0))))
                               (vec3 0.0 0.0 0.0) (vec3 1.3 1.3 1.3))))
            (* (exp (* -0.9 r2)) lined power
               (mix (vec3 1.0 1.0 1.0) split
                    (* 0.55 (- 1.0 (smoothstep 0.24 0.32
                                               (swizzle luck :y))))))))))))

(define-shader-function snow-flash (phase footprint dx dy snow-share packed
                                    direct overcast shaded sun to-eye)
  (let* ((crystals (* snow-share (- 1.0 (* 0.8 packed)) direct
                      (- 1.0 overcast)
                      (- 1.0 (smoothstep 0.04 0.14 footprint))
                      (smoothstep 0.0 0.12 (dot shaded sun)))))
    (only-where (> crystals 0.01) (vec3 0.0 0.0 0.0)
      (let* ((halfway (normalize (+ sun to-eye)))
             (lattice (crystal-lattice (max 0.006 (* 7.0 footprint))))
             (density (swizzle lattice :x))
             (wider (swizzle lattice :y)))
        (* crystals 5.5
           (+ (* (- 1.0 wider) (snow-crystal phase density dx dy shaded halfway))
              (* wider (snow-crystal phase (max 1.0 (* 0.5 density)) dx dy
                                 shaded halfway))))))))

;;; What reaches the eye from a snow bank: SKY multiplies the light of
;;; the sky and SUN that of the sun.
(define-shader-struct snow-response
  (sky :vec3)
  (sun :vec3))

;;; Half the sunlight lands on a grain and leaves again. The rest soaks
;;; in, wanders and comes out nearby, so it bends around a crest and
;;; bleeds past the edge of a shadow. Ice takes a little red on the way.
;;; Snow also throws light onward, and brightens as you look toward the
;;; sun. OPEN is how much sky the spot sees. In a hollow light bounces
;;; between the walls, which deepens its blue.
(define-shader-function snow-light (snow-share packed press shaded sun to-eye
                                   lambert-base direct overcast open)
  (let* ((facing (dot shaded sun))
         (lands (* (max 0.0 facing) direct))
         (wrap (vec3 0.09 0.15 0.27))
         (bent (clamp (/ (+ (vec3 facing facing facing) wrap)
                         (+ (vec3 1.0 1.0 1.0) wrap))
                      (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0)))
         (past (sqrt direct))
         (soaked (* bent (vec3 direct (mix direct past 0.22)
                               (mix direct past 0.48))))
         (toward (max 0.0 (* -1.0 (dot to-eye sun))))
         (onward (+ 0.90 (* 1.55 toward toward toward toward
                            (- 1.0 (* 0.6 packed)))))
         (lip (smoothstep 0.004 0.041 press))
         (berm (* lip 0.16 direct))
         (arrives (+ (* 1.16 onward
                        (+ (* lands (vec3 0.50 0.44 0.36))
                           (* soaked (vec3 0.50 0.56 0.64))))
                     (vec3 berm berm berm)))
         (bare (* 0.95 lambert-base direct))
         (bounced (/ (vec3 1.0 1.0 1.0)
                     (- (vec3 1.0 1.0 1.0)
                        (* (vec3 0.68 0.80 0.91) (- 1.0 open)))))
         ;; The sky is brightest on the sun's side. This is what shapes
         ;; the drifts once they lie in shade.
         (side (+ 1.0 (* 0.40 (- 1.0 (* 0.8 overcast))
                         (dot (swizzle shaded :xz) (swizzle sun :xz)))))
         ;; The loose lip sees open sky even before sunrise. The deeper
         ;; the cut, the more blue light returns from its packed walls.
         (cut-fill (+ (vec3 1.0 1.0 1.0) (* lip (vec3 0.18 0.20 0.22))
                      (* packed (vec3 -0.24 -0.16 -0.06))))
         (sky (* 1.16 side bounced cut-fill)))
    (make-snow-response
     :sky (mix (vec3 1.0 1.0 1.0) sky snow-share)
     :sun (mix (vec3 bare bare bare) arrives snow-share))))

;;; Shaded snow shows the colour of its sky: violet at dusk, ink by
;;; night, a paler blue than the zenith by day. Take out the green that
;;; needles lend the forest floor and lean a little toward that blue.
(define-shader-function snow-skylight (fill cover)
  (only-where (> cover 0.0) fill
    (let* ((r (swizzle fill :x))
           (b (swizzle fill :z))
           (level (dot fill (vec3 0.2126 0.7152 0.0722))))
      (mix fill
           (mix (vec3 r (min (swizzle fill :y) (* 0.5 (+ r b))) b)
                (* level (vec3 0.78 0.98 1.52)) 0.38)
           cover))))

;;; Loose snow streams low over the open fells. Grains bunch into long
;;; ribbons that wander from side to side, and gusts come and go. It is
;;; one thin layer over the ground, so it thickens as the view flattens.
(define-shader-function spindrift (xz footprint time gust to-eye)
  (let* ((veil (* gust 0.38 (min 1.0 (/ 0.11 (+ 0.06 (max 0.0
                                                  (swizzle to-eye :y)))))
                  (- 1.0 (smoothstep 0.25 0.95 footprint)))))
    (only-where (> veil 0.012) 0.0
      (let* ((q (windward xz))
             (all (uint #xffffffff))
             (u (swizzle q :x))
             (v (swizzle q :y))
             (gone (* 6.4 time))
             (along (- u (* 0.8 gone)))
             (gusts (* (sin (+ (* 0.041 along) (* 0.9 (sin (* 0.033 v)))))
                       (sin (+ (* 0.0173 along) (* 0.029 v)))))
             (bend (+ (* 0.75 (sin (+ (* 0.31 (- u gone)) (* 0.17 v))))
                      (* 0.30 (sin (- (* 0.83 (- u gone)) (* 0.39 v))))))
             (wave (wind-wave (vec2 (* 0.14 (- u gone))
                                    (* 1.30 (+ v bend))) all))
             ;; Fine strands follow the ribbon's own contours.
             (lanes (+ (swizzle wave :x)
                       (* 0.24 (sin (+ (* 9.0 (swizzle wave :x))
                                       (* 5.1 (+ v bend))))))))
        (* veil (smoothstep -0.05 0.62 lanes)
           (+ 0.25 (* 0.75 (smoothstep -0.28 0.36 gusts))))))))

;;; Both terrain rings spend most of the ride on bare ground. At zero
;;; cover the powder tint is white and the direct gain is exactly 0.95.
(define-shader-abstraction ground-snow-light
    (cover packed press shaded sun to-eye lambert direct overcast open)
  `(counted-fold (once (if (> ,cover 0.0) (uint 1) (uint 0)) unused
                       (make-snow-response
                        :sky (vec3 1.0 1.0 1.0)
                        :sun (* 0.95 ,lambert ,direct (vec3 1.0 1.0 1.0))))
     (snow-light ,cover ,packed ,press ,shaded ,sun ,to-eye
                 ,lambert ,direct ,overcast ,open)))
