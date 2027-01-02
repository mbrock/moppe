;;; -- grass ------------------------------------------------------------------
;;;
;;; World-anchored 44 cm tiles. Cull once and keep the habitat and wind
;;; samples for all the shoots in a tile. The opaque draw uses the smallest
;;; power of two that fits its surviving blades, up to 64. The cutout draw
;;; grows whole rosettes at their own projected size, independently of the
;;; number of grass blades. Larger patches carry the unresolved foliage.
;;;
;;; HEIGHTS and FINE-HEIGHTS are the same fields the terrain draws. A root
;;; remains fixed in that field as the camera moves.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *grass*
    '((window :vec4)               ; first cell x, z, tiles per side, tile m
      (lattice :vec4)              ; 1/step x, 1/step z, height scale, samples
      (habitat :vec4)              ; reach, density, pass limit, focal px
      (hearth :vec4)               ; fire ring and trodden radius
      (interaction :vec4)          ; side-plane scales or mover position, radius
      (stand-field :vec4)          ; have stand, 1 / period x, z, 0
      ;; Three nearby floors. Middle x, z, then the unit vector along
      ;; the width. The size holds half extents and a trodden margin.
      (floor-a :vec4)
      (size-a :vec4
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)))
      (floor-b :vec4)
      (size-b :vec4
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)))
      (floor-c :vec4)
      (size-c :vec4
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)))))
  (defparameter *grass-class*
    '((class :vec4))))             ; first record, rosette, short strip, 0

;;; The class of a tile with this many live shoots, 0 to 6: it draws two to
;;; that power (1, 2, 4, 8, 16, 32, or 64 shoots).
(define-shader-function grass-class (shoots)
  (+ (if (> shoots (uint 1)) (uint 1) (uint 0))
     (if (> shoots (uint 2)) (uint 1) (uint 0))
     (if (> shoots (uint 4)) (uint 1) (uint 0))
     (if (> shoots (uint 8)) (uint 1) (uint 0))
     (if (> shoots (uint 16)) (uint 1) (uint 0))
     (if (> shoots (uint 32)) (uint 1) (uint 0))))

(define-shader-struct grass-medium
  (leaf-area :float) (moisture :float) (forest-cover :float)
  (riparian :float) (clump :float) (canopy-height :float)
  (blade-tint :vec3) (heather :float) (soil :float) (fern :float)
  (bank :float) (fireweed :float) (berry :float) (osier :float)
  (sod :float))

;;; Open pasture and fen edges have isolated thickets. Vary the
;;; position and footprint of each stool within a 13 m patch. The
;;; taller ones grow in the wettest ground in the hollow.
(define-shader-function willow-stool (xz wet clump)
  (let* ((site (+ (* xz (/ 1.0 13.0)) (vec2 1.034 -0.371)))
         (cid (cell-identity (floor site)))
         (seed (plant-hash cid (uint 46)))
         (shift (vec2 (plant-hash cid (uint 47))
                      (plant-hash cid (uint 48))))
         ;; Leave 4.16 m to the boundary, enough for the longest
         ;; sheared ellipse (deep radius <= 3.22 / 0.79).
         (offset (* 13.0 (- (- (fract site) (vec2 0.32 0.32)) (* shift 0.36))))
         (across (+ (swizzle offset :x) (* (- seed 0.49)
                                           (swizzle offset :y))))
         (deep (* (swizzle offset :y) (mix 0.79 1.21 (swizzle shift :x))))
         (radius (+ 1.28 (* 1.26 (swizzle shift :y)) (* 0.68 wet)))
         (r2 (/ (+ (* across across) (* deep deep)) (* radius radius)))
         (site-chance (+ 0.19 (* 0.40 wet) (* 0.51 clump))))
    (* (- 1.0 (smoothstep (- site-chance 0.12) site-chance seed))
       (- 1.0 (smoothstep 0.04 1.0 r2)))))

;;; How much sward one patch carries, as moppe_grass_medium: closed canopy
;;; thins it, soil water sets how lush it is, a trail clears it, a slope
;;; past what roots hold sheds it, and the high fells give way to heath.
(define-shader-function read-grass-medium (xz land floor up rise density
                                           stand heath plants more scars
                                           bedrock)
  (let* ((moisture (clamp (swizzle land :x) 0.0 1.0))
         (canopy (clamp (swizzle stand :x) 0.0 1.0))
         ;; Fallen leaves smother some of the sward beneath a turned grove.
         (smothered (- 1.0 (* 0.45 (clamp (swizzle stand :y) 0.0 1.0))))
         (clump (+ (* 0.55 (value-noise (* xz 0.085)))
                   (* 0.45 (value-noise (+ (* xz 0.021) (vec2 17.3 4.1))))))
         (light (max (+ 0.10 (* 0.14 (smoothstep 0.15 0.55 moisture)))
                     (expt (- 1.0 canopy) 2.8)))
         (damp (+ 0.75 (* 0.25 (smoothstep 0.02 0.48 moisture))))
         (standable (smoothstep 0.52 0.78 up))
         (cleared (* (- 1.0 (smoothstep 0.80 0.86 (swizzle floor :z)))
                     (- 1.0 (clamp (* (swizzle floor :w) 1.6) 0.0 1.0))))
         (variation (+ 0.88 (* 0.24 (smoothstep 0.18 0.72 clump))))
         (snow (snow-reach rise (swizzle floor :y) 0.0 (swizzle land :z) 0.0))
         (alpine (- 1.0 (smoothstep 0.50 0.67 rise)))
         ;; Overhanging sedges and ferns root right along dry damp riverbanks,
         ;; strictly above the waterline so nothing grows submerged in shallows.
         (shore-m (shore-metres (swizzle floor :x)))
         (riparian (* (smoothstep 0.35 1.15 shore-m)
                      (- 1.0 (smoothstep 2.0 4.6 (+ shore-m
                                                    (* 1.4 (- clump 0.5)))))
                      standable cleared alpine (- 1.0 snow)))
         (ashore (max (smoothstep 1.0 2.4 (+ shore-m (* 1.6 (- clump 0.5))))
                      (* 0.88 riparian)))
         ;; Apply the same exclusions to woodland flowers, ferns, grass
         ;; and the shrubs. Leave the sheltered margins for colonisation.
         (pocket (pavement-soil xz moisture (swizzle heath :z)
                                (swizzle heath :y) up))
         (exposure (exposed-granite (swizzle bedrock :x) pocket up))
         (soil (* (- 1.0 (smoothstep 0.30 0.48 exposure))
                  (- 1.0 (swizzle bedrock :w))
                  (- 1.0 (smoothstep 0.39 0.57 (swizzle scars :z)))))
         (rooted (* smothered light damp standable cleared variation alpine
                    (- 1.0 snow) ashore))
         (cover (clamp (* rooted density) 0.0 1.0))
         ;; Grass is a turf or it is not there, never a scatter of single
         ;; stalks. Whether roots hold -- the slope, bare rock or dirt,
         ;; snow, the fells -- is a threshold: past it the sward closes,
         ;; below it the ground is bare, and the clump noise moves the
         ;; threshold so marginal ground breaks into ragged patches. How
         ;; lush the turf grows -- shade, water -- only thins it toward a
         ;; floor that still reads as a sward.
         ;; Lichen, sphagnum, and the alvar's pavement hold their ground
         ;; against it; grass keeps to their hollows.
         (alvar (smoothstep 0.15 0.45 (swizzle more :z)))
         (sward (smoothstep 0.49 0.68 pocket))
         (heath-mat (smoothstep 0.15 0.45 (swizzle plants :x)))
         (lichen (* heath-mat (- 1.0 (* 0.65 (heath-hollow pocket)))))
         (holds (* standable cleared alpine (- 1.0 snow) ashore
                   (- 1.0 (* 0.85 lichen))
                   (- 1.0 (* 0.60 (smoothstep 0.15 0.45 (swizzle plants :w))))
                   (mix 1.0 sward alvar)))
         ;; The spring fen's sedge stands lush and green.
         (fen (smoothstep 0.12 0.45 (swizzle bedrock :y)))
         ;; Fireweed stands tall among the blades; grazing crops them.
         (fireweed (smoothstep 0.10 0.45 (swizzle scars :x)))
         ;; Heather, crowberry, and dwarf birch stand among the blades and
         ;; give them their colour.
         (shrubs (smoothstep 0.15 0.45 (+ (swizzle plants :y)
                                          (swizzle more :x))))
         (turned (smoothstep 0.45 0.80 (+ rise (* 0.2 (- (swizzle heath :y)
                                                         0.5)))))
         ;; Ling: its foliage and faded spikes, seen together.
         (ling (smoothstep 0.15 0.45 (swizzle plants :y)))
         ;; A spike spends its upper third in bloom. This is the colour
         ;; seen through many of them at eye height. The canopy samples
         ;; below put the olive leaves back in the lower part of a crown.
         (ling-tint (mix (vec3 0.47 0.42 0.38) (vec3 0.482 0.346 0.418)
                         (ling-bloom rise (swizzle heath :y))))
         (ferns (* (max (smoothstep 0.12 0.44 canopy) (* 0.92 riparian))
                   (smoothstep 0.12 0.40 moisture)
                   (- 1.0 ling) (- 1.0 (* 0.78 fireweed))
                   standable cleared (- 1.0 snow) alpine ashore soil
                   (step 0.001 density)))
         ;; A continuous turf needs more soil and less foot traffic
         ;; than a few tufted grasses. They take root along its edges,
         ;; on the raised parts of a moss bed and in sunny gaps.
         ;; The trail lane spans many metres. It suppresses tall
         ;; stalks, while the actual tread and floors are tested below.
         (footfall (* (- 1.0 (* 0.63 (smoothstep 0.78 0.98 (swizzle floor :z))))
                      (- 1.0 (smoothstep 0.17 0.69 (swizzle floor :w)))))
         (bank (* standable footfall ashore soil alpine (- 1.0 snow)
                  (- 1.0 ling) (- 1.0 fireweed)
                  (- 1.0 (smoothstep 0.59 0.94 canopy))
                  (- 1.0 (smoothstep 0.15 0.45 (swizzle plants :x)))
                  (- 1.0 (smoothstep 0.15 0.45 (swizzle more :z)))
                  (step 0.001 density)))
         ;; Bilberry thrives under an open canopy, even in gaps in
         ;; the crowns. It displaces the tall grass on the same soil.
         (berry (* (smoothstep 0.12 0.74 (swizzle plants :z))
                   (smoothstep 0.08 0.45 (max canopy (* 0.85 (swizzle land :w))))
                   (smoothstep 0.69 0.92 up) cleared alpine ashore soil
                   (- 1.0 fireweed) (- 1.0 snow) (- 1.0 ling)
                   (step 0.001 density)))
         (edge (mix 0.25 0.60 clump))
         (turf (* (smoothstep (- edge 0.05) (+ edge 0.05) holds)
                  (mix 0.38 1.0 cover) (- 1.0 (* 0.36 heath-mat))))
         (haven (* turf soil cleared alpine (- 1.0 snow)
                   (- 1.0 (smoothstep 0.045 0.31 canopy))
                   (- 1.0 (smoothstep 0.13 0.46 (swizzle scars :y)))
                   (- 1.0 (smoothstep 0.11 0.58 (swizzle floor :z)))
                   (- 1.0 (smoothstep 0.04 0.21 (swizzle floor :w)))
                   (- 1.0 fireweed) (- 1.0 ling)
                   (smoothstep 0.78 0.95 up) (step 0.001 density)))
         (osier (only-where (> haven 0.085) 0.0
                  (* haven (willow-stool xz moisture clump))))
         (tint (mix (turf-colour (smoothstep 0.08 0.62 moisture)
                                 (swizzle scars :y))
                    (vec3 0.16 0.254 0.119) osier)))
    (make-grass-medium
     ;; Ling grows a little higher up the fell than grass.
     :leaf-area
     (* soil (step 0.001 density)
        (max (max turf (* 0.82 riparian))
             (* 0.95 ling
                (smoothstep (- edge 0.05) (+ edge 0.05)
                            (* standable cleared ashore
                               (- 1.0 (smoothstep 0.58 0.72 rise))
                               (- 1.0 (smoothstep 0.0 0.15 snow)))))))
     :soil (* soil (- 1.0 (* 0.36 lichen)))
     :berry berry
     :osier osier
     :fireweed fireweed
     :fern ferns
     :bank bank
     ;; A cut into stony ground leaves pockets of loose soil at the
     ;; lip. The metre-scale trail lane cannot tell which side of a
     ;; root is worn away. Test the actual tread under each blade.
     :sod (* standable smothered ashore alpine (- 1.0 snow)
             (mix 0.26 1.0 (* soil (mix 1.0 sward alvar)))
             (- 1.0 (* 0.46 canopy))
             (- 1.0 (smoothstep 0.17 0.69 (swizzle floor :w)))
             (- 1.0 (smoothstep 0.39 0.57 (swizzle scars :z)))
             (clamp density 0.0 1.0))
     :moisture moisture
     :forest-cover canopy
     :riparian riparian
     :clump clump
     :canopy-height (* (- 1.0 (* 0.51 berry))
                       (- 1.0 (* 0.57 heath-mat))
                       0.42 (+ 0.72 (* 0.22 moisture)) (+ 0.88 (* 0.12 clump))
                       (- 1.0 (* 0.55 (swizzle more :z)))
                       (- 1.0 (* 0.45 shrubs))
                       (+ 1.0 (* 1.6 fireweed))
                       (+ 1.0 (* 0.5 fen))
                       (- 1.0 (* 0.55 (swizzle scars :y)))
                       (mix 0.36 1.0 (smoothstep 0.06 0.46
                                                 (clamp (* rooted density)
                                                        0.0 1.0))))
     ;; Under a turned grove the grass is drying toward straw too.
     ;; Sedge is straw-green, the alvar's turf parched, and among the
     ;; dwarf birch and heather the blades take their ruska.
     :blade-tint (mix (mix
                  (mix (mix (mix (mix tint (vec3 0.56 0.58 0.26)
                                     (smoothstep 0.1 0.4 (swizzle more :y)))
                                (* (pavement-sward pocket moisture) 1.12)
                                (smoothstep 0.1 0.4 (swizzle more :z)))
                           (mix (mix (* (heath-colour (swizzle heath :x)
                                                            moisture 0.04)
                                        0.92)
                                     ling-tint ling)
                                (vec3 0.80 0.52 0.15)
                                (* turned
                                   (smoothstep 0.1 0.4 (swizzle more :x))))
                           shrubs)
                      (vec3 0.50 0.46 0.24)
                      (* 0.6 (clamp (swizzle stand :y) 0.0 1.0)))
                  (vec3 0.502 0.248 0.182) (* 0.81 fireweed))
                  (vec3 0.36 0.478 0.156) (* 0.85 fen))
     :heather ling)))

;;; Mounds a few blades across, each with a small stand of seed heads
;;; at its crest. The canopy and the near tile lookup use the same site.
(define-shader-function tussock-field (xz)
  (let* ((swale (value-noise (+ (* xz 0.82) (vec2 3.8 7.1))))
         (across (vec2 (dot xz (vec2 0.60 0.80)) (dot xz (vec2 -0.8 0.60))))
         (crest (value-noise (* across 2.45))))
    (+ (* 0.64 swale) (* 0.36 crest))))

(define-shader-function tussock-cover (field)
  (smoothstep 0.25 0.735 field))

(define-shader-function fern-patch (xz)
  (max (smoothstep 0.45 0.77 (value-noise (+ (* xz 0.46) (vec2 9.2 -4.7))))
       ;; Bracken holds whole glades between the smaller clumps.
       (* 0.92 (smoothstep 0.50 0.66
                 (value-noise (+ (* xz 0.075) (vec2 -3.1 21.7)))))))

;;; Meadow flowers arrive in single-species colonies, never as confetti:
;;; an 11-metre lattice, warped so no border runs straight, decides where a
;;; drift lies and which species it is, and a finer noise shapes its edge.
;;; Petal tints are display-space.
(define-shader-struct flower-drift
  (presence :float) (tint :vec3) (diameter :float) (species :float))

(define-shader-function read-flower-drift (xz moisture forest-cover leaf-area)
  (let* ((wander (value-noise (* xz 0.117)))
         (warped (+ xz (* (vec2 7.9 -6.1) (- wander 0.5))))
         (id (cell-identity (floor (/ warped 11.0))))
         (choice (plant-hash id (uint 29)))
         (rich (plant-hash id (uint 31)))
         (field (value-noise (* warped 0.22)))
         (colony (smoothstep (mix 0.62 0.28 rich) (mix 0.81 0.49 rich) field))
         (open-sky (- 1.0 (smoothstep 0.20 0.68 forest-cover)))
         (damp-band (* (smoothstep 0.06 0.20 moisture)
                       (- 1.0 (smoothstep 0.82 0.99 moisture))))
         (sward (smoothstep 0.12 0.40 leaf-area)))
    (make-flower-drift
     :presence (* colony open-sky damp-band sward)
     ;; Oxeye daisy, buttercup, harebell, red campion.
     :tint (if (< choice 0.30) (vec3 0.93 0.93 0.86)
               (if (< choice 0.56) (vec3 0.97 0.78 0.14)
                   (if (< choice 0.80) (vec3 0.44 0.46 0.88)
                       (vec3 0.88 0.46 0.62))))
     ;; Approximate diameter of an individual corolla in the mesh.
     :diameter (if (< choice 0.30) 0.105
                   (if (< choice 0.56) 0.058 (if (< choice 0.80) 0.044 0.066)))
     :species (if (< choice 0.30) 0.0
                  (if (< choice 0.56) 1.0 (if (< choice 0.80) 2.0 3.0))))))

;;; The chromaticity a drift keeps once its heads are too small to resolve.
(define-shader-function flower-wash (tint)
  (let* ((luma (dot tint (vec3 0.299 0.587 0.114))))
    (mix (vec3 luma luma luma) tint 0.55)))

(define-shader-function feature-pixels (metres focal distance)
  (/ (* metres focal) (max distance 0.5)))

(define-shader-function fern-detail (focal distance)
  (smoothstep 0.35 1.55 (feature-pixels 0.048 focal distance)))

(define-shader-function blade-pixels (focal distance)
  (/ (* 0.018 focal) (max distance 0.5)))

(define-shader-function blade-resolved (pixels)
  (smoothstep 0.225 1.16 pixels))

;;; A long lens can still resolve blades at the edge of their physical
;;; budget. Let the volume take that share as the last fans retire.
(define-shader-function blade-budget (horizontal reach)
  (- 1.0 (smoothstep (* 0.84 reach) (* 0.99 reach) horizontal)))

;;; A flowering shoot has a wider crown than a blade. Keep a sparse
;;; continuation of the very same shoots while that feature is visible.
;;; The rest of the crown is already carried in the volume below them.
(define-shader-function shoot-detail (pixels ling)
  (mix (blade-resolved pixels)
       (* 0.78 (mix (blade-resolved pixels)
                    (blade-resolved (* 1.53 pixels)) 0.28))
       ling))

;;; Each world tile owns one phase for thinning its ordered shoots. A
;;; dense tile can shed several blades in one frame on a fast descent.
;;; Let a band of neighbouring ranks share that change. The integral of
;;; the symmetric ramp is still WANTED. Narrow it at either end of the
;;; budget to keep the very first and last blades.
(define-shader-function lod-phase (cell)
  (plant-hash cell (uint #x51a7)))

(define-shader-function lod-band (wanted)
  (+ 0.52 (* 0.16 (max 0.0 (min wanted (- 64.0 wanted))))))

(define-shader-function lod-presence (wanted threshold)
  (let* ((band (lod-band wanted)))
    (* (smoothstep (- threshold band) (+ threshold band) wanted)
       (smoothstep 0.0 0.52 wanted))))

(define-shader-function lod-shoots (wanted cell cap)
  ;; The analytic end of the ramp includes shoots whose vertex
  ;; presence is already too small to draw. Test the last candidate
  ;; once per tile, before allocating a slot or emitting a whole fan.
  ;; The heather cushion can only reduce this upper bound. Leave a
  ;; small margin for rounding and retain the exact vertex test.
  (let* ((phase (lod-phase cell))
         (end (- (+ wanted (lod-band wanted)) phase))
         (count (min (uint (* -1.0 (floor (* -1.0 (max end 0.0))))) cap))
         (last (- (max count (uint 1)) (uint 1)))
         (presence (lod-presence wanted (+ (float last) phase))))
    (if (< presence 0.0009) last count)))

(define-shader-function pad-local (xz frame)
  (let* ((d (- xz (swizzle frame :xy)))
         (axis (swizzle frame :zw)))
    (vec2 (abs (dot d axis))
          (abs (- (* (swizzle d :y) (swizzle axis :x))
                  (* (swizzle d :x) (swizzle axis :y)))))))

(define-shader-function floor-cover (xz frame dims)
  (let* ((zero-m (quantity 0.0 :quantity :distance :unit :metre))
         (eps-m (quantity 0.001 :quantity :distance :unit :metre))
         (local (pad-local xz frame))
         (dx (- (assume-quantity (swizzle local :x)
                                 :quantity :distance :unit :metre)
                (swizzle dims :x)))
         (dz (- (assume-quantity (swizzle local :y)
                                 :quantity :distance :unit :metre)
                (swizzle dims :y)))
         (margin (swizzle dims :z)))
    (* (step 0.0 (representation (max dx dz)))
       (if (> margin zero-m)
           (let* ((ox (max dx zero-m))
                  (oz (max dz zero-m))
                  (outside-m (interpret (sqrt (+ (* ox ox) (* oz oz)))
                                        :quantity :distance :unit :metre)))
             (mix 0.12 1.0 (representation
                            (smoothstep zero-m (max margin eps-m) outside-m))))
           1.0))))

(define-shader-function yard-cover (xz a sizes-a b sizes-b c sizes-c fire)
  (let* ((offset (- xz (swizzle fire :xz)))
         (radius (swizzle fire :w)))
    (* (step (* radius radius) (dot offset offset))
       ;; The CPU fills these in order. Away from buildings this
       ;; uniform branch skips all three tests, even in the far sward.
       (only-where (> (representation (swizzle sizes-a :x)) 0.0) 1.0
         (min (floor-cover xz a sizes-a)
              (min (floor-cover xz b sizes-b) (floor-cover xz c sizes-c)))))))

;;; The meadow takes the same broad pressure as the trees. Faster
;;; fronts break up along the crosswind direction. The small eddies
;;; turn the tips as they pass and die down in the lulls. Keep this
;;; work in the tile or plant pass, once for each sample of time.
(define-shader-function wind-gust (xz time)
  (let* ((down (dot xz (vec2 0.83 0.56)))
         (across (dot xz (vec2 -0.56 0.83)))
         (broad (wind-pressure xz time))
         (p (vec2 (- (* down 0.212) (* time 0.69))
                  (+ (* across 0.102) (* 0.65 broad))))
         (front (smoothstep 0.34 0.84 (value-noise p)))
         (q (vec2 (- (* down 0.56) (* time 1.17))
                  (+ (* across 0.53) (* 0.38 front) (* time 0.19))))
         (pulse (value-noise q))
         (surge (+ 0.09 (* 0.42 broad) (* 0.34 front)
                   (* 0.066 pulse)))
         (eddy (* (- pulse 0.5) (+ 0.04 (* 0.15 surge)))))
    (vec2 surge eddy)))

(define-shader-function fern-clump-id (id clump)
  (uvec2 (+ (* (swizzle id :x) (uint 2654435761)) clump)
         (+ (* (swizzle id :y) (uint 2246822519))
            (* clump (uint 3266489917)))))

(define-shader-abstraction grass-live-limit () '(uint 131072))

;;; One tangent plane per live 44 cm patch. The terrain rasterizes the
;;; three corners of a near strip, including the cut below the road. A
;;; direct fine-height lookup at a stem can be half a metre higher. Pay
;;; for the fit here, once, in place of the texture reads at every vertex
;;; of every shoot. The two slopes are signed rise per metre.
(define-shader-abstraction sward-plane (xz)
  `(let* ((spacing (vec2 (swizzle scale :x) (swizzle scale :z)))
          (stride 0.25)
          (st (* spacing stride))
          (at-grid (/ ,xz st))
          (f (fract at-grid))
          (upper (> (+ (swizzle f :x) (swizzle f :y)) 1.0))
          (flip (if upper -1.0 1.0))
          (origin (+ (floor at-grid)
                     (if upper (vec2 1.0 1.0) (vec2 0.0 0.0))))
          (phase (* (- at-grid origin) flip))
          (h (counted-fold (k (uint 3) total (vec3 0.0 0.0 0.0))
               (let* ((corner (if (= k (uint 0)) (vec2 0.0 0.0)
                                  (if (= k (uint 1)) (vec2 1.0 0.0)
                                      (vec2 0.0 1.0))))
                      (g (* (+ origin (* corner flip)) stride))
                      (y (survey-height g :bank)))
                 (+ total (* y (vec3 (if (= k (uint 0)) 1.0 0.0)
                                   (swizzle corner :x) (swizzle corner :y)))))))
          (delta (- (swizzle h :yz)
                    (vec2 (swizzle h :x) (swizzle h :x))))
          (slope (/ (* delta flip) st)))
     (vec3 (+ (swizzle h :x) (dot phase delta))
           (swizzle slope :x) (swizzle slope :y))))

(define-shader-function soil-on-face (up)
  (smoothstep 0.63 0.78 up))

(define-shader-function soil-on-grade (grade)
  (soil-on-face (/ 1.0 (sqrt (+ 1.0 (dot grade grade))))))

;;; What traffic made of the surface at a point near WAY, in metres.
(define-shader-function way-relief (spot across along way)
  (if (> (road-point-footpath way) 0.5)
      (path-bed spot across along (road-point-half-width way)
                (road-point-passage way))
      (roadbed-level along across (road-point-half-width way)
                     (road-point-shoulder way) (road-point-ground way)
                     (road-point-cover way))))

;;; The triangle under a trail can be a metre below the visible
;;; surface. Seat the tufts on the same ribbon as road-ribbon-body.
;;; Differentiate its fade into the hillside as well. A flat patch
;;; over that join would hang clear of the ground at one end.
(define-shader-abstraction bank-plane (point route paint outward bank)
  `(let* ((xz ,point)
          (way ,route)
          (field ,bank)
          (hit (road-nearest road-segments road-index xz t))
          (span (swizzle road-shape :w))
          (run (road-run road-index (swizzle ,paint :w)))
          (along (road-point-along way))
          (end (if (> run 0.0) (min along (- run along)) 1.0e6))
          (gap (- (swizzle hit :y) (swizzle hit :x)))
          (support (smoothstep 0.0 span (min gap end))))
     (only-where (and (= (swizzle hit :w) (swizzle ,paint :w))
                      (> support 0.0)) field
       (let* ((ac (road-point-across way))
              (hw (road-point-half-width way))
              (toe (* 1.6 span))
              (out (- (abs ac) hw (road-point-shoulder way)))
              (f (clamp (/ out toe) 0.0 1.0))
              (hold (* support (- 1.0 (smoothstep 0.0 toe out))))
              (skin (if (> (road-point-footpath way) 0.5)
                        (path-section xz ac along hw (road-point-passage way))
                        (vec2 (way-relief xz ac along way) 0.0)))
              (tread (+ (bench-level xz way) (swizzle skin :x)))
              ;; A root can be 22 cm from the tile centre, beyond
              ;; the crest. Carry the mean slope over that distance
              ;; instead of extrapolating the steep face of the cut.
              (bank-slope (* (if (< ac 0.0) -0.55 0.55)
                             (swizzle skin :y)))
              (delta (- (+ tread 0.06) (swizzle field :x)))
              (lift (- (* hold delta) 0.06))
              (fall (/ (* -6.0 f (- 1.0 f) delta support) toe)))
         (if (> lift 0.0)
             (vec3 (+ (swizzle field :x) lift)
                   (+ (mix (swizzle field :yz) (road-point-slope way) hold)
                      (* ,outward (+ fall (* hold bank-slope)))))
             field)))))

;;; On the built tread, root at the crowned road surface.
(define-shader-abstraction shoot-plane (point track route paint bank outward)
  `(let* ((centre ,point)
          (strip ,track)
          (road ,route))
     (only-where (> strip 0.5)
       (let* ((field (sward-plane centre)))
         (only-where ,bank field
           (bank-plane centre road ,paint ,outward field)))
       (let* ((ac (road-point-across road))
              (hw (road-point-half-width road))
              (along (road-point-along road))
              (bed (road-tread-height
                    (road-point-centre road) ac
                    (vec4 hw 0.0 (swizzle road-shape :z)
                          0.0)))
              (top (roadbed-level along ac hw (road-point-shoulder road)
                                  (road-point-ground road)
                                  (road-point-cover road)))
              (bed (if (> (road-point-bench road) 0.5)
                       (bench-level centre road) bed)))
         (vec3 (- (+ bed top) 0.013)
               (road-point-slope road))))))

;;; The coarse shore lane is a habitat estimate. A fine depression
;;; flooded by an actual sheet must not sprout daisies under water.
(define-shader-abstraction dry-shoots (xz y)
  `(let* ((site (* ,xz (swizzle lattice :xy)))
          (extent (swizzle size :xy))
          (level (* (swizzle (sheet-between water-levels site extent) :x)
                    (swizzle scale :y))))
     (only-where (and (> level ,y) (wet-cell heights water-levels site extent))
         1.0
       (- 1.0 (smoothstep 0.0 0.054 (- level ,y))))))

;;; Project the whole patch through the lens at any zoom. A patch
;;; extends in view depth too. The CPU supplies the norms of x +/- w
;;; and y +/- w so corners stay visible until fully offscreen.
(define-shader-function plant-in-view (clip radius side-scales)
  (let* ((w (swizzle clip :w))
         (pad (* radius side-scales)))
    (and (> w (* -1.0 radius))
         (< (abs (swizzle clip :x)) (+ w (swizzle pad :x)))
         (< (abs (swizzle clip :y)) (+ w (swizzle pad :y))))))

(define-shader grass-tiles-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint
                        :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (tile-data :storage-buffer :binding 7 :element :vec4
                            :access :read-write)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (detail :texture-2d :binding 3)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (plants :texture-2d :binding 5)
                 (more-plants :texture-2d :binding 4)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
                 (water-levels :texture-2d :binding 14)
                 (closure :texture-2d :binding 9)
                 (litter :texture-2d :binding 10)
                 (linear-repeat :sampler :binding 1)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z))))
    (when (< index (* side side))
      (let* ((tile (swizzle window :w))
             (cell (window-cell window index))
             (centre (* (+ cell (vec2 0.5 0.5)) tile))
             (eye (swizzle camera-position :xyz))
             (across (- centre (swizzle eye :xz)))
             (horizontal (sqrt (dot across across)))
             (reach (swizzle habitat :x))
             (height (sample-ground-fine heights fine-heights centre lattice))
             (clip (* view-proj
                      (vec4 (- (vec3 (swizzle centre :x) (+ height 0.5)
                                     (swizzle centre :y))
                               eye)
                            1.0)))
             ;; A tile reaches above its root and sideways in wind.
             (radius (+ (* 0.75 tile) 1.25))
             (offset (- (vec3 (swizzle centre :x) height (swizzle centre :y))
                        eye))
             (distance (sqrt (dot offset offset)))
             (pixels (blade-pixels (swizzle habitat :w) distance))
             (fade (blade-budget horizontal reach))
             (fronds (fern-detail (swizzle habitat :w) distance))
             ;; Beyond the last fern or the widest flowering shoot,
             ;; neither draw can receive an instance. This also covers
             ;; looking down from high above the tile window.
             (inside (and (> fade 0.0)
                          (or (> fronds 0.0)
                              (> (blade-resolved (* 1.53 pixels)) 0.0))
                          (plant-in-view clip radius (swizzle interaction :xy)))))
        ;; Cull frustum/range before sampling 11 material textures per tile.
        (when inside
          (let* ((detail-uv (field-uv centre lattice))
                 (uv (+ detail-uv (/ (vec2 0.5 0.5) (swizzle lattice :w))))
                 (normal (normalize
                          (unpack-normal
                           (swizzle (sample-level normals linear-repeat uv 0.0)
                                    :xy))))
                 (near-road (road-search road-segments road-index centre
                                          (< horizontal 300.0) :paint))
                 (road (road-point road-segments road-index centre near-road))
                 (ac (road-point-across road))
                 (hw (road-point-half-width road))
                 (direction (road-point-dir road))
                 (outside (* (if (< ac 0.0) -1.0 1.0)
                             (vec2 (- 0.0 (swizzle direction :y))
                                   (swizzle direction :x))))
                 (passage (road-point-passage road))
                 (bench (and (> (road-point-bench road) 0.5)
                             (<= hw 2.0)
                             (< (abs ac) (+ hw (road-point-shoulder road)
                                            (* 1.6 (swizzle road-shape :w))))))
                 ;; Retain a tile crossing the edge. Cull individual
                 ;; roots against the tangent to the worn boundary.
                 (surveyed (and (> (road-point-found road) 0.5)
                                (< (max (road-point-paved road)
                                        (road-point-footpath road)) 0.5)
                                (< (abs ac) (+ hw (road-point-shoulder road)
                                               1.0))))
                 (bed (roadbed-where surveyed (road-point-along road) ac hw
                        (road-point-shoulder road) (road-point-ground road)
                        (road-point-cover road)))
                 (margin (only-where bench 2.0
                           (if surveyed (roadbed-edge bed)
                               (path-margin centre ac (road-point-along road)
                                            hw passage))))
                 (path-edge (and (> margin -0.22) (< margin 0.96)))
                 (verge (if bench (vec2 (step margin -0.22) 0.0)
                            (road-margins road centre)))
                 (strip (* (- 1.0 (max (road-point-paved road)
                                       (road-point-footpath road)))
                           (- 1.0 (road-point-deck road))
                           (swizzle verge :x)))
                 (land-sample (sample-level landscape linear-repeat uv 0.0))
                 (soil (sample-level ground linear-repeat uv 0.0))
                 (rim (local-shore (swizzle soil :x)
                                   (* detail-uv (swizzle size :xy))
                                   height normal (swizzle size :xy)))
                 (medium (read-grass-medium
                          centre land-sample
                          ;; The coarse trail lane does not clear a verge.
                          (* (vec4 rim (swizzle soil :yzw))
                             (vec4 1.0 1.0 (- 1.0 (swizzle verge :y)) 1.0))
                          (swizzle normal :y)
                          (/ (- height (swizzle relief :x))
                             (max (swizzle relief :y) 1.0))
                          (swizzle habitat :y)
                          (read-stand closure litter linear-repeat centre
                                      (swizzle stand-field :x)
                                      (swizzle stand-field :yz)
                                      (swizzle land-sample :w))
                          (read-heath detail linear-repeat detail-uv lattice)
                          (* (sample-level plants linear-repeat uv 0.0)
                             (- 1.0 (swizzle verge :y)))
                          (* (sample-level more-plants linear-repeat uv 0.0)
                             (vec4 (- 1.0 (swizzle verge :y))
                                   (- 1.0 (swizzle verge :y))
                                   (- 1.0 (swizzle verge :y)) 1.0))
                          (* (sample-level scars linear-repeat uv 0.0)
                             (vec4 (- 1.0 (swizzle verge :y)) 1.0 1.0 1.0))
                          (sample-level bedrock linear-repeat uv 0.0)))
                 (fern-base (grass-medium-fern medium))
                 (patch-fern (only-where (and (> fronds 0.0)
                                               (> fern-base 0.01))
                                         0.0 (fern-patch centre)))
                 (bank (grass-medium-bank medium))
                 (patch (only-where (or path-edge (> bank 0.01)) 0.0
                          (tussock-field centre)))
                 (mound (* bank (tussock-cover patch)))
                 (site (* fern-base patch-fern (- 1.0 (* 0.79 mound))))
                 (turf (grass-medium-leaf-area medium))
                 (leaf (* (max turf (* 0.63 mound))
                          (- 1.0 (* 0.61 site fronds))))
                 ;; The rest of the vegetation stops at the shoulder.
                 ;; Only a short rough sward reclaims a forest track.
                 (faces (road-earthwork road centre height))
                 (yard-share (yard-cover centre floor-a size-a floor-b size-b
                                         floor-c size-c hearth))
                 (tunnel-mouth (if (tunnel-clearing road height) 0.0 1.0))
                 (clear (* (dry-shoots centre height)
                           (- 1.0 (max (swizzle faces :x) (swizzle faces :y)))
                           (- 1.0 (swizzle verge :x)) yard-share tunnel-mouth))
                 (crop
                   (only-where (> strip 0.5) 0.0
                     (* (roadbed-sod bed)
                        (- 1.0 (snow-reach
                                (/ (- height (swizzle relief :x))
                                   (max (swizzle relief :y) 1.0))
                                (swizzle normal :y) 0.0
                                (swizzle land-sample :z) 0.0))
                        (dry-shoots centre (road-point-centre road))
                        (clamp (swizzle habitat :y) 0.0 1.0) yard-share)))
                 ;; Gaps and seed beds follow the adjacent tussocks.
                 ;; Cut the growth nearer the ground on kept paths.
                 (growth (smoothstep 0.24 0.69 patch))
                 ;; The broken sod piles up along the lip, then thins
                 ;; sharply where slabs of the old pavement show.
                 (heap (- 1.0 (smoothstep 0.13 0.49 (abs margin))))
                 (sod (min 1.0
                        (* (grass-medium-sod medium)
                           (mix 0.37 1.0 growth) (+ 0.73 (* 4.62 heap))
                           ;; No rim of turf on bare rock, a thin one in
                           ;; the shade.
                           (- 1.0 (roadbed-slab bed))
                           (- 1.0 (* 0.72 (roadbed-litter bed)))
                           (- 1.0 (* 0.22 (swizzle passage :y))))))
                 (cropped (- 1.0 (smoothstep 0.33 0.96 margin)))
                 (turn (drive-sweep (swizzle near-road :yz)))
                 (open (- 1.0 (smoothstep 0.06 0.72 (swizzle turn :x))))
                 (area (* open (+ (* (mix leaf sod cropped) clear) crop)))
                 (heather (if path-edge 0.0
                              (* (- 1.0 strip) (grass-medium-heather medium))))
                 (wanted (* area (shoot-detail pixels heather) fade 64.0))
                 (identity (cell-identity cell))
                 ;; The leaflets can still cover pixels after the grass
                 ;; thins out. Retire a complete fan, never half a frond.
                 (fans (if path-edge 0.0 (* 2.15 site fade fronds clear open)))
                 ;; The habitat normal is interpolated over many metres.
                 ;; Check the actual triangle once per surviving patch,
                 ;; before the LOD counts and their vertex ramps diverge.
                 (possible (> (lod-presence (max wanted fans)
                                            (lod-phase identity))
                              0.0008))
                 (plane (only-where possible (vec3 0.0 0.0 0.0)
                          (shoot-plane centre strip road near-road
                                       bench outside)))
                 (hold (if possible
                           (soil-on-grade (swizzle plane :yz)) 0.0))
                 (wanted (* wanted hold))
                 (fans (* fans hold))
                 (shoots (lod-shoots wanted identity (uint 64)))
                 (fan-count (lod-shoots fans identity (uint 3))))
            (when (or (> fan-count (uint 0)) (> shoots (uint 0)))
              (let* ((pool (atomic-add arguments (uint 80) (uint 1))))
                (when (< pool (grass-live-limit))
                  (let* ((wet (grass-medium-moisture medium))
                         (canopy (grass-medium-forest-cover medium))
                         ;; Mask each fraction before packing the two
                         ;; bytes. Scaling a packed word corrupts its
                         ;; low byte across the edge of a track.
                         (reeds (floor (+ 0.5 (* 255.0 (- 1.0 strip)
                                                (grass-medium-riparian
                                                 medium)))))
                         (willow-herb (if path-edge 0.0
                                          (* (- 1.0 strip)
                                             (grass-medium-fireweed medium))))
                         (g-now (wind-gust centre (swizzle camera-position :w)))
                         (g-prev (wind-gust centre (swizzle relief :z)))
                         (tint (mix (grass-medium-blade-tint medium)
                                    (vec3 0.56 0.524 0.244)
                                    (* 0.53 mound
                                       (- 1.0 (grass-medium-osier medium)))))
                         (lift (grass-medium-canopy-height medium))
                         (fringe (mix 0.112 0.44 (* mound mound mound)))
                         (tuft-height (mix fringe (max lift fringe)
                                           (smoothstep 0.02 0.42 turf)))
                         (tint (mix tint (vec3 0.58 0.525 0.231) (* 0.71 strip)))
                         (tuft-height (mix tuft-height (+ 0.105 (* 0.102 crop))
                                           strip))
                         ;; Sheltered clumps stand well above the crop.
                         ;; Leave the short blades in their shade.
                         (clipped (* (+ 0.154 (* 0.181 growth)
                                        (* 0.042 heap))
                                     (- 1.0 (* 0.25 (swizzle passage :y)))))
                         (tuft-height (mix tuft-height clipped cropped))
                         ;; Occasional tufts of ripe seed heads.
                         ;; Ripe bands follow the sunny swells. Shoots
                         ;; in a damp hollow stay green longer.
                         (ripe (smoothstep 0.26 0.71
                                           (- (grass-medium-bank medium)
                                              (* 0.57 (grass-medium-osier
                                                       medium)))))
                         (mound (mix (* mound (+ 0.80 (* 0.20 ripe)))
                                     (* 0.84 crop) strip))
                         (mound (if path-edge (* 0.60 growth) mound))
                         ;; Where only cropped turf grows there are no
                         ;; reeds, fireweed, heather or fern fans. Reuse
                         ;; their lanes for the signed edge and its normal.
                         (field (+ reeds
                                   (* 256.0 (floor (+ 0.5 (* 255.0 willow-herb))))))
                         (field (if path-edge (- -2.0 margin) field))
                         ;; Keep the same five vec4s per tile. The count
                         ;; is integral, leaving its fraction for mound.
                         (count-mound (+ (float shoots) (* 0.5 mound)))
                         (base (* pool (uint 5))))
                    (set-buffer-element tile-data base
                                        (vec4 (swizzle cell :x)
                                              (swizzle cell :y)
                                              count-mound (swizzle plane :x)))
                    (set-buffer-element tile-data (+ base (uint 1))
                                        (vec4 wanted wet
                                              canopy field))
                    (set-buffer-element tile-data (+ base (uint 2))
                                        (vec4 (swizzle tint :x)
                                              (swizzle tint :y)
                                              (swizzle tint :z)
                                              tuft-height))
                    (set-buffer-element tile-data (+ base (uint 3))
                                        (vec4 (if path-edge (swizzle outside :x)
                                                  heather)
                                              (swizzle plane :yz)
                                              (if path-edge (swizzle outside :y)
                                                  fans)))
                    (set-buffer-element tile-data (+ base (uint 4))
                                        (vec4 (swizzle g-now :x)
                                              (swizzle g-now :y)
                                              (swizzle g-prev :x)
                                              (swizzle g-prev :y)))
                    (when (> shoots (uint 0))
                      ;; Use the cutout pipeline where the bells of a
                      ;; flowering sprig or a grain can cover a pixel.
                      ;; Each count class shares one list between the
                      ;; two meshes. Fill from opposite ends. Each live
                      ;; tile emits at most one entry, so the two ends
                      ;; cannot cross before the live pool is full.
                      (let* ((tips (or (and (> (max heather willow-herb) 0.01)
                                            (> pixels 0.90))
                                       (and (> mound 0.64) (> pixels 1.62))))
                             ;; Keep every row of seed heads and ferns.
                             (compact (and (not tips) (< pixels 0.99)
                                           (<= mound 0.64)))
                             (size-class (grass-class shoots))
                             (bucket (if tips (uint 15)
                                         (if compact (+ size-class (uint 7))
                                             size-class)))
                             (list (if tips (uint 10) size-class))
                             (at (+ (* bucket (uint 5)) (uint 1)))
                             (n (atomic-add arguments at (uint 1)))
                             (slot (if compact
                                       (- (- (grass-live-limit) (uint 1)) n)
                                       n)))
                        (set-buffer-element tiles
                          (+ (* list (grass-live-limit)) slot) pool)))
                    (when (> fan-count (uint 0))
                      (let* ((slot (atomic-add arguments (uint 71) fan-count))
                             (first (+ (* (uint 7) (grass-live-limit)) slot)))
                        (let-vars ((clump (uint 0)))
                          (while (< clump fan-count)
                            (set-buffer-element tiles (+ first clump)
                              (+ (* pool (uint 16)) clump))
                            (set-var clump (+ clump (uint 1)))))))))))))))))

