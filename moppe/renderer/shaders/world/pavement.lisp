;;; An old paved lane's surface, in the road's own frame: ALONG and ACROSS
;;; metres.  Each feature's relief fades to its mean where a pixel
;;; (FOOTPRINT metres) is too wide to resolve it, and what it shaded then is
;;; left to the roughness: the potholes' and patches' walls, the edge where
;;; the asphalt breaks off onto the sand.  Cracks are lines box filtered to
;;; the pixel, so a crack far off thins to a faint tint, never a crawl.

(define-shader-struct asphalt
  (slope :vec2)                    ; rise per metre along and across
  (look :vec4)                     ; asphalt's share of the pixel (the rest
                                   ; is the sand edge), open crack, sealed
                                   ; crack, pothole
  (work :vec4)                     ; polish, repair, tyre distance, side
  (rough :float)                   ; roughness
  (grit :float))                   ; how rough its aggregate stands, 0..2

;;; How much of a feature FREQUENCY cycles a metre a pixel FOOTPRINT metres
;;; wide still resolves.
(define-shader-function resolved (frequency footprint)
  (- 1.0 (smoothstep 0.25 0.6 (* frequency footprint))))

;;; Noise for cracks: value noise at FREQ cycles a metre (along, across),
;;; roughened by two finer octaves so its isolines wander and jag as
;;; cracks do; (value, gradient per metre).  The finer octaves give way to
;;; their mean where a pixel would not resolve them.
(define-shader-function crack-noise (on freq offset footprint)
  (let* ((a (value-noise-gradient (+ (* on freq) offset)))
         (f2 (* freq 2.7))
         (f3 (* freq 7.3))
         (w2 (* 0.35 (resolved (swizzle f2 :y) footprint)))
         (w3 (* 0.16 (resolved (swizzle f3 :y) footprint)))
         (b (value-noise-gradient (+ (* on f2) (vec2 4.1 1.9) offset)))
         (c (value-noise-gradient (+ (* on f3) (vec2 9.7 6.3) offset))))
    (+ (vec3 (swizzle a :x) (* (swizzle a :yz) freq))
       (* w2 (vec3 (- (swizzle b :x) 0.5) (* (swizzle b :yz) f2)))
       (* w3 (vec3 (- (swizzle c :x) 0.5) (* (swizzle c :yz) f3))))))

;;; A crack along the isoline 0.5 of noise N (value, gradient per metre),
;;; HALF metres either side, filtered to FOOTPRINT.
(define-shader-function crack-line (n half footprint)
  (road-cover (/ (abs (- (swizzle n :x) 0.5))
                 (max (sqrt (dot (swizzle n :yz) (swizzle n :yz))) 0.001))
              half (* 0.5 footprint)))

;;; The slope of SMOOTHSTEP (LOW, HIGH, N) for noise N (value, gradient).
(define-shader-function step-slope (n low high)
  (let* ((k (clamp (/ (- (swizzle n :x) low) (- high low)) 0.0 1.0)))
    (* (/ (* 6.0 k (- 1.0 k)) (- high low)) (swizzle n :yz))))

;;; A joint opens along a construction line. Once the tip catches
;;; the edge of a chip it follows a different course for a few cm.
;;; X is the signed gap, Y the half-opening and Z the surviving run.
;;; Keep it in the road frame. A crossing road has its own joints.
(define-shader-function road-split (along across half-width old half footprint)
  (let* ((d (abs across))
         (edge (- d (- half-width 0.456)))
         (centre (< d 0.18))
         (gap (if centre across edge))
         (reach (+ 0.113 half (* 0.5 footprint))))
    (only-where (and (< (abs gap) reach) (or centre (> old 0.0)))
        (vec3 1.0 0.001 0.0)
      (let* ((k (if centre 2.2 (if (< across 0.0) 4.7 5.5)))
             (bow (- (value-noise (vec2 (* 0.351 along) k)) 0.5))
             (n (- (value-noise (vec2 (* 2.21 along) k)) 0.5))
             (chip (- (value-noise (vec2 (* 13.5 along) k)) 0.5))
             (age (value-noise (vec2 (* along 0.206) (+ k 1.37))))
             (end (if centre (smoothstep 0.63 0.79 age)
                      (* old (smoothstep 0.205 0.55 (+ age (* n 0.33))))))
             (shift (+ (* 0.155 bow) (* 0.041 n)
                       (* 0.016 chip (resolved 13.5 footprint))))
             (width (* half (+ 0.84 (* 0.74 chip) (* 0.50 n)))))
        (vec3 (- gap shift) width end)))))

