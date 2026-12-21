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
                    (* 0.34 (- (value-noise (* xz 3.25)) 0.5))))))
    (+ d (* ragged width root))))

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

;;; A shallow floor, a clean wall, and the crumb pushed out above it.
;;; The derivative is taken from the same signed profile. Widen it by
;;; a pixel for filtering without deepening a rut as it recedes.
;;; Return the slope and the floor and rim coverage.
(define-shader-function stamped-soil (along side car px crumb)
  (let* ((field (tyre-face along side car))
         (distance (+ (swizzle field :x) (* 0.003 crumb)))
         (width (+ 0.0045 px))
         (outer (+ width 0.0065))
         (across (clamp (+ 0.5 (/ distance (* 2.0 width))) 0.0 1.0))
         (back (clamp (/ (- distance width) (- outer width)) 0.0 1.0))
         (depth (smoothstep (- 0.0 width) width distance))
         (skirt (- 1.0 (smoothstep width outer distance)))
         (tilt (- (* (/ 0.0234 width) across (- 1.0 across))
                  (* 1.38 back (- 1.0 back)))))
    (vec4 (* tilt (swizzle field :yz)) (- 1.0 depth) (* skirt depth))))

;;; Small angular clasts in the till. Each has a flat cleaved face,
;;; an eroded arris and a pocket where it sits. Collisions and real
;;; cast shadows belong to larger stones in the scatter pass. Work in
;;; a local eight metre chart so the facets hold still on an 80 km map.
(define-shader-function till-chip (phase frequency deposit foot)
  (let* ((p (* phase frequency))
         (span (* frequency 8.0))
         (site (floor p))
         (tile (- site (* span (floor (/ site span)))))
         (seed (plant-hash (cell-identity tile) (uint 263)))
         (chance (fract (* seed 41.0)))
         (kept (* (smoothstep (- chance 0.07) (+ chance 0.07) deposit)
                  (- 1.0 (smoothstep 0.10 0.43 (* frequency foot))))))
    (only-where (> kept 0.001) (vec4 0.0 0.0 0.0 0.0)
      (let* ((shift (- (fract (* seed (vec2 7.0 113.0))) (vec2 0.5 0.5)))
             (q (/ (- (fract p) (vec2 0.5 0.5) (* shift 0.44)) frequency))
             (length (+ 0.058 (* 0.146 (fract (* 17.0 seed)))))
             (extent (/ (* (vec2 length length)
                           (vec2 1.0 (+ 0.46 (* 0.39 seed)))) frequency))
             (rake (- (* 5.3 (fract (* 71.9 seed))) 2.65))
             (piece (tread-block q extent rake))
             (width (max 0.002 (* 0.75 foot)))
             (d (swizzle piece :x))
             (face (- 1.0 (smoothstep (- 0.0 width) width d)))
             (toe (- 1.0 (smoothstep 0.0 (+ 0.005 width) d)))
             (lip (smoothstep (- 0.0 width 0.006) 0.0 d))
             (ease (min 1.0 (/ 0.004 width)))
             (slope (- (* shift face 0.39)
                       (* 0.98 (swizzle piece :yz) toe lip ease)))
             (tone (+ 0.36 (* 0.60 (fract (* 193.0 seed))))))
        (* kept (vec4 slope (* face tone) (* (- toe face) ease)))))))