(define-shader-program grass-tiles
  :compute grass-tiles-compute)

;;; Individual stiffness stays with the root. All time dependence
;;; comes from the two wind samples, including the flutter. There is
;;; no shared tip oscillator to keep flowers swaying in a lull.
(define-shader-function blade-sway-gust (root bend flutter surge eddy)
  (let* ((phase (dot (swizzle root :xz) (vec2 8.21 13.41)))
         (yielding (+ 0.91 (* 0.13 (sin phase))))
         (lean (* 0.24 bend yielding))
         (turn (* eddy (+ lean (* 0.22 flutter))))
         (dx (- (* 0.83 surge lean) (* 0.56 turn)))
         (dz (+ (* 0.56 surge lean) (* 0.83 turn)))
         (dy (* -0.26 surge surge lean)))
    (vec3 dx dy dz)))

;;; One gust per plant and frame. Keep the two 16-byte instance rows:
;;; each slope component takes nine bits, surge nine and eddy six.
;;; These integers are exact in float32. At full flex the angular
;;; quantisation moves a reed tip by less than half a millimetre.
(define-shader-function shoot-wind (xz time slope)
  (let* ((g (wind-gust xz time))
         (tilt (floor (+ 255.5 (* 255.0 (clamp slope -1.0 1.0)))))
         (wind (floor (+ 0.5 (* 500.0 (swizzle g :x)))))
         (eddy (floor (+ 31.5 (* 250.0 (swizzle g :y))))))
    (+ (* 32768.0 tilt) (* 64.0 wind) eddy)))