;;; A transverse break can stop at the construction joint. Successive
;;; slabs vary in length and the ends veer around the harder aggregate.
;;; Use the same short station as the centre dashes so a crack a few mm
;;; wide still resolves after hundreds of kilometres.
(define-shader-function slab-break (along across station half pixel)
  (let* ((k (floor (/ along 4.5)))
         (step (- (* 4.5 (fract (/ station 4.5))) 2.25))
         (seed (value-noise (vec2 k 14.0)))
         (dist (- step (* 2.67 (- seed 0.5)))))
    (only-where (< (abs dist) (+ 0.69 pixel)) 0.0
      (let* ((n (value-noise (vec2 k (* across 2.45))))
             (tip (value-noise (vec2 (* 0.18 across) k)))
             (jag (value-noise (vec2 k (* across 16.0))))
             (angle (* (- seed 0.5) 0.8 (clamp (* 0.32 across) -1.0 1.0)))
             (shift (+ angle (* 0.21 (- n 0.5))
                       (* 0.041 (- jag 0.5) (resolved 16.0 pixel))))
             (open (smoothstep 0.31 0.57 (+ tip (* 0.23 (- n 0.5)))))
             (width (* half (+ 0.65 (* 0.63 jag)))))
        (* open (road-cover (- dist shift) width (* 0.5 pixel)))))))

;;; Mirror paved_lane_offset and paved_flow in terrain/. Both tyres
;;; wander together. Below 5.7 metres, traffic shares the centre lane.
;;; Return distance from the tyre's midline and which wheel it is.
(define-shader-function paved-wheel (along across half-width)
  (let* ((lane (if (< half-width 2.85) 0.0 (min 2.1 (* 0.55 half-width))))
         (d (- (if (> lane 0.0) (abs across) across) lane)))
    (only-where (and (>= half-width 1.32) (< (abs (- (abs d) 0.76)) 0.55))
        (vec2 1.0 0.0)
      (let* ((drift (+ (* 0.083 (sin (* along 0.131)))
                       (* 0.055 (sin (+ 1.37 (* along 0.236))))))
             (at (- d drift)))
        (vec2 (- (abs at) 0.76) (if (< at 0.0) -1.0 1.0))))))

;;; On the shared crown the wheels still burnish the exposed stone.
;;; Offset both tracks from a turn tangent to the two outgoing rays.
;;; The centre C on their bisector stands one radius from both lines.
;;; Beyond either tangent point follow that straight lane. This signed
;;; distance and its first derivative agree there.
(define-shader-function turn-distance (p u v radius sine)
  (let* ((c (* (+ u v) (/ radius sine)))
         (q (- p c))
         (ahead (max 0.0 (max (dot q u) (dot q v)))))
    (- radius (sqrt (max 0.0 (- (dot q q) (* ahead ahead)))))))

(define-shader-function axle-pass (dist lane)
  (let* ((d (abs (- (abs (- (abs dist) lane)) 0.76))))
    (- 1.0 (smoothstep 0.045 0.54 d))))

(define-shader-function apron-polish (p axis half arm paved)
  (let* ((lane (if (< half 2.85) 0.0 (min 2.1 (* 0.55 half))))
         (cosine (dot axis arm))
         (sine (sqrt (max 0.01 (- 1.0 (* cosine cosine)))))
         (across (- (* (swizzle axis :x) (swizzle p :y))
                    (* (swizzle axis :y) (swizzle p :x))))
         (main (* 0.63 (axle-pass across lane)))
         (turn (only-where (and paved (> sine 0.28)) 0.0
                 (let* ((radius (max 5.2 (* 1.74 half)))
                        (a (turn-distance p axis arm radius sine))
                        (b (turn-distance p (* -1.0 axis) arm radius sine)))
                   (* 0.36 (max (axle-pass a lane) (axle-pass b lane))
                      (smoothstep 0.28 0.55 sine))))))
    (max main turn)))

