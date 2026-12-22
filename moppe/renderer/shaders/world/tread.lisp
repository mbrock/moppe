;;; A way worn through the turf. The survey gives a centre line, a
;;; cut and a crossfall. Travel leaves compacted fines in the middle,
;;; pushes loose till to the sides and opens a face under the roots.
;;; The planted edge, the scatter and the material read one margin.
;;;
;;; Passage.x is past use, passage.y the work still put into the way.
;;; The distinction matters on an abandoned but well established line.

(define-shader-function tread-passage (word)
  (/ (vec2 (float (mod word (uint 256)))
           (float (mod (/ word (uint 256)) (uint 256))))
     255.0))

;;; Byte two of the survey is terrain::TreadPrint. A negative lane
;;; tag distinguishes paths from carriageways through interpolation.
;;; Keep the three prints in order for either class of path.
(define-shader-function tread-print (word)
  (float (logand (shift-right word (uint 16)) (uint 255))))

(define-shader-function path-tag (print-style faint)
  (- -1.0 print-style (* 3.0 faint)))

(define-shader-function path-faint (code)
  (step 3.5 (- 0.0 code)))

(define-shader-function path-print (code)
  (max 0.0 (floor (- -0.5 code (* 3.0 (path-faint code))))))

;;; Height and derivative across the little bank, in metres and m/m.
;;; Keep the survey at the centre, including its drainage plane. On a
;;; sidehill leave the lower side open. See RoadSurface::nearest.
(define-shader-function trail-bank (across half tilt wear)
  (let* ((d (/ (abs across) (max 0.01 half)))
         (side (if (< across 0.0) -1.0 1.0))
         (rise (clamp (/ (- d 0.62) 0.46) 0.0 1.0))
         (fall (clamp (/ (- d 1.08) 0.40) 0.0 1.0))
         (lip (* (min (* 0.095 half) 0.075) (+ 0.5 (* 0.5 wear))
                 (clamp (+ 1.0 (* 20.0 side tilt)) 0.0 1.0))))
    (* (if (> half 0.01) lip 0.0)
       (vec2 (- (smoothstep 0.62 1.08 d) (smoothstep 1.08 1.48 d))
                 (* (/ (* 6.0 side) (max 0.01 half))
                    (- (/ (* rise (- 1.0 rise)) 0.46)
                       (/ (* fall (- 1.0 fall)) 0.40)))))))

;;; The walked width changes slowly with use. On either bank short
;;; tongues of roots hold together. Their phase belongs to the field,
;;; even at the junction of two independently surveyed paths.
(define-shader-function path-margin (xz across along half-width faint passage)
  (let* ((care (swizzle passage :y))
         (wear (swizzle passage :x))
         (width (min 1.0 (* 1.5 half-width)))
         (sweep (+ (* 0.078 (sin (* along 0.83)))
                   (* 0.035 (sin (+ 1.8 (* along 1.94))))))
         (reach (mix (+ 0.74 (* 0.15 wear) (* 0.10 care)) 1.0
                     (step 1.99 half-width)))
         (d (- (abs across) (* half-width reach) (* width sweep)))
         (ragged (mix (+ 0.45 (* 0.09 faint)) 0.26 care))
         (root (only-where (< (abs d) 0.47) 0.0
                 (+ (* 0.85 (- (value-noise (* xz 0.75)) 0.5))
                    (* 0.34 (- (value-noise (* xz 3.25)) 0.5))
                    (* 0.17 (- (value-noise (* xz 9.125)) 0.5))))))
    (+ d (* ragged width root (- 1.0 (smoothstep 0.27 0.47 (abs d)))))))