(define-shader-function shoot-tilt (packed)
  (- (/ (floor (/ packed 32768.0)) 255.0) 1.0))

(define-shader-function shoot-sway (root flex packed)
  (let* ((wind (* 512.0 (fract (/ packed 32768.0))))
         (surge (* (floor wind) 0.002))
         (eddy (* (- (* 64.0 (fract wind)) 31.0) 0.004)))
    (blade-sway-gust root (* 0.33 flex) (* 0.11 flex) surge eddy)))

;;; Tussocks caught on the loose rim grow in a narrow strip just
;;; outside the tread. Move the leaves of a crown together.
;;; Limit the shift to part of the tile that supplied the root plane.
(define-shader-function bank-crown (site outward margin age tile)
  (let* ((d (+ margin (* tile (dot (- site (vec2 0.5 0.5)) outward))))
         (lip (mix 0.046 0.184 age))
         (pull (* 0.78 (- 1.0 (smoothstep 0.10 0.36 d))))
         (shift (clamp (* pull (- lip d)) -0.07 0.12)))
    (+ site (* outward (/ shift tile)))))

;;; Dry leaves persist as fine straw above this year's green blades.
;;; The shaded sheath at the base is still wrapped in the old thatch.
(define-shader-function bank-leaf-tint (grass dry vigour s)
  (let* ((living (mix (vec3 0.371 0.406 0.18) grass
                      (+ 0.26 (* 0.32 vigour))))
         (bleached (smoothstep 0.15 0.92 s))
         (tip (mix living (vec3 0.697 0.64 0.314) (* 0.52 bleached)))
         (straw (mix (vec3 0.606 0.47 0.26) (vec3 0.947 0.849 0.645)
                     (+ (* 0.71 bleached) (* 0.29 vigour))))
         (leaf (mix tip straw dry)))
    (mix (vec3 0.397 0.331 0.164) leaf (smoothstep 0.0 0.29 s))))

;;; In each quarter of the blade, the middle of its quadratic
;;; spine stands -A/64 away from the straight chord. Project that
;;; distance across the strip in its own half widths. Fade the
;;; correction when the blade turns edge on or stops resolving.
(define-shader-function blade-bow (offset tangent edge a width detail)
  (let* ((normal (cross3 tangent offset))
         (side (dot edge normal))
         (projection (/ (* side (dot a normal))
                        (max 0.000001 (+ (* side side)
                                        (* 0.06 (dot normal normal)))))))
    (* detail (clamp (/ projection (* -64.0 (max width 0.001))) -1.3 1.3))))