;;; A quartic hollow and twice as broad a swell carry the same
;;; volume. Return height, transverse slope and rut depth in metres.
(define-shader-function paved-flow (along across wheel)
  (let* ((u (/ (swizzle wheel :x) 0.145)))
    (only-where (< (abs u) 2.0) (vec3 0.0 0.0 0.0)
      (let* ((side (if (< across 0.0) -1.0 1.0))
             (depth (+ 0.0042 (* 0.0021 (sin (+ (* along 0.405) (* 0.73 side))))
                        (* 0.0013 (sin (+ (* along 1.31)
                                          (* 1.74 (swizzle wheel :y)))))))
             (h (max 0.0 (- 1.0 (* u u))))
             (b (- 1.0 (* 0.25 u u))))
        (* depth (vec3 (- (* b b) (* 2.0 h h))
                       (/ (* u (- (* 8.0 h) b)) 0.145) 1.0))))))

(define-shader-function paved-lane (along across half-width)
  (let* ((wheel (paved-wheel along across half-width))
         (flow (paved-flow along across wheel))
         (out (if (< half-width 2.85) 1.0 (swizzle wheel :y))))
    (vec2 (+ 0.145 (swizzle flow :x)) (* out (swizzle flow :y)))))

;;; Compare the stone here to the spill point on the lower ridge,
;;; 138 mm from the tyre centre and 0.58 times the rut depth above
;;; grade. Account for camber and let water escape down steep runs.
;;; Short stretches where the rut is shallow drain to the verge.
(define-shader-function paved-basin
    (along across half-width work crown grade grain)
  (let* ((wheel (swizzle work :zw))
         (flow (paved-flow along across wheel))
         (out (if (< half-width 2.85) 1.0 (swizzle wheel :y)))
         (spill (- (* 0.58 (swizzle flow :z))
                   (* crown (- 0.138 (* out (swizzle wheel :x))))))
         (head (- spill (swizzle flow :x) (* 0.103 (abs grade)) grain)))
    (* (smoothstep 0.00006 0.0038 head)
       (- 1.0 (swizzle work :y))
       (- 1.0 (smoothstep 0.085 0.137 (abs (swizzle wheel :x)))))))

;;; The sawcut is gradually lost as chips come off the edge. Restrict
;;; the horizontal shift to 33 mm so the broken face remains inside
;;; the 110 mm wide survey bevel, including the last two centimetres
;;; of taper on either side. Use the same break in shade and relief.
(define-shader-function wearing-edge (along across)
  (let* ((a (value-noise (vec2 (* 0.81 along) (* 0.71 across))))
         (b (value-noise (vec2 (* 4.93 along) (* 0.38 across))))
         (c (value-noise (vec2 (* 16.8 along) (* 0.52 across)))))
    (+ (* 0.036 (- a 0.5)) (* 0.020 (- b 0.5)) (* 0.010 (- c 0.5)))))