;;; A broken sod edge. Strip a shallow notch just inside the roots
;;; and gather that volume on the outside. Its two smooth profiles
;;; have the same integral across the way. The smaller relief comes
;;; from the soil matrix and tightens under traffic. Scatter and live
;;; plants sample this bed too, down to each individual stone.
(define-shader-function bank-section (xz across half-width passage d)
  (let* ((wear (swizzle passage :x))
         (width (clamp (* half-width 0.185) 0.09 0.185))
         (u (/ d width))
         (cut (max 0.0 (- 1.0 (* (+ u 0.79) (+ u 0.79)))))
         (heap (max 0.0 (- 1.0 (* (- u 0.79) (- u 0.79)))))
         (knots (- (value-noise (* xz 3.75)) 0.5))
         (lump (- (value-noise (* xz 10.25)) 0.5))
         (edge (- 1.0 (smoothstep 0.0 0.39 (abs d))))
         (turf (* (smoothstep -0.02 0.15 d)
                  (- 1.0 (smoothstep 0.41 0.92 d))))
         (rise (+ 0.137 (* 0.103 wear) (* 0.165 knots)
                  (* 0.092 lump)))
         (volume (* width rise))
         (height (+ (* volume (- (* heap heap) (* cut cut)))
                    (* (+ (* knots 0.016) (* lump 0.011))
                       (+ (* (- 1.0 (smoothstep -0.22 0.05 d))
                             (- 0.66 (* 0.41 wear))) (* 1.32 edge)
                          (* 1.82 turf)))))
         (grade (* (if (< across 0.0) -4.0 4.0) rise
                   (- (* (+ u 0.79) cut) (* (- u 0.79) heap)))))
    (vec2 height grade)))

(define-shader-function path-section (xz across along half-width faint passage)
  (bank-section xz across half-width passage
                (path-margin xz across along half-width faint passage)))

(define-shader-function path-bed (xz across along half-width faint passage)
  (swizzle (path-section xz across along half-width faint passage) :x))

;;; One rubber block, rounded by wear. The returned distance and
;;; outward gradient are in the plane of the tyre, first along it,
;;; then across it. Rotate the gradient back out of the block.
(define-shader-function tread-block (p extent rake)
  (let* ((c (/ 1.0 (sqrt (+ 1.0 (* rake rake)))))
         (d (* (vec2 (+ (swizzle p :x) (* rake (swizzle p :y)))
                     (- (swizzle p :y) (* rake (swizzle p :x)))) c))
         (q (+ (- (abs d) extent) (vec2 0.003 0.003)))
         (out (max q (vec2 0.0 0.0)))
         (l (sqrt (dot out out)))
         (dist (- (+ l (min 0.0 (max (swizzle q :x) (swizzle q :y)))) 0.003))
         (n (if (> l 0.00001) (/ out (max l 0.00001))
                (if (> (swizzle q :x) (swizzle q :y))
                    (vec2 1.0 0.0) (vec2 0.0 1.0))))
         (dx (* (swizzle n :x) (if (< (swizzle d :x) 0.0) -1.0 1.0)))
         (dy (* (swizzle n :y) (if (< (swizzle d :y) 0.0) -1.0 1.0))))
    (vec3 dist (* c (- dx (* dy rake))) (* c (+ dy (* dx rake))))))

;;; See tools/figure/bike.py and rally_car.py. Stagger the shoulder
;;; blocks and alternate the rake on the bike's rear wheel. Keep a
;;; whole number of pairs in each nine metres of local ribbon phase.
(define-shader-function tyre-face (along side car)
  (let* ((pitch (if car 0.03813559 0.05056180))
         (turn (/ along pitch))
         (sign (if (< side 0.0) -1.0 1.0))
         (row (floor (+ turn 0.5)))
         (trail (- turn row))
         (shift (if car 0.5 0.45))
         (outer (+ row (floor (+ (- trail shift) 0.5))))
         (a (* sign (if (< (fract (* row 0.5)) 0.5) -0.15 0.26)))
         (b (* sign (if (< (fract (* outer 0.5)) 0.5) -0.15 0.26)))
         (centre
           (tread-block
             (vec2 (* pitch trail) (if car side (- side (* 0.0166 sign))))
             (if car (vec2 0.0146 0.026) (vec2 0.013 0.013))
             (if car 0.0 a)))
         (block
           (tread-block
             (vec2 (* pitch (- turn outer shift))
                   (- side (* sign (if car 0.061 0.0468))))
             (if car (vec2 0.0146 0.027) (vec2 0.012 0.011))
             (if car (* 0.08 sign) b))))
    (if (< (swizzle centre :x) (swizzle block :x)) centre block)))