;;; The loose part of the track has both the largest grains and the
;;; deepest occlusion. Keep the line through it comparatively quiet.
(define-shader-abstraction close-trail (base phase foot grain travel normal-axis
                                      stamp pos half-width faint care)
  `(let* ((on (swizzle ,travel :x))
          (side (swizzle ,travel :y))
          (line (wheel-line on side ,half-width))
          (car (or (> ,half-width 4.0) (= ,half-width 2.0)))
          (wheel (if car 0.097 0.061))
          (margin (path-margin ,pos side on ,half-width ,faint ,care))
          (wear (swizzle ,care :x))
          (half (min 1.4 ,half-width))
          (d (abs line))
          (press (- 1.0 (smoothstep 0.055 (* 0.70 half) d)))
          (bank (smoothstep (* -0.5 half) 0.0 margin))
          (bed (- 1.0 (smoothstep -0.02 0.09 margin)))
          (g (- (swizzle ,grain :x) 0.5))
          (lod (* 1.442695 (log (max 1.0 (* 432.0 ,foot)))))
          (p (turn-uv ,phase 0.75 0.375))
          (soil (read-grain detail linear-repeat p lod))
          (silt (read-grain detail linear-repeat (turn-uv ,phase 2.625 -1.375)
                            (+ lod 1.8)))
          (pocket (- (swizzle soil :x) 0.5))
          (fine (- (swizzle silt :x) 0.5))
          (particles (- (swizzle soil :w) 0.46))
          (spread (clamp (+ 0.08 (* 0.18 (- 1.0 press))
                            (* 0.41 bank) (* 0.61 pocket) (* 0.53 g))
                         0.016 0.93))
          (fine-chips (till-chip (+ ,phase (vec2 0.4 0.7)) 22.0
                                 (+ 0.14 spread) ,foot))
          (chips (till-chip ,phase 9.0 spread ,foot))
          (clasts (+ chips (* 0.73 fine-chips)))
          (face (min (swizzle clasts :z) 1.0))
          (soil-w (- 1.0 (* 0.70 face)))
          (chip-ao (- 1.0 (* 0.89 (max 0.0 (swizzle clasts :w)))))
          ;; In firm, dry soil a block leaves just a polished spot.
          ;; Darker fines take a full impression. A break in the
          ;; turf can obscure a whole row of the previous pass.
          (px (max 0.001 (max (swizzle ,stamp :y) (swizzle ,stamp :z))))
          (lay (* (- 1.0 (smoothstep 0.005 0.020 px))
                  (- 1.0 ,faint) soil-w
                  (smoothstep 0.11 0.56 wear)
                  (smoothstep -0.26 0.13
                              (+ (* -1.15 g) (* 0.81 pocket) (* 0.45 fine)
                                 (* 0.16 wet)))))
          (mark (only-where (and (< d (+ wheel 0.022)) (> lay 0.01))
                    (vec4 0.0 0.0 0.0 0.0)
                  (* lay (stamped-soil (swizzle ,stamp :x) line car
                                       px (+ particles fine)))))
          (hole (swizzle mark :z))
          (bead (swizzle mark :w))
          (along ,normal-axis)
          (left (vec2 (- 0.0 (swizzle along :y)) (swizzle along :x)))
          (block-n (+ (* (swizzle mark :x) along)
                      (* (swizzle mark :y) left
                         (if (and car (< side 0.0)) -1.0 1.0))))
          ;; The compressed line makes a shallow trough. Fines
          ;; pushed up on either side survive the loss of lug detail.
          (groove (/ (- d wheel) 0.089))
          (brink (* (max 0.0 (- 1.0 (abs groove)))
                    (if (> groove 0.12) -0.059 0.14)
                    (if (if car (< (abs side) 0.80) (< line 0.0)) -1.0 1.0)))
          (erosion (+ (* 0.19 (material-slope soil (vec2 0.8944 0.4472)))
                      (* 0.10 (material-slope silt (vec2 0.8858 -0.4640)))))
          (slope (+ block-n (swizzle clasts :xy)
                    (* soil-w (- 1.0 (* 0.67 hole))
                       (+ (* (+ 0.76 (* 1.3 bank)) erosion)
                          (* brink left)))))
          (colour (* ,base
                     (clamp (+ 1.0 (* 0.66 pocket) (* 0.71 fine)
                               (* 0.37 particles) (* 0.14 bead)
                               (* -0.38 hole)) 0.38 1.66)))
          (ash (mix (vec3 0.311 0.289 0.269) (vec3 0.712 0.689 0.638)
                    (clamp (+ 0.12 face pocket) 0.0 1.0)))
          (ao (* (max 0.42 chip-ao) (- 1.0 (* 0.61 hole))
                 (- 1.0 (* bank (smoothstep -0.24 0.30 pocket) 0.18))))
          (tint (* (mix colour ash face) (+ 0.52 (* 0.48 ao)))))
     (make-ground-finish
       :tint (mix ,base tint bed)
       :slope (* bed slope)
       :rough-change (* bed (+ (* -0.16 face) (* -0.11 hole) (* 0.06 bank)))
       :occlusion (mix 1.0 ao bed))))

;;; Recent passages. Only this small window changes with the rider.
;;; The grid lives at the tail of the shared contact buffer. Its
;;; capsule ends, like the ground under them, are relative to the eye.
;;; The phase winds around nine tyre-scaled metres. Preserve the lug
;;; spacing and alternating rake across that wrap, even for a giant bike.
(define-shader-function rolled-soil (length side half skid px grain)
  (let* ((scale (max 0.02 (/ half 0.065)))
         (station (/ length scale))
         (d (/ side scale))
         (width (/ px scale))
         (visible (- 1.0 (smoothstep 0.009 0.029 width)))
         (churn (- 1.0 (smoothstep 0.058 (+ 0.069 width)
                                    (+ (abs d) (* 0.011 grain)))))
         (block (only-where (> visible 0.0) (vec4 0.0 0.0 0.0 0.0)
                  (* visible (- 1.0 skid)
                     (stamped-soil station d nil (max width 0.001) grain))))
         (hole (swizzle block :z))
         (ridge (swizzle block :w))
         (lip (/ (- (abs d) 0.064) (+ 0.017 width)))
         (wall (* (- 1.0 (smoothstep 0.0 1.0 (abs lip)))
                  (if (< lip 0.30) 0.31 -0.16)
                  (if (< d 0.0) -1.0 1.0)))
         (tone (+ (* churn (+ 0.235 (* 0.19 skid) (* 0.10 grain)))
                  (* 0.46 hole) (* -0.11 ridge))))
    (vec4 (swizzle block :x) (+ wall (swizzle block :y)) tone churn)))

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
                     (let* ((i (+ (uint (swizzle span :x)) (* k (uint 2))))
                            (a (buffer-element contacts i))
                            (b (buffer-element contacts (+ i (uint 1))))
                            (d (- p (swizzle a :xy)))
                            (axis (swizzle a :zw))
                            (s (clamp (dot d axis) 0.0 (swizzle b :x)))
                            (delta (- d (* s axis)))
                            (side (- (* (swizzle d :y) (swizzle axis :x))
                                     (* (swizzle d :x) (swizzle axis :y))))
                            (gap (- (sqrt (dot delta delta)) (swizzle b :z))))
                       (if (< gap (swizzle best :x))
                           (vec4 gap (float i) s side) best))))
              (clear (swizzle hit :x)))
         (only-where (< clear 0.079) away
           (let* ((i (uint (swizzle hit :y)))
                  (axis (swizzle (buffer-element contacts i) :zw))
                  (left (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
                  (b (buffer-element contacts
                       (if (> i (uint 0)) (+ i (uint 1)) (uint 0))))
                  (depth (rolled-soil (+ (swizzle hit :z) (swizzle b :y))
                                      (swizzle hit :w) (swizzle b :z)
                                      (swizzle b :w) ,pixel ,grain))
                  (cover (* ,held (- 1.0 (smoothstep 0.0 0.078 clear))
                            (- 1.0 (smoothstep 324.0 576.0 radius2))
                            (- 1.0 (smoothstep 0.03 0.14 ,pixel)))))
             (* cover (vec4 (+ (* axis (swizzle depth :x))
                               (* left (swizzle depth :y)))
                            (swizzle depth :zw)))))))))