;;; The grader cuts out the old lanes at a junction. Their weathering
;;; goes with them, just as their wheel ruts do in the road section.
(define-shader-function asphalt
    (along across half-width station footprint retained)
  (let* ((on (vec2 along across))
         (d (abs across))
         ;; Where it is old, and the wheel paths.
         (old (smoothstep 0.35 0.55 (value-noise (+ (* on 0.08)
                                                    (vec2 3.7 9.1)))))
         (wheel (paved-wheel along across half-width))
         (wear (* retained
                  (- 1.0 (smoothstep 0.062 0.41 (abs (swizzle wheel :x))))))
         ;; The edge, crumbling into the sand, and the ravelled strip
         ;; inside it where the stones have come loose.
         (crumble (+ half-width
                     (only-where (< (abs (- d half-width)) 0.68) 0.0
                       (wearing-edge along across))))
         (cover (road-cover d crumble (max (* 0.5 footprint) 0.007)))
         (ravel (* retained (- 1.0 (smoothstep 0.1 0.6 (- crumble d)))
                   (+ 0.4 (* 0.6 old))))
         ;; Patches, cut in and laid newer, standing a little proud.
         (pn (value-noise-gradient (+ (* on (vec2 0.07 0.3)) (vec2 5.1 2.3))))
         (pn (vec3 (swizzle pn :x) (* (swizzle pn :yz) (vec2 0.07 0.3))))
         (patch (* retained (smoothstep 0.68 0.74 (swizzle pn :x))))
         (patch-slope (* retained 0.006 (step-slope pn 0.68 0.74)))
         ;; Potholes in the wheel paths and by the edge, where it is old.
         (where (* (max wear (smoothstep (- half-width 1.0)
                                         (- half-width 0.3) d))
                   retained old (- 1.0 patch)))
         ;; Both the hole and its slope carry WHERE. A new lane or
         ;; a mended patch needs none of the three noise octaves.
         (hn (only-where (> where 0.0) (vec3 0.0 0.0 0.0)
               (crack-noise on (vec2 0.9 0.9) (vec2 1.3 7.7) footprint)))
         ;; A hole's edge is broken sharp, as wide as a pixel allows.
         (hole-edge (max (* 0.5 footprint (sqrt (dot (swizzle hn :yz)
                                                     (swizzle hn :yz))))
                         0.006))
         (hole (* where (smoothstep (- 0.93 hole-edge) (+ 0.93 hole-edge)
                                    (swizzle hn :x))))
         (hole-slope (* -0.12 where (step-slope hn 0.91 0.95)
                        (- 1.0 (smoothstep 0.05 0.2 footprint))))
         ;; Cracks: blocks where it is old, alligator in the wheel paths,
         ;; a wandering joint down the middle, and one along each edge.
         ;; Along some stretches they have been sealed with bitumen.
         (seal (smoothstep 0.68 0.74 (value-noise (vec2 (* along 0.02) 1.7))))
         ;; Sealing is poured by hand, wider and narrower as it goes.
         (half (mix 0.0025 (mix 0.008 0.016 (value-noise (* on 1.3))) seal))
         (blocks
           (only-where (> (* old retained) 0.0) 0.0
             (* old old (slab-break along across station half footprint)
                (resolved 0.9 footprint))))
         (alligator
           (only-where (and (> old 0.1) (> wear 0.1)) 0.0
             (* old wear wear (crack-line (crack-noise on (vec2 1.28 2.4)
                                                       (vec2 2.9 6.1) footprint)
                                         (* 0.80 half) footprint)
                (resolved 2.4 footprint))))
         (split (road-split along across half-width old half footprint))
         (joint (* (swizzle split :z)
                   (road-cover (swizzle split :x) (swizzle split :y)
                               (* 0.5 footprint))))
         (crack (* retained (- 1.0 hole) (- 1.0 patch) cover
                   (max (max blocks alligator) joint)))
         (polish (* wear (+ 0.29 (* 0.28 old) (* 0.31 (swizzle pn :x))
                           (* 0.20 (value-noise (* on (vec2 1.28 5.2)))))))
         (binder (mix 0.748 0.79 retained))
         (rough (mix (mix (mix (mix (mix binder 0.487 polish) 0.62 patch)
                               0.88 ravel)
                          0.32 (* crack seal))
                     0.92 hole)))
    (make-asphalt
     :slope (* (+ patch-slope hole-slope) cover)
     :look (vec4 cover (* crack (- 1.0 seal)) (* crack seal) hole)
     :rough (mix 0.9 rough cover)
     :work (vec4 wear patch wheel)
     :grit (* (+ 1.0 (* 1.5 ravel) (* -0.5 wear) (* -0.4 patch)
                 (* 1.0 hole))
              cover))))

