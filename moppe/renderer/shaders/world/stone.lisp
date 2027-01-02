;;; A centimetre skin shared by steep land, exposed slabs and loose blocks.
;;; All lengths inside the lattice are in metres. Shift by whole repeats
;;; before interpolation loses the small differences on an 80 km map.
(define-shader-function stone-phase (relative eye)
  (+ relative (* 16.0 (fract (* eye 0.0625)))))

;;; Mineral inclusions live at the rock's surface. Carry the analytic
;;; derivative with the value so the light catches the same grains that
;;; show in the colour. Both ends of every edge wrap at the 16 m repeat.
(define-shader-function stone-grain (p mask)
  (let* ((a (logand (uint (int (floor (swizzle p :x)))) mask))
         (b (logand (uint (int (floor (swizzle p :y)))) mask))
         (c (logand (uint (int (floor (swizzle p :z)))) mask))
         (i (logand (+ a (uint 1)) mask))
         (j (logand (+ b (uint 1)) mask))
         (k (logand (+ c (uint 1)) mask))
         (f (fract p))
         (u (* f f (- (vec3 3.0 3.0 3.0) (* 2.0 f))))
         (du (* 6.0 f (- (vec3 1.0 1.0 1.0) f)))
         (x (swizzle u :x))
         (y (swizzle u :y))
         (z (swizzle u :z))
         (lo (vec4 (plant-hash (uvec2 a b) c) (plant-hash (uvec2 i b) c)
                   (plant-hash (uvec2 a j) c) (plant-hash (uvec2 i j) c)))
         (hi (vec4 (plant-hash (uvec2 a b) k) (plant-hash (uvec2 i b) k)
                   (plant-hash (uvec2 a j) k) (plant-hash (uvec2 i j) k)))
         (v (mix lo hi z))
         (dx (mix (- (swizzle v :y) (swizzle v :x))
                  (- (swizzle v :w) (swizzle v :z)) y))
         (dy (mix (- (swizzle v :z) (swizzle v :x))
                  (- (swizzle v :w) (swizzle v :y)) x))
         (dz (- hi lo))
         (w (mix (swizzle dz :xy) (swizzle dz :zw) y))
         (row (mix (swizzle v :xy) (swizzle v :zw) y)))
    (vec4 (* du (vec3 dx dy (mix (swizzle w :x) (swizzle w :y) x)))
          (mix (swizzle row :x) (swizzle row :y) x))))

;;; Both the large joints and individual crystals use the nearer of
;;; two offset cubic lattices. Return coordinates about the chosen site.
(define-shader-function stone-cell (p)
  (let* ((a (- (fract p) (vec3 0.5 0.5 0.5)))
         (b (- (fract (+ p (vec3 0.5 0.5 0.5))) (vec3 0.5 0.5 0.5))))
    (if (< (dot a a) (dot b b)) a b)))

;;; A component of the local frame or a folded plane carries its slope
;;; in XYZ and its value in W. Only the surface hit needs the slope.
(define-shader-function stone-fold (f)
  (let* ((t0 (- (fract (swizzle f :w)) 0.5)))
    (vec4 (* (swizzle f :xyz) (if (< t0 0.0) -1.0 1.0)) (abs t0))))

(define-shader-function stone-opening (f lo hi)
  (let* ((s (clamp (/ (- (swizzle f :w) lo) (- hi lo)) 0.0 1.0))
         (g (/ (* 6.0 s (- 1.0 s)) (- hi lo))))
    (vec4 (* g (swizzle f :xyz)) (* s s (- 3.0 (* 2.0 s))))))

(define-shader-function stone-joint (f open width bevel)
  (let* ((t0 (- 1.0 (* bevel (- (swizzle f :w) width))))
         (k (clamp t0 0.0 1.0))
         (g (if (and (> t0 0.0) (< t0 1.0))
                (* -1.0 bevel (swizzle open :w)) 0.0)))
    (+ (* k open) (vec4 (* g (swizzle f :xyz)) 0.0))))

