;;; The bed of an unsealed way, as its traffic and its woods leave it.
;;;
;;; Two ruts lie below the old surface with the gravel they displaced
;;; heaped along both sides. As the way narrows the ruts draw together
;;; into the one hollow of a walk. Frost and rain make lumps and
;;; potholes. Turf survives between the wheels where the road is quiet,
;;; and creeps in from both verges as a mat with a broken earth face.
;;;
;;; How much of each there is depends on the land. Every survey segment
;;; carries terrain::BedGround at its two ends. LAND is damp and peat,
;;; stone, the upkeep its traffic pays for, and lime. COVER is bedrock
;;; and the trees around. A wet hollow is cut deep and holds water, till
;;; refuses the wheels and leaves boulders, heath sand drifts, roots
;;; cross under trees, nothing wears a groove in bare rock, and a busy
;;; road is graded flat to its edges.
;;;
;;; Everything that touches the way reads this one shape: the mesh, the
;;; material, the puddles, the grass and stones, and the wheels, through
;;; moppe/terrain/roadbed.cc. Keep the two in step, number for number.
;;; The noise hashes integers so both arrive at the same millimetre.

(define-shader-struct roadbed
  (height :float)    ; metres above the formation
  (rut :float)       ; one on the floor of a wheel path
  (sod :float)       ; cover of living turf
  (face :float)      ; bare broken edge of that turf
  (loose :float)     ; share of thrown-up stone
  (low :float)       ; depth below the old surface, over 10 cm
  (edge :float)      ; metres beyond the edge of the turf
  (damp :float)      ; the ground here: damp and peat,
  (stone :float)     ; stone, from fines to boulders,
  (graded :float)    ; how lately a blade passed,
  (lime :float)      ; limestone,
  (slab :float)      ; bare bedrock,
  (root :float)      ; a tree root,
  (knot :float)      ; the metres of height that root adds,
  (litter :float)    ; needles and leaf mould under the trees,
  (native :float))   ; and soil never covered with gravel

;;; One where there is room for a single pair of wheels, zero where two
;;; carts can meet.
(define-shader-function bed-narrow (half-width)
  (- 1.0 (smoothstep 2.0 2.8 half-width)))

;;; One where only feet and single wheels fit.
(define-shader-function bed-foot (half-width)
  (- 1.0 (smoothstep 0.95 1.65 half-width)))

(define-shader-function bed-word (word)
  (/ (vec4 (float (logand word (uint 255)))
           (float (logand (shift-right word (uint 8)) (uint 255)))
           (float (logand (shift-right word (uint 16)) (uint 255)))
           (float (shift-right word (uint 24))))
     255.0))

;;; Both wheels drift together. Use the same offset for the road mesh,
;;; its shading normal, wear, and the places where the grass recovers.
(define-shader-function wheel-drift (along)
  (+ (* 0.13 (sin (* along 0.11))) (* 0.058 (sin (+ 1.7 (* along 0.27))))))

;;; A walk, edges and all, wanders a little more.
(define-shader-function bed-drift (along half-width)
  (* (wheel-drift along) (+ 1.0 (* 0.35 (bed-foot half-width)))))

;;; Metres from the middle of the nearest wheel path.
(define-shader-function wheel-offset (along across half-width)
  (abs (- (abs (- across (bed-drift along half-width)))
          (* (mix 0.95 0.78 (bed-narrow half-width))
             (- 1.0 (bed-foot half-width))))))

(define-shader-function bed-random (cell lane)
  (plant-hash (cell-identity cell) lane))

(define-shader-function bed-noise (p lane)
  (let* ((i (floor p))
         (f (fract p))
         (u (* f f f (+ (* f (- (* f 6.0) (vec2 15.0 15.0)))
                        (vec2 10.0 10.0)))))
    (mix (mix (bed-random i lane) (bed-random (+ i (vec2 1.0 0.0)) lane)
              (swizzle u :x))
         (mix (bed-random (+ i (vec2 0.0 1.0)) lane)
              (bed-random (+ i (vec2 1.0 1.0)) lane) (swizzle u :x))
         (swizzle u :y))))

(define-shader-function bed-wander (x lane)
  (let* ((i (floor x))
         (f (fract x))
         (u (* f f (- 3.0 (* 2.0 f)))))
    (mix (bed-random (vec2 i 0.0) lane)
         (bed-random (vec2 (+ i 1.0) 0.0) lane) u)))