;;; IF accepts scalar and vector results. Carry the whole finish through
;;; the conditional so each caller can use its colour, relief and grit.
(define-shader-abstraction asphalt-where
    (test along across half-width station footprint retained)
  `(counted-fold (once (if ,test (uint 1) (uint 0)) unused
       (make-asphalt :slope (vec2 0.0 0.0)
                     :look (vec4 0.0 0.0 0.0 0.0)
                     :work (vec4 0.0 0.0 1.0 0.0)
                     :rough 0.9 :grit 0.0))
     (asphalt ,along ,across ,half-width ,station ,footprint ,retained)))

(define-shader-function road-marking
    (along across half-width run paint-on paint-pixel retained)
  (let* ((d (abs across))
         ;; The joining lane starts a dash later. The white edge can
         ;; follow the full radius around a shared paved corner.
         (painted (if (> run 0.0)
                      (smoothstep 7.0 9.0 (min along (- run along))) 1.0))
         (edge-paint (max painted (- 1.0 retained)))
         (is-highway (smoothstep 3.5 3.9 half-width))
         ;; A pixel can cover a metre down a lane yet only centimetres
         ;; across it. Keep those filters separate.
         (across-px (max 0.0025 (swizzle paint-pixel :y)))
         (along-px (max 0.004 (swizzle paint-pixel :x)))
         (dash (abs (- (* 9.0 (fract (/ paint-on 9.0))) 1.75)))
         (ends (mix (road-cover dash 1.50 along-px) 0.33333
                    (smoothstep 0.75 2.6 along-px)))
         ;; A turning head has an outside edge, but the little circle
         ;; used to form it is not itself a lane.
         (center-stripe (if (< run 0.0) 0.0
                          (* ends (road-cover d 0.075 across-px))))
         (edge-stripe (road-cover (abs (- d (- half-width 0.32)))
                                  0.060 across-px))
         ;; Flakes break away where the mineral aggregate shows through.
         ;; Retain broad weathering after individual chips stop resolving.
         (stripe (max (* painted center-stripe)
                      (* 0.98 edge-paint edge-stripe))))
    (* is-highway stripe (- 1.0 (smoothstep 0.28 0.85 across-px)))))

;;; Return the unmarked surface and how much the paint crew laid down.
;;; The cache keeps the mean coverage. A close view resolves the film.
(define-shader-function pavement-coat
    (along across half-width look work micro meso edge-width run
     paint-on paint-pixel retained)
  (let* ((grain (swizzle micro :x))
         (fleck (swizzle meso :x))
         (pebble (swizzle micro :w))
         (wear (swizzle work :x))
         ;; A paved lane: old asphalt bleached pale by the sun, its stones
         ;; showing through, darker where it has been patched or lies damp,
         ;; worn lighter in the wheel paths. The edge crumbles into
         ;; a strip of sand where gather-roots collects fallen leaves.
         (on (vec2 along across))
         (tone (mix (+ 0.44 (* 0.31 (- grain 0.5)))
                    (value-noise (* on 0.35)) retained))
         (mended (* 0.8 (swizzle work :y)))
         (tar (mix (* (mix (vec3 0.353 0.317 0.271)
                           (vec3 0.422 0.385 0.335) tone)
                      (mix 0.97 1.025 grain)
                      (+ 1.0 (* 0.074 wear)))
                   (vec3 0.269 0.251 0.228) (* 0.7 mended)))
         ;; Clusters of projecting aggregate wear pale together. Keep
         ;; the ravel between individual chips and metre-wide repairs
         ;; visible as the fine wearing course integrates to its mean.
         ;; A fresh patch has bitumen over those crowns again.
         (crown (- pebble 0.48))
         (exposed (* (- 1.0 mended) (+ 0.052 (* 0.028 wear))))
         (tar (* tar (+ 1.0 (* exposed crown)
                        (* 0.108 (- grain 0.5)))))
         ;; Its cracks: open ones dark, sealed ones a band of black
         ;; bitumen; a pothole's floor the gravel under it.
         (tar (* tar (- 1.0 (* 0.22 (swizzle look :y)))))
         (tar (mix tar (vec3 0.24 0.235 0.225) (* 0.8 (swizzle look :z))))
         ;; A pothole's floor is the dusty base course, dimmer under its
         ;; broken rim, which shadows the edge inside it.
         (tar (mix tar (* (mix (vec3 0.29 0.27 0.23) (vec3 0.35 0.33 0.29)
                               fleck)
                          (mix 0.85 1.12 grain)
                          (- 1.0 (* 0.45 (- 1.0 (smoothstep 0.3 1.0
                                                            (swizzle look
                                                                     :w))))))
                   (swizzle look :w)))
         (stripe (road-marking along across half-width run
                               paint-on paint-pixel retained))
         (scuff (only-where (> stripe 0.0) 0.0
                  (mix 0.82 0.99 (value-noise (* on (vec2 0.42 2.8))))))
         (pit (* (smoothstep 0.60 0.87 (+ grain (* 0.16 fleck)))
                 (- 1.0 (smoothstep 0.02 0.095 edge-width))))
         (paint-fade (* (- 1.0 (swizzle look :w)) scuff
                        (- 1.0 (* 0.38 pit))))
         (paint-mask (* stripe paint-fade)))
    (vec4 tar paint-mask)))

(define-shader-function marked-pavement (coat)
  (mix (swizzle coat :xyz) (vec3 0.945 0.898 0.799)
       (* 0.882 (swizzle coat :w))))

;;; A single pair of periodic samples carries both surfaces. Align
;;; their axes with the coarse gravel and rotate the grades back into
;;; the horizontal plane. The film height is unsigned and additive.
(define-shader-abstraction rolled-at (uv lod &optional span)
  `(let* ((stone (sample-bed ,uv (vec2 3.0 0.0) ,lod ,span)))
     (grain-sample stone (vec2 0.875 0.5) 0.012)))