;;; Footprint of one row. The rounded rectangle is the plan distance
;;; to the rubber. Narrowing or widening the filter changes the optical
;;; edge but never moves the location of that edge in the ground.
(define-shader-function lug-print (station side car pixel)
  (let* ((block (tyre-face station side car))
         (width (+ 0.0058 (* 0.60 pixel)))
         (u (clamp (- 0.5 (/ (swizzle block :x) (* 2.0 width))) 0.0 1.0)))
    (vec3 (* (/ -3.0 width) u (- 1.0 u) (swizzle block :yz))
          (* u u (- 3.0 (* 2.0 u))))))

;;; A section of a rolling wheel. D and B come from the normal load
;;; on the rear contact and the material that supported it. See
;;; sample_tyre_mark. The two flanks together have the area of the
;;; centre, so only the compacted fraction D-B is lost to pore space.
;;; A block presses some of that material into the gap half a pitch
;;; ahead of it. The integral of the difference over a turn is zero.
;;; Return along and across derivatives, signed height, and contact.
(define-shader-function rut-section (station side car half skid section pixel)
  (let* ((scale (max 0.02 (/ half (if car 0.101 0.065))))
         (px (/ pixel scale))
         (d (/ side scale))
         (on (/ station scale))
         (u (/ (abs side) half))
         (v (- (* 2.0 u) 3.0))
         (q (max 0.0 (- 1.0 (* u u))))
         (r (max 0.0 (- 1.0 (* v v))))
         (depth (swizzle section :x))
         (bank (swizzle section :y))
         (visible (* (- 1.0 skid) (- 1.0 (smoothstep 0.005 0.026 px))))
         (block (only-where (and (< u 1.0) (> visible 0.001))
                    (vec3 0.0 0.0 0.0)
                  (* visible
                     (- (lug-print (+ on (if car 0.019067795 0.02528090))
                                   d car px)
                        (lug-print on d car px)))))
         ;; The casing distributes the load across the section. The
         ;; outer blocks remain proud of it and still press into soil
         ;; at the shoulders. Taper their disturbance at the sidewall.
         (push (* 0.29 depth))
         (shoulder (clamp (/ (- u 0.49) 0.51) 0.0 1.0))
         (contact (- 1.0 (* shoulder shoulder (- 3.0 (* 2.0 shoulder)))))
         (roll (* push (swizzle block :z)))
         (height (+ (* -1.0 depth q q) (* bank r r) (* roll contact)))
         (slope (* (if (< side 0.0) 1.0 -1.0)
                   (/ (+ (* -4.0 depth u q) (* 8.0 bank v r)
                         (* roll (/ 6.0 0.51) shoulder (- 1.0 shoulder))) half)))
         (lug (* (/ push scale) contact (swizzle block :xy))))
    (vec4 (+ (vec2 0.0 slope) lug) height (* q q))))

;;; The last legible wheel line through an older bed. Fine, damp
;;; sections retain an impression. On hard or abandoned ground only
;;; the shallower, broadened line remains. The weathering is tied to
;;; the soil under the wheel so positions stay fixed as the eye moves.
(define-shader-function old-wheel (xz line across car station passage pixel)
  (let* ((half (if car 0.101 0.065))
         (d (abs line)))
    (only-where (< d (* 2.0 half)) (vec4 0.0 0.0 0.0 0.0)
      (let* ((wear (swizzle passage :x))
             (moist (value-noise (* xz 1.375)))
             (crumb (value-noise (* xz 5.0)))
             (left (if (and car (< across 0.0)) -1.0 1.0))
             (soft (smoothstep 0.30 0.74 (+ (* 0.86 moist) (* 0.38 crumb))))
             (lay (* (smoothstep 0.075 0.48 wear)
                     (if car (+ 0.12 (* 0.88 soft)) 1.0)))
             (depth (* lay (+ (if car 0.0016 0.0036) (* 0.0092 soft))))
             ;; A wheel skids on the stony patches. The lost rotation
             ;; shifts following blocks along the track by up to 2 cm.
             (phase (+ station (* 0.020 (- moist 0.5))))
             (rut (rut-section phase line car half
                               (* 0.90 (- 1.0 soft))
                               (vec2 depth (* 0.39 depth))
                               (+ pixel (* 0.003 (- 1.0 crumb))))))
        (vec4 (swizzle rut :x) (* left (swizzle rut :y))
              (swizzle rut :z) (* (swizzle rut :w) lay
                                  (if car 0.44 1.0)))))))

