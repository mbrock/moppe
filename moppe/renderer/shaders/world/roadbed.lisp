;;; The bed of an unsealed road, as its traffic and its woods leave it.
;;;
;;; Two ruts lie below the old surface with the gravel they displaced
;;; heaped along both sides. Frost and rain make lumps and potholes.
;;; Turf survives between the wheels where the road is quiet, and creeps
;;; in from both verges as a mat with a broken earth face.
;;;
;;; How much of each there is depends on the land. Every survey segment
;;; carries LAND, terrain::BedGround at its two ends: damp and peat,
;;; stone, the upkeep its traffic pays for, and lime. A wet hollow is cut
;;; deep and holds water, till refuses the wheels and leaves boulders,
;;; heath sand drifts, and a busy road is graded flat to its edges.
;;;
;;; Everything that touches the road reads this one shape: the mesh, the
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
  (lime :float))     ; and limestone

;;; One where there is room for a single pair of wheels, zero where two
;;; carts can meet.
(define-shader-function bed-narrow (half-width)
  (- 1.0 (smoothstep 2.0 2.8 half-width)))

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

;;; Metres from the middle of the nearest wheel path.
(define-shader-function wheel-offset (along across half-width)
  (abs (- (abs (- across (wheel-drift along)))
          (mix 0.95 0.78 (bed-narrow half-width)))))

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

(define-shader-function roadbed-at (along across half-width shoulder land)
  (let* ((x (- across (wheel-drift along)))
         (is-track (bed-narrow half-width))
         ;; The survey changes over a field cell. Real ground changes
         ;; within it, and a grader stops where its driver turns.
         (damp (clamp (+ (swizzle land :x)
                         (* 0.42 (- (bed-wander (* 0.019 along) (uint 57)) 0.5)))
                      0.0 1.0))
         (stone (clamp (+ (swizzle land :y)
                          (* 0.46 (- (bed-wander (* 0.027 along) (uint 58))
                                     0.5)))
                       0.0 1.0))
         (graded (* (- 1.0 (* 0.5 is-track))
                    (smoothstep 0.66 0.97
                      (+ (swizzle land :z)
                         (* 0.40 (- (bed-wander (* 0.007 along) (uint 59))
                                    0.5))))))
         (wheel (mix 0.95 0.78 is-track))
         (clod (- (bed-noise (vec2 (* 2.3 along) (* 2.9 across)) (uint 44))
                  0.5))
         (crumb (- (bed-noise (vec2 (* 5.3 along) (* 6.1 across)) (uint 55))
                   0.5))
         (crust (- (bed-noise (vec2 (* 12.0 along) (* 13.0 across)) (uint 56))
                   0.5))
         ;; The walls of a rut slump and break unevenly.
         (d (+ (abs (- (abs x) wheel)) (* 0.09 clod) (* 0.09 crumb)
               (* 0.05 crust)))
         ;; Each wheel path deepens and fades over some eight metres.
         (wear (bed-wander (* 0.13 along)
                           (if (< x 0.0) (uint 41) (uint 42))))
         (give (* (+ 0.62 (* 1.45 damp)) (- 1.0 (* 0.62 stone))
                  (- 1.0 (* 0.74 graded))))
         (depth (min 0.21 (* (mix 0.115 0.098 is-track) give
                             (+ 0.18 (* 0.95 wear)))))
         (trough (- 1.0 (smoothstep (+ 0.10 (* 0.06 damp))
                                    (+ 0.28 (* 0.09 damp)) d)))
         (berm (bed-heap (/ (- d 0.45) 0.21)))
         (broad (- (bed-noise (vec2 (* 0.61 along) (* 0.97 across)) (uint 43))
                   0.5))
         (rough (* (+ 0.72 (* 0.80 stone)) (- 1.0 (* 0.55 graded))))
         (lumps (* rough
                   (+ (* 0.044 broad) (* 0.026 clod) (* 0.017 crumb))
                   (- 1.0 (* 0.65 trough))))
         (crumbs (* 0.011 crust (- 1.0 (* 0.4 trough))))
         (hole (bed-pothole along x wheel (+ 0.14 (* 0.66 damp))))
         ;; Turf finds little to hold on a rock.
         (barren (* (smoothstep 0.62 1.0 stone) (- 1.0 damp)))
         ;; V is how far this point lies beyond the edge of the turf.
         (left (< across 0.0))
         (creep (bed-wander (* 0.17 along) (if left (uint 49) (uint 50))))
         (ragged (- (bed-noise (vec2 (* 1.25 along) (* 1.7 across)) (uint 51))
                    0.5))
         (v (+ (- (abs across) half-width)
               (* (mix 0.30 0.0 is-track) (- 1.0 (* 0.8 graded)))
               (* (mix 0.62 0.25 is-track) creep (- 1.0 (* 0.75 graded)))
               (* 0.46 ragged) (* 0.13 crumb) (* -0.48 barren)))
         (mat (+ 0.055 (* 0.075 (bed-wander (* 0.41 along)
                                 (if left (uint 52) (uint 53))))))
         (turf (smoothstep -0.045 0.085 v))
         (windrow (* (bed-heap (/ (+ v 0.36) 0.30))
                     (+ 0.022 (* 0.026 clod) (* 0.030 graded))))
         ;; Grass keeps the middle of the quiet stretches.
         (quiet (smoothstep 0.36 0.62
                            (+ (bed-wander (* 0.043 along) (uint 54))
                               (* 0.17 is-track)
                               (* 0.60 (- 0.72 (swizzle land :z)))
                               (* -0.80 graded) (* -0.40 barren))))
         (median (* (smoothstep 0.22 0.52 (+ (* 0.80 quiet) (* 0.62 ragged)))
                    (- 1.0 (smoothstep -0.06 0.09
                             (- (abs x) (+ 0.37 (* 0.26 ragged)))))))
         (apron (- 1.0 (smoothstep 0.0 (max shoulder 0.01)
                                   (- (abs across) half-width))))
         (layer (mix 0.030 0.015 is-track))
         (heaps (+ (* 0.30 depth berm) (* 0.036 median)))
         (hollows (+ (* depth trough) hole)))
    (make-roadbed
     :height (- (+ (* apron (+ layer (* mat turf) windrow lumps crumbs)) heaps)
                hollows)
     :rut trough
     :sod (max turf median)
     :face (- 1.0 (smoothstep 0.02 0.115 (abs (- v 0.005))))
     :loose (clamp (+ (* 0.75 berm)
                      (bed-heap (/ (+ v 0.36) 0.42))
                      (* 0.55 (- 1.0 (smoothstep 0.10 0.50 (abs x)))))
                   0.0 1.0)
     :low (* 10.0 hollows)
     :edge v :damp damp :stone stone :graded graded
     :lime (swizzle land :w))))