(define-shader grass-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (to-fragment :vec3 :location 0)
               (blade-normal :vec3 :location 1)
               (albedo :vec3 :location 2)
               (exposure :float :location 3)
               (dry-stem :float :location 4 :interpolation :flat)
               (here :vec4 :location 5)
               (then :vec4 :location 6)
               (petals :float :location 7)
               (blade :float :location 8 :interpolation :flat)
               (frond-uv :vec2 :location 9))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (weather :uniform-block :binding 8 :members #.*rain*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint)
                 (draw :uniform-block :binding 3 :members #.*grass-class*)
                 (tile-data :storage-buffer :binding 5 :element :vec4)))
  (let* ((slot (if (> (swizzle class :z) 0.5)
                   (- (- (grass-live-limit) (uint 1)) instance-index)
                   instance-index))
         (entry (buffer-element tiles (+ (uint (swizzle class :x)) slot)))
         (fern (> (swizzle class :y) 0.5))
         (pool (if fern (/ entry (uint 16)) entry))
         (base (* pool (uint 5)))
         (d0 (buffer-element tile-data base))
         (shoots (uint (swizzle d0 :z)))
         (shoot (+ (/ vertex-index (uint 10))
                   (if fern (* (mod entry (uint 16)) (uint 6)) (uint 0)))))
    (set-output clip-position (vec4 0.0 0.0 2.0 1.0))
    (set-output to-fragment (vec3 0.0 0.0 0.0))
    (set-output blade-normal (vec3 0.0 1.0 0.0))
    (set-output albedo (vec3 0.0 0.0 0.0))
    (set-output exposure 0.0)
    (set-output dry-stem 0.0)
    (set-output petals 0.0)
    (set-output blade 1.0)
    (set-output frond-uv (vec2 0.0 -1.0))
    (set-output here (vec4 0.0 0.0 0.0 1.0))
    (set-output then (vec4 0.0 0.0 0.0 1.0))
    (when (or fern (< shoot shoots))
      (let* ((cell (swizzle d0 :xy))
             (mound (* 2.0 (fract (swizzle d0 :z))))
             (d1 (buffer-element tile-data (+ base (uint 1))))
             (d2 (buffer-element tile-data (+ base (uint 2))))
             (d3 (buffer-element tile-data (+ base (uint 3))))
             (d4 (buffer-element tile-data (+ base (uint 4))))
             (wanted (swizzle d1 :x))
             (wet (swizzle d1 :y))
             (canopy (swizzle d1 :z))
             (path-edge (< (swizzle d1 :w) 0.0))
             (field (/ (max (swizzle d1 :w) 0.0) 256.0))
             (riparian (* (fract field) (/ 256.0 255.0)))
             (fireweed (/ (floor field) 255.0))
             (blade-tint (swizzle d2 :xyz))
             (canopy-height (swizzle d2 :w))
             (heather (if path-edge 0.0 (swizzle d3 :x)))
             (grade (swizzle d3 :yz))
             (ground-normal (normalize (vec3 (* -1.0 (swizzle grade :x)) 1.0
                                             (* -1.0 (swizzle grade :y)))))
             (fans (swizzle d3 :w))
             (id (cell-identity cell))
             (threshold (+ (float (if fern (/ shoot (uint 6)) shoot))
                           (lod-phase id)))
             (clump-id (fern-clump-id id (/ shoot (uint 6))))
             (corner (mod vertex-index (uint 10)))
             (section (float (/ corner (uint 2))))
             (right-edge (if (= (mod corner (uint 2)) (uint 1)) 1.0 -1.0))
             (tile (swizzle window :w))
             (identity (uvec2 (+ (* (swizzle id :x) (uint 73856093)) shoot)
                              (+ (* (swizzle id :y) (uint 19349663))
                                 (* shoot (uint 83492791)))))
             (tuft (if path-edge (/ shoot (uint 8)) (/ shoot (uint 4))))
             (tuft-id (uvec2 (+ (* (swizzle id :x) (uint 2654435761)) tuft)
                             (+ (* (swizzle id :y) (uint 2246822519))
                                (* tuft (uint 3266489917)))))
             (tuft-pos (vec2 (+ 0.14 (* 0.72 (plant-hash tuft-id (uint 1))))
                             (+ 0.14 (* 0.72 (plant-hash tuft-id (uint 2))))))
             (blade-jit (vec2 (- (plant-hash identity (uint 1)) 0.5)
                              (- (plant-hash identity (uint 2)) 0.5)))
             ;; Cut sod breaks off in small tufts with a shared root.
             (crop-age (plant-hash tuft-id (uint 6)))
             (outside (swizzle d3 :xw))
             (tile-margin (- -2.0 (swizzle d1 :w)))
             (cluster (only-where path-edge tuft-pos
                        (bank-crown (- (* tuft-pos 1.11) (vec2 0.055 0.055))
                                    outside tile-margin crop-age tile)))
             (scatter (if path-edge (mix 0.067 0.194 crop-age) 0.34))
             (root-xz (+ (* cell tile)
                         (* (+ cluster (* blade-jit scatter)) tile)))
             (clump-xz (+ (* cell tile)
                          (* (vec2 (+ 0.18 (* 0.64
                                              (plant-hash clump-id (uint 3))))
                                   (+ 0.18 (* 0.64
                                              (plant-hash clump-id (uint 4)))))
                             tile)))
             (plant-xz (if fern
                           (+ clump-xz (* blade-jit 0.06))
                           root-xz))
             (centre (* (+ cell (vec2 0.5 0.5)) tile))
             (local (- plant-xz centre))
             (margin (if path-edge
                         (+ tile-margin (dot local outside))
                         1.0))
             (plant-h (+ (swizzle d0 :w) (dot grade local)))
             (eye (swizzle camera-position :xyz))
             (root (vec3 (swizzle plant-xz :x) plant-h (swizzle plant-xz :y)))
             (offset (- root eye))
             (distance (sqrt (dot offset offset)))
             (focal (swizzle habitat :w))
             (pixels (blade-pixels focal distance))
             (resolved (blade-resolved pixels))
             (ling (and (not fern)
                        (> heather 0.001)
                        (< (plant-hash identity (uint 7)) heather)))
             (sedge (and (not fern) (not ling)
                         (> riparian 0.22)
                         (< (plant-hash identity (uint 9)) (* 0.72 riparian))))
             (crown (only-where ling (vec3 0.5 0.0 0.0)
                      (ling-profile root-xz)))
             (ling-old (only-where ling 0.0 (ling-age root-xz)))
             (ling-young (- 1.0 (smoothstep 0.25 0.40 ling-old)))
             (cushion (only-where ling 1.0
                        (ling-cushion (swizzle crown :x) ling-old)))
             (bloom-rise (/ (- plant-h (swizzle relief :x))
                            (max (swizzle relief :y) 1.0)))
             (micro (smoothstep 1.5 4.0 pixels))
             ;; Use the cull's actual budget. Reconstructing it at
             ;; another root, especially on a graded bank, let entire
             ;; shoots vanish while their vertex scale was still high.
             (patch (if ling (smoothstep 0.10 0.35 cushion) 1.0))
             (foot (contact-at offset))
             (free (* (contact-cover foot) (flag-cover offset)
                      (smoothstep -0.016 0.028 margin)))
             (presence (* free (lod-presence (if fern fans (* wanted patch))
                                             threshold))))
        ;; Every vertex of this shoot has the same presence. Leave the
        ;; whole strip clipped before computing its shape, tint and motion.
        (when (> presence 0.001)
          (let* ((vigour (plant-hash identity (uint 4)))
                 (layer-r (plant-hash identity (uint 14)))
                 ;; A few torn fibres turn back over the bank. They
                 ;; are shorter and stiffer than the living blades.
                 (rootlet (and (< margin 0.093) (< layer-r 0.19)))
                 (is-grass (and (not fern) (not ling) (not sedge)))
                 (lawny (and is-grass (< layer-r (- 0.54 (* 0.29 mound)))))
                 (willow-herb (and is-grass (not lawny)
                              (< (plant-hash identity (uint 38))
                                 (* 0.49 fireweed))))
                 (crest (* (smoothstep 0.64 0.97 mound)
                           (smoothstep 0.16 0.80 crop-age)))
                 (seed-stalk (and is-grass (not willow-herb)
                                  (> layer-r (- 1.0 (* crest 0.425)))
                                  (< canopy (+ 0.43 (* 0.30 crest)))))
                 (scale (* (sqrt presence)
                           (+ 0.60 (* 0.35 wet) (* 0.08 (- 1.0 canopy)))
                           (+ 0.65 (* 0.65 vigour vigour))
                           (- 1.0 (* 0.32 (smoothstep 0.40 0.95 canopy)))))
                 (up (normalize (mix ground-normal (vec3 0.0 1.0 0.0)
                                     (if ling 0.82 0.72))))
                 (turn (if fern
                           (+ (* 6.2831853 (plant-hash clump-id (uint 5)))
                              (* (float (mod shoot (uint 6))) 1.256637)
                              (* 0.34 (- (plant-hash identity (uint 6)) 0.5)))
                           (+ (* 6.2831853 (plant-hash identity (uint 5)))
                              (* 0.55 (- (plant-hash identity (uint 6)) 0.5)))))
                 ;; Successive leaves open around a common crown.
                 (turn (if path-edge
                           (+ (* 6.2831853 crop-age) (* 0.21 turn)
                              (* 2.399963 (float (mod shoot (uint 8)))))
                           turn))
                 (sideways (normalize (+ (cross3 up (vec3 0.0 0.0 1.0))
                                         (vec3 0.001 0.0 0.0))))
                 (along (normalize (cross3 sideways up)))
                 (any-way (normalize (+ (* sideways (cos turn))
                                        (* along (sin turn)))))
                 (downhill (vec3 (* -1.0 (swizzle crown :y)) 0.0
                                 (* -1.0 (swizzle crown :z))))
                 (fall (sqrt (dot downhill downhill)))
                 (out (if ling
                          (normalize (+ any-way
                                        (* (/ downhill (max fall 0.001)) 0.7
                                           (smoothstep 0.05 0.40 fall))))
                          any-way))
                 (out (only-where rootlet out
                        (normalize (- (* out 0.58)
                                      (vec3 (swizzle outside :x) 0.0
                                            (swizzle outside :y))))))
                 (spread (+ 0.78 (* 0.46 (plant-hash identity (uint 11)))))
                 (fern-size (* (+ 0.78 (* 0.72 (plant-hash clump-id (uint 6))))
                               (+ 0.85 (* 0.30 (plant-hash identity (uint 12))))
                               (sqrt presence)))
                 (blade-reach (if fern (* 0.45 fern-size)
                                  (* scale spread
                                     (if ling (* 0.15 (- 1.25 cushion))
                                         (if sedge 0.34
                                             (if lawny 0.125
                                                 (if seed-stalk 0.14 0.21)))))))
                 (climb (if fern (* 0.47 fern-size)
                            (if ling
                                (* scale 0.46 (+ 0.25 (* 0.75 cushion))
                                   (- 1.0 (* 0.40 ling-young))
                                   (- 1.0 (* 0.45
                                             (smoothstep 0.45 0.80 bloom-rise)))
                                   (+ 0.85 (* 0.30
                                              (plant-hash identity (uint 12)))))
                                (* (sqrt presence) canopy-height
                                   (+ 0.62 (* 0.58 vigour vigour)) spread
                                   (if sedge 2.15
                                       (if lawny 0.74
                                           (if seed-stalk (+ 1.71 (* 0.76 crop-age))
                                                   (if willow-herb 1.50 1.13))))))))
                 ;; Some old blades lie almost flat across their
                 ;; neighbours. A few new ones rise through the mat.
                 (straw (plant-hash identity (uint 19)))
                 (dry (only-where (and path-edge (not rootlet)) 0.0
                        (smoothstep 0.32 0.91
                          (- (+ (* 0.62 crop-age) (* 0.28 straw)
                                (* 0.40 layer-r) (* 0.085 vigour))
                             (* 0.46 wet) (* 0.31 canopy)))))
                 (laid (if path-edge (smoothstep 0.19 0.95 straw) 0.0))
                 ;; A blade aimed along the way has more room to
                 ;; unroll than one caught under a passing wheel.
                 (blade-reach
                   (only-where path-edge blade-reach
                     (let* ((toward (- 0.0 (dot outside (swizzle out :xz))))
                            (room (/ (+ margin 0.071) (max 0.25 toward)))
                            (length (* (sqrt presence) spread
                                       (+ 0.095 (* 0.11 vigour)
                                          (* 0.068 laid)))))
                       (min room (if rootlet (* 0.60 length) length)))))
                 ;; The low rosette fills out before any leaf stands
                 ;; tall. Keep the highest straw in proportion to its
                 ;; span so it can still turn down under its own weight.
                 (climb
                   (only-where path-edge climb
                     (let* ((high (* (sqrt presence) canopy-height
                                     (+ 0.21 (* 0.25 vigour) (* 0.19 dry))
                                     (- 1.0 (* 0.40 laid)))))
                       (if rootlet (* 0.082 scale)
                           (min high (* blade-reach (+ 0.49 (* 0.39 dry))))))))
                 ;; Give each shoot the room to open. Only a shoot
                 ;; within its own reach of a solid tests the far end
                 ;; of its arc. Turn a blocked one aside, with some
                 ;; of its spread going up instead.
                 (room (swizzle foot :x))
                 (nearby (* (swizzle foot :w)
                            (- 1.0 (smoothstep 9.0 18.0 distance))))
                 (obstruction
                   (only-where (and (> nearby 0.0)
                                    (< room (+ 0.057 blade-reach))) 0.0
                     (let* ((tip (+ offset (* out blade-reach)
                                    (* up (min 0.13 (* climb 0.58)))))
                            (gap (swizzle (contact-at tip) :x)))
                       (* nearby (- 1.0 (smoothstep -0.024 0.057 gap))))))
                 (bend (* obstruction (if (< layer-r 0.5) -1.0 1.0)))
                 (out (normalize (+ (* out (- 1.0 (* 0.91 obstruction)))
                                    (* (cross3 up out) bend))))
                 (climb (+ climb (* 0.38 blade-reach obstruction)))
                 (blade-reach (* blade-reach (- 1.0 (* 0.48 obstruction))))
                 (far-w (mix 1.0 1.25 (smoothstep 6.0 24.0 distance)))
                 (width (if fern (* 0.104 fern-size)
                            (* scale far-w
                               (if ling 0.033
                                   (if willow-herb 0.042
                                       (if sedge 0.017
                                           (if lawny 0.0092
                                               (if seed-stalk 0.0040 0.0105))))))))
                 (width (if path-edge
                            (* width (if rootlet 0.43
                                         (mix 0.89 (mix 0.51 0.29 micro) dry)))
                            width))
                 (lift (if fern 1.46
                           (if ling 1.0
                               (if sedge 1.38
                                   (if (or willow-herb seed-stalk) 1.42
                                       (if lawny 1.35 1.60))))))
                 (arch (if fern 0.82
                           (if ling 0.06
                               (if sedge 0.52
                                   (if (or willow-herb seed-stalk) 0.47
                                       (if lawny 0.52 0.74))))))
                 ;; A low arch catches the light on the bent part of
                 ;; the blade. Some dry tips trail back to the ground.
                 (turn-down (+ 1.56 (* 0.31 crop-age) (* 0.30 laid)))
                 (lift (if path-edge (* 2.0 turn-down) lift))
                 (arch (if path-edge (* turn-down turn-down) arch))
                 (olive (- (plant-hash identity (uint 17)) 0.5))
                 (own (* blade-tint
                         (vec3 (+ 1.0 (* 0.18 olive)) 1.0 (- 1.0 (* 0.16 olive)))
                         (+ 0.96 (* 0.11 straw))))
                 (tint (mix blade-tint own resolved))
                 (bloom (clamp (+ (ling-bloom bloom-rise 0.5) (* 0.5 ling-young))
                               0.0 1.0))
                 (ling-leaf (only-where ling (vec3 0.0 0.0 0.0)
                              (mix (mix (vec3 0.28 0.31 0.17)
                                        (vec3 0.40 0.33 0.21)
                                        (plant-hash identity (uint 31)))
                                   (vec3 0.40 0.38 0.35)
                                   (* 0.6 (smoothstep 0.70 0.85 ling-old)))))
                 (ling-spike (only-where ling (vec3 0.0 0.0 0.0)
                               (mix (mix (vec3 0.58 0.40 0.54)
                                         (vec3 0.43 0.27 0.24)
                                         (smoothstep 0.65 0.95
                                                     (plant-hash identity
                                                                 (uint 33))))
                                    (vec3 0.52 0.48 0.46)
                                    (smoothstep (- bloom 0.15) (+ bloom 0.15)
                                                (plant-hash identity
                                                            (uint 37))))))
                 (from-mover (- plant-xz (swizzle interaction :xz)))
                 (mover-distance (sqrt (dot from-mover from-mover)))
                 (radius (swizzle interaction :w))
                 (response (if (> radius 0.0)
                               (- 1.0 (smoothstep (* 0.18 radius) radius
                                                  mover-distance))
                               0.0))
                 (away (/ from-mover (max mover-distance 0.08)))
                 ;; Flatten the two intermediate rows onto their neighbours
                 ;; before dropping them from the index list. A small margin
                 ;; accounts for the tile centre vs the individual root.
                 (collapse (if (or fern (> mound 0.64)) 0.0
                               (- 1.0 (smoothstep 1.075 1.35 pixels))))
                 (odd (float (mod (/ corner (uint 2)) (uint 2))))
                 (t0 (if seed-stalk
                         (if (< section 2.0) (* section 0.38)
                             (+ 0.63 (* (- section 2.0) 0.185)))
                         (* (- section (* odd collapse)) 0.25)))
                 (rise (- (* lift t0) (* arch t0 t0)))
                 ;; Bury the base through small differences between
                 ;; the tile's tangent plane and the ribbon triangles.
                 (seat (if path-edge (* 0.044 (max 0.0 (- 1.0 (* 4.0 t0))))
                           0.0))
                 (upper (* (smoothstep 0.0 0.58 t0) response))
                 (lean (mix 0.81 1.21 laid))
                 (reach-t (if path-edge (* t0 (mix lean 1.0 t0))
                              (if (or fern ling) t0
                                  (expt (max t0 0.0001) 1.32))))
                 ;; Older stalks bow together downwind under the seed head.
                 (droop (if seed-stalk
                            (* (+ 0.087 (* 0.236 crop-age)) t0 t0 t0 climb)
                            0.0))
                 ;; Keep the strip, its two edges and wind offsets local to
                 ;; the stem. At 70 km float world positions advance 7.8 mm
                 ;; at a time, enough to collapse a narrow tip every gust.
                 (spine (- (+ (* out (* blade-reach reach-t))
                              (* up (- (* climb rise) seat))
                              (* (vec3 0.83 -0.12 0.56) droop)
                              (* (vec3 (swizzle away :x) 0.0 (swizzle away :y))
                                 (* 0.42 upper)))
                           (* up (* climb rise 0.72 response))))
                 (plume (if seed-stalk
                            (mix 0.89 (+ 6.35 (* 4.65 vigour))
                                 (smoothstep 0.63 0.815 t0))
                            (if willow-herb (+ 0.46 (* 0.75 (smoothstep 0.04 0.34 t0)))
                                1.0)))
                 (half-width
                   (if fern
                       (* width (+ 0.14 (* 0.86 (sin (* 3.1415927
                                                       (expt (max t0 0.001)
                                                             0.78))))))
                       (* width plume
                          (if ling (* (+ 0.65 (* 0.41 (sin (* t0 3.14))))
                                          (- 1.0 (* 0.70 (smoothstep 0.68 1.0 t0))))
                              (if (>= t0 0.999) 0.0
                                  (expt (max (- 1.0 (* 0.96 t0)) 0.0) 0.62))))))
                 (side (normalize (cross3 out up)))
                 (twist (+ (* 6.2831853 (plant-hash identity (uint 23)))
                           (* 2.2 t0)))
                 ;; Light follows the curl. Differentiate the three
                 ;; offsets of the spine, including its sideways hook,
                 ;; and roll the ribbon around that local tangent.
                 (curl (if path-edge
                           (* olive blade-reach t0 (- 2.51 (* 2.09 t0))) 0.0))
                 (tangent
                   (only-where path-edge out
                     (normalize
                       (+ (* out blade-reach (+ lean (* 2.0 (- 1.0 lean) t0)))
                          (* up climb (- lift (* 2.0 arch t0)))
                          (* side olive blade-reach (- 2.51 (* 4.18 t0)))))))
                 (face (if path-edge
                           (normalize (+ (cross3 side tangent)
                                         (* side (* 0.49 (sin twist)))))
                           (normalize (+ up (* out (* 0.55 rise))
                                         (* side (* 0.12 (sin twist)))))))
                 (edge (normalize (cross3 face tangent)))
                 ;; The folded sides of a grass leaf collect skylight
                 ;; even at the upright base. Roll its silhouette with
                 ;; the tangent, but light the pair of faces together.
                 (face (only-where path-edge face
                         (normalize (+ up (* face (+ 0.38 (* 0.31 t0)))))))
                 ;; A receding shoot cannot carry a full-length wind bend
                 ;; after most of its height has gone away.
                 (stiff (* (smoothstep 0.0 0.32 climb)
                           (if path-edge (if rootlet 0.0 (mix 0.58 0.81 dry))
                               (if ling 0.28 (if lawny 0.62
                                                 (if seed-stalk 1.49 1.02))))))
                 (t2 (* t0 t0))
                 (bend (* stiff 0.62 t2))
                 (flutter (* stiff 0.22 t2 t0 micro))
                 ;; Leave room to integrate coverage at each silhouette.
                 ;; The original edge is still at u = +/-1. Cap expansion
                 ;; on stems close to edge-on and on very fine tips.
                 (skirt (if fern 1.0
                            (+ 1.0 (min 1.25
                                        (/ (* 0.47 distance)
                                           (max 0.001 (* half-width focal)))))))
                 (bow (only-where (and path-edge (> micro 0.0)) 0.0
                        (blade-bow offset tangent edge
                          (- (* out blade-reach (- 1.0 lean))
                             (* up climb arch) (* side 2.09 olive blade-reach))
                          half-width micro)))
                 ;; Share the extra width between the two silhouettes.
                 (across (+ (* right-edge (+ skirt (* 0.5 (abs bow))))
                            (* 0.5 bow)))
                 (rest (+ spine (* edge (* half-width across)) (* side curl)))
                 (sway-now (if (> t0 0.001)
                               (blade-sway-gust root bend flutter
                                                (swizzle d4 :x) (swizzle d4 :y))
                               (vec3 0.0 0.0 0.0)))
                 (sway-prev (if (> t0 0.001)
                                (blade-sway-gust root bend flutter
                                                 (swizzle d4 :z) (swizzle d4 :w))
                                (vec3 0.0 0.0 0.0)))
                 (current (+ rest sway-now))
                 (previous (+ rest sway-prev))
                 (light (mix 0.72 t0 (smoothstep 0.30 0.92
                                                   (if ling (* pixels 2.3)
                                                       pixels))))
                 ;; A tip hanging back into the crown lies in the same
                 ;; shadow as the bases around it.
                 (light (only-where path-edge light
                          (mix light
                               (* (smoothstep 0.0 0.083 (* climb rise))
                                  (+ 0.36 (* 0.64 t0)))
                               resolved)))
                 (fern-age (plant-hash clump-id (uint 7)))
                 (fern-tint (mix (vec3 0.271 0.34 0.145)
                                 (vec3 0.557 0.543 0.218)
                                 (clamp (+ (* 0.65 t0) (* 0.35 fern-age))
                                        0.0 1.0)))
                 ;; The first frosts take the bracken a clump at a time,
                 ;; through straw gold to rust.
                 (fern-tint (mix fern-tint
                                 (mix (vec3 0.72 0.56 0.20)
                                      (vec3 0.58 0.32 0.13)
                                      (smoothstep 0.66 1.0 fern-age))
                                 (* (smoothstep 0.42 0.62 fern-age)
                                    (+ 0.62 (* 0.38 t0)))))
                 (sedge-tint (mix (vec3 0.20 0.33 0.12) (vec3 0.46 0.45 0.18)
                                  (smoothstep 0.55 1.0 t0)))
                 (grass-tint (if lawny
                                 (* tint (vec3 0.88 0.98 0.86))
                                 (if seed-stalk
                                     (mix tint
                                          (mix (vec3 0.59 0.422 0.218)
                                               (vec3 0.99 0.879 0.63)
                                               (+ (* 0.62 vigour)
                                                  (* 0.38 crop-age)))
                                          (smoothstep 0.44 0.87 t0))
                                     (mix tint (vec3 0.60 0.53 0.225)
                                          (* mound vigour t0)))))
                 (grass-tint
                   (only-where path-edge grass-tint
                     (if rootlet
                         (mix (vec3 0.425 0.31 0.16) (vec3 0.78 0.66 0.39)
                              vigour)
                         (bank-leaf-tint grass-tint dry vigour t0))))
                 (willow-herb-tint
                   (mix (mix (vec3 0.35 0.294 0.125) blade-tint
                             (smoothstep 0.04 0.61 t0))
                        (mix (vec3 0.616 0.297 0.293) (vec3 0.81 0.56 0.49)
                             vigour)
                        (smoothstep 0.59 0.91 t0)))
                 (section-tint
                   (if fern fern-tint
                       (if sedge (mix blade-tint sedge-tint resolved)
                           (if ling
                               (mix ling-leaf ling-spike
                                    (smoothstep 0.44 0.82 t0))
                               (if willow-herb willow-herb-tint grass-tint)))))
                 (here-clip (* view-proj (vec4 (+ offset current) 1.0))))
            (set-output clip-position (clip here-clip (swizzle temporal :zw)))
            (set-output to-fragment (+ offset current))
            (set-output blade-normal face)
            (set-output albedo (srgb section-tint))
            (set-output exposure light)
            (set-output dry-stem (if path-edge (mix 0.10 1.0 dry) 0.0))
            (set-output petals
                        (if path-edge (- bow 2.0)
                            (if (or ling willow-herb)
                                (smoothstep 0.45 0.86 t0) 0.0)))
            (set-output blade (if fern 0.0 1.0))
            ;; Vertex interpolation stays within one strip. The y ranges
            ;; distinguish an uncut blade, a sprig, and a grain head.
            (set-output frond-uv
                        (vec2 across (if (or fern ling willow-herb) t0
                                         (if seed-stalk (+ 2.0 t0)
                                             (if path-edge (- -1.0 t0) -1.0)))))
            (set-output here here-clip)
            (set-output then
                        (* previous-view-proj
                           (vec4 (+ (- root (swizzle previous-camera-position :xyz))
                                    previous)
                                 1.0)))))))))

;;; Signed inset from the leaf edge and a vein/bell lighting term.
;;; Work in the strip's own coordinates so the serrations sway with it.
(define-shader-function fern-leaflet (uv pixels repeat-detail)
  (let* ((u (abs (swizzle uv :x)))
         (v (swizzle uv :y))
         (side (step 0.0 (swizzle uv :x)))
         (row (+ (* v (+ 12.5 (* v 3.4))) (* side 0.36)))
         (sweep (* u (+ 0.42 (* u 0.72) (* v 0.54))))
         (phase (- row sweep))
         (rib (- (fract phase) 0.5))
         ;; Paired lobes sweep forward from each pinna. Fade the
         ;; secondary cuts first and preserve the mean width beyond.
         (fine (* repeat-detail (smoothstep 1.8 5.0 pixels)))
         (fold (fract (+ (* u 6.8) (* (abs rib) -1.32)
                         (* (floor phase) 0.31) (* side 0.28))))
         (lobe (smoothstep 0.0 0.26 (min fold (- 1.0 fold))))
         (lip (+ 1.0 (* fine (- (* 0.53 lobe) 0.367))))
         (w (* (mix 0.405 0.092 (* u u)) lip
               (smoothstep 0.065 0.20 v)
               (- 1.0 (smoothstep 0.77 1.0 u))))
         (leaf (- w (abs rib)))
         (stem (- (mix 0.066 0.031 v) u))
         (midrib (- 1.0 (smoothstep 0.0 0.065 (abs rib))))
         (light (+ 0.83 (* 0.34 u) (* 0.45 rib) (* 0.33 midrib)
                   (* fine (- (* 0.19 lobe) 0.137)))))
    ;; Subpixel rows become one strip with the mean width of the
    ;; paired leaflets, rather than a different set of holes each frame.
    (vec2 (mix (- (mix 0.06 0.56 (smoothstep 0.065 0.20 v)) u)
               (max stem leaf) repeat-detail)
          (mix 1.0 (if (> stem 0.0) 1.21 light) repeat-detail))))

(define-shader-function ling-sprig (uv pixels repeat-detail)
  (let* ((u (abs (swizzle uv :x)))
         (v (swizzle uv :y))
         (detail (* repeat-detail (smoothstep 1.12 3.20 pixels)))
         (bloom (smoothstep 0.38 0.74 v))
         (side (step 0.0 (swizzle uv :x)))
         ;; Alternate short scaly leaves, then pendant bells. Each
         ;; bell has a dark throat and catches the light on its lip.
         (phase (+ (* v 14.5) (* side 0.47)
                   (* u (mix -1.26 -0.26 bloom))))
         (y (- (fract phase) 0.5))
         (x (* (- u 0.56) 2.12))
         (ring (+ (* x x) (* 5.2 y y)))
         (bell (* 0.40 (- 1.0 ring)))
         (leaf (- (mix 0.43 0.09 (* u u)) (abs y)))
         (stem (- (mix 0.24 0.12 v) u))
         (inset (max stem (mix leaf bell bloom)))
         (lip (* (smoothstep 0.08 0.32 y) bloom))
         (light (mix 0.55 (+ 0.95 (* 0.25 u) (* lip 0.62))
                     (smoothstep -0.08 0.08 inset))))
    (vec2 (mix 0.28 (clamp inset -0.26 0.40) detail)
          (mix 1.0 light detail))))