(define-shader-abstraction marking-at (uv lod &optional span)
  `(let* ((film (sample-bed ,uv (vec2 3.0 1.0) ,lod ,span))
          (slope (grain-sample film (vec2 0.875 0.5) 0.002)))
     (vec4 (swizzle slope :xy) (* 0.002 (swizzle film :x))
           (swizzle film :w))))

;;; The washed stone exposed by a passing wheel is lighter and less
;;; rough than the surrounding binder. Both surfaces slope with the
;;; actual facets. The paint catches on their crowns and pools between
;;; them. Fade the coupon to its mean before even a chip is subpixel.
(define-shader-abstraction close-pavement (coat phase foot state wear patch)
  `(let* ((uv (turn-uv ,phase 1.75 1.0))
          (span (ground-print-offset ,patch))
          (spread (turn-uv span 1.75 1.0))
          (level (+ (deposit-level ,patch) 1.0))
          (lod (max 0.0 level))
          (stone (rolled-at uv lod spread))
          (fines (sand-at ,phase (+ level 1.0) span))
          (tone (swizzle stone :w))
          (rise (swizzle stone :z))
          (dust (swizzle fines :w))
          (top (smoothstep -0.00017 0.00084 rise))
          (look (asphalt-look ,state))
          (tar (swizzle ,coat :xyz))
          (coat-w (swizzle ,coat :w))
          (film (only-where (> coat-w 0.001) (vec4 0.0 0.0 0.0 0.0)
                  (marking-at uv lod spread)))
          (paint (* coat-w (swizzle film :w)))
          (solid (* (- 1.0 (swizzle look :w))
                    (- 1.0 (swizzle look :z))))
          (fresh (* solid top (smoothstep -0.38 0.53 tone)))
          (crack (* (swizzle look :y) 0.215))
          (light (clamp (+ 1.012 (* 0.91 tone)
                           (* 296.0 rise) (* 0.53 dust)
                           (* 144.0 (swizzle fines :z))) 0.39 1.84))
          (rock (mix tar (vec3 0.721 0.693 0.643) (* 0.39 fresh)))
          (black (mix tar (* rock light (- 1.0 crack))
                      (mix 0.15 0.87 solid)))
          (white (* (vec3 0.957 0.902 0.792)
                    (clamp (+ 0.956 (* 0.31 tone) (* 0.25 dust)
                              (* 61.0 (swizzle film :z))) 0.60 1.10)))
          (colour (mix black white paint))
          (grade (+ (swizzle stone :xy) (* coat-w (swizzle film :xy))
                    (* 0.28 (swizzle fines :xy))))
          (packed (- 1.0 (* 0.48 ,wear)))
          (shading (clamp (+ 1.0 (* 0.39 tone) (* 131.0 rise)) 0.57 1.0))
          (finish (- 1.0 (smoothstep 0.009 0.037 ,foot))))
     (make-ground-finish
       :tint (mix (marked-pavement ,coat) colour finish)
       :slope (* solid packed grade)
       :sunlight (+ 1.0 (* 0.46 (- shading 1.0)))
       :rough-change (+ (* -0.14 fresh) (* -0.08 paint))
       :occlusion shading)))