;;; Six square faces and eight diagonal bisectors. The signed inset
;;; is the distance to the nearest of those planes. Choose its inward
;;; normal in cell space, then take it back through the same folds.
(define-shader-function stone-facet (cell square hex u v w)
  (let* ((q (abs cell))
         (dx (* u (if (< (swizzle cell :x) 0.0) 1.0 -1.0)))
         (dy (* v (if (< (swizzle cell :y) 0.0) 1.0 -1.0)))
         (dz (* w (if (< (swizzle cell :z) 0.0) 1.0 -1.0)))
         (side (if (> (swizzle q :x) (max (swizzle q :y) (swizzle q :z)))
                   dx (if (> (swizzle q :y) (swizzle q :z)) dy dz)))
         (inward (if (< hex square) (* 0.57735027 (+ dx dy dz)) side)))
    (vec4 (swizzle inward :xyz) (min square hex))))

(define-shader-struct stone-face
  (profile :vec4)
  (bed :float)
  (warp :float)
  (joint :float))

;;; Expand the same section twice. View and light march through scalar
;;; depths only. At the hit, differentiate the selected branch instead
;;; of sampling another four complete profiles over the neighbouring faces.
;;; The coefficients close over 16 m. A sheared, warped cell retains
;;; its sign but its inset is no longer a safe sphere-tracing step.
(define-shader-abstraction stone-section (p lime slope)
  (flet ((plane (x y z)
           (let* ((n `(vec3 ,x ,y ,z)) (d `(dot ,p ,n)))
             (if slope `(vec4 ,n ,d) d)))
         (fold (f)
           (if slope `(stone-fold ,f) `(abs (- (fract ,f) 0.5))))
         (value (f)
           (if slope `(swizzle ,f :w) f))
         (opens (f lo hi)
           (if slope `(stone-opening ,f ,lo ,hi) `(smoothstep ,lo ,hi ,f)))
         (joint (inset open width bevel)
           (if slope
               `(stone-joint ,inset ,open ,width ,bevel)
               `(* ,open (clamp (- 1.0 (* ,bevel (- ,inset ,width)))
                                0.0 1.0)))))
    `(let* ((t0 ,(fold (plane 0.375 0.25 -0.1875)))
            (t1 ,(fold (plane -1.625 1.125 1.75)))
            (t2 ,(fold (plane 5.625 4.875 -3.25)))
            (t3 ,(fold (plane -2.8125 6.375 4.875)))
            (fold ,(fold (plane -0.75 0.1875 -0.5)))
            (warp (+ (* 0.31 t0) (* 0.067 t1) (* 0.021 t2)))
            (u (+ ,(plane 0.6875 -0.625 0.375) (* 0.36 fold)
                  (* 0.027 t3) warp))
            (v (+ ,(plane -0.3125 1.8125 0.3125) (* 1.36 warp)
                  (* 0.014 t3)))
            (w (- ,(plane -0.4375 0.1875 0.75) warp (* 0.19 t1)))
            (cell (stone-cell (vec3 ,(value 'u) ,(value 'v) ,(value 'w))))
            (q (abs cell))
            (square (- 0.5 (max (swizzle q :x)
                                (max (swizzle q :y) (swizzle q :z)))))
            (hex (* 0.57735027 (- 0.75 (dot q (vec3 1.0 1.0 1.0)))))
            (seam ,(if slope '(stone-facet cell square hex u v w)
                        '(min square hex)))
            ;; Some cross joints have healed. Beds run through them.
            (broken ,(opens '(+ fold (* 0.37 t1) (* 0.15 t3)) 0.33 0.67))
            (joint ,(joint 'seam 'broken 0.009 33.0))
            ;; A long worn sill below a short lip. Refold across the back.
            (dip (+ v (* 0.31 fold)))
            (bed ,(fold `(+ dip (* 0.46 ,(fold 'dip)))))
            (split ,(joint 'bed (opens 't0 0.08 0.45) 0.007 16.0))
            ;; A limestone sheet opens into flatter, wider beds.
            ;; Vary the thickness along the dip. Blend the openings
            ;; after folding so every proportion closes at 16 m.
            (beds
              (only-where (> ,lime 0.001) split
                (let* ((rise ,(fold (plane 0.125 1.125 -0.0625)))
                       (course (+ ,(plane 0.0625 2.375 -0.0625)
                                  (* 0.67 rise) (* 0.34 warp)
                                  (* 0.066 t1) (* 0.035 t2)))
                       (shelf ,(fold `(+ course (* 0.57 ,(fold 'course)))))
                       (washed ,(opens '(+ fold (* 0.4 t1) (* 0.24 t0))
                                       0.085 0.37))
                       (ledge ,(joint 'shelf 'washed 0.021 13.0)))
                  (mix split ledge ,lime))))
            (cut ,(if slope '(if (> (swizzle joint :w) (swizzle beds :w))
                                 joint beds)
                      '(max joint beds)))
            (flake ,(fold '(+ (* 3.0 v) (* 2.0 warp))))
            (profile (+ (* 0.023 cut) (* 0.008 flake)
                        (* 0.010 t1) (* 0.004 t2) (* 0.003 t3))))
       ,(if slope '(make-stone-face :profile profile :bed (swizzle v :w)
                                    :warp (swizzle warp :w)
                                    :joint (swizzle cut :w))
            'profile))))

(define-shader-function stone-depth (p lime)
  (stone-section p lime nil))

(define-shader-function stone-profile (p lime)
  (stone-section p lime t))

(define-shader-struct stone-hit
  (tilt :vec3)
  (mineral :vec3)
  (shift :vec3)
  (recess :float)
  (polish :float)
  (light :float)
  (weight :float))

;;; Even all the terms of the profile at their maxima fit in 35.5 mm.
;;; Slow down near the lips. The gap is vertical clearance, not a safe
;;; step along an oblique ray. Cap the stride at 4 mm, then divide any
;;; remaining depth between the last two probes. On the first sign
;;; change tighten the bracket once across the crease.
(define-shader-function stone-intersection (p ray lime)
  (let* ((bracket
           (counted-fold (i (uint 10) state
                           (vec4 0.0 (stone-depth p lime) 0.0 0.0))
             (only-where (> (swizzle state :y) 0.0) state
               (let* ((before (swizzle state :x))
                      (last (swizzle state :y))
                      (near (+ before (min 0.004 (+ (* 0.80 last) 0.00032))))
                      (d (if (= i (uint 9)) 0.036
                             (if (= i (uint 8))
                                 (max near (mix before 0.036 0.47)) near)))
                      (gap (- (stone-depth (- p (* ray d)) lime) d)))
                 (vec4 d gap before last)))))
         (b (swizzle bracket :x))
         (a (swizzle bracket :z))
         (hi (- 0.0 (swizzle bracket :y)))
         (lo (swizzle bracket :w))
         (first (mix a b (/ lo (max 0.0000001 (+ lo hi)))))
         (gap (- (stone-depth (- p (* ray first)) lime) first))
         (left (if (> gap 0.0) (vec2 first gap) (vec2 a lo)))
         (right (if (> gap 0.0) (vec2 b hi) (vec2 first (- 0.0 gap))))
         (total (max 0.0000001 (+ (swizzle left :y) (swizzle right :y)))))
    (mix (swizzle left :x) (swizzle right :x) (/ (swizzle left :y) total))))

(define-shader-function stone-blocker (p sun depth step-m lime)
  ;; Nothing can block the ray above the mesh. Soften distant shadows.
  (only-where (> depth 0.0006) 0.0
    (let* ((over (- depth (stone-depth (+ p (* sun step-m)) lime))))
      (smoothstep 0.0006 (+ 0.002 (* 0.065 step-m)) over))))

;;; A stretched grain, cut obliquely to all three world axes. Integer
;;; rows keep even the inclined section continuous across the repeat.
;;; The long axis is along strike. The shortest is across the beds.
(define-shader-function stone-fabric (p frequency mask)
  (let* ((a (vec3 1.0 0.0 1.0))
         (b (vec3 -1.0 4.0 1.0))
         (c (vec3 -2.0 -1.0 2.0))
         (q (vec3 (dot a p) (dot b p) (dot c p)))
         (f (stone-grain (* q frequency) mask))
         (g (+ (* a (swizzle f :x)) (* b (swizzle f :y))
               (* c (swizzle f :z)))))
    (vec4 (* g 0.25) (swizzle f :w))))

;;; One mineral facet per small Voronoi crystal. Quantise the
;;; nearest site on each half lattice independently. A site cannot
;;; change as the point crosses a different cube of the same block.
(define-shader-function stone-crystal (p)
  (let* ((to-nearest (stone-cell p))
         (q (floor (+ (* 2.0 (- p to-nearest)) (vec3 0.5 0.5 0.5))))
         (i (logand (uint (int (swizzle q :x))) (uint 4095)))
         (j (logand (uint (int (swizzle q :y))) (uint 4095)))
         (k (logand (uint (int (swizzle q :z))) (uint 4095))))
    (plant-hash (uvec2 i j) k)))

;;; Sheets of mica follow a folded cleavage. They separate into
;;; flakes before crossing the next block. Rare quartz lenses run
;;; obliquely to the beds, narrowing where the matrix is finer.
(define-shader-function stone-minerals (at face pixel fleck grain crystal lime)
  (let* ((bed (stone-face-bed face))
         (warp (stone-face-warp face))
         (vein (+ (dot at (vec3 -0.1875 1.1875 0.375))
                  (* 0.37 warp) (* 0.031 (- fleck 0.5))
                  (* 0.008 (- grain 0.5))))
         (d (abs (- (fract vein) 0.5)))
         (width (+ 0.0025 (* 0.024 fleck fleck)))
         (aa (clamp (* pixel 1.24) 0.001 0.045))
         (quartz (* (- 1.0 (smoothstep (- width aa) (+ width aa) d))
                    (smoothstep 0.047 0.137 warp)
                    (smoothstep 0.16 0.39 grain)
                    (- 1.0 (smoothstep 0.013 0.042 pixel))))
         (leaf (+ (* 2.0 bed) (* 2.31 warp)
                  (* 0.34 (- fleck 0.5)) (* 0.08 (- grain 0.5))))
         (band (abs (- (fract leaf) 0.5)))
         (mica (* (- 1.0 (smoothstep 0.015 0.21 band))
                  (smoothstep 0.28 0.66 (- 1.0 fleck))
                  (- 1.0 (smoothstep 0.016 0.049 pixel))))
         (warm (smoothstep 0.25 0.77 (+ fleck (* 0.72 (- warp 0.10)))))
         (smoke (mix (vec3 0.946 0.993 1.045) (vec3 1.17 1.045 0.93) warm))
         (spar (smoothstep 0.61 0.87 (+ grain (* 0.35 (- crystal 0.5)))))
         (dark (- 1.0 (smoothstep 0.10 0.29
                          (+ grain (* 0.38 (- crystal 0.5))))))
         (granite (* smoke (- 1.0 (* 0.47 mica)) (- 1.0 (* 0.54 dark))
                     (+ 1.085 (* 0.39 spar) (* 0.68 (- grain 0.5))
                        (* 0.22 (- fleck 0.5)) (* 0.915 (- crystal 0.5)))))
         (lens (* (vec3 3.11 2.87 2.58) (+ 0.47 (* 0.58 grain)
                                           (* 0.45 crystal))))
         ;; A darker lamina in the chalk breaks into little pits.
         (trace (abs (- (fract (+ (* 5.75 (swizzle at :y))
                                  (* 0.125 (swizzle at :x))
                                  (* 0.75 warp) (* 0.19 fleck)
                                  (* 0.07 grain))) 0.5)))
         (stain (* (- 1.0 (smoothstep 0.012 0.095 trace))
                   (smoothstep 0.19 0.68 fleck)))
         (chalk (* (mix (vec3 1.04 1.06 1.09) (vec3 1.42 1.235 1.04)
                        (smoothstep 0.095 0.87 fleck))
                   (+ 1.094 (* 0.55 (- grain 0.5))
                      (* 0.43 (- crystal 0.5)) (* -0.35 stain)
                      (* -0.39 dark)))))
    (vec4 (mix (mix granite lens quartz) chalk lime)
          (* (- 1.0 lime) quartz))))

(define-shader-function stone-skin (surface n view sun pixel weight mode lime)
  (let* ((coarse (vec3 (dot surface (vec3 2.0 -1.0 2.0))
                       (dot surface (vec3 2.0 2.0 -1.0))
                       (dot surface (vec3 -1.0 2.0 2.0))))
         (fleck (stone-grain (* coarse 2.0) (uint 31)))
         (p (+ surface (* (- (swizzle fleck :w) 0.5)
                          (vec3 0.042 0.032 -0.017))))
         (nv (max 0.0 (dot n view)))
         (ray (/ view (max nv 0.28)))
         (depth (if (> mode 3.5) (stone-depth p lime)
                    (stone-intersection p ray lime)))
         (at (if (> mode 3.5) p (- p (* ray depth))))
         (face (stone-profile at lime))
         (relief (swizzle (stone-face-profile face) :xyz))
         (resolved (- 1.0 (smoothstep 0.005 0.033 pixel)))
         (fine (- 1.0 (smoothstep 0.005 0.016 pixel)))
         (grain (only-where (> fine 0.001) (vec4 0.0 0.0 0.0 0.5)
                  (stone-fabric (+ at (* (- (swizzle fleck :w) 0.5)
                                          (vec3 0.006 0.013 -0.009)))
                                32.0 (uint 511))))
         (pin (- 1.0 (smoothstep 0.0009 0.0055 pixel)))
         (crystal
           (only-where (> pin 0.001) 0.5
             (mix 0.5 (stone-crystal
                        (* 128.0 (+ at (* (swizzle grain :w)
                                          (vec3 0.002 0.001 -0.003)))))
                  pin)))
         ;; Convert n + grad(depth) to a tilt before adding grain.
         (scale (max 0.28 (+ 1.0 (dot n relief))))
         (g (+ (* (/ resolved scale) relief)
               (* 0.017 (+ (* (swizzle fleck :x) (vec3 2.0 -1.0 2.0))
                           (* (swizzle fleck :y) (vec3 2.0 2.0 -1.0))
                           (* (swizzle fleck :z) (vec3 -1.0 2.0 2.0))))
               (* fine (mix 0.29 0.215 lime) (swizzle grain :xyz))))
         (slope (- g (* n (dot g n))))
         (tilt (/ slope (sqrt (+ 1.0 (* 0.55 (dot slope slope))))))
         (nl (max 0.0 (dot n sun)))
         (shadow
           (only-where (and (< mode 3.5) (> nl 0.01)) 0.0
             (max (stone-blocker at sun (- depth (* 0.012 nl)) 0.012 lime)
                  (max (stone-blocker at sun (- depth (* 0.032 nl)) 0.032 lime)
                       (stone-blocker at sun (- depth (* 0.072 nl))
                                      0.072 lime)))))
         (w (* weight (smoothstep 0.03 0.24 nv)))
         (mineral (stone-minerals at face pixel (swizzle fleck :w)
                                  (mix 0.5 (swizzle grain :w) fine)
                                  crystal lime)))
    (make-stone-hit :tilt (* w tilt)
                    :mineral (mix (vec3 1.0 1.0 1.0) (swizzle mineral :xyz) w)
                    :shift (* w (- at p))
                    :recess (* w (mix (smoothstep 0.008 0.034 depth)
                                    (stone-face-joint face) 0.77))
                    :polish (* w (swizzle mineral :w))
                    :light (- 1.0 (* w 0.83 shadow)) :weight w)))

(define-shader-abstraction read-stone (p n view sun pixel distance mask mode lime)
  `(let* ((range-m (assume-quantity ,distance :quantity :distance :unit :metre))
          (fade (representation
                  (smoothstep (quantity 15.0 :quantity :distance :unit :metre)
                              (quantity 36.0 :quantity :distance :unit :metre)
                              range-m)))
          (amount (* ,mask (- 1.0 fade)
                     (- 1.0 (smoothstep 0.012 0.055 ,pixel)))))
     (counted-fold (once (if (and (> ,mode 1.5) (> amount 0.002))
                             (uint 1) (uint 0)) unused
        (make-stone-hit :tilt (vec3 0.0 0.0 0.0)
                        :shift (vec3 0.0 0.0 0.0)
                        :mineral (vec3 1.0 1.0 1.0) :recess 0.0
                        :polish 0.0 :light 1.0 :weight 0.0))
       (stone-skin ,p ,n ,view ,sun ,pixel amount ,mode ,lime))))

;;; The hit lies on this pixel's eye ray: its current UV is unchanged.
;;; In the previous camera a fracture moves differently from its lip.
;;; Project the displacement as a vector to keep millimetre precision.
(define-shader-function stone-motion (here then hit previous)
  (let* ((past (only-where (> (stone-hit-weight hit) 0.0) then
                 (+ then (* previous (vec4 (stone-hit-shift hit) 0.0))))))
    (- (clip-uv past) (clip-uv here))))

(define-shader-function stone-view (color hit mode)
  (if (and (> mode 2.5) (< mode 3.5))
      (vec3 (stone-hit-recess hit) (* 0.42 (stone-hit-weight hit))
            (- 1.0 (stone-hit-light hit)))
      color))