;;; Awned spikelets, drawn into the same curved top two sections that
;;; survive at distance. Keep the centre line whole right into the tip.
(define-shader-function grain-head (uv pixels repeat-detail)
  (let* ((u (abs (swizzle uv :x)))
         (v (- (swizzle uv :y) 2.0))
         (side (step 0.0 (swizzle uv :x)))
         ;; An alternating pair of kernels taper to long pale awns.
         ;; A continuous midrib survives when those gaps become subpixel.
         (grain (+ (* v 20.0) (* side 0.47) (* -0.75 u) (* -0.68 u u)))
         (rib (- (fract grain) 0.5))
         (edge (- (mix 0.41 0.048 (smoothstep 0.10 0.89 u)) (abs rib)))
         (inset (max (- 0.16 u) edge))
         (detail (* repeat-detail (smoothstep 1.62 3.14 pixels)
                    (smoothstep 0.63 0.73 v)))
         (light (+ 0.71 (* u 0.64) (* rib 0.55)
                   (* 0.28 (smoothstep 0.72 0.96 v)))))
    (vec2 (mix 0.055 inset detail) (mix 1.0 light detail))))

(define-shader-abstraction grass-fragment-body (cutout)
  ;; A blade's projected width also depends on its taper and which
  ;; way it faces. Measure it on the strip before a fragment discards.
  `(let* ((du (derivative-x frond-uv))
          (dv (derivative-y frond-uv))
          (foot (+ (* du du) (* dv dv)))
          (span (/ 2.0 (sqrt (max 0.0001 (swizzle foot :x)))))
          (steady (smoothstep 0.25 1.25 span))
          ;; Length of the strip crossing a one-pixel footprint.
          ;; These blades have no petals. Their two spare lanes
          ;; carry the bow of the chord and position along the leaf.
          (inset (only-where (> dry-stem 0.0) (swizzle frond-uv :x)
                   (let* ((q (fract (* -4.0 (swizzle frond-uv :y)))))
                     (- (swizzle frond-uv :x)
                        (* (+ petals 2.0) 4.0 q (- 1.0 q))))))
          (edge (* 0.5 span (- 1.0 (abs inset))))
          (coverage (min (min 1.0 span) (max 0.0 (+ 0.5 edge))))
          ,@(when cutout
            `((size (blade-pixels (swizzle habitat :w)
                                  (sqrt (dot to-fragment to-fragment))))
              (v (swizzle frond-uv :y))
              (rows (if (>= v 2.0) 20.0 15.0))
              (cycles (* rows (sqrt (swizzle foot :y))))
              (fine (* steady (- 1.0 (smoothstep 0.16 0.51 cycles))))
              (shape (if (< blade 0.5) (fern-leaflet frond-uv size fine)
                         (if (>= v 2.0) (grain-head frond-uv size fine)
                             (if (>= v 0.0) (ling-sprig frond-uv size fine)
                                 (vec2 1.0 1.0))))))))
     ,@(when cutout
         `((when (or (< (swizzle shape :x) 0.0)
                     (< coverage 0.01)) (discard))))
     (let* ((eye (swizzle camera-position :xyz))
            (world-position (+ eye to-fragment))
            (distance (sqrt (dot to-fragment to-fragment)))
            (view (/ to-fragment (max distance 0.0001)))
            ;; A leaf has no back: it faces whoever looks at it.
            (n0 (normalize blade-normal))
            (n (if (> (dot n0 view) 0.0) (* -1.0 n0) n0))
            (l (swizzle sun-direction :xyz))
            (pixels (blade-pixels (swizzle habitat :w) distance))
            ;; Only a grass blade settles to the ensemble; a flower's or fern's
            ;; parts keep their own shading.
            (resolved (mix 1.0 (blade-resolved pixels) blade))
            (resolvable (* steady (smoothstep 1.5 4.0 pixels)))
            (petal (smoothstep 0.25 0.75 petals))
            ;; At a grazing angle the two sides exchange places.
            ;; Return to the ensemble response through that crossing.
            (facing (smoothstep 0.0 0.16 (abs (dot n0 view))))
            (direct (* resolved facing (mix 0.38 1.0 steady)))
            (exp-t (clamp exposure 0.0 1.0))
            (root-ao (mix (if (> dry-stem 0.0) 0.77 0.50) 1.20
                          (smoothstep 0.0 1.0 exp-t)))
            (tip-warm (mix (vec3 0.90 0.97 0.94) (vec3 1.08 1.04 0.86)
                           (* (smoothstep 0.35 1.0 exp-t) blade)))
            (stroke-p (vec2 (* (+ (* 0.83 (swizzle world-position :x))
                                  (* 0.56 (swizzle world-position :z))) 0.22)
                            (* (+ (* -0.56 (swizzle world-position :x))
                                  (* 0.83 (swizzle world-position :z))) 0.72)))
            (brush (only-where (> blade 0.5) 0.0
                     (- (value-noise stroke-p) 0.5)))
            (painterly (* (vec3 (+ 1.0 (* 0.14 brush))
                                (+ 1.0 (* 0.06 brush))
                                (- 1.0 (* 0.14 brush)))
                          (+ 1.0 (* 0.10 brush))))
            (albedo-grad (* albedo root-ao tip-warm
                            (mix (vec3 1.0 1.0 1.0) painterly blade)))
            (albedo-here ,(if cutout
                              `(* albedo-grad (swizzle shape :y))
                              `albedo-grad))
            ;; The sun's shadow, four taps up close and single tap past 12 m,
            ;; combined with terrain horizons and canopy closure outside cascades.
            (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
            (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
            (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
            (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
            (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
            (opp-h (horizon-at ha hb (* -1.0 l)))
            (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                           world-gi))
            (bias (ground-shadow-bias distance 1.86))
            (shadow-sample
              (if (< distance 12.0)
                  (sun-lit-with-trust shadow-map shadow-compare
                                      to-fragment world-position bias 0.5)
                  (sun-lit-once-with-trust shadow-map shadow-compare
                                           to-fragment world-position bias)))
            (taps (swizzle shadow-sample :x))
            (shadow-trust (swizzle shadow-sample :y))
            (canopy-far (mix 1.0 (- 1.0 (* 0.62 (swizzle canopy-info :x)))
                             (* (- 1.0 shadow-trust) (swizzle world-gi :w))))
            (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                              (swizzle world-position :y) (swizzle relief :x)
                              (swizzle relief :y)))
            (cast (* (mix 1.0 taps (clamp (* 2.5 (- 1.0 fog)) 0.0 1.0))
                     h-lit canopy-far))
            (lambert (mix (+ 0.30 (* 0.46 (abs (swizzle l :y))))
                          (clamp (/ (+ (dot n l) 0.10) 1.10) 0.0 1.0)
                          direct))
            (back (mix 0.30 (expt (max (dot (* -1.0 n) l) 0.0) 1.8) resolvable))
            (transmitted (mix (* (/ 0.14 3.2) cast)
                              (* back (exp (* -2.0 (- 1.0 exposure))) cast)
                              direct))
            (toward (clamp (dot view l) 0.0 1.0))
            (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
            (bounce-albedo (default-bounce-albedo world-position relief))
            (sky (world-sky-indirect (swizzle ambient :xyz)
                                     (swizzle sun-diffuse :xyz) l
                                     (swizzle sky-sun :xyz) overcast n gi-sample
                                     (swizzle canopy-info :y)
                                     (swizzle canopy-info :z)
                                     (swizzle world-gi :z)
                                     (swizzle world-gi :w) h-lit opp-h
                                     bounce-albedo cast 0.0))
            (back-sky (only-where (< resolved 0.99) sky
                        (world-sky-indirect (swizzle ambient :xyz)
                                            (swizzle sun-diffuse :xyz) l
                                            (swizzle sky-sun :xyz) overcast
                                            (* -1.0 n) gi-sample
                                            (swizzle canopy-info :y)
                                            (swizzle canopy-info :z)
                                            (swizzle world-gi :z)
                                            (swizzle world-gi :w) h-lit opp-h
                                            bounce-albedo cast 0.0)))
            (ensemble-sky (* 0.5 (+ sky back-sky)))
            (sun-light (swizzle sun-diffuse :xyz))
            (lit (* albedo-here (+ (mix ensemble-sky sky resolved)
                                   (* sun-light (* lambert cast
                                                   (- 1.0 (* 0.45 transmitted))))
                                   (lamp-light lamp lamp-color world-position
                                               (vec3 0.0 1.0 0.0)))))
            (glow (* (vec3 (sqrt (swizzle albedo-here :x))
                           (sqrt (swizzle albedo-here :y))
                           (sqrt (swizzle albedo-here :z)))
                     sun-light (mix (vec3 0.92 1.0 0.24) (vec3 1.0 0.90 0.74)
                                    (max petal dry-stem))
                     (* transmitted (+ 0.20 (* 0.80 toward toward toward))
                        (mix 3.2 2.1 petal))))
            (wobble (* 0.25 resolvable))
            (axis (normalize (vec3 (* wobble (swizzle n :x)) 1.0
                                   (* wobble (swizzle n :z)))))
            (half (normalize (- l view)))
            (axial (dot axis half))
            (glint (* (expt (sqrt (clamp (- 1.0 (* axial axial)) 0.0 1.0))
                            (mix 10.0 64.0 resolvable))
                      (+ 0.10 (* 0.90 toward toward))))
            (sheen (* (swizzle sun-specular :xyz)
                      (* glint cast (smoothstep 0.40 2.0 pixels)
                         (* (mix 0.16 1.0 steady)
                            (mix 0.40 1.0 resolvable))
                         (+ 0.30 (* 0.70 exposure)) 2.4
                         (- 1.0 (* 0.78 petal)))))
            ;; Light shines through the thin edges of dry straw.
            ;; Below a pixel carry their mean, retiring the glint
            ;; on the rolled face as its normal stops resolving.
            (sheen
              (only-where (> dry-stem 0.0) sheen
                (let* ((rim (mix 0.39 (smoothstep 0.26 0.92 (abs inset))
                                 steady))
                       (flash (expt (abs (dot n half)) 12.0))
                       (translucent (* rim (+ 0.034 (* 0.156 toward))))
                       (shine (* dry-stem cast resolved exp-t
                                 (+ translucent (* 0.19 resolvable flash)))))
                  (+ sheen (* sun-light (vec3 1.0 0.817 0.51) shine))))))
       (set-output color (vec4 (hazed (+ lit glow sheen) world-position eye
                                      fog-color (swizzle sky-sun :xyz) relief)
                               coverage))
       (surface-motion (vec4 (- (clip-uv then) (clip-uv here))
                       0.0 coverage)
                       albedo-here n 0.82))))

(define-surface-fragment grass-fragment
    (:stage :fragment
     :inputs ((to-fragment :vec3 :location 0)
              (blade-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (exposure :float :location 3)
              (dry-stem :float :location 4 :interpolation :flat)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (petals :float :location 7)
              (blade :float :location 8 :interpolation :flat)
              (frond-uv :vec2 :location 9))
     :outputs ((color :vec4 :location 0)
               (motion :vec4 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (grass-fragment-body nil))

(define-surface-fragment grass-fern-fragment
    (:stage :fragment
     :inputs ((to-fragment :vec3 :location 0)
              (blade-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (exposure :float :location 3)
              (dry-stem :float :location 4 :interpolation :flat)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (petals :float :location 7)
              (blade :float :location 8 :interpolation :flat)
              (frond-uv :vec2 :location 9))
     :outputs ((color :vec4 :location 0)
               (motion :vec4 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (grass-fragment-body t))

(define-shader-program grass
  :vertex grass-vertex
  :fragment grass-fragment)
(define-shader-program grass-guided
  :vertex grass-vertex
  :fragment grass-fragment-guided)

(define-shader-program grass-fern
  :vertex grass-vertex
  :fragment grass-fern-fragment)
(define-shader-program grass-fern-guided
  :vertex grass-vertex
  :fragment grass-fern-fragment-guided)

;;; -- the sward canopy -------------------------------------------------------
;;;
;;; Lift a 4x4 grid over each terrain-aligned patch. As the shoots
;;; shrink, march a short ray through the sward and integrate extinction
;;; front to back. Once the whole meadow is subpixel the soil remains.

(define-shader-function grass-gust (xz time)
  (swizzle (wind-gust xz time) :x))

(define-shader-function ensemble-axis (xz ground-normal time)
  (normalize (+ (mix (normalize ground-normal) (vec3 0.0 1.0 0.0) 0.72)
                (* (vec3 0.83 0.0 0.56) (* 0.24 (grass-gust xz time))))))

;;; The middle rung: what single blades no longer carry, while the sward's
;;; whole height still spans a pixel.
(define-shader-function canopy-fraction (focal distance budget)
  (* (- 1.0 (* (blade-resolved (blade-pixels focal distance)) budget))
     (smoothstep 0.28 1.15 (feature-pixels 0.42 focal distance))))

;;; Each listed sward patch: its cell (x, z), then the ground height under
;;; each of its 5x5 vertices.
(define-shader-abstraction sward-patch-words ()
  `(uint 27))

;;; The patches in view, in the window's own order.  An atomic append
;;; would order them as the GPU's threads happened to run, and the canopy
;;; blends, so its overlaps would round differently from run to run.
;;; SWARD-CELLS marks each cell in view and counts each group of 64;
;;; SWARD-PATCHES then puts a marked cell after every marked cell before
;;; it: the groups' counts before its own, then its own group's marks.
(define-shader sward-cells-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id)
              (local :uint :built-in :local-invocation-index))
     :shared ((seen :uint 64))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (marks :storage-buffer :binding 2 :element :uint
                        :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (heights :texture-2d :binding 0)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z)))
         (cells (* side side))
         (patch (swizzle window :w))
         (cell (+ (swizzle window :xy)
                  (vec2 (float (mod index side)) (float (/ index side)))))
         (centre (* (+ cell (vec2 0.5 0.5)) patch))
         (radius (+ (* 0.72 patch) 1.0))
         (across (- centre (swizzle camera-position :xz)))
         (height (sample-ground heights centre lattice))
         (clip (* view-proj
                  (vec4 (- (vec3 (swizzle centre :x) (+ height 0.3)
                                 (swizzle centre :y))
                           (swizzle camera-position :xyz))
                        1.0)))
         (visible (and (< index cells)
                       (< (sqrt (dot across across))
                          (+ (swizzle habitat :x) radius))
                       (plant-in-view clip radius (swizzle interaction :xy))))
         (mark (if visible (uint 1) (uint 0))))
    (set-shared-element seen local mark)
    (workgroup-barrier)
    (when (< index cells)
      (set-buffer-element marks index mark))
    (when (= local (uint 0))
      (let* ((count (counted-fold (i (uint 64) total (uint 0))
                      (+ total (shared-element seen i)))))
        (set-buffer-element marks (+ cells (/ index (uint 64))) count)
        (atomic-add arguments (uint 1) count)))))

(define-shader-program sward-cells
  :compute sward-cells-compute)

(define-shader sward-patches-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (marks :storage-buffer :binding 2 :element :uint)
                 (tiles :storage-buffer :binding 3 :element :uint
                        :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z)))
         (cells (* side side)))
    (when (and (< index cells) (> (buffer-element marks index) (uint 0)))
      (let* ((group-index (/ index (uint 64)))
             (group-start (* group-index (uint 64)))
             (before (counted-fold (g group-index total (uint 0))
                       (+ total (buffer-element marks (+ cells g)))))
             (slot (counted-fold (j (- index group-start) total before)
                     (+ total (buffer-element marks (+ group-start j)))))
             (cell (+ (swizzle window :xy)
                      (vec2 (float (mod index side)) (float (/ index side)))))
             (at (* slot (sward-patch-words))))
        (set-buffer-element tiles at (bit-cast :uint (swizzle cell :x)))
        (set-buffer-element tiles (+ at (uint 1))
                            (bit-cast :uint (swizzle cell :y)))
        ;; The translucent meadow has to sit on the same triangles as
        ;; the blades it replaces. The raw hill can stand a metre above
        ;; a cutting and project a strip of heather across a solid rock.
        (let-vars ((corner (uint 0)))
          (while (< corner (uint 25))
            (let* ((xz (* (+ cell (/ (vec2 (float (mod corner (uint 5)))
                                           (float (/ corner (uint 5))))
                                     4.0))
                          (swizzle window :w)))
                   (node (* xz (swizzle lattice :xy))))
              (set-buffer-element
               tiles (+ at (uint 2) corner)
               (bit-cast :uint
                         (survey-height node :bank (swizzle interaction :zw)))))
            (set-var corner (+ corner (uint 1)))))))))

(define-shader-program sward-patches
  :compute sward-patches-compute)