;;; A boot leaves two rounded rectangles. The outer cup has 1.69
;;; times the area, so it returns two fifths of the inner volume.
;;; The rest went into pores. Transverse bars move soil from one
;;; side of each lug to the other. The ripple is odd about the pad
;;; centre, so it adds nothing to either integral.
(define-shader-function sole-pressure (point radius depth bars)
  (let* ((p (/ point radius))
         (q (* p p))
         (r (dot q q))
         (cup (max 0.0 (- 1.0 r)))
         (rim (max 0.0 (- 1.0 (/ r 2.8561))))
         (rise (/ 0.40 1.69))
         (slope (* 8.0 depth (- cup (* (/ rise 2.8561) rim))))
         (height (* depth (- (* rise rim rim) (* cup cup))))
         (phase (* 179.52 (swizzle point :x)))
         (pressure (+ 1.0 (* bars (sin phase))))
         (rib (* height bars 179.52 (cos phase))))
    (vec3 (+ (* slope pressure (/ (* p q) radius)) (vec2 rib 0.0))
          (* height pressure))))

;;; Fourteen steps fit in the nine metres of local station. Keep the
;;; alternating feet in phase where that short odometer turns over.
;;; Small changes of gait follow the full distance, drying follows
;;; the soil so the feet disappear first from the hard patches.
(define-shader-function old-step (xz line along station passage faint pixel)
  (let* ((steps (* station (/ 14.0 9.0)))
         (foot (if (< (fract (* steps 0.5)) 0.5) -1.0 1.0))
         (phase (* (- (fract steps) 0.5) (/ 9.0 14.0)))
         (index (floor (* along (/ 14.0 9.0))))
         (pace (sin (* index 2.198)))
         (splay (* foot (+ 0.091 (* 0.036 pace))))
         (x (- phase (* 0.035 pace)))
         (y (- line (* foot (+ 0.090 (* 0.027 (sin (* index 1.392))))))))
    (only-where (and (< (abs x) 0.20) (< (abs y) 0.11))
        (vec4 0.0 0.0 0.0 0.0)
      (let* ((damp (value-noise (* xz 1.375)))
             (crumb (value-noise (* xz 5.0)))
             (soft (smoothstep 0.31 0.84 (+ damp (* 0.32 crumb))))
             (lay (smoothstep 0.035 0.42 (swizzle passage :x)))
             (clear (- 1.0 (smoothstep 0.013 0.032 pixel)))
             (depth (* lay clear (- 1.0 (* 0.36 faint))
                       (+ 0.0026 (* 0.008 soft))))
             (p (vec2 (+ x (* splay y)) (- y (* splay x))))
             (bars (* 0.24 (- 1.0 (smoothstep 0.004 0.018 pixel))))
             (heel (sole-pressure (- p (vec2 -0.085 0.0))
                                  (vec2 0.055 0.047) depth bars))
             (toe (sole-pressure (- p (vec2 0.052 (* -0.006 foot)))
                                 (vec2 0.091 0.058) (* 0.82 depth) bars))
             (pad (+ heel toe)))
        (vec4 (- (swizzle pad :x) (* splay (swizzle pad :y)))
              (+ (swizzle pad :y) (* splay (swizzle pad :x)))
              (swizzle pad :z)
              (clamp (* -180.0 (swizzle pad :z)) 0.0 1.0))))))

(define-shader-function old-rut (xz along across half-width station code
                                 passage pixel)
  (let* ((print-style (path-print code))
         (line (wheel-line along across half-width print-style)))
    (only-where (= print-style 1.0)
        (old-wheel xz line across (> print-style 1.5) station passage pixel)
      (old-step xz line along station passage (path-faint code) pixel))))