;;; A round-shouldered heap of height one and half-width one.
(define-shader-function bed-heap (u)
  (let* ((b (max 0.0 (- 1.0 (* u u)))))
    (* b b)))

;;; One pothole at most every 3.2 m, near a wheel path. It stays inside
;;; its own cell, so a single one needs asking.
(define-shader-function bed-pothole (along x wheel chance)
  (let* ((cell (floor (* along 0.3125)))
         (id (vec2 cell 0.0))
         (reach (+ 0.24 (* 0.30 (bed-random id (uint 46)))))
         (on (- along (+ (* 3.2 cell) 0.6
                         (* 2.0 (bed-random id (uint 47))))))
         (which (bed-random id (uint 48)))
         (side (if (< which 0.5) -1.0 1.0))
         (off (- x (* side (+ wheel -0.10 (* 0.30 (fract (* 2.0 which)))))))
         (u (/ on reach))
         (v (/ off (* 0.76 reach))))
    (* (step (bed-random id (uint 45)) chance)
       (+ 0.030 (* 0.10 (- reach 0.24)))
       (- 1.0 (smoothstep 0.22 1.0 (+ (* u u) (* v v)))))))

;;; A tree root across the way, at most PACE of them a metre in each lane.
;;; It is thick on the side of its tree and dives under at the other.
;;; X is its cover, Y how far its back stands up, Z the cover that does.
;;; The thin end lies flush with the soil.
(define-shader-function bed-root (along x half chance pace lane)
  (let* ((turn (* pace along))
         (id (vec2 (floor turn) 0.0))
         (rows (vec2 0.0 1.0)))
    (only-where (<= (bed-random id lane) chance) (vec3 0.0 0.0 0.0)
      (let* ((part (fract turn))
             (on (- (/ (- part 0.32 (* 0.36 (bed-random (+ id rows) lane))) pace)
                    (* 1.7 (- (bed-random (+ id (* 2.0 rows)) lane) 0.5) x)
                    (* 0.30 (- (bed-wander
                                 (+ (* 1.7 x)
                                    (* 31.0 (bed-random (+ id (* 3.0 rows))
                                                        lane)))
                                 lane)
                               0.5))))
             (rim (min part (- 1.0 part)))
             (from (if (< (bed-random (+ id (* 4.0 rows)) lane) 0.5)
                       (- 0.0 x) x))
             (thick (bed-random (+ id (* 5.0 rows)) lane))
             (girth (* (+ 0.022 (* 0.038 thick thick))
                       (- 1.0 (* 0.7 (smoothstep (* -0.5 half) (* 1.1 half)
                                                 from)))))
             (cover (* (bed-heap (/ on (* 2.1 girth)))
                 (smoothstep 0.0 0.16 rim)
                 (- 1.0 (smoothstep 1.3 1.8 (abs x))))))
        (vec3 cover (* 1.1 girth)
              (* cover (smoothstep 0.012 0.036 girth)))))))