(define-shader sward-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (to-fragment :vec3 :location 0)
               (ground-position :vec3 :location 1)
               (ground-normal :vec3 :location 2)
               (sway-axis :vec3 :location 3)
               (tint :vec3 :location 4)
               (grain-xz :vec2 :location 5)
               (medium :vec4 :location 6)
               (cover :vec4 :location 7)
               (here :vec4 :location 8)
               (then :vec4 :location 9))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint)
                 (heights :texture-2d :binding 0)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (water-levels :texture-2d :binding 2)
                 (normals :texture-2d :binding 1)
                 (detail :texture-2d :binding 3)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (plants :texture-2d :binding 5)
                 (more-plants :texture-2d :binding 4)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
                 (closure :texture-2d :binding 9)
                 (litter :texture-2d :binding 10)
                 (linear-repeat :sampler :binding 1)))
  (let* ((at (* instance-index (sward-patch-words)))
         (cell (vec2 (bit-cast :float (buffer-element tiles at))
                     (bit-cast :float (buffer-element tiles
                                                      (+ at (uint 1))))))
         (corner (vec2 (float (mod vertex-index (uint 5)))
                       (float (/ vertex-index (uint 5)))))
         (xz (* (+ cell (/ corner 4.0)) (swizzle window :w)))
         (detail-uv (field-uv xz lattice))
         (uv (+ detail-uv (/ (vec2 0.5 0.5) (swizzle lattice :w))))
         (normal (normalize
                  (unpack-normal
                   (swizzle (sample-level normals linear-repeat uv 0.0) :xy))))
         (height (bit-cast :float
                           (buffer-element tiles
                                           (+ at (uint 2) vertex-index))))
         (soil (sample-level ground linear-repeat uv 0.0))
         (rim (local-shore (swizzle soil :x) (* detail-uv (swizzle size :xy))
                           height normal (swizzle size :xy)))
         (grass-here (read-grass-medium
                      xz (sample-level landscape linear-repeat uv 0.0)
                      (vec4 rim (swizzle soil :yzw))
                      (swizzle normal :y)
                      (/ (- height (swizzle relief :x))
                         (max (swizzle relief :y) 1.0))
                      (swizzle habitat :y)
                      (read-stand closure litter linear-repeat xz
                                  (swizzle stand-field :x)
                                  (swizzle stand-field :yz)
                                  (swizzle (sample-level landscape
                                                         linear-repeat uv 0.0)
                                           :w))
                      (read-heath detail linear-repeat detail-uv lattice)
                  (sample-level plants linear-repeat uv 0.0)
                  (sample-level more-plants linear-repeat uv 0.0)
                  (sample-level scars linear-repeat uv 0.0)
                  (sample-level bedrock linear-repeat uv 0.0)))
         (drift (read-flower-drift xz (grass-medium-moisture grass-here)
                                   (grass-medium-forest-cover grass-here)
                                   (* (grass-medium-leaf-area grass-here)
                                      (- 1.0 (grass-medium-heather
                                              grass-here)))))
         (eye (swizzle camera-position :xyz))
         (ground-point (vec3 (swizzle xz :x) height (swizzle xz :y)))
         (offset (- ground-point eye))
         (distance (sqrt (dot offset offset)))
         (focal (swizzle habitat :w))
         (across (- xz (swizzle eye :xz)))
         (horizontal (sqrt (dot across across)))
         (budget (blade-budget horizontal (swizzle habitat :z)))
         (dry (dry-shoots xz height))
         (weight (* dry (canopy-fraction focal distance budget)))
         (ling (grass-medium-heather grass-here))
         (bank (grass-medium-bank grass-here))
         (age (only-where (> ling 0.001) 0.5 (ling-age xz)))
         (lift (mix (grass-medium-canopy-height grass-here)
                    (mix 0.19 0.29 (smoothstep 0.25 0.40 age)) ling))
         (axis (ensemble-axis xz normal (swizzle camera-position :w)))
         (previous-axis (ensemble-axis xz normal (swizzle relief :z)))
         ;; A whole canopy is represented at its optical centroid. The
         ;; first few unresolved blades should never lift a solid roof
         ;; through the skyline. Keep the roots registered to the soil.
         (centre (* lift weight (mix 0.23 0.48
                                  (grass-medium-leaf-area grass-here))))
         (current (vec3 (* (swizzle axis :x) centre 0.24) centre
                        (* (swizzle axis :z) centre 0.24)))
         (previous (vec3 (* (swizzle previous-axis :x) centre 0.24) centre
                         (* (swizzle previous-axis :z) centre 0.24)))
         (here-clip (* view-proj (vec4 (+ offset current) 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output to-fragment (+ offset current))
    (set-output ground-position ground-point)
    (set-output ground-normal normal)
    (set-output sway-axis axis)
    (set-output tint (mix (grass-medium-blade-tint grass-here)
                          (* (flower-wash (flower-drift-tint drift)) 0.81)
                          (* 0.21 (flower-drift-presence drift)
                             (- 1.0 (smoothstep 0.43 1.19
                                      (feature-pixels
                                       (flower-drift-diameter drift)
                                                      focal distance))))))
    ;; Rebase the fine strokes before interpolation. The origin may
    ;; jump only by a shared repeat of the two integer transforms.
    (set-output grain-xz
                (- xz (* (floor (* (swizzle eye :xz) 0.025)) 40.0)))
    (set-output medium (vec4 (grass-medium-leaf-area grass-here)
                             (grass-medium-clump grass-here)
                             (grass-medium-fern grass-here) lift))
    (set-output cover (vec4 dry ling age bank))
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (+ (- ground-point (swizzle previous-camera-position :xyz))
                            previous)
                         1.0)))))

;;; The mean projected leaf area along a ray through a clump, its grazing
;;; path capped by the clump's finite width.
(define-shader-function sward-path (axis ray clump)
  (let* ((mu (abs (dot (normalize axis) (normalize ray))))
         (area (mix 0.22 0.68 (sqrt (clamp (- 1.0 (* mu mu)) 0.0 1.0))))
         (limited (/ area (mix 2.55 3.15 (clamp clump 0.0 1.0)))))
    (/ area (sqrt (+ (* mu mu) (* limited limited))))))

(define-shader-function sward-extinction (leaf clump)
  (* 3.65 (clamp leaf 0.0 1.0) (mix 0.88 1.12 (clamp clump 0.0 1.0))))

(define-shader-function mean-transmission (depth)
  (if (< depth 0.001) 1.0 (/ (- 1.0 (exp (* -1.0 depth))) depth)))

;;; The light a symmetric, two-sided leaf-normal distribution returns: four
;;; lobes of one tilt around the axis, weighted by how squarely each faces
;;; the viewer, never a sampled normal.
(define-shader-function sward-radiance (tint axis sun view sun-light
                                        sun-shine sky cast visibility
                                        sun-mean overcast lamp-fill)
  (let* ((base (srgb (* tint (+ 0.58 (* 0.66 0.72)))))
         (up (normalize axis))
         (helper (if (< (abs (swizzle up :y)) 0.92) (vec3 0.0 1.0 0.0)
                     (vec3 1.0 0.0 0.0)))
         (tangent (normalize (cross3 helper up)))
         (bitangent (normalize (cross3 up tangent)))
         (up-view (* 0.872506 (dot up view)))
         (t-view (* 0.488603 (dot tangent view)))
         (b-view (* 0.488603 (dot bitangent view)))
         (view-weight (+ (vec4 0.12 0.12 0.12 0.12)
                         (abs (vec4 (+ up-view t-view) (+ up-view b-view)
                                    (- up-view t-view) (- up-view b-view)))))
         (up-sun (* 0.872506 (dot up sun)))
         (t-sun (* 0.488603 (dot tangent sun)))
         (b-sun (* 0.488603 (dot bitangent sun)))
         (facing (abs (vec4 (+ up-sun t-sun) (+ up-sun b-sun)
                            (- up-sun t-sun) (- up-sun b-sun))))
         (mean-sun (/ (dot view-weight facing)
                      (max (dot view-weight (vec4 1.0 1.0 1.0 1.0)) 0.001)))
         (toward (clamp (dot view sun) 0.0 1.0))
         (reflected (* base sun-light (* mean-sun sun-mean)))
         (transmitted (* (vec3 (sqrt (swizzle base :x)) (sqrt (swizzle base :y))
                               (sqrt (swizzle base :z)))
                         sun-light (vec3 0.92 1.0 0.24)
                         (* 0.14 sun-mean
                            (+ 0.20 (* 0.80 toward toward toward)))))
         (half (normalize (- sun view)))
         (along (dot up half))
         (axial (sqrt (clamp (- 1.0 (* along along)) 0.0 1.0)))
         (sheen (* (expt axial 10.0) (+ 0.12 (* 0.88 toward toward)))))
    (+ (* base (+ sky lamp-fill))
       (* (+ reflected transmitted
             (* sun-shine (* 0.055 sheen sun-mean)))
          visibility))))

;;; One sample of the canopy column: density (denser toward the basal mat,
;;; with an upper-leaf shoulder), its lateral gradient, and its height.
(define-shader-function sward-sample (start view along ground-point normal
                                      column axis lift clump ling age)
  (let* ((point (+ start (* view along)))
         (h (clamp (/ (dot (- point ground-point) normal) column) 0.0 1.0))
         (rest (- (swizzle point :xz) (* (swizzle axis :xz) (* lift h 0.24))))
         (basal (+ 0.62 (* 0.88 (- 1.0 h))))
         (upper (* 0.34 (smoothstep 0.48 0.82 h)))
         ;; A cushion occupies the same place as its stems. Do not
         ;; scramble its xz by sample height, or fill the gap between
         ;; two plants when the last individual shoots retire.
         (warp (vec2 (* 3.7 h) (* -2.9 h)))
         (woody (smoothstep 0.02 0.70 ling))
         (lawn (only-where (< woody 1.0) (vec3 0.5 0.0 0.0)
                 (value-noise-gradient (+ (* rest 1.35) warp))))
         (tips (only-where (> woody 0.0) (vec3 0.5 0.0 0.0)
                 (ling-profile rest)))
         (fine (mix lawn tips woody))
         (broad (only-where (< woody 1.0) 0.5
                  (value-noise (- (+ (* rest 0.31) (vec2 11.3 7.1))
                                  (* warp 0.42)))))
         (crown (ling-cushion (swizzle fine :x) age))
         (leaf (* (smoothstep 0.0 0.27 crown)
                  (smoothstep (- h 0.44) (+ h 0.06) crown)))
         (density (* (+ basal upper) (mix 0.72 1.28 (swizzle fine :x))
                     (mix 0.86 1.14 (mix broad 0.5 woody))
                     (mix 0.94 1.06 clump)))
         (gradient (* (swizzle fine :yz) (* 1.35 (+ basal upper)
                                            (mix 0.56 0.62 ling)))))
    (vec4 (* density (mix 1.0 leaf ling)) gradient h)))

;;; What one sample adds before extinction: the canopy's radiance, shaded
;;; by height and by its clump's own facing.
(define-shader-function sward-source (radiance sample axis sun ling)
  (let* ((density (swizzle sample :x))
         (clump-normal (normalize (- axis (* (vec3 (swizzle sample :y) 0.0
                                                   (swizzle sample :z))
                                             0.38))))
         (reference (+ 0.28 (* 0.72 (clamp (/ (+ (dot axis sun) 0.12) 1.12)
                                           0.0 1.0))))
         (local (+ 0.28 (* 0.72 (clamp (/ (+ (dot clump-normal sun) 0.12)
                                          1.12)
                                       0.0 1.0)))))
    (* radiance (mix 0.46 1.0 (swizzle sample :w))
       (mix (vec3 1.0 1.0 1.0) (vec3 0.54 0.80 0.28)
            (* ling (- 1.0 (smoothstep 0.27 0.67 (swizzle sample :w)))))
       (mix 1.08 0.86 (clamp (/ density 2.2) 0.0 1.0))
       (clamp (/ local reference) 0.68 1.32))))

;;; Use the same tapered strokes as the turf at walking distance.
;;; One layer picks out the windward tips of a clump, the next keeps
;;; groups of clumps legible when individual tufts span less than a
;;; pixel. Reduce each towards the baked mean, with no change in energy
;;; when its last mip runs out. The two axes repeat in 40 metres.
(define-shader-abstraction sward-grain (phase footprint)
  `(let* ((p (* ,phase 0.025))
          (ridge (vec2 (dot p (vec2 3.0 2.0)) (dot p (vec2 -5.0 8.0))))
          (reach (turn-uv p 1.0 -1.0))
          (level (* 1.442695 (log (max 1.0 (* ,footprint 18.1)))))
          (fine-level (+ level 2.08))
          (fine (sample-level detail linear-repeat
                              (ground-tile-uv ridge (vec2 1.0 0.0))
                              fine-level))
          (mid (sample-level detail linear-repeat
                             (ground-tile-uv reach (vec2 1.0 0.0))
                             level))
          (fine-w (- 1.0 (smoothstep 4.0 6.0 fine-level)))
          (mid-w (- 1.0 (smoothstep 4.0 6.0 level)))
          (leaves (* (- (swizzle fine :w) 0.191) fine-w))
          (tufts (* (- (swizzle mid :w) 0.191) mid-w))
          (crease (* (- (swizzle mid :x) 0.388) mid-w))
          (strokes (+ (* leaves 0.94) (* tufts 0.55)))
          (light (clamp (+ 1.0 strokes (* 0.51 crease)) 0.62 1.72)))
     (* (vec3 (+ 1.0 (* strokes 0.16)) 1.0 (- 1.0 (* strokes 0.25)))
        light)))

(define-overlay-fragment sward-fragment
    (:stage :fragment
     :inputs ((to-fragment :vec3 :location 0)
              (ground-position :vec3 :location 1)
              (ground-normal :vec3 :location 2)
              (sway-axis :vec3 :location 3)
              (tint :vec3 :location 4)
              (grain-xz :vec2 :location 5)
              (medium :vec4 :location 6)
              (cover :vec4 :location 7)
              (here :vec4 :location 8)
              (then :vec4 :location 9))
     :outputs ((color :vec4 :location 0)
               (motion :vec4 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (weather :uniform-block :binding 8 :members #.*rain*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (heights :texture-2d :binding 0)
                 (water-levels :texture-2d :binding 2)
                 (detail :texture-2d :binding 3)
                 (ground :texture-2d :binding 7)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((dx (derivative-x grain-xz))
         (dy (derivative-y grain-xz))
         ;; Rebased plan coordinates retain their derivatives far
         ;; from the origin. Read them before any fragment rejects.
         (dh-x (derivative-x (swizzle ground-position :y)))
         (dh-y (derivative-y (swizzle ground-position :y)))
         (face (cross3 (vec3 (swizzle dx :x) dh-x (swizzle dx :y))
                       (vec3 (swizzle dy :x) dh-y (swizzle dy :y))))
         (up (/ (abs (swizzle face :y))
                (sqrt (max 1e-20 (dot face face)))))
         (field-xz (swizzle ground-position :xz))
         (turf (swizzle medium :x))
         (bank (swizzle cover :w))
         (clump (swizzle medium :y))
         (fern (swizzle medium :z))
         (lift (swizzle medium :w))
         ;; Decide what the lens resolves at the pixel. Interpolating
         ;; the decision across a whole patch paints its diagonals.
         (across (- field-xz (swizzle camera-position :xz)))
         (horizontal (sqrt (dot across across)))
         (budget (blade-budget horizontal (swizzle habitat :z)))
         (distance (sqrt (dot to-fragment to-fragment)))
         (reach (swizzle habitat :x))
         ;; A dry corner can face a submerged one across several
         ;; metres of open beach. Interpolate the signed shore distance
         ;; before applying a growth threshold, as the real stems do.
         (soil-uv (+ (field-uv field-xz lattice)
                     (/ (vec2 0.5 0.5) (swizzle lattice :w))))
         (shore (shore-metres
                  (local-shore (swizzle (sample-level ground linear-repeat soil-uv 0.0) :x)
                               (* (field-uv field-xz lattice) (swizzle size :xy))
                               (swizzle ground-position :y) ground-normal
                               (swizzle size :xy))))
         (margin (smoothstep 0.52 3.1 (+ shore (* 1.6 (- clump 0.5)))))
         (density-fraction
           (* margin (swizzle cover :x)
              (canopy-fraction (swizzle habitat :w) distance budget)
              (- 1.0 (smoothstep (* 0.90 reach) (* 0.995 reach) horizontal))))
         (ling (swizzle cover :y))
         (age (swizzle cover :z)))
    ;; Reject empty, bare, or blade-owned pixels before road search,
    ;; shadow taps, canopy marching, and detail noise.
    (when (or (< lift 0.006) (< (max turf (max bank fern)) 0.001)
              (< density-fraction 0.001))
      (discard))
    (let* ((eye (swizzle camera-position :xyz))
           (world-position (+ eye to-fragment))
           (view (/ to-fragment (max distance 0.0001)))
           (axis (normalize sway-axis))
           ;; Nothing grows on a road's tread or its bared batters: the
           ;; canopy's vertices are metres apart, wider than the tread, so
           ;; each fragment asks for itself, as the blades' cull does.
           (road-found (road-search road-segments road-index field-xz
                                     (< distance 400.0) :paint))
           (road (planting-road field-xz (swizzle ground-position :y)
                                road-found))
           (faces (swizzle road :xy))
           (verge (swizzle road :zw))
           (room (* (soil-on-face
                      (mix (+ up (* 0.16 (- clump 0.5)))
                           (swizzle ground-normal :y)
                           (smoothstep 32.0 75.0 distance)))
                    (contact-cover (contact-at (- ground-position eye)))
                    (flag-cover (- ground-position eye))))
           (open (* room (yard-cover field-xz floor-a size-a floor-b size-b
                                floor-c size-c hearth)
                    (- 1.0 (max (swizzle faces :x) (swizzle faces :y)))
                    (- 1.0 (swizzle verge :x))))
           ;; Beer-Lambert coverage of the upper leaves this rung owns.
           (site (only-where (> bank 0.01) 0.0
                   (tussock-field field-xz)))
           (mound (* bank (tussock-cover site)))
           ;; Keep the same pockets of bracken as whole fans retire.
           (fronds (* fern (- 1.0 (* budget (fern-detail (swizzle habitat :w)
                                                          distance)))
                      (only-where (> fern 0.01) 0.0 (fern-patch field-xz))
                      (- 1.0 (* 0.79 mound))))
           (leaf (max turf (* 0.44 (max mound fronds))))
           (extinction (sward-extinction leaf clump))
           ;; The retiring shoots surrender a fraction of projected
           ;; coverage. Scaling optical depth before exponentiation
           ;; made even a small share nearly opaque at grazing angles.
           ;; A missing shoot is a hole in the meadow, even when the
           ;; remaining leaves are dense within each clump.
           (occupied-area (smoothstep 0.0 0.85
                             (+ leaf (* bank (- site 0.5) 0.37))))
           (fraction (* (clamp density-fraction 0.0 1.0) open
                        (mix 0.32 1.0 occupied-area)))
           (depth (* extinction (sward-path axis view clump)))
           (coverage-limit (* fraction (- 1.0 (exp (* -1.0 depth))))))
      (when (or (< fraction 0.001) (< coverage-limit 0.002))
        (discard))
      (let* ((l (swizzle sun-direction :xyz))
             (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                               (swizzle world-position :y) (swizzle relief :x)
                               (swizzle relief :y)))
             (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
             (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
             (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
             (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
             (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
             (opp-h (horizon-at ha hb (* -1.0 l)))
             (canopy-info (read-canopy-wall closure linear-repeat gi-uv
                                            gi-sample world-gi))
             (shadow-sample
               (sun-lit-with-trust shadow-map shadow-compare
                                   to-fragment world-position
                                   (ground-shadow-bias distance 1.86) 0.5))
             (taps (swizzle shadow-sample :x))
             (shadow-trust (swizzle shadow-sample :y))
             (canopy-far (mix 1.0 (- 1.0 (* 0.62 (swizzle canopy-info :x)))
                              (* (- 1.0 shadow-trust) (swizzle world-gi :w))))
             (cast (* (mix 1.0 taps (clamp (* 2.5 (- 1.0 fog)) 0.0 1.0))
                      h-lit canopy-far))
             (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
             (sun-light (swizzle sun-diffuse :xyz))
             (bounce-albedo (default-bounce-albedo world-position relief))
             (sky-up (world-sky-indirect (swizzle ambient :xyz) sun-light l
                                         (swizzle sky-sun :xyz) overcast axis
                                         gi-sample (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         bounce-albedo cast 0.0))
             (sky-dn (world-sky-indirect (swizzle ambient :xyz) sun-light l
                                         (swizzle sky-sun :xyz) overcast
                                         (* -1.0 axis) gi-sample
                                         (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         bounce-albedo cast 0.0))
             (sky-indirect (* 0.5 (+ sky-up sky-dn)))
             (sun-mean (mix 0.92 1.0 (mean-transmission
                                      (* extinction (sward-path axis l clump)))))
             (tips (mix tint (vec3 0.583 0.529 0.281) (* 0.63 mound)))
             (tops (mix tips (vec3 0.362 0.425 0.169) (* 0.82 fronds)))
             (radiance (sward-radiance tops axis l view sun-light
                                       (swizzle sun-specular :xyz)
                                       sky-indirect cast cast sun-mean
                                       overcast
                                       (lamp-light lamp lamp-color world-position
                                                   (vec3 0.0 1.0 0.0))))
             ;; March from the envelope toward the ground plane, no further
             ;; than the medium's lateral correlation length.
             (n (normalize ground-normal))
             (column (max (dot (- world-position ground-position) n) 0.02))
             (path (min (/ column (max (* -1.0 (dot view n)) 0.025))
                        (mix 2.2 3.1 (clamp clump 0.0 1.0))))
             (total (* depth (mix 0.82 1.18 (mix 0.5 site bank))))
             ;; When the canopy is only a few pixels high the two
             ;; samples in each half approach their common midpoint.
             ;; Keep their optical depths separate so the transition
             ;; conserves coverage even in a gap between cushions.
             (pixel (/ distance (max 1.0 (swizzle habitat :w))))
             (spread (* 0.125 (smoothstep 2.5 5.0 (/ lift (max 0.0001 pixel)))))
             (s0 (sward-sample world-position view (* path (- 0.25 spread))
                               ground-position n column axis lift
                               clump ling age))
             (s1 (only-where (> spread 0.0) s0
                   (sward-sample world-position view (* path (+ 0.25 spread))
                                 ground-position n column axis lift
                                 clump ling age)))
             (s2 (sward-sample world-position view (* path (- 0.75 spread))
                               ground-position n column axis lift
                               clump ling age))
             (s3 (only-where (> spread 0.0) s2
                   (sward-sample world-position view (* path (+ 0.75 spread))
                                 ground-position n column axis lift
                                 clump ling age)))
             ;; Normalising by the samples would turn even a tiny tip
             ;; in a heath gap into a full opaque column.
             (sum (mix (+ (swizzle s0 :x) (swizzle s1 :x) (swizzle s2 :x)
                          (swizzle s3 :x)) 4.0 ling))
             (c0 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s0 :x)) sum)))))
             (c1 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s1 :x)) sum)))))
             (c2 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s2 :x)) sum)))))
             (c3 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s3 :x)) sum)))))
             (r1 (- 1.0 c0))
             (r2 (* r1 (- 1.0 c1)))
             (r3 (* r2 (- 1.0 c2)))
             (accumulated (+ (* (sward-source radiance s0 axis l ling) c0)
                             (* (sward-source radiance s1 axis l ling)
                                (* r1 c1))
                             (* (sward-source radiance s2 axis l ling)
                                (* r2 c2))
                             (* (sward-source radiance s3 axis l ling)
                                (* r3 c3))))
             (occupied (- 1.0 (* r3 (- 1.0 c3))))
             (coverage (* occupied fraction))
             ;; Use the projected patch, including zoom and grazing
             ;; stretch. Bound the mean footprint at a silhouette.
             (foot (clamp (sqrt (sqrt (* (dot dx dx) (dot dy dy))))
                          (* 0.8 pixel) (* 3.5 pixel)))
             (grain (sward-grain grain-xz foot))
             (brush (value-noise
                      (vec2 (* (dot field-xz (vec2 0.83 0.56)) 0.22)
                            (* (dot field-xz (vec2 -0.56 0.83)) 0.72))))
             (stain (- (value-noise (+ (* field-xz 0.16) (vec2 31.7 8.3)))
                       0.5))
             (sheaf (* (- brush 0.5) (- 1.0 (smoothstep 0.38 1.0 foot))))
             (paint (vec3 (+ 1.0 (* 0.14 sheaf))
                          (+ 1.0 (* 0.06 sheaf))
                          (- 1.0 (* 0.14 sheaf))))
             (shaded (* (/ accumulated (max occupied 0.001)) grain paint
                        (+ 1.0 (* 0.46 stain) (* 0.24 sheaf)))))
        (set-output color (vec4 (hazed shaded world-position eye fog-color
                                       (swizzle sky-sun :xyz) relief)
                                coverage))
        ;; A few translucent tips must not replace the entire motion
        ;; vector of the road or ground beneath them.
        (set-output motion (vec4 (- (clip-uv then) (clip-uv here))
                                 0.0 coverage))))))

(define-shader-program sward
  :vertex sward-vertex
  :fragment sward-fragment)
(define-shader-program sward-overlay
  :vertex sward-vertex
  :fragment sward-fragment-overlay)

;;; -- Botanical wildflowers --------------------------------------------------
;;;
;;; The head sets the budget. A plant has one home, yaw, size, hue and
;;; flex for its entire life. Only the index list changes, staggered by
;;; individual while the head still covers a few pixels. Under one pixel
;;; the drift's colour remains in the sward.

;;; Entries in each slice, as flower_species_max_instances in GrassPass.
(define-shader-abstraction flower-limit ()
  `(uint 8192))