;;; The third column of GroundAtlas is a pair of sediment samples.
;;; Its channels are signed height, both grades, and mineral response.
;;; A rotation is periodic over eight metres. Work relative to the
;;; camera so that millimetre grains survive the 80 km map.
(define-shader-function grain-sample (texel axis height-range)
  (let* ((d (- (* texel 255.0) (vec4 128.0 128.0 128.0 128.0)))
         (uv (/ (swizzle d :yz) 63.0)))
    (vec4 (dot uv axis)
          (- (* (swizzle axis :x) (swizzle uv :y))
             (* (swizzle axis :y) (swizzle uv :x)))
          (* (swizzle d :x) (/ height-range 127.0))
          (/ (swizzle d :w) 74.0))))

(define-shader-abstraction grit-at (phase lod &optional span)
  `(let* ((uv (turn-uv ,phase 0.875 0.5))
          (tap (sample-bed uv (vec2 2.0 0.0) ,lod
                           ,(when span `(turn-uv ,span 0.875 0.5)))))
     (grain-sample tap (vec2 0.875 0.5) 0.024)))

(define-shader-abstraction sand-at (phase lod &optional span)
  `(let* ((uv (turn-uv ,phase 3.375 -2.125))
          (tap (sample-bed uv (vec2 2.0 1.0) ,lod
                           ,(when span `(turn-uv ,span 3.375 -2.125)))))
     (grain-sample tap (vec2 0.84375 -0.53125) 0.006)))

;;; A bare wheel line contains mostly fines. Towards the verge there
;;; is room for the entire crown of each chip to show. The stone
;;; continues below grade. Its visible fraction sets the relief.
(define-shader-function grit-share (distance margin wear)
  (let* ((edge (smoothstep -0.38 -0.055 margin))
         (travel (- 1.0 (smoothstep 0.09 0.51 distance)))
         (packed (* travel (+ 0.62 (* 0.38 wear)))))
    (* (mix (- 0.66 (* 0.46 packed)) 1.0 edge)
       (- 1.0 (smoothstep 0.018 0.18 margin)))))

;;; One mat of leaves embedded in soil. R spans 255 height steps
;;; centred on the survey datum. See render::RootMat. Average heights
;;; preserve that level at a coarse mip. The alpha lane identifies
;;; the visible stem lying on each column.
(define-shader-abstraction turf-sample (phase lod)
  `(sample-level detail linear-repeat
                 (ground-tile-uv (turn-uv ,phase 0.375 0.125)
                                 (vec2 1.0 0.0))
                 (max 0.0 (- ,lod 1.35))))

(define-shader-function turf-layer (d)
  (* (smoothstep -0.068 0.075 d)
     (- 1.0 (smoothstep 0.51 0.92 d))))

(define-shader-function turf-relief (tufts)
  (* (- (swizzle tufts :x) 0.388) 0.019842))

;;; A shoulder holds most of the coarse fraction. The repeat passage
;;; down the road takes fines out of the crowns and packs the rest
;;; down in two parallel channels. Match road-albedo's wheel spacing.
(define-shader-function road-grit (on side half track)
  (let* ((d (abs (- side (wheel-drift on))))
         (rut (abs (- d (mix 1.20 0.78 track))))
         (edge (- (abs side) half)))
    (mix (mix 0.28 0.72 (smoothstep 0.08 0.46 rut))
         0.95 (smoothstep -0.5 0.06 edge))))

;;; March towards the sun in the plane of the bed. The near shadow
;;; cascade cannot resolve the shadow of a 5 mm chip. Compare its
;;; two neighbours against the height of the ray above the bed,
;;; accounting for the grade of the underlying ground and cut bank.
(define-shader-abstraction grit-sun (where lod light n grade coverage level)
  `(only-where (and (< ,lod 2.45) (> (swizzle ,light :y) 0.01))
     1.0
     (let* ((h (swizzle ,light :xz))
            (len (max 0.015 (sqrt (dot h h))))
            (dir (/ h len))
            (ray (- (/ (dot ,n ,light) (* (max 0.35 (swizzle ,n :y)) len))
                    (dot dir ,grade)))
            (a (grit-at (+ ,where (* dir 0.0048)) ,lod))
            (b (grit-at (+ ,where (* dir 0.012)) (+ ,lod 0.6)))
            (rise (max (/ (- (swizzle a :z) ,level) 0.0048)
                       (/ (- (swizzle b :z) ,level) 0.012)))
            (occ (smoothstep -0.06 0.28 (- (* ,coverage rise) ray))))
       (- 1.0 (* 0.74 occ (- 1.0 (smoothstep 1.1 2.45 ,lod)))))))

