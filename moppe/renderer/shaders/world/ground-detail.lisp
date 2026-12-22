;;; -- the ground's detail ---------------------------------------------------
;;;
;;; Below the terrain's own samples the ground is read from one small tiling
;;; sheet (render/ground_detail.hh): grain, the slope of that grain, and a
;;; mosaic of stones.  A fragment reads it at four scales, each a whole
;;; number of tiles across the world so the world's seam stays shut, and
;;; each turned by a different lattice step so the scales never line up.
;;; Across a world five kilometres wide:
;;;
;;;   micro    2.7 m a tile   grain from 4 cm, pebbles of 8 cm
;;;   meso     17 m           hummocks from 27 cm, stones of half a metre
;;;   macro    110 m          patches from 1.7 m
;;;   region   700 m          drifts from 11 m
;;;
;;; Read each scale at its own mip level. Smaller marks merge into their
;;; surroundings while larger patterns keep their contrast. Seven other
;;; tiles hold soil, granite, litter, two grades of till, asphalt and paint.

(eval-when (:compile-toplevel :load-toplevel :execute)
  ;; Tiles across the world along x and along z; a scale's count is the
  ;; step's length.
  (defparameter *detail-micro* '(1851.0 0.0))
  (defparameter *detail-meso* '(263.0 129.0))
  (defparameter *detail-macro* '(40.0 21.0))
  (defparameter *detail-region* '(6.0 4.0))
  (defun detail-tiles (lattice)
    (sqrt (+ (* (first lattice) (first lattice))
             (* (second lattice) (second lattice))))))

;;; Integer multiple of the 5 km reference lattice so ground grain and stones
;;; keep their physical size in metres on 10..160 km worlds while keeping the
;;; periodic torus seam shut.
(define-shader-function detail-world-scale (extent)
  (max 1.0 (floor (+ (/ extent 5000.0) 0.5))))

(define-shader-function turn-uv (uv a b)
  (vec2 (- (* a (swizzle uv :x)) (* b (swizzle uv :y)))
        (+ (* b (swizzle uv :x)) (* a (swizzle uv :y)))))

;;; GroundAtlas has eight periodic 512-square tiles with 32 texels
;;; of wrapping border. At the last mip the first and last half texel
;;; coincide. Beyond it the grain returns to the sheet's mean.
(define-shader-function ground-tile-uv (uv tile)
  (+ (* (fract uv) (vec2 0.2222222222 0.4444444444))
     (vec2 0.0138888889 0.0277777778)
     (* (vec2 0.25 0.5) tile)))

;;; Width of an equal-area square on the actual surface. Two screen
;;; directions need not stay orthogonal on a slope. Cap the aspect
;;; ratio at grazing incidence so a sliver cannot select a close layer.
(define-shader-function ground-width (dx dy)
  (let* ((area (cross3 dx dy))
         (bound (* 0.0625 (+ (dot dx dx) (dot dy dy)))))
    (sqrt (max bound (sqrt (dot area area))))))

;;; Project the screen pixel onto the plane of the deposit. Its area
;;; governs transitions between representations, but a long narrow
;;; footprint should not erase equally much detail in both directions.
;;; Diagonalise J J^T in metres, independent of screen roll. The minor
;;; width follows from the determinant without subtracting nearly equal
;;; eigenvalues. Limit anisotropy to four (one square filter per tap).
(define-shader-struct ground-print
  (width :float)
  (offset :vec2))

(define-shader-function project-ground (dx dy)
  (let* ((x (vec2 (swizzle dx :x) (swizzle dy :x)))
         (z (vec2 (swizzle dx :y) (swizzle dy :y)))
         (xx (dot x x))
         (xz (dot x z))
         (zz (dot z z))
         (e (- xx zz))
         (major (* 0.5 (+ xx zz (sqrt (+ (* e e) (* 4.0 xz xz))))))
         (area (- (* (swizzle x :x) (swizzle z :y))
                  (* (swizzle x :y) (swizzle z :x))))
         (minor (/ (* area area) (max major 1.0e-16)))
         (width (max minor (* 0.0625 major)))
         (axis (if (>= xx zz) (vec2 (- major zz) xz)
                   (vec2 xz (- major xx))))
         ;; A box of length l has variance l^2/12. The four centres at
         ;; -3, -1, 1, 3 have variance 5 in units of offset squared.
         (span (/ (max 0.0 (- major width))
                  (* 60.0 (max 1.0e-30 (dot axis axis))))))
    (make-ground-print :width (sqrt width) :offset (* axis (sqrt span)))))

;;; The coarse deposit turns by (7,4) in eight metres. The rolled
;;; course and the finer bed use twice and four times its frequency.
(define-shader-function deposit-level (patch)
  (* 1.442695 (log (max 0.25 (* 516.0 (ground-print-width patch))))))

;;; Wrap every tap in its own tile. Differentiating atlas coordinates
;;; would read through a seam into a different material.
(define-shader-abstraction sample-bed (uv tile lod &optional offset)
  (flet ((fetch (at)
           `(sample-level detail linear-repeat (ground-tile-uv ,at ,tile)
                          bed-level)))
    `(let* ((bed-uv ,uv)
            (bed-level ,lod))
       ,(if offset
            `(let* ((inner ,offset)
                    (outer (* 3.0 inner)))
               (* 0.25 (+ ,(fetch '(- bed-uv outer))
                          ,(fetch '(- bed-uv inner))
                          ,(fetch '(+ bed-uv inner))
                          ,(fetch '(+ bed-uv outer)))))
            (fetch 'bed-uv)))))

(define-shader-function grain-mean (tap level)
  (mix tap (vec4 0.5 0.5 0.5 0.48) (smoothstep 5.0 8.0 level)))

(define-shader-abstraction read-grain (sheet sampler uv lod)
  `(let* ((grain-level ,lod)
          (grain-tap (sample-level ,sheet ,sampler (ground-tile-uv ,uv (vec2 0.0 0.0))
                                   grain-level)))
     (grain-mean grain-tap grain-level)))

(define-shader-abstraction read-detail (sheet sampler uv lattice extent
                                        footprint)
  (let ((a (first (symbol-value lattice)))
        (b (second (symbol-value lattice)))
        (tiles (detail-tiles (symbol-value lattice))))
    ;; The 512-texel tile stores several octaves in each channel. Sample
    ;; their filtered mean over the pixel's footprint at this scale.
    `(let* ((rd-scale (detail-world-scale ,extent)))
       (read-grain ,sheet ,sampler (* (turn-uv ,uv ,a ,b) rd-scale)
                     (* 1.442695
                        (log (max 1.0 (/ (* ,footprint ,(* tiles 512.0)
                                            rd-scale)
                                         ,extent))))))))

;;; The relief's slope along the world's x and z at one root-mean-square a
;;; unit, from a read at that lattice step.
(define-shader-abstraction detail-slope (texel lattice)
  (let* ((a (first (symbol-value lattice)))
         (b (second (symbol-value lattice)))
         (tiles (detail-tiles (symbol-value lattice))))
    `(let* ((slope-uv (* (- (* (swizzle ,texel :yz) 2.0) (vec2 1.0 1.0))
                         ,(/ 4.0 tiles))))
       (vec2 (+ (* ,a (swizzle slope-uv :x)) (* ,b (swizzle slope-uv :y)))
             (- (* ,a (swizzle slope-uv :y)) (* ,b (swizzle slope-uv :x)))))))

;;; A stone's face (1) against its seams (0), and its own tone, 0 to 1.
(define-shader-function stone-face (stone)
  (smoothstep 0.10 0.34 stone))

(define-shader-function stone-tone (stone)
  (clamp (/ (- stone 0.4) 0.6) 0.0 1.0))

;;; Low vegetation and litter scatter sunlight back into the shade.
;;; The material reflects the cooler sky as well. Limit the warm lobe
;;; to sun above the horizon, and leave the snow response independent.
(define-shader-function ground-fill (sky sun altitude direct horizon rough
                                    up snow occlusion compaction)
  (let* ((open (* (smoothstep -0.02 0.30 altitude) horizon
                  (smoothstep 0.34 0.86 up) (- 1.0 snow)
                  (- 1.0 (smoothstep 0.62 0.96 compaction))))
         (soft (smoothstep 0.65 0.90 rough))
         (return-light (mix (vec3 0.022 0.014 0.008)
                            (vec3 0.111 0.103 0.080) soft))
         (filtered (* sky (vec3 1.025 0.97 0.84))))
    (mix sky (+ filtered (* sun return-light occlusion
                            (- 1.0 (* 0.72 direct)))) open)))

;;; Two families of joints. The broad stain and weathering belong to
;;; the cached material. Recover the signed distance again at boot height
;;; so a fissure can be thinner than one cache texel. The frequencies are
;;; whole cycles over the 5 km reference period, including the oblique axis.
(define-shader-function granite-joints (xz patch drift fleck grain)
  (let* ((a (+ (dot xz (vec2 0.1786 0.0646)) (* 0.35 patch)
               (* 0.012 (- grain 0.5))))
         (b (+ (dot xz (vec2 -0.039 0.1236)) (* 0.45 drift)
               (* 0.082 fleck) (* 0.009 (- grain 0.5))))
         (side (* (- (fract (vec2 a b)) (vec2 0.5 0.5)) (vec2 5.26 7.72))))
    (vec4 side (smoothstep 0.35 0.60 fleck) (smoothstep 0.45 0.70 patch))))

;;; Work in a nearby 8 m cell. The three integer lattices in that cell
;;; repeat across the world seam. Interpolate the offset from the eye
;;; before adding its phase, so the far end of an 80 km map still resolves
;;; a needle several millimetres wide.
(define-shader-function grain-phase (local eye)
  (+ (swizzle local :xz) (* 8.0 (fract (* (swizzle eye :xz) 0.125)))))

;;; The slopes are differences in the tile's axes. Rotate them back
;;; into the tangent plane, preserving their magnitude.
(define-shader-function material-slope (texel axis)
  (let* ((d (- (* (swizzle texel :yz) 2.007874) (vec2 1.007874 1.007874))))
    (vec2 (dot axis d)
          (- (* (swizzle axis :x) (swizzle d :y))
             (* (swizzle axis :y) (swizzle d :x))))))

(define-shader-struct ground-finish
  (tint :vec3)
  (slope :vec2)
  (rough-change :float)
  (occlusion :float)
  (sunlight :float))

;;; The sheltered lip collects fine soil and moss. The two bevels
;;; have opposite normals. Coarse pixels average across the opening.
(define-shader-abstraction joint-detail (rock grain foot)
  `(let* ((patch (swizzle (read-detail detail linear-repeat field-uv
                                       *detail-macro* metres ,foot) :x))
          (drift (swizzle (read-detail detail linear-repeat field-uv
                                       *detail-region* metres ,foot) :x))
          (fleck (swizzle (read-detail detail linear-repeat field-uv
                                       *detail-meso* metres ,foot) :x))
          (j (granite-joints xz patch drift fleck ,grain))
          (jag (* 0.030 (- (swizzle ,rock :x) 0.51)))
          (side (+ (swizzle j :xy) (vec2 jag jag)))
          (gap (abs side))
          (rad (+ 0.013 (* 0.018 fleck)))
          (aa (+ 0.003 (* 0.50 ,foot)))
          (jaw (* (vec2 (- 1.0 (smoothstep (- rad aa) (+ rad aa)
                                             (swizzle gap :x)))
                        (- 1.0 (smoothstep (- rad aa) (+ rad aa)
                                             (swizzle gap :y))))
                  (swizzle j :zw)))
          (bevel (* (vec2 (- 1.0 (smoothstep 0.0 0.09 (swizzle gap :x)))
                          (- 1.0 (smoothstep 0.0 0.09 (swizzle gap :y))))
                    (swizzle j :zw)))
          (incline (* bevel (clamp (* side 40.0)
                                   (vec2 -1.0 -1.0) (vec2 1.0 1.0))))
          (slope (+ (* (vec2 0.94 0.34) (swizzle incline :x))
                    (* (vec2 -0.30 0.95) (swizzle incline :y)))))
     (vec4 slope (max (swizzle jaw :x) (swizzle jaw :y))
           (max (swizzle bevel :x) (swizzle bevel :y)))))

;;; At walking distance each layer owns its colour and relief.
;;; On soil, one bounded parallax step seats chips and litter in the clods.
;;; The direction of the feldspar grain runs through the granite instead.
;;; Interpolate coverage in the mip chain, including the contact shadows.
(define-shader-abstraction close-ground (base phase foot view grain
                                         stone burn canopy patch)
  `(let* ((uv ,phase)
          (width (ground-print-width ,patch))
          (span (ground-print-offset ,patch))
          (lod (* 1.442695 (log (max 0.25 (* width 143.1)))))
          (earth-uv (turn-uv uv 0.375 0.125))
          (first-tap (only-where (< ,foot 0.025) (vec4 0.388 0.5 0.5 0.191)
                       (sample-bed earth-uv (vec2 1.0 0.0)
                                   (max 0.0 (+ lod 0.5)))))
          (lift (* (- (swizzle first-tap :x) 0.388) 0.019842
                   (- 1.0 ,stone) (- 1.0 (smoothstep 0.006 0.025 ,foot))))
          (offset (* (swizzle ,view :xz)
                     (/ lift (max (abs (swizzle ,view :y)) 0.48))))
          (point (+ uv offset))
          (soil (only-where (< ,stone 0.99)
                  first-tap
                  (sample-bed (turn-uv point 0.375 0.125) (vec2 1.0 0.0)
                              (max 0.0 (+ lod 0.5))
                              (turn-uv span 0.375 0.125))))
          (rock (only-where (> ,stone 0.002) (vec4 0.5 0.5 0.5 0.0)
                  (sample-bed (turn-uv uv 0.125 0.125) (vec2 0.0 1.0)
                              (max 0.0 (- lod 0.66))
                              (turn-uv span 0.125 0.125))))
          (bits (sample-bed (turn-uv point 0.25 -0.125) (vec2 1.0 1.0)
                            (max 0.0 lod) (turn-uv span 0.25 -0.125)))
          ;; Some clumps lie open, others keep last year's straw. Where
          ;; fire went through, only mineral chips and charred stems remain.
          (g (swizzle ,grain :x))
          (clump (smoothstep 0.22 0.66 g))
          ;; Needles and humus collect in sheltered ground between
          ;; the stones. Out in the open the same straw is sun-bleached.
          (duff (* (smoothstep 0.08 0.56 ,canopy)
                   (- 1.0 ,stone) (- 1.0 ,burn)))
          (twig (* (swizzle bits :y) (- 1.0 ,stone)
                   (mix (+ 0.16 (* 0.83 clump)) 1.0 duff)))
          ;; Loose chips sit proud of the clods. Only the finest
          ;; footprints resolve a sharp edge against the soil.
          (chip-face (swizzle bits :z))
          (sharp (- 1.0 (smoothstep 0.006 0.026 ,foot)))
          (high (smoothstep 0.16 0.69
                            (+ chip-face (* 0.35 (- 0.42 (swizzle soil :x))))))
          (chip (* (mix chip-face high sharp) (- 1.0 ,stone)
                   (- 1.0 (* 0.72 clump)) (- 1.0 (* 0.67 duff))))
          (leaf (* (swizzle bits :x) (- 1.0 ,burn)
                   (smoothstep 0.19 0.68 (+ (* 0.82 ,canopy) g))))
          (crack (only-where (> ,stone 0.04) (vec4 0.0 0.0 0.0 0.0)
                   (joint-detail rock g ,foot)))
          (seam (swizzle crack :z))
          (bevel (swizzle crack :w))
          (lichen (* (swizzle rock :w) ,stone (- 1.0 bevel)
                     (smoothstep 0.07 0.40 g)))
          (age (smoothstep 0.57 0.92 (swizzle rock :w)))
          (powdery (mix (vec3 0.239 0.194 0.109) (vec3 0.52 0.451 0.243) age))
          (grit (- (swizzle soil :x) 0.388))
          (stone-light (clamp (+ 1.0 (* 1.34 (- (swizzle rock :x) 0.51))
                                 (* 0.68 grit))
                              0.44 1.68))
          ;; The scoured slab has the same mixture of dark mica,
          ;; quartz and pink feldspar as the rocks that broke off it.
          (flecks (only-where (and (> ,stone 0.02) (< ,foot 0.031))
                    (vec4 0.5 0.5 0.5 0.0)
                    (sample-bed (turn-uv uv 0.5 -0.375) (vec2 0.0 1.0)
                                (max 0.0 (+ lod 1.16))
                                (turn-uv span 0.5 -0.375))))
          (fresh (- 1.0 (smoothstep 0.008 0.031 ,foot)))
          (mica (+ (swizzle flecks :x) (* 0.35 (- (swizzle rock :x) 0.5))))
          (spark (* (smoothstep 0.61 0.85 mica) fresh))
          (dark (* (- 1.0 (smoothstep 0.24 0.42 mica)) fresh))
          (iron (mix (vec3 0.58 0.53 0.42) (vec3 0.62 0.36 0.21)
                     (smoothstep 0.2 0.84 (swizzle rock :x))))
          (vein (* (mix (* ,base stone-light) iron (* 0.74 spark))
                   (- 1.0 (* 0.64 dark))))
          (crust (mix vein (* powdery (mix 0.78 1.08 stone-light)) lichen))
          (lichen-edge (smoothstep 0.32 0.62 (+ g (* 0.8 grit))))
          (lip (mix crust (vec3 0.104 0.11 0.032) (* 0.82 bevel lichen-edge)))
          (stone-colour (mix lip (* (vec3 0.052 0.045 0.034) stone-light)
                             (* seam 0.91)))
          (h (swizzle soil :x))
          (grain-light (clamp (+ 1.04 (* 1.78 grit))
                              0.36 1.76))
          ;; Tufts hold on the high side of a boundary. Vary the
          ;; colour across the ridge instead of multiplying the whole
          ;; transition by the same fine grain.
          (green (- (swizzle ,base :y) (* 0.83 (swizzle ,base :x))))
          ;; Dry stalks remain part of the mat as chlorophyll recedes.
          ;; Open mineral earth loses the fibres first.
          (verdant (smoothstep 0.012 0.065 green))
          (dry (smoothstep -0.035 0.018 green))
          (mat (* (max dry verdant) (- 1.0 ,burn)))
          (moss (* verdant (- 1.0 ,burn)))
          (tip (swizzle soil :w))
          (tuft (* moss (smoothstep 0.34 0.61
                                   (+ h (* 0.39 tip) (* 0.32 (- g 0.5))))))
          (root (* ,base (- 1.0 (* 0.34 mat (- 1.0 tuft)
                                    (- 1.0 (smoothstep 0.22 0.55 h))))))
          (pile (mix root (vec3 0.227 0.245 0.062) (* 0.5 tuft)))
          (leaf-green (mix (vec3 0.155 0.185 0.032) (vec3 0.44 0.402 0.117) g))
          (blade (mix (mix (vec3 0.146 0.095 0.030)
                           (vec3 0.571 0.411 0.132)
                           (smoothstep 0.16 0.78 tip)) leaf-green verdant))
          (humus (* duff (- 1.0 (smoothstep 0.13 0.64
                                (+ h (* 0.32 (- g 0.5)) (* 0.26 tip))))))
          (litter-bed (mix pile (vec3 0.125 0.065 0.027) (* 0.78 humus)))
          (soil-colour (mix (* litter-bed grain-light)
                            blade (* mat (smoothstep 0.03 0.85 tip)
                                     (- 1.0 humus))))
          (mineral (mix (mix (vec3 0.178 0.152 0.119)
                             (vec3 0.467 0.384 0.274) chip-face)
                        (vec3 0.356 0.319 0.274) ,burn))
          (straw (mix (vec3 0.42 0.273 0.107) (vec3 0.018 0.012 0.010)
                      ,burn))
          (stalk (mix straw (* (vec3 0.377 0.182 0.068) grain-light) duff))
          (bed (mix (mix (mix soil-colour stone-colour ,stone) mineral chip)
                    stalk (* twig (- 1.0 chip))))
          (tint (mix bed (mix (vec3 0.38 0.126 0.027)
                              (vec3 0.69 0.36 0.064) g) leaf))
          (contact (* (swizzle bits :w) (- 1.0 (* 0.93 ,stone))))
          (cavity (* (- 1.0 ,stone) (- 1.0 (smoothstep 0.17 0.43 h))))
          (occlusion (clamp (- 1.0 (* contact 0.87) (* 0.29 cavity)
                               (* 0.37 ,stone seam)) 0.20 1.0))
          (earth-slope (material-slope soil (vec2 0.94868 0.31623)))
          (slab-slope (material-slope rock (vec2 0.707107 0.707107)))
          ;; The top faces of the larger flakes lie flatter than
          ;; the grit between them.
          (slope (mix (* earth-slope (mix 0.46 1.0 mat)
                          (- 1.0 (* 0.79 chip)))
                      (+ (* slab-slope 0.29) (* 0.51 (swizzle crack :xy))
                         (* fresh 0.23
                            (material-slope flecks (vec2 0.80 -0.60))))
                      ,stone)))
     (make-ground-finish
      :tint (* tint (mix 0.54 1.0 occlusion))
      :slope slope
      :sunlight 1.0 :occlusion occlusion
      :rough-change (+ (* 0.24 lichen) (* -0.08 leaf)
                       (* -0.18 chip) (* -0.28 grit (- 1.0 ,stone))))))

;;; At arm's length the gravel in the coarse ground cache has collapsed
;;; to an average. Recover broad, water-worn faces with finer grit in
;;; their hollows. The centre tap moves the sample towards the viewer
;;; on high points. Use a matched gradient without derivatives in this
;;; non-uniform branch. UV advances three turns every eight metres.
(define-shader-abstraction close-shingle (base phase foot view grain)
  `(let* ((d (max 0.0039 (min ,foot 0.025)))
          (lod (* 1.442695 (log (max 1.0 (* 192.0 ,foot)))))
          (p0 (* 0.375 ,phase))
          (lift (* (- (swizzle ,grain :w) 0.42) 0.016
                   (- 1.0 (smoothstep 0.006 0.024 ,foot))))
          (p (+ p0 (* (swizzle ,view :xz)
                      (/ (* lift 0.375) (max 0.5 (abs (swizzle ,view :y)))))))
          (c (read-grain detail linear-repeat p lod))
          (u (* 0.375 d))
          (cx (read-grain detail linear-repeat (+ p (vec2 u 0.0)) lod))
          (cz (read-grain detail linear-repeat (+ p (vec2 0.0 u)) lod))
          (fine (read-grain detail linear-repeat
                            (turn-uv ,phase 0.75 0.375) (+ lod 0.91)))
          (plate (sample-level detail linear-repeat
                                (ground-tile-uv (turn-uv ,phase 0.125 0.125)
                                 (vec2 0.0 1.0)) (max 0.0 (- lod 0.81))))
          (pebble (swizzle c :w))
          (age (swizzle c :x))
          (quartz (swizzle fine :w))
          ;; Expose individual stones through silt in broken shoals.
          (stream (read-grain detail linear-repeat (* 0.125 ,phase)
                              (max 0.0 (- lod 1.54))))
          (sheet (+ (* 0.58 (swizzle plate :x)) (* 0.42 age)))
          (island (+ (* 0.41 sheet) (* 0.59 (swizzle stream :x))))
          (show (smoothstep 0.37 0.76
                            (+ island (* 0.58 (- pebble 0.48)))))
          (face (* show (smoothstep 0.24 0.58 (+ pebble (* 0.18 (- age 0.5))))))
          (tone (stone-tone pebble))
          (warm (* (smoothstep 0.18 0.63 age)
                   (- 1.0 (smoothstep 0.54 0.92 tone))))
          (mineral (mix (vec3 0.97 1.0 1.045) (vec3 1.29 1.06 0.82) warm))
          (highlight (smoothstep 0.68 0.92 quartz))
          (colour (* ,base mineral (+ 0.82 (* 0.99 tone))))
          (silt (* ,base (vec3 1.34 1.08 0.84)
                   (clamp (+ 1.01 (* 0.61 (- quartz 0.5))
                             (* 1.83 (- sheet 0.51))) 0.39 1.59)))
          (chip (mix silt colour face))
          (glint (* (vec3 0.079 0.071 0.06) highlight
                    (+ 0.44 (* 0.94 (swizzle stream :w)))))
          (du (- (swizzle cx :w) pebble))
          (dv (- (swizzle cz :w) pebble))
          (slope (* (vec2 du dv) (/ 0.0081 d) show)))
     (make-ground-finish
       :tint (+ chip glint)
       :slope (+ slope (* 0.16 (detail-slope fine *detail-micro*))
                 (* 0.34 (material-slope plate (vec2 0.707107 0.707107))))
       :rough-change (* 0.17 (- 1.0 face))
       :sunlight 1.0 :occlusion (mix 0.81 1.0 face))))

;;; Between metres and kilometres, retain the same patches as the material
;;; cache even where one of its outer rings spans many pixels. Anchor the
;;; wind-combed strokes in a fixed frame and bend them by height. Rotating
;;; absolute world coordinates by the pixel normal made the paint swim.
;;; The near mesh and the far mesh must agree throughout their overlap.
(define-shader-abstraction ground-colour-variation
    (span footprint rough compact canopy)
  `(let* ((open (* (- 1.0 ,compact) (- 1.0 snow-share) (- 1.0 puddle)
                   (- 1.0 steep) (smoothstep 0.50 0.88 ,rough)))
          (wind (* open (- 1.0 (smoothstep 0.24 0.76 ,footprint))))
          (stroke (only-where (> wind 0.01) 0.0
                    (let* ((comb (* (turn-uv field-uv 223.0 -91.0)
                                    (vec2 1.0 3.0) (detail-world-scale ,span)))
                           (bend (vec2 0.0 (* (swizzle world :y) 0.084)))
                           (lod (* 1.442695 (log (max 1.0
                                                     (* 68.0 ,footprint)))))
                           (mark (read-grain detail linear-repeat
                                             (+ comb bend) lod)))
                      (* wind (- (swizzle mark :x) 0.5)))))
          (hill (* open (- 1.0 (* 0.74 (smoothstep 0.06 0.52 ,canopy)))))
          (w1 (* hill (smoothstep 23.0 70.0 distance)
                 (- 1.0 (smoothstep 3.5 9.0 ,footprint))))
          (w2 (* hill (smoothstep 170.0 790.0 distance)
                 (- 1.0 (smoothstep 17.0 50.0 ,footprint))))
          (clump (only-where (> w1 0.01) 0.0
                   (* w1 (- (swizzle (read-detail detail linear-repeat
                                                  field-uv *detail-macro*
                                                  ,span ,footprint) :x) 0.5))))
          (wash (only-where (> w2 0.01) 0.0
                  (* w2 (- (swizzle (read-detail detail linear-repeat
                                                 field-uv *detail-region*
                                                 ,span ,footprint) :x) 0.5)))))
     (+ (vec3 1.0 1.0 1.0) (* (vec3 0.52 0.34 0.07) stroke)
        (* (vec3 0.65 0.60 0.48) clump) (* (vec3 0.45 0.36 0.25) wash))))