(define-shader-abstraction read-pavement (base phase foot patch)
  `(counted-fold (once (if (> share 0.01) (uint 1) (uint 0)) unused
       (make-ground-finish :tint ,base :slope (vec2 0.0 0.0)
                           :rough-change 0.0 :sunlight 1.0 :occlusion 1.0))
     (let* ((look (asphalt-look tar))
            (meso (only-where (> (swizzle look :w) 0.0) micro
                    (read-detail detail linear-repeat field-uv
                                 *detail-meso* metres ,foot)))
            (work (asphalt-work tar))
            (laid (pavement-coat road-on road-side road-half look work
                                 micro meso (max (* 0.75 ,foot) 0.003)
                                 (swizzle run-info :x)
                                 (swizzle stripe :x) pixel retained))
            (coat (mix laid (vec4 ,base 0.0)
                       (* (max 0.0 (swizzle run-info :w))
                          (- 1.0 (smoothstep -1.2 -0.56 edge))))))
       (counted-fold (once (if (< ,foot 0.037) (uint 1) (uint 0)) unused
            (make-ground-finish :tint (marked-pavement coat)
                                :slope (vec2 0.0 0.0)
                                :rough-change 0.0 :sunlight 1.0
                                :occlusion 1.0))
         (close-pavement coat ,phase ,foot tar (swizzle work :x) ,patch)))))

;;; Reconstruct the parent bevel. At reading distance replace it by
;;; a shorter broken face, including the coarse bedding below it.
;;; Neither endpoint of the 110 mm interval moves. Keep the paint
;;; above the stones in the same places where it catches the light.
(define-shader-abstraction wearing-relief (rel along side half run r2 parent)
  `(let* ((d (- (abs ,side) ,half))
          (shift (only-where (< (abs d) 0.060) 0.0
                   (wearing-edge ,along ,side)))
          (cover (- 1.0 (smoothstep -0.022 0.022 (- d shift))))
          (bevel (clamp (- 0.5 (/ d 0.11)) 0.0 1.0))
          (lip (only-where (< (abs d) 0.056) 0.0
                 (- 0.065 (swizzle (shoulder-stone ,along ,side
                                     (max 0.055 (swizzle ,run :z))) :x))))
          (rut (only-where (< d -0.055) 0.0
                 (let* ((wheel (paved-wheel ,along ,side ,half))
                        (flow (paved-flow ,along ,side wheel)))
                   (- (* (swizzle ,parent :y) (swizzle flow :x))
                      (* 0.008 (swizzle ,parent :x))))))
          (lift (+ (* lip (- cover bevel)) rut))
          (phase (grain-phase ,rel (swizzle camera-position :xyz)))
          (uv (turn-uv phase 1.75 1.0))
          (lod (+ 1.7 (* 0.23 ,r2)))
          (top (only-where (> cover 0.0) 0.0
                 (let* ((stone (rolled-at uv lod))
                        (line (road-marking ,along ,side ,half
                                (swizzle ,run :x) (swizzle ,run :y)
                                (vec2 0.007 0.007) (swizzle ,parent :y)))
                        (coat (only-where (> line 0.0) 0.0
                                (swizzle (marking-at uv lod) :z))))
                   (+ (swizzle stone :z)
                      (* line coat
                         (- 1.0 (* (max 0.0 (swizzle ,run :w))
                                   (- 1.0 (smoothstep -1.2 -0.56 d)))))))))
          (bed (only-where (< cover 1.0) 0.0
                 (let* ((rock (grit-at phase (- lod 0.9)))
                        (sand (sand-at phase (+ lod 1.1)))
                        (end (max 0.06 (swizzle ,run :z)))
                        (keep (- 1.0 (smoothstep (* 0.67 end) end d))))
                   (* keep (+ (* 0.94 (swizzle rock :z))
                              (* 0.86 (swizzle sand :z))))))))
     (+ (* lift (- 1.0 (smoothstep 15.0 64.0 ,r2)))
        (* (mix bed top cover) (- 1.0 (smoothstep 8.0 36.0 ,r2))))))