(define-shader-function roadbed-at (along across half-width shoulder land cover)
  (let* ((x (- across (bed-drift along half-width)))
         (is-track (bed-narrow half-width))
         (on-foot (bed-foot half-width))
         (lateral (mix across x on-foot))
         ;; The survey changes over a field cell. Real ground changes
         ;; within it, and a grader stops where its driver turns.
         (damp (clamp (+ (swizzle land :x)
                         (* 0.42 (- (bed-wander (* 0.019 along) (uint 57)) 0.5)))
                      0.0 1.0))
         (stone (clamp (+ (swizzle land :y)
                          (* 0.46 (- (bed-wander (* 0.027 along) (uint 58))
                                     0.5)))
                       0.0 1.0))
         (graded (* (- 1.0 (* 0.5 is-track)) (- 1.0 (* 0.5 on-foot))
                    (smoothstep 0.66 0.97
                      (+ (swizzle land :z)
                         (* 0.40 (- (bed-wander (* 0.007 along) (uint 59))
                                    0.5))))))
         (wheel (* (mix 0.95 0.78 is-track) (- 1.0 on-foot)))
         (clod (- (bed-noise (vec2 (* 2.3 along) (* 2.9 across)) (uint 44))
                  0.5))
         (crumb (- (bed-noise (vec2 (* 5.3 along) (* 6.1 across)) (uint 55))
                   0.5))
         (crust (- (bed-noise (vec2 (* 12.0 along) (* 13.0 across)) (uint 56))
                   0.5))
         (broad (- (bed-noise (vec2 (* 0.61 along) (* 0.97 across)) (uint 43))
                   0.5))
         ;; Bedrock breaks through a thin bed. The gravel of a proper
         ;; road buries most of it.
         (rock (* (swizzle cover :x) (mix (mix 0.50 0.57 is-track) 1.0 on-foot)
                  (- 1.0 (* 0.6 graded))))
         (slab (smoothstep 0.48 0.62
                           (+ rock (* 0.70 broad) (* 0.22 clod))))
         ;; Dry sand never packs. Every step digs it out.
         (sandy (* (- 1.0 damp) (- 1.0 (smoothstep 0.14 0.42 stone))))
         ;; The walls of a rut slump and break unevenly.
         (d (+ (abs (- (abs x) wheel)) (* 0.09 clod) (* 0.09 crumb)
               (* 0.05 crust)))
         ;; Each wheel path deepens and fades over some eight metres.
         ;; The two ruts wear on their own. A walk has only one hollow.
         (wear (mix (bed-wander (* 0.13 along)
                                (if (< x 0.0) (uint 41) (uint 42)))
                    (bed-wander (* 0.13 along) (uint 41)) on-foot))
         (give (* (+ 0.62 (* 1.45 damp) (* 0.55 sandy))
                  (- 1.0 (* 0.62 stone))
                  (- 1.0 (* 0.74 graded)) (- 1.0 (* 0.94 slab))))
         (depth (min (mix 0.21 0.16 on-foot)
                     (* (mix (mix 0.115 0.098 is-track) 0.088 on-foot) give
                        (+ (mix 0.18 0.06 on-foot) (* 0.95 wear)))))
         (trough (- 1.0 (smoothstep
                          (mix (+ 0.10 (* 0.06 damp))
                               (* half-width (+ 0.24 (* 0.10 damp))) on-foot)
                          (mix (+ 0.28 (* 0.09 damp))
                               (* half-width (+ 0.74 (* 0.14 damp))) on-foot)
                          d)))
         (berm (bed-heap (/ (- d (mix 0.45 (* 0.98 half-width) on-foot))
                            (mix 0.21 (* 0.28 half-width) on-foot))))
         (rough (* (+ 0.72 (* 0.80 stone)) (- 1.0 (* 0.55 graded))
                   (- 1.0 (* 0.25 on-foot)) (- 1.0 (* 0.7 slab))))
         (lumps (+ (* rough
                      (+ (* 0.044 broad) (* 0.026 clod) (* 0.017 crumb))
                      (- 1.0 (* 0.65 trough)))
                   (* slab (+ (* 0.050 broad) (* 0.010 crumb)))))
         (crumbs (* 0.011 crust (- 1.0 (* 0.4 trough)) (- 1.0 (* 0.6 slab))))
         (hole (* (- 1.0 (* 0.45 on-foot)) (- 1.0 slab)
                  (bed-pothole along x wheel (+ 0.14 (* 0.66 damp)))))
         ;; Turf finds little to hold on a rock.
         (barren (* (smoothstep 0.62 1.0 stone) (- 1.0 damp)))
         ;; People step round a wet place, and the way grows wider there.
         (skirt (* 0.34 on-foot half-width (smoothstep 0.50 0.95 damp)))
         ;; V is how far this point lies beyond the edge of the turf.
         (left (< across 0.0))
         (creep (mix (bed-wander (* 0.17 along) (uint 49))
                     (bed-wander (* 0.17 along) (uint 50))
                     (smoothstep -0.3 0.3 across)))
         (ragged (- (bed-noise (vec2 (* 1.25 along) (* 1.7 across)) (uint 51))
                    0.5))
         (v (+ (- (abs lateral) half-width skirt)
               (* (mix 0.30 0.0 is-track) (- 1.0 (* 0.8 graded)))
               (* (mix (mix 0.62 0.25 is-track) 0.12 on-foot) creep
                  (- 1.0 (* 0.75 graded)))
               (* (mix 0.46 0.28 on-foot) ragged) (* 0.13 crumb)
               (* (mix -0.48 -0.20 on-foot) barren)))
         (mat (* (- 1.0 (* 0.4 on-foot))
                 (+ 0.055 (* 0.075 (bed-wander (* 0.41 along)
                                     (if left (uint 52) (uint 53)))))))
         (turf (* (- 1.0 slab) (smoothstep -0.045 0.085 v)))
         (windrow (* (bed-heap (/ (+ v 0.36) 0.30)) (- 1.0 (* 0.75 on-foot))
                     (+ 0.022 (* 0.026 clod) (* 0.030 graded))))
         ;; Grass keeps the middle of the quiet stretches.
         (quiet (smoothstep 0.36 0.62
                            (+ (bed-wander (* 0.043 along) (uint 54))
                               (* 0.17 is-track)
                               (* 0.60 (- 0.72 (swizzle land :z)))
                               (* -0.80 graded) (* -0.40 barren))))
         (median (* (smoothstep 0.22 0.52 (+ (* 0.80 quiet) (* 0.62 ragged)))
                    (- 1.0 on-foot) (- 1.0 slab)
                    (- 1.0 (smoothstep -0.06 0.09
                             (- (abs x) (+ 0.37 (* 0.26 ragged)))))))
         ;; Tussocks stand in the mire, and one steps from one to the
         ;; next.
         (tussock (* on-foot (- 1.0 slab) (smoothstep 0.45 0.85 damp)
                     (smoothstep 0.13 0.56
                       (+ (* 0.55 broad) clod (* 0.30 crumb)
                          (* 0.10 crust)))))
         (stool (* tussock (+ 0.060 (* 1.05 depth trough))))
         (apron (- 1.0 (smoothstep 0.0 (max shoulder 0.01)
                                   (- (abs across) half-width))))
         (layer (* (mix 0.030 0.015 is-track) (- 1.0 on-foot)))
         ;; The soil goes and the roots stay where they were.
         (woods (* (swizzle cover :y)
                   (mix (* 0.42 is-track) 0.95 on-foot)
                   (- 1.0 (* 0.8 graded))
                   (+ 0.25 (* 0.85 (bed-wander (* 0.11 along) (uint 63))))))
         (root-a (bed-root along x half-width woods 0.625 (uint 61)))
         (root-b (bed-root along x half-width woods 0.43 (uint 62)))
         (stand (* 0.45 depth trough))
         (roots (* (- 1.0 slab)
                   (max (* (swizzle root-a :z) (+ (swizzle root-a :y) stand))
                        (* (swizzle root-b :z) (+ (swizzle root-b :y) stand)))))
         (bark (* (- 1.0 slab)
                  (max (swizzle root-a :x) (swizzle root-b :x))))
         (heaps (+ (* (mix 0.30 0.16 on-foot) depth berm) (* 0.036 median)
                   stool roots))
         (hollows (+ (* depth trough) hole)))
    (make-roadbed
     :height (- (+ (* apron (+ layer (* mat turf) windrow lumps crumbs)) heaps)
                hollows)
     :rut trough
     :sod (* (max (max turf median) (smoothstep 0.22 0.55 tussock)) (- 1.0 (* 0.8 (smoothstep 0.2 0.5 bark))))
     :face (* (- 1.0 slab)
              (- 1.0 (smoothstep 0.02 0.115 (abs (- v 0.005)))))
     :loose (* (- 1.0 (* 0.75 slab)) (- 1.0 (* 0.5 on-foot (- 1.0 stone)))
               (clamp (+ (* 0.75 berm)
                         (bed-heap (/ (+ v 0.36) 0.42))
                         (* 0.55 (- 1.0 on-foot)
                            (- 1.0 (smoothstep 0.10 0.50 (abs x)))))
                      0.0 1.0))
     :low (* 10.0 (max 0.0 (- hollows roots stool)))
     :edge (- v (* 1.5 slab)) :damp damp :stone stone :graded graded
     :lime (swizzle land :w)
     :slab slab :root bark :knot roots
     :litter (* (swizzle cover :y) (- 1.0 slab) (- 1.0 (* 0.75 trough)))
     :native on-foot)))