;;; The bed where TEST holds, bare level ground elsewhere.
(define-shader-abstraction roadbed-where (test along across half shoulder ground)
  `(counted-fold (once (if ,test (uint 1) (uint 0)) unused
                   (make-roadbed :height 0.0 :rut 0.0 :sod 0.0 :face 0.0
                                 :loose 0.0 :low 0.0 :edge 0.0
                                 :damp 0.0 :stone 0.0 :graded 0.0
                                 :lime 0.0))
     (roadbed-at ,along ,across ,half ,shoulder ,ground)))

(define-shader-function roadbed-level (along across half-width shoulder land)
  (roadbed-height (roadbed-at along across half-width shoulder land)))

;;; The grade along the road and across it, over the width of a texel.
;;; An odometer of 100 km counts in centimetres, so step the station by
;;; exact binary fractions.
(define-shader-function roadbed-grade (along across half-width shoulder
                                       land width)
  (let* ((w (max width 0.03))
         (stride (if (< w 0.0625) 0.0625 w)))
    (counted-fold (tap (uint 4) grade (vec2 0.0 0.0))
      (let* ((side (if (= (mod tap (uint 2)) (uint 0)) 1.0 -1.0))
             (axis (if (< tap (uint 2)) (vec2 side 0.0) (vec2 0.0 side)))
             (h (roadbed-level (+ along (* stride (swizzle axis :x)))
                               (+ across (* w (swizzle axis :y)))
                               half-width shoulder land)))
        (+ grade (* axis (/ (vec2 h h) (* 2.0 (vec2 stride w)))))))))

;;; Rain runs to the lowest places first: the deep ends of the ruts and
;;; the potholes. The nearest to one are the last to dry.
(define-shader-function roadbed-basin (along across bed)
  (let* ((stretch (mist-noise2 (vec2 (* 0.19 along) (* 0.31 across))))
         (shape (mist-noise2 (vec2 (* 0.83 along) (+ 17.0 (* 1.45 across))))))
    (* (- 1.0 (roadbed-sod bed))
       (clamp (+ (* 0.47 (min 1.3 (roadbed-low bed))) (* 0.30 stretch)
                 (* 0.15 shape) (* 0.40 (- (roadbed-damp bed) 0.42)))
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
         (dry (clamp (+ 0.10 (* 0.55 fleck) (* 0.34 loose)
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
         (near (mix lane grass sod))
         (mean (mix (* soil (vec3 0.525 0.455 0.360) (mix 0.94 1.04 fleck)
                       (- 1.0 (* 0.16 rut)))
                    grass (roadbed-sod bed))))
    (mix near mean far)))

;;; Chips thrown out by the wheels, few in the fines they packed.
(define-shader-function roadbed-grit (bed)
  (* (- 1.0 (roadbed-sod bed))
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