;;; Mineral faces in linear reflectance. Soil still coats the
;;; smaller chips up to the waterline in the surrounding matrix.
(define-shader-function fracture-tint (grit tint)
  (let* ((gneiss (vec3 0.084 0.074 0.066))
         (silica (vec3 0.524 0.480 0.398))
         (ore (mix gneiss silica (smoothstep -0.52 0.77 grit))))
    (mix tint ore 0.77)))

;;; The caller supplies the actual soil, including its water, mineral
;;; composition, compaction, and any grass left on a drive's crown.
;;; Keep that mean over the coarser bed as the grains become visible.
(define-shader-abstraction close-trail (base phase foot grain travel normal-axis
                                      stamp pos half-width code care patch)
  `(let* ((on (swizzle ,travel :x))
          (side (swizzle ,travel :y))
          (line (wheel-line on side ,half-width (path-print ,code)))
          (margin (path-margin ,pos side on ,half-width
                               (path-faint ,code) ,care))
          (wear (swizzle ,care :x))
          (press (- 1.0 (smoothstep 0.08 0.5 (abs line))))
          (bank (smoothstep -0.31 0.04 margin))
          (bed (- 1.0 (smoothstep -0.08 0.084 margin)))
          (scale-lod (* 1.442695 (log (max 0.25 (* 516.0 ,foot)))))
          (lod (max 0.0 scale-lod))
          (p (turn-uv ,phase 0.75 0.375))
          (soil (read-grain detail linear-repeat p lod))
          (pocket (- (swizzle soil :x) 0.5))
          (span (ground-print-offset ,patch))
          (bed-lod (deposit-level ,patch))
          (clast (grit-at ,phase (max 0.0 bed-lod) span))
          (matrix (sand-at ,phase (+ bed-lod 2.0) span))
          (pore (swizzle matrix :z))
          (strip (cart-sod on side ,half-width (path-print ,code)))
          (median (swizzle strip :x))
          (loose (* (grit-share (abs line) margin wear)
                    (- 1.0 (* 0.77 median))))
          (stone (swizzle clast :z))
          (fresh (* loose (smoothstep 0.0004 0.0039 stone)))
          (level (* 55.0 loose stone))
          (grit (swizzle clast :w))
          (sand (swizzle matrix :w))
          (px (max 0.0003 (max (swizzle ,stamp :y) (swizzle ,stamp :z))))
          (mark (old-rut ,pos on side ,half-width (swizzle ,stamp :x)
                         ,code ,care px))
          (height (swizzle mark :z))
          ;; The compressed clay between stones is darker and smoother.
          (packed (swizzle mark :w))
          (fine (- 1.0 (* 0.25 press) (* 0.26 packed)))
          (hole (* (max 0.0 (- 0.0 height)) 54.0))
          (bead (* (max 0.0 height) 113.0))
          (along ,normal-axis)
          (left (vec2 (- 0.0 (swizzle along :y)) (swizzle along :x)))
          (block-n (+ (* (swizzle mark :x) along)
                      (* (swizzle mark :y) left)))
          (scarp (bank-section ,pos side ,half-width ,care margin))
          (bed-n (* left (+ (swizzle scarp :y) (swizzle strip :z))))
          (grade (+ bed-n block-n))
          (sunlight (grit-sun ,phase lod sun normal grade loose stone))
          ;; The root mat above the cut is fibrous and rough. Broken
          ;; clods expose humus in the cavities under its tufts.
          (tufts (turf-sample ,phase lod))
          (lump (- (swizzle tufts :x) 0.388))
          (blade (swizzle tufts :w))
          (edge (+ margin (* 0.088 lump) (* 0.092 pocket)
                   (* 2.7 pore)))
          (lip (* (smoothstep -0.098 0.068 edge)
                  (- 1.0 (smoothstep 0.19 0.51 edge))))
          (sod (max (turf-layer edge) median))
          (slope (+ grade (* loose (swizzle clast :xy))
                    (* fine (- 1.0 (* 0.7 fresh)) (swizzle matrix :xy))
                    (* (+ 0.05 (* 0.16 bank))
                       (material-slope soil (vec2 0.8944 0.4472)))
                    (* sod (material-slope tufts (vec2 0.94868 0.31623)))))
          (light (clamp (+ 1.03 (* 0.26 pocket)
                              (* loose (+ (* 0.86 grit) (* 0.63 level)))
                              (* fine (+ (* 0.78 sand) (* 205.0 pore)))
                              (* 0.22 bead) (* -0.14 hole) (* -0.22 packed)
                              (* 1.85 sod lump)) 0.36 1.87))
          (clay (* ,base (vec3 1.023 1.036 1.058)))
          (earth (mix clay (vec3 0.089 0.059 0.035) (* bank bed 0.37)))
          (humus (mix earth (vec3 0.078 0.045 0.022)
                      (* lip (- 0.40 (* 0.44 lump)))))
          (mineral (fracture-tint (- grit 0.13) humus))
          (soil-tone (mix humus mineral (* 0.89 fresh)))
          (bare (- 1.0 (smoothstep -0.12 0.08 lump)))
          (loam (mix soil-tone (vec3 0.064 0.036 0.018) (* 0.49 bare)))
          (blade-tip (mix (vec3 0.128 0.136 0.032)
                          (vec3 0.56 0.389 0.136)
                          (smoothstep 0.21 0.87 blade)))
          (live (mix (vec3 0.106 0.091 0.034) (vec3 0.285 0.247 0.089)
                     (smoothstep 0.16 0.94 blade)))
          (pile (mix loam (mix blade-tip live median)
                     (smoothstep 0.08 0.84 blade)))
          (plain (* (mix soil-tone pile sod) light))
          (ao (* (- 1.0 (* 0.26 hole))
                 (clamp (+ 0.98 level (* 0.27 loose grit)) 0.43 1.0)
                 (- 1.0 (* lip (clamp (- 0.38 (* 1.5 lump)) 0.1 0.72)))))
          (near (- 1.0 (smoothstep 0.009 0.031 ,foot))))
     (make-ground-finish
       :tint (mix ,base plain near)
       :slope (* near slope)
       :sunlight (mix 1.0 sunlight near)
       :rough-change (* bed (+ (* -0.10 hole) (* -0.12 fresh) (* 0.046 bank)))
       :occlusion (mix 1.0 ao near))))

;;; A shallow pass bends the grass, a deep block ruptures the root mat.
;;; Torn clumps on either side expose loose subsoil too. Keep grit faces
;;; by carrying the original fine variations into that soil.
(define-shader-function broken-turf (base impression grain)
  (let* ((relief (swizzle impression :w))
         (cut (- 0.0 relief))
         (fibre (- (swizzle grain :x) 0.5))
         (leaf (- 1.0 (smoothstep 0.017 0.06
                       (- (swizzle base :x) (swizzle base :y)))))
         (depth (smoothstep 0.0014 0.0068 (+ cut (* fibre 0.0025))))
         (grip (smoothstep 0.37 0.66 (swizzle grain :w)))
         (bank (* grip (smoothstep 0.0013 0.0040 relief)))
         (solid (+ (dot base (vec3 1.85 3.8 2.1)) (* 0.77 fibre)))
         (clod (* (vec3 0.134 0.085 0.047)
                  (clamp (+ 0.19 solid) 0.43 2.4))))
    (mix base clod (* (+ 0.34 (* 0.64 leaf))
                      (+ depth (* 0.46 bank))))))

;;; Recent passages. Only this small window changes with the rider.
;;; The grid lives at the tail of the shared contact buffer. Its
;;; capsule ends, like the ground under them, are relative to the eye.
;;; The phase winds around nine tyre-scaled metres. Preserve the lug
;;; spacing and alternating rake across that wrap, even for a giant bike.
(define-shader-function rolled-soil (length side half section px grain)
  (let* ((d (swizzle section :x))
         (b (swizzle section :y))
         (slip (clamp (/ (- (/ b (max 0.000001 d)) 0.4) 0.3) 0.0 1.0))
         (print (rut-section length side nil half slip section px))
         (height (swizzle print :z))
         (hold (smoothstep 0.0002 0.004 d))
         (sink (clamp (- 0.0 (/ height (max 0.006 d))) -0.5 1.5))
         (tone (* hold (+ (* (swizzle print :w)
                             (+ 0.096 (* 0.19 slip) (* 0.12 grain)))
                          (* 0.161 sink)))))
    (vec4 (swizzle print :xy) tone height)))

(define-shader-abstraction tyre-contact (relative pixel grain held)
  `(let* ((header (swizzle road-batter :z))
          (p (swizzle ,relative :xz))
          (radius2 (dot p p))
          (away (vec4 0.0 0.0 0.0 0.0)))
     (only-where (and (> header 0.0) (< radius2 576.0)
                      (< ,pixel 0.14) (> ,held 0.0)) away
       (let* ((start (uint header))
              (area (buffer-element contacts start))
              (cell (floor (- p (swizzle area :xy))))
              (x (swizzle cell :x))
              (z (swizzle cell :y))
              (inside (and (> header 0.0) (>= x 0.0) (>= z 0.0)
                           (< x (swizzle area :z)) (< z (swizzle area :w))))
              (slot (if inside (+ x (* z (swizzle area :z))) 0.0))
              ;; A frame with no contacts has just row zero. Keep
              ;; speculative reads inside it even on that first frame.
              (span (buffer-element contacts
                      (if inside (+ start (uint 1) (uint slot)) (uint 0))))
              ;; Select one closest impression, not the sum of caps
              ;; on either side of every join. Ties go to the last ride.
              (hit (counted-fold (k (if inside (uint (swizzle span :y))
                                         (uint 0))
                                   best (vec4 1.0 0.0 0.0 0.0))
                     (let* ((i (+ (uint (swizzle span :x)) (* k (uint 3))))
                            (a (buffer-element contacts i))
                            (b (buffer-element contacts (+ i (uint 1))))
                            (d (- p (swizzle a :xy)))
                            (axis (swizzle a :zw))
                            (s (clamp (dot d axis) 0.0 (swizzle b :x)))
                            (delta (- d (* s axis)))
                            (side (- (* (swizzle d :y) (swizzle axis :x))
                                     (* (swizzle d :x) (swizzle axis :y))))
                            (gap (- (sqrt (dot delta delta)) (swizzle b :z))))
                       (if (and (< gap (swizzle best :x)) (< gap (swizzle b :z)))
                           (vec4 gap (float i) s side) best))))
              (clear (swizzle hit :x)))
         (only-where (> (swizzle hit :y) 0.0) away
           (let* ((i (uint (swizzle hit :y)))
                  (axis (swizzle (buffer-element contacts i) :zw))
                  (left (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
                  (b (buffer-element contacts
                       (if (> i (uint 0)) (+ i (uint 1)) (uint 0))))
                  (c (buffer-element contacts
                       (if (> i (uint 0)) (+ i (uint 2)) (uint 0))))
                  (along (swizzle hit :z))
                  (half (max 0.0001 (swizzle b :z)))
                  (section (mix (swizzle c :xy) (swizzle c :zw)
                                (/ along (max 0.0001 (swizzle b :x)))))
                  (radius (+ clear half))
                  (side (if (< (swizzle hit :w) 0.0) (- 0.0 radius) radius))
                  (depth (rolled-soil (+ along (swizzle b :y)) side half
                                      section ,pixel ,grain))
                  (cover (* ,held
                            (- 1.0 (smoothstep 324.0 576.0 radius2))
                            (- 1.0 (smoothstep 0.03 0.14 ,pixel)))))
             (* cover (vec4 (+ (* axis (swizzle depth :x))
                               (* left (swizzle depth :y)))
                            (swizzle depth :zw)))))))))