;;; The bed where TEST holds, bare level ground elsewhere.
(define-shader-abstraction roadbed-where (test along across half shoulder
                                         ground cover)
  `(counted-fold (once (if ,test (uint 1) (uint 0)) unused
                   (make-roadbed :height 0.0 :rut 0.0 :sod 0.0 :face 0.0
                                 :loose 0.0 :low 0.0 :edge 0.0
                                 :damp 0.0 :stone 0.0 :graded 0.0
                                 :lime 0.0 :slab 0.0 :root 0.0 :knot 0.0
                                 :litter 0.0 :native 0.0))
     (roadbed-at ,along ,across ,half ,shoulder ,ground ,cover)))

(define-shader-function roadbed-level (along across half-width shoulder land
                                       cover)
  (roadbed-height (roadbed-at along across half-width shoulder land cover)))

;;; The grade along the road and across it, over the width of a texel.
;;; An odometer of 100 km counts in centimetres, so step the station by
;;; exact binary fractions. HEIGHT is the bed's own at the point.
(define-shader-function roadbed-grade (height along across half-width
                                       shoulder land cover width)
  (let* ((w (max width 0.03))
         (stride (if (< w 0.0625) 0.0625 w)))
    (counted-fold (tap (uint 2) grade (vec2 0.0 0.0))
      (let* ((axis (if (< tap (uint 1)) (vec2 1.0 0.0) (vec2 0.0 1.0)))
             (h (roadbed-level (+ along (* stride (swizzle axis :x)))
                               (+ across (* w (swizzle axis :y)))
                               half-width shoulder land cover)))
        (+ grade (* axis (/ (- h height) (if (< tap (uint 1)) stride w))))))))

;;; Rain runs to the lowest places first: the deep ends of the ruts and
;;; the potholes. The nearest to one are the last to dry.
(define-shader-function roadbed-basin (along across bed)
  (let* ((stretch (mist-noise2 (vec2 (* 0.19 along) (* 0.31 across))))
         (shape (mist-noise2 (vec2 (* 0.83 along) (+ 17.0 (* 1.45 across))))))
    (* (- 1.0 (roadbed-sod bed)) (- 1.0 (* 0.94 (roadbed-slab bed)))
       (clamp (+ (* 0.47 (min 1.3 (roadbed-low bed))) (* 0.30 stretch)
                 (* 0.15 shape)
                 (* (mix 0.40 0.12 (roadbed-native bed))
                    (- (roadbed-damp bed) 0.42)))
              0.0 1.0))))

;;; Fines and damp settle on the floor of a rut. What the wheels threw
;;; out dries pale on the ridges with its stones showing. The broken
;;; side of the turf is dark humus. GROUND is the forest floor.
(define-shader-function roadbed-colour (bed ground micro fleck far)
  (let* ((grain (swizzle micro :x))
         (pebble (swizzle micro :w))
         (rut (roadbed-rut bed))
         (loose (roadbed-loose bed))
         ;; Rust-brown heath sand, grey till, bone-white limestone.
         (lime (roadbed-lime bed))
         (soil (mix (mix (vec3 1.09 0.99 0.84) (vec3 0.93 0.98 1.06)
                         (roadbed-stone bed))
                    (vec3 1.16 1.26 1.42) (* 0.8 lime)))
         (soil (* soil (- 1.06 (* 0.31 (smoothstep 0.35 0.95
                                         (roadbed-damp bed))))
                  ;; Wet peat loses its rust.
                  (mix (vec3 1.0 1.0 1.0) (vec3 0.93 1.02 1.16)
                       (roadbed-damp bed))
                  (mix 1.0 1.12 (roadbed-graded bed))))
         (stone (* (mix (vec3 0.35 0.305 0.255) (vec3 0.575 0.52 0.44)
                        (stone-tone pebble))
                   (mix (vec3 1.0 1.0 1.0) soil 0.5)))
         ;; Heath sand drains at once and dries evenly.
         (sand (* (roadbed-native bed)
                  (- 1.0 (smoothstep 0.05 0.35 (roadbed-damp bed)))
                  (- 1.0 (smoothstep 0.16 0.42 (roadbed-stone bed)))))
         (dry (clamp (+ 0.10 (* 0.28 sand) (* (mix 0.55 0.26 (roadbed-native bed)) fleck)
                        (* 0.13 (roadbed-native bed)) (* 0.34 loose)
                        (* 0.42 (- grain 0.5)) (* -0.22 (roadbed-low bed))
                        (* -0.35 (- (roadbed-damp bed) 0.4)))
                     0.0 1.0))
         (fines (* soil (mix (vec3 0.405 0.318 0.230) (vec3 0.635 0.535 0.410) dry)
                   (mix 0.74 1.24 grain)))
         (chips (* (mix (mix 0.20 0.50 loose) 0.07 rut) (stone-face pebble)))
         (bare (mix fines stone chips))
         (bare (* bare (- 1.0 (* 0.08 (min 1.0 (roadbed-low bed))))))
         (humus (* (vec3 0.255 0.190 0.135) (mix 0.72 1.25 grain)))
         (grass (mix ground (vec3 0.37 0.375 0.142) 0.30))
         (sod (smoothstep 0.30 0.62
                (+ (roadbed-sod bed) (* 0.34 (- grain 0.5))
                   (* 0.20 (- fleck 0.5)))))
         (lane (mix bare humus (* 0.88 (roadbed-face bed))))
         (plain (* soil (vec3 0.525 0.455 0.360) (mix 0.94 1.04 fleck)
                   (- 1.0 (* 0.16 rut))))
         (earth (mix lane plain far))
         ;; Nobody carried gravel to a footpath. It shows its own soil:
         ;; black peat, pale dry sand, or the brown of rotted needles.
         (native (roadbed-native bed))
         (peat (smoothstep 0.42 0.86 (- (roadbed-damp bed)
                                        (* 0.4 (roadbed-stone bed)))))
         (earth (* earth (mix (vec3 1.0 1.0 1.0) (vec3 0.56 0.51 0.50)
                              (* native peat))))
         (earth (* earth (mix (vec3 1.0 1.0 1.0) (vec3 1.19 1.15 1.07)
                              sand)))
         (mould (* (vec3 0.330 0.225 0.140) (mix 0.70 1.28 grain)
                   (mix 0.86 1.14 fleck)))
         (earth (mix earth mould
                     (* 0.80 (roadbed-litter bed) (mix 0.45 1.0 native)
                        (smoothstep (mix 0.24 0.04 native) (mix 0.66 1.0 native)
                          (+ (* 0.62 fleck) (* 0.30 grain)
                             (* 0.22 (roadbed-litter bed)))))))
         ;; The slab is the same rock as beside the way. Boots and tyres
         ;; only wear away the lichen and the thin moss where they go.
         ;; That pale line is all there is to follow. Feet keep to it
         ;; more closely than wheels, and rub it cleaner.
         (scour (* (mix (vec3 0.565 0.53 0.50) (vec3 0.66 0.62 0.575) native)
                   (mix 0.80 1.16 grain) (mix 0.90 1.08 fleck)))
         (rubbed (mix rut (smoothstep 0.06 0.62 rut) native))
         (stoneface (mix ground scour
                         (min 0.92 (* (mix 0.03 (mix 0.66 0.90 native) rubbed)
                                      (mix (mix 0.72 0.84 native) 1.12
                                           fleck)))))
         (earth (mix earth stoneface (roadbed-slab bed)))
         ;; The back of a root is rubbed smooth and pale.
         (root (roadbed-root bed))
         (bark (* (mix (vec3 0.300 0.225 0.170) (vec3 0.56 0.485 0.40)
                       (* (mix 0.45 1.0 rut) (smoothstep 0.45 0.98 root)))
                  (mix 0.80 1.16 grain)))
         ;; Wet mould gathers against both its sides.
         (earth (* earth (- 1.0 (* 0.55 (smoothstep 0.0 0.18 root)))))
         (earth (mix earth bark (smoothstep 0.16 0.40 root))))
    (mix earth grass (mix sod (roadbed-sod bed) far))))

;;; Chips thrown out by the wheels, few in the fines they packed.
(define-shader-function roadbed-grit (bed)
  (* (- 1.0 (roadbed-sod bed))
     (- 1.0 (* 0.86 (roadbed-slab bed)))
     (- 1.0 (smoothstep 0.2 0.5 (roadbed-root bed)))
     (- 1.0 (* 0.6 (roadbed-native bed)
               (smoothstep 0.4 0.9 (roadbed-damp bed))))
     (* (mix (mix 0.55 0.42 (roadbed-rut bed)) 0.95 (roadbed-loose bed))
        (mix 0.45 1.15 (roadbed-stone bed)))))

;;; A control vertex records its own height above the formation and how
;;; far that is this road's shape alone, in eighths. The vertices between
;;; four of them then replace the flat plane with the shape itself.
(define-shader-function pack-bed-relief (height share)
  (+ (* 2.0 (floor (+ 0.5 (* 8.0 (clamp share 0.0 1.0)))))
     0.5 (clamp height -0.45 0.45)))

(define-shader-function unpack-bed-relief (word)
  (let* ((share (floor (* 0.5 word))))
    (vec2 (- word (* 2.0 share) 0.5) (* 0.125 share))))