;;; Camera slices follow FlowerMeshLibrary. The shadow map uses the
;;; last five crown meshes again, with independent instance counts.
(define-shader-abstraction shrub-count ()
  `(uint 7))

(define-shader-abstraction tall-count ()
  `(uint 5))

(define-shader-abstraction crown-start ()
  `(uint 32))

(define-shader-abstraction caster-start ()
  `(+ (crown-start) (shrub-count)))

(define-shader-abstraction crown-limit ()
  `(uint 32768))

;;; Five words per indirect draw, followed by the reservation counters.
;;; Match FlowerDraws in grass_pass.cc.
(define-shader-abstraction botanical-counters ()
  `(* (uint 5) (+ (caster-start) (tall-count))))

;;; The same cells and random lanes belong to the same plant whether
;;; a shoot, a branch or just the crown is legible. The first of three
;;; flower candidates yields its place to a woody root in that cell.
(define-shader-function first-shoot (cid)
  (uvec2 (* (swizzle cid :x) (uint 1597334677))
         (* (swizzle cid :y) (uint 3812015801))))

(define-shader-function shoot-root (cell tile fid)
  (let* ((jitter (vec2 (plant-hash fid (uint 2))
                       (plant-hash fid (uint 3)))))
    (+ (* cell tile) (* (+ (vec2 0.1 0.1) (* jitter 0.8)) tile))))

(define-shader-abstraction shoot-bend (point g)
  `(vec2 (shoot-wind ,point (swizzle camera-position :w) (swizzle ,g :x))
         (shoot-wind ,point (swizzle relief :z) (swizzle ,g :z))))

(define-shader-abstraction plant-medium (point land flr g rise stand uv)
  `(read-grass-medium ,point ,land ,flr (swizzle ,g :y) ,rise
                      (swizzle habitat :y) ,stand
                      (read-heath detail linear-repeat
                                  (field-uv ,point lattice) lattice)
                      (sample-level plants linear-repeat ,uv 0.0)
                      (sample-level more-plants linear-repeat ,uv 0.0)
                      (sample-level scars linear-repeat ,uv 0.0)
                      (sample-level bedrock linear-repeat ,uv 0.0)))

(define-shader-function woody-root (open verge fid)
  (< (plant-hash fid (uint 48))
     (* (smoothstep 0.82 0.99 open)
        (- 1.0 (smoothstep 0.04 0.32 (swizzle verge :y))))))

;;; The low bits address the torus. All bits still seed the plant.
(define-shader-function shrub-address (cid)
  (+ (logand (swizzle cid :x) (uint 1023))
     (* (uint 1024) (logand (swizzle cid :y) (uint 1023)))))

;;; Only the seven visible crowns have larger reservations. No distant
;;; thicket can compete with a flower, a nearby plant or a caster.
(define-shader-function botanical-limit (sp)
  (if (and (>= sp (crown-start)) (< sp (caster-start)))
      (crown-limit) (flower-limit)))

(define-shader-function botanical-base (sp)
  (let* ((crowns (- (clamp sp (crown-start) (caster-start)) (crown-start))))
    (+ (* (- sp crowns) (flower-limit)) (* crowns (crown-limit)))))

;;; A whole plant uses its unmodified hue. During a handoff, pack
;;; 13 bits of hue and 10 of coverage exactly in the same float.
;;; The sign selects opposite sides of one sample mask.
(define-shader-function pack-plant-fade (hue share)
  (if (>= share 1.0) hue
      (* (if (< share 0.0) -1.0 1.0)
         (+ (floor (* hue 8192.0))
            (* 8192.0 (+ 1.0 (floor (+ 0.5 (* 1023.0 (abs share))))))))))

;;; Meadows, river banks, woody crowns and their shadow casters share
;;; a single instance layout. Only successful reservations contribute
;;; to an indirect draw, even if a species fills its entire range.
(define-shader-abstraction write-plant (slice pose motion)
  `(let* ((bin ,slice)
          (slot (atomic-add arguments (+ (botanical-counters) bin) (uint 1))))
     (when (< slot (botanical-limit bin))
       (let* ((dst (* (+ (botanical-base bin) slot) (uint 2))))
         (atomic-add arguments (+ (* bin (uint 5)) (uint 1)) (uint 1))
         (set-buffer-element instances dst ,pose)
         (set-buffer-element instances (+ dst (uint 1)) ,motion)))))

;;; The cull supplies a single root, growth, yaw, wind and hue tuple.
;;; A negative threshold selects the other half of the same coverage mask.
(define-shader-abstraction write-shoot (slice share)
  `(write-plant ,slice (vec4 root growth)
                (vec4 yaw wind (pack-plant-fade hue ,share))))

(define-shader-function crown-slice (kind)
  (+ (- kind (uint 16)) (crown-start)))

;;; Recover the original species in all three views and the sun map.
(define-shader-function shrub-form (slice)
  (if (>= slice (crown-start))
      (let* ((crown (if (>= slice (caster-start))
                        (- slice (tall-count)) slice)))
        (+ (- crown (crown-start)) (uint 16)))
      (if (and (>= slice (+ (uint 16) (shrub-count))) (< slice (uint 30)))
          (- slice (shrub-count)) slice)))

(define-shader flower-cull-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (weather :uniform-block :binding 8 :members #.*rain*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (instances :storage-buffer :binding 2 :element :vec4
                            :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (sites :storage-buffer :binding 7 :element :float)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (detail :texture-2d :binding 3)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (plants :texture-2d :binding 5)
                 (more-plants :texture-2d :binding 4)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
                 (water-levels :texture-2d :binding 14)
                 (closure :texture-2d :binding 9)
                 (litter :texture-2d :binding 10)
                 (linear-repeat :sampler :binding 1)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z)))
         (total (* side side)))
    (when (< index total)
      (let* ((tile (swizzle window :w))
             (cell (+ (swizzle window :xy)
                      (vec2 (float (mod index side)) (float (/ index side)))))
             (centre (* (+ cell (vec2 0.5 0.5)) tile))
             (eye (swizzle camera-position :xyz))
             (across (- centre (swizzle eye :xz)))
             (horiz-dist (sqrt (dot across across)))
             (max-reach (swizzle habitat :x)))
        (when (< horiz-dist max-reach)
          (let* ((h (sample-ground-fine heights fine-heights centre lattice))
                 (world (vec3 (swizzle centre :x) (+ h 0.25)
                              (swizzle centre :y)))
                 (clip (* view-proj (vec4 (- world eye) 1.0)))
                 (radius (+ (* 0.85 tile) 3.2)))
            (when (plant-in-view clip radius (swizzle interaction :xy))
              (let* ((uv (+ (field-uv centre lattice)
                            (/ (vec2 0.5 0.5) (swizzle lattice :w))))
                     (g-norm (normalize
                              (unpack-normal
                               (swizzle (sample-level normals linear-repeat
                                                      uv 0.0)
                                        :xy))))
                     (land (sample-level landscape linear-repeat uv 0.0))
                     (flr (sample-level ground linear-repeat uv 0.0))
                     (rise (/ (- h (swizzle relief :x))
                              (max (swizzle relief :y) 1.0)))
                     (stand (read-stand closure litter linear-repeat centre
                                        (swizzle stand-field :x)
                                        (swizzle stand-field :yz)
                                        (swizzle land :w)))
                     (medium (plant-medium centre land flr g-norm rise
                                           stand uv))
                     (road-found (road-search road-segments road-index
                                               centre (< horiz-dist 400.0) :paint))
                     (road (planting-road centre h road-found))
                     (faces (swizzle road :xy))
                     (verge (swizzle road :zw))
                     (open (* (yard-cover centre floor-a size-a floor-b size-b
                                          floor-c size-c hearth)
                              (- 1.0 (max (swizzle faces :x)
                                          (swizzle faces :y)))
                              (- 1.0 (swizzle verge :x))))
                     (wet (grass-medium-moisture medium))
                     (canopy (grass-medium-forest-cover medium))
                     (leaf-area (grass-medium-leaf-area medium))
                     (heather (grass-medium-heather medium))
                     (drift (read-flower-drift centre wet canopy
                                               (* leaf-area
                                                  (- 1.0 heather))))
                     ;; Woodland floor starflowers (wood anemones) colonize
                     ;; dappled moist birch & spruce floors near roots.
                     (anem-warp (+ centre
                                   (* (vec2 5.3 -4.7)
                                      (- (value-noise (* centre 0.14)) 0.5))))
                     (anem-patch (smoothstep 0.52 0.78
                                             (value-noise (* anem-warp 0.28))))
                     (shore-ok (smoothstep 0.40 1.20
                                           (shore-metres (swizzle flr :x))))
                     (snow-here (snow-reach rise (swizzle flr :y) 0.0
                                            (swizzle land :z) 0.0))
                     (anem-pres (* anem-patch (grass-medium-soil medium)
                                   (smoothstep 0.16 0.42 canopy)
                                   (- 1.0 (smoothstep 0.78 0.96 canopy))
                                   (smoothstep 0.14 0.36 wet)
                                   (smoothstep 0.65 0.88 (swizzle g-norm :y))
                                   (- 1.0 heather)
                                   (- 1.0 snow-here)
                                   shore-ok
                                   (- 1.0 (smoothstep 0.45 0.62 rise))))
                     (meadow-pres (* (flower-drift-presence drift)
                                     (- 1.0 heather)))
                     (use-anem (and (> anem-pres 0.14)
                                    (> anem-pres (* meadow-pres 1.15))))
                     (ground-cover (* open (dry-shoots centre h)))
                     (cid (cell-identity cell))
                     (first-id (first-shoot cid))
                     (occupied (and (> (buffer-element sites (shrub-address cid))
                                       0.0)
                                    (woody-root ground-cover verge first-id)))
                     (pres (* ground-cover
                              (if use-anem anem-pres meadow-pres)))
                     (duff (* ground-cover (step 0.001 (swizzle habitat :y))
                              (- 1.0 snow-here) shore-ok
                              (- 1.0 (grass-medium-fireweed medium))
                              (smoothstep 0.78 0.95 (swizzle g-norm :y))
                              (smoothstep 0.07 0.52 canopy)
                              (- 1.0 (smoothstep 0.41 0.94 (swizzle flr :z)))
                              (- 1.0 (smoothstep 0.16 0.58 (swizzle flr :w)))))
                     ;; Metre-scale colonies leave light for anemones
                     ;; and ferns. Drier ridges carry red lingonberries.
                     (bed (* ground-cover (grass-medium-berry medium)
                             (smoothstep 0.27 0.63
                               (value-noise (* anem-warp 0.47)))))
                     (red-share (smoothstep 0.44 0.81
                                  (+ (value-noise (* centre 0.27))
                                     (* 1.34 (- 0.23 wet)))))
                     (sp (if use-anem (uint 4)
                             (min (uint (+ (flower-drift-species drift) 0.5))
                                  (uint 3))))
                     (delta (- world eye))
                     (distance (sqrt (dot delta delta)))
                     (diameter (if use-anem 0.071
                                   (flower-drift-diameter drift)))
                     (pixels (feature-pixels diameter (swizzle habitat :w)
                                             distance))
                     ;; Fruit, branches, then the whole berry tuft.
                     (bush-px (feature-pixels 0.32 (swizzle habitat :w)
                                              distance))
                     (bush-keep (smoothstep 1.15 3.8 bush-px))
                     (fade (- 1.0 (smoothstep (* 0.75 max-reach) max-reach
                                              distance))))
                (when (and (> fade 0.0)
                           (or (and (> duff 0.02) (< distance 12.0))
                               (> bed 0.02)
                               (and (> pres 0.08) (> pixels 0.25))))
                  (let* ((chance (* pres (if use-anem 0.95 1.34)))
                         ;; A fourth candidate, independent of living plants,
                         ;; grows scarcer away from the birch litter sheet.
                         (leaves (* 0.75 (smoothstep 0.01 0.47
                                                     (swizzle stand :y))))
                         (debris (* duff (+ 0.24 leaves)
                                    (- 1.0 (smoothstep 6.0 12.0 distance))))
                         (limit (if (> debris 0.0) (uint 4) (uint 3)))
                         (uc (swizzle first-id :x))
                         (vc (swizzle first-id :y)))
                    (let-vars ((i (if occupied (uint 1) (uint 0))))
                      (while (< i limit)
                        (let* ((fid (uvec2 (+ uc (* i (uint 374761393)))
                                           (+ vc (* i (uint 668265263)))))
                               (fallen (= i (uint 3)))
                               (bush (< (plant-hash fid (uint 9)) bed))
                               (vigor (plant-hash fid (uint 4)))
                               (flower-size (if fallen (+ 0.48 (* 1.12 vigor))
                                                (+ (if bush 0.92 (if use-anem 0.78 0.96))
                                                   (* 0.52 vigor))))
                               (px (* pixels flower-size))
                               (keep (* fade
                                        (if bush
                                            bush-keep
                                            (smoothstep 0.36 1.02 px))))
                               ;; Let neighbouring plants share the change.
                               ;; A stable rank opens a short coverage ramp
                               ;; instead of dropping a whole tuft at once.
                               (rank (* 0.80 (plant-hash fid (uint 7))))
                               (share (smoothstep rank (+ rank 0.20) keep)))
                          (when (if fallen
                                    (< (plant-hash fid (uint 7)) debris)
                                    (and (or bush
                                             (and (> pres 0.08)
                                                  (< (plant-hash fid (uint 1))
                                                     chance)))
                                         (> share 0.0)))
                            (let* ((lod (plant-hash fid (uint 8)))
                                   (fine (and (> px (+ 4.1 (* 3.2 lod)))
                                              (< distance
                                                 (- 25.0 (* 9.0 lod)))))
                                   (red (< (plant-hash fid (uint 10)) red-share))
                                   (close (and (> bush-px (+ 36.0 (* 32.0 lod)))
                                               (< distance (+ 2.8 (* 2.1 lod)))))
                                   (twig (< (* (+ 0.24 leaves)
                                               (plant-hash fid (uint 11))) 0.14))
                                   (kind (if red (uint 17) (uint 16)))
                                   ;; Fold before either fade starts.
                                   (fold (if (or fallen (not bush)) 0.0
                                           (max (smoothstep (+ 7.0 (* 2.0 lod))
                                                            (+ 13.0 (* 3.0 lod))
                                                            distance)
                                                (- 1.0 (smoothstep 4.0 10.0
                                                                   bush-px)))))
                                   (live (if bush
                                             (+ kind (if close (uint 0)
                                                         (shrub-count)))
                                             (if fine sp (+ sp (uint 5)))))
                                   (slice (if fallen
                                              (if twig (uint 30) (uint 31))
                                              live))
                                   (pxz (shoot-root cell tile fid))
                                   (plane (sward-plane pxz))
                                   (root (vec3 (swizzle pxz :x)
                                               (swizzle plane :x)
                                               (swizzle pxz :y)))
                                   (growth flower-size)
                                   (yaw (* 6.2831853 (plant-hash fid (uint 5))))
                                   (wind (if fallen (swizzle plane :yz)
                                             (shoot-bend pxz g-norm)))
                                   (hue (plant-hash fid (uint 6)))
                                   (hit (contact-at (- root eye)))
                                   (hold (soil-on-grade (swizzle plane :yz)))
                                   (grows (or fallen
                                              (> hold (plant-hash fid
                                                                  (uint 29)))))
                                   (free (and grows
                                              (> (* (contact-cover hit)
                                                    (flag-cover (- root eye)))
                                                 0.5))))
                              (when (and free (< fold 1.0))
                                (write-shoot slice
                                  (if fallen 1.0 (* share (- 1.0 fold)))))
                              (when (and free (> fold 0.0))
                                (write-shoot (crown-slice kind)
                                  (if (< fold 1.0) (- fold 1.0) share))))))
                        (set-var i (+ i (uint 1)))))))))))))))

(define-shader-program flower-cull
  :compute flower-cull-compute)

(define-shader-function pad-bob (seed time)
  (let* ((motion (+ (* seed 6.2831853) (* time 1.23))))
    (vec3 (* 0.008 (sin motion)) (* 0.0013 (cos (* 1.74 motion)))
          (* 0.006 (cos motion)))))

;;; The same scaffold grows as a low mat or a narrow spire. The sun
;;; and camera must see the same proportions and slope at every tier.
(define-shader-function shrub-stretch (juniper thorn hue)
  (if juniper
      (mix (vec3 1.28 0.52 1.14) (vec3 0.68 1.61 0.63) hue)
      (if thorn
          (vec3 (+ 0.83 (* 0.36 hue)) 1.0
                (+ 0.79 (* 0.42 (fract (* 5.7 hue)))))
          (vec3 1.0 1.0 1.0))))

(define-shader-function botanical-lean (gx gz hue height)
  (vec3 (* (+ (* gx 0.28) (* (- hue 0.5) 0.16)) height)
        0.0
        (* (+ (* gz 0.28) (* (- (fract (* hue 7.13)) 0.5) 0.16)) height)))

(define-shader flower-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (to-fragment :vec3 :location 0)
               (surface-normal :vec3 :location 1)
               (albedo :vec3 :location 2)
               (part-ao :vec4 :location 3)
               (here :vec4 :location 4)
               (then :vec4 :location 5)
               (coverage :float :location 6 :interpolation :flat))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (instances :storage-buffer :binding 2 :element :vec4)
                 (draw :uniform-block :binding 3 :members #.*grass-class*)
                 (meshes :storage-buffer :binding 5 :element :vec4)))
  (let* ((sp (uint (+ (swizzle class :x) 0.5)))
         (safe-inst (min instance-index (- (botanical-limit sp) (uint 1))))
         (inst (* (+ (botanical-base sp) safe-inst) (uint 2)))
         (i0 (buffer-element instances inst))
         (i1 (buffer-element instances (+ inst (uint 1))))
         (root (swizzle i0 :xyz))
         (scale (swizzle i0 :w))
         (yaw (swizzle i1 :x))
         (gx (shoot-tilt (swizzle i1 :y)))
         (gz (shoot-tilt (swizzle i1 :z)))
         (packet (swizzle i1 :w))
         (code (floor (/ (abs packet) 8192.0)))
         (hue-v (if (< code 1.0) packet
                    (- (/ (abs packet) 8192.0) code)))
         (share (if (< code 1.0) 1.0
                    ;; Even a threshold rounded to zero must retain its
                    ;; side of the mask. A signed zero compares as positive.
                    (* (if (< packet 0.0) -1.0 1.0)
                       (max 0.000001 (/ (- code 1.0) 1023.0)))))
         (vbase (* vertex-index (uint 3)))
         (v0 (buffer-element meshes vbase))
         (v1 (buffer-element meshes (+ vbase (uint 1))))
         (v2 (buffer-element meshes (+ vbase (uint 2))))
         (fallen (or (= sp (uint 30)) (= sp (uint 31))))
         (form (shrub-form sp))
         (thorn (= form (uint 19)))
         (juniper (= form (uint 20)))
         (stretch (if fallen
                      (vec3 (+ 0.78 (* 0.58 hue-v)) 1.0
                            (if (< hue-v 0.5) -0.78 1.0))
                      (shrub-stretch juniper thorn hue-v)))
         (lp (* (swizzle v0 :xyz) scale stretch))
         (part (swizzle v0 :w))
         (ln (/ (swizzle v1 :xyz) stretch))
         (ao (swizzle v1 :w))
         (col0 (swizzle v2 :xyz))
         (pad (and (> part 3.5) (< part 4.5)))
         (floating (> (swizzle class :y) 0.5))
         ;; Shrub leaves spend 14 bits of this lane on local UVs.
         (shrub-leaf (and (> part 6.5) (< part 7.5)))
         (lane (swizzle v2 :w))
         (row (floor (/ lane 128.0)))
         (flex (if (or floating fallen) 0.0
                   (if shrub-leaf (/ (floor (/ row 128.0)) 1023.0) lane)))
         (local (if shrub-leaf
                    (vec2 (/ (- (- lane (* 128.0 row)) 63.0) 63.0)
                          (/ (- row (* 128.0 (floor (/ row 128.0)))) 127.0))
                    (vec2 (if pad lane 0.0) hue-v)))
         (cy (cos yaw))
         (sy (sin yaw))
         (rx (- (* (swizzle lp :x) cy) (* (swizzle lp :z) sy)))
         (rz (+ (* (swizzle lp :x) sy) (* (swizzle lp :z) cy)))
         (rnx (- (* (swizzle ln :x) cy) (* (swizzle ln :z) sy)))
         (rnz (+ (* (swizzle ln :x) sy) (* (swizzle ln :z) cy)))
         ;; Gentle lean with terrain slope + organic individual tilt.
         (ly (swizzle lp :y))
         (shear (botanical-lean gx gz hue-v 1.0))
         (lean (* shear ly))
         ;; Deadwood and the curled edges of leaves hug the actual
         ;; triangle. Their instance uses the wind lanes for its slope.
         (along-plane (dot (vec2 rx rz) (swizzle i1 :yz)))
         (offset (if fallen (vec3 rx (+ ly along-plane) rz)
                     (+ (vec3 rx ly rz) lean)))
         ;; Mover footsteps part flowers smoothly just like grass blades.
         (from-mover (- (swizzle root :xz) (swizzle interaction :xz)))
         (mover-d (sqrt (dot from-mover from-mover)))
         (m-rad (swizzle interaction :w))
         (push (if (> m-rad 0.0)
                   (* (- 1.0 (smoothstep (* 0.18 m-rad) m-rad mover-d)) flex)
                   0.0))
         (away (/ from-mover (max mover-d 0.08)))
         (separation (if (and floating (> m-rad 0.0))
                         (* 0.42 (- 1.0 (smoothstep 0.0 m-rad mover-d))) 0.0))
         (parted (+ offset
                    (vec3 (* (swizzle away :x) (+ (* 0.34 push) separation))
                          (* -0.45 ly push)
                          (* (swizzle away :y) (+ (* 0.34 push) separation)))))
         (now (swizzle camera-position :w))
         (last (swizzle relief :z))
         (now-offset (+ parted
                        (if floating (pad-bob hue-v now)
                            (shoot-sway root flex (swizzle i1 :y)))))
         (then-offset (+ parted
                         (if floating (pad-bob hue-v last)
                             (shoot-sway root flex (swizzle i1 :z)))))
         (current (+ (- root (swizzle camera-position :xyz)) now-offset))
         (slope (if fallen (swizzle i1 :yz) (vec2 0.0 0.0)))
         ;; A standing shoot shears horizontally with height. Apply
         ;; the inverse transpose after rotating the stretched normal.
         (ny (if fallen (swizzle ln :y)
                 (- (swizzle ln :y) (dot (vec2 rnx rnz) (swizzle shear :xz)))))
         (n-world (normalize (- (vec3 rnx ny rnz)
                                (* (swizzle ln :y)
                                   (vec3 (swizzle slope :x) 0.0
                                         (swizzle slope :y))))))
         ;; Subtle per-blossom colour & luminance variety.
         (tint-var
           (if (> part 3.5)
               (mix (vec3 0.86 0.94 0.94) (vec3 1.16 1.04 0.80) hue-v)
             (if (> part 1.5)
                       (vec3 (+ 0.94 (* 0.12 hue-v))
                             (+ 0.95 (* 0.10 (fract (* hue-v 3.7))))
                             (+ 0.93 (* 0.14 (fract (* hue-v 5.3)))))
                       (vec3 (+ 0.92 (* 0.16 hue-v)) 1.0
                             (+ 0.92 (* 0.14 (- 1.0 hue-v)))))))
         ;; Only the oldest leaves of a cane turn, in different
         ;; stages of copper and ochre from plant to plant.
         (rust (and (> part 6.5) (< part 7.5)
                    (> (swizzle col0 :x) (swizzle col0 :y))))
         ;; At the autumn equinox the earliest bushes are already bare.
         ;; Fruit stays on the female wood after the leaves fall.
         (spent (and thorn shrub-leaf (> hue-v 0.93)))
         (male (and thorn (> part 7.5) (< (fract (* hue-v 7.13)) 0.16)))
         ;; Hazels at the edge of a wood go butter yellow one by one.
         (turning (only-where (and shrub-leaf (not juniper)) 0.0
                    (smoothstep 0.48 0.88 (fract (* hue-v 4.31)))))
         (pigment (if (and thorn shrub-leaf)
                      (mix (vec3 0.90 1.0 1.02) (vec3 1.22 1.01 0.56)
                           (smoothstep 0.65 0.93 hue-v))
                    (if rust
                      (mix (vec3 0.72 1.63 1.12) (vec3 1.06 0.80 0.88)
                           (smoothstep 0.25 0.84 hue-v))
                      (* tint-var (mix (vec3 1.0 1.0 1.0)
                                       (vec3 1.42 1.10 0.62) turning)))))
         (here-clip (* view-proj (vec4 current 1.0))))
    (set-output clip-position (if (or spent male) (vec4 0.0 0.0 -1.0 1.0)
                                  (clip here-clip (swizzle temporal :zw))))
    (set-output coverage share)
    (set-output to-fragment current)
    (set-output surface-normal n-world)
    (set-output albedo (srgb (* col0 pigment)))
    (set-output part-ao (vec4 (if (and juniper shrub-leaf) 10.0
                                  (if (and thorn shrub-leaf) 7.25 part))
                              ao local))
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (+ (- root (swizzle previous-camera-position :xyz))
                            then-offset)
                         1.0)))))

;;; How far a broad leaf reaches either side of its midrib, in half
;;; widths: two round lobes at the stalk, a double row of teeth, and a
;;; short drip tip. The teeth close up before they are finer than a pixel.
(define-shader-function leaf-margin (v distance2)
  (let* ((round-v (expt (clamp v 0.0 1.0) 0.72))
         (blade (* 0.97 (expt (max 0.0001 (sin (* 3.14159265 round-v))) 0.62)))
         (coarse (- 1.0 (fract (- (* 8.0 v) 0.2))))
         (small (- 1.0 (fract (* 24.0 v))))
         (near (- 1.0 (smoothstep 6.0 42.0 distance2))))
    (- blade (* near (+ (* 0.10 coarse) (* 0.05 small)))
       (* (- 1.0 near) 0.07))))

(define-surface-fragment flower-fragment
    (:stage :fragment
     :inputs ((to-fragment :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (part-ao :vec4 :location 3)
              (here :vec4 :location 4)
              (then :vec4 :location 5)
              (coverage :float :location 6 :interpolation :flat)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((rank (temporal-ign (floor (swizzle fragment :xy)) temporal))
         ;; Measure the needle spacing before the coverage mask
         ;; can retire another pixel in this quad.
         (axis (- (* 26.0 (swizzle part-ao :w))
                  (* 6.8 (abs (swizzle part-ao :z)))))
         (span (+ (abs (derivative-x axis)) (abs (derivative-y axis)))))
    (when (or (if (< coverage 0.0) (< rank (abs coverage))
                  (>= rank coverage))
              (and (> (swizzle part-ao :x) 6.5) (< (swizzle part-ao :x) 7.1)
                   (> (abs (swizzle part-ao :z))
                      (leaf-margin (swizzle part-ao :w)
                                   (dot to-fragment to-fragment)))))
      (discard))
    (let* ((eye (swizzle camera-position :xyz))
           (world-position (+ eye to-fragment))
           (dist (max (sqrt (dot to-fragment to-fragment)) 0.001))
           (view (/ to-fragment dist))
           (to-eye (* -1.0 view))
           (n0 (normalize surface-normal))
           ;; Two-sided petals and hollow bells light cleanly from both sides.
           (n (if (> (dot n0 view) 0.0) (* -1.0 n0) n0))
           (l (swizzle sun-direction :xyz))
           (part (swizzle part-ao :x))
           (ao (swizzle part-ao :y))
           (is-petal (and (> part 1.5) (< part 2.5)))
           (is-disc (and (> part 2.5) (< part 3.5)))
           (is-pad (and (> part 3.5) (< part 4.5)))
           (reed (and (> part 4.5) (< part 6.5)))
           (leaf (and (> part 6.5) (< part 7.5)))
           (fruit (and (> part 7.5) (< part 8.5)))
           (needle (> part 9.5))
           (translucent (or is-petal reed leaf needle))
           ;; Fine floret micro-grain on golden flower discs up close.
           (disc-grain (if is-disc
                           (mix 0.99
                                (+ 0.82 (* 0.34 (value-noise
                                              (* (swizzle world-position :xz) 210.0))))
                                (smoothstep 0.95 2.4
                                  (feature-pixels 0.00476 (swizzle habitat :w) dist)))
                           1.0))
           ;; A slim network of raised veins and last summer's copper
           ;; flecks. Back off the sub-centimetre pattern before it aliases.
           (pad-col (only-where is-pad albedo
                      (let* ((rib (swizzle part-ao :z))
                             (seed (swizzle part-ao :w))
                             (detail (- 1.0 (smoothstep 1.5 6.0 dist)))
                             (fleck (value-noise (* (swizzle world-position :xz)
                                                  112.0)))
                             (bronze (smoothstep 0.60 0.91 seed))
                             (veins (- 1.0 (smoothstep 0.0 0.12 rib)))
                             (freckle (smoothstep 0.68 0.86 fleck))
                             (mottle (+ 0.92 (* 0.16 fleck) (* 0.22 veins)
                                        (* -0.21 freckle)))
                             (tint (mix (vec3 1.0 1.0 1.0)
                                        (vec3 1.12 0.78 0.65) bronze)))
                        (* albedo tint (mix 1.0 mottle detail)))))
           ;; Raised midrib and arching side veins. A leaf rather than
           ;; a world-space texture is the unit of variation. Ease out
           ;; the small ribs before either side fits in one pixel.
           (leaf-col (only-where (and leaf (< dist 7.0)) pad-col
                       (let* ((x (swizzle part-ao :z))
                              (u (abs x))
                              (v (swizzle part-ao :w))
                              (q (* 6.8 (- v (* u (+ 0.148 (* u 0.036))))))
                              (p (abs (- (fract (+ q 0.5)) 0.5)))
                              (rib (- 1.0 (smoothstep 0.016 0.091 u)))
                              (lines (- 1.0 (smoothstep 0.03 0.11 p)))
                              (mottle (value-noise (* (vec2 x v)
                                                      (vec2 6.0 24.0))))
                              (vein (+ (* 0.51 rib (- 1.0 v))
                                       (* 0.24 lines (- 1.0 u))))
                              ;; The blade swells between its side veins.
                              (quilt (+ 0.80 (* 0.42 (smoothstep 0.02 0.44 p))
                                        (* -0.16 u u)))
                              (glow (vec3 (+ 0.93 (* 0.23 mottle))
                                          (+ 0.82 (* 0.27 mottle))
                                          (+ 0.75 (* 0.36 mottle))))
                              (detail (- 1.0 (smoothstep 1.1 7.0 dist))))
                         (mix albedo
                              (+ (* albedo glow quilt)
                                 (* (vec3 0.47 0.44 0.156) vein))
                              detail))))
           (silver (and leaf (> part 7.125) (> (dot n0 view) 0.0)))
           ;; A folded juniper spray carries many narrow blue-green
           ;; needles. Their pale upper bands follow the moving rib.
           ;; Average them away when the spacing crosses a pixel.
           (spray (only-where (and needle (< span 0.52)) leaf-col
                    (let* ((stripe (- 1.0 (smoothstep 0.04 0.25
                                       (abs (- (fract axis) 0.5)))))
                           (band (* (- stripe 0.29)
                                    (- 1.0 (smoothstep 0.16 0.52 span)))))
                      (* leaf-col (+ (vec3 1.0 1.0 1.0)
                                     (* (vec3 0.74 0.51 0.83) band))))))
           (base-col (* (if silver (mix leaf-col (vec3 0.61 0.67 0.60) 0.48)
                            spray) disc-grain))
           (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
           (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
           (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
           (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
           (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
           (opp-h (horizon-at ha hb (* -1.0 l)))
           (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                          world-gi))
           (shadow-sample (sun-lit-with-trust shadow-map shadow-compare
                                              to-fragment world-position 0.65 0.5))
           (cast (* (swizzle shadow-sample :x) h-lit))
           (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
           (sun-light (swizzle sun-diffuse :xyz))
           (bounce-albedo (default-bounce-albedo world-position relief))
           (sky (world-sky-indirect (swizzle ambient :xyz) sun-light l
                                    (swizzle sky-sun :xyz) overcast n gi-sample
                                    (swizzle canopy-info :y)
                                    (swizzle canopy-info :z)
                                    (swizzle world-gi :z)
                                    (swizzle world-gi :w) h-lit opp-h
                                    bounce-albedo cast 0.0))
           ;; Soft wrapped diffuse on delicate translucent petals.
           (ndotl (if translucent
                      (clamp (/ (+ (dot n l) 0.24) 1.24) 0.0 1.0)
                      (clamp (dot n l) 0.0 1.0)))
           ;; Silky backlit subsurface glow through thin flower petals!
           (toward (clamp (dot view l) 0.0 1.0))
           (back-n (clamp (/ (+ (dot (* -1.0 n) l) 0.35) 1.35) 0.0 1.0))
           (sss (if translucent
                    (* (vec3 (sqrt (swizzle base-col :x))
                             (sqrt (swizzle base-col :y))
                             (sqrt (swizzle base-col :z)))
                       sun-light
                       (* cast ao
                          (if needle 0.19 (if leaf 0.45 (if reed 0.82 1.0)))
                                  (+ (* 0.58 (expt toward 2.4))
                                     (* 0.24 back-n))))
                    (vec3 0.0 0.0 0.0)))
           ;; Delicate waxy sheen on cupped petals (buttercup & daisy highlights).
           (half-v (normalize (+ l to-eye)))
           (spec (if is-petal
                     (* (swizzle sun-specular :xyz)
                        (* cast ao 0.16
                           (expt (clamp (dot n half-v) 0.0 1.0) 28.0)))
                     (vec3 0.0 0.0 0.0)))
           ;; The wax film reflects skylight even when a leaf is in
           ;; shade. Keep the flash grazing the lifted rim tight.
           (wax (only-where (or is-pad leaf fruit) (vec3 0.0 0.0 0.0)
                  (let* ((grazing (- 1.0 (clamp (dot n to-eye) 0.0 1.0)))
                         (flash (expt (max 0.0 (dot n half-v)) 86.0)))
                    ;; Under a wood the film mirrors leaves, not open sky.
                    ;; The raw ambient light turned shaded hazel blue-grey.
                    (+ (* sky ao
                          (+ 0.022 (* 0.15 grazing grazing grazing)))
                       (* (swizzle sun-specular :xyz) cast ao
                          (if fruit 0.72 (if leaf 0.22 0.39)) flash)))))
           (lit (+ (* base-col (+ (* sky ao)
                                  (* sun-light (* ndotl cast ao))
                                  (lamp-light lamp lamp-color world-position n)))
                   ;; Both sides of a culm catch the sky. A loose
                   ;; seed head is lit around its whole circumference.
                   (* (if reed (if (> part 5.5) 0.54 0.25) 0.0)
                      base-col (+ sky (* sun-light cast)))
                   sss spec wax)))
      (set-output color (vec4 (hazed lit world-position eye fog-color
                                     (swizzle sky-sun :xyz) relief)
                              1.0))
      (surface-motion (- (clip-uv then) (clip-uv here))
                      base-col n 0.68))))

(define-shader-program flowers
  :vertex flower-vertex
  :fragment flower-fragment)
(define-shader-program flowers-guided
  :vertex flower-vertex
  :fragment flower-fragment-guided)
