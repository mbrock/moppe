;;; -- grass ------------------------------------------------------------------
;;;
;;; As undergrowth.metal's grass, without its mesh stages.  Nothing is
;;; stored: a window of 0.6-metre ground tiles anchored to the world lattice
;;; surrounds the camera, and GRASS-TILES keeps those in view that the grass
;;; medium says carry blades -- light and water, no trail worn across, ground
;;; a root could hold -- appending each with its blade count and counting it
;;; into its class's indexed indirect draw.  A tile is an instance of up to
;;; 32 four-section blades, which GRASS-VERTEX grows from hashes and the
;;; terrain's own fields, so the sward cannot drift from the ground it
;;; stands on.  A blade's count and shape follow its projected width: the
;;; field thins blade by blade into the ground's own turf colour.
;;;
;;; A tile's shoots are ordered, the first few standing where the field has
;;; thinned, so a tile's class is how many it draws: 1, 2, 4, 8, 16, or 32,
;;; the least that holds its live ones.  Most tiles in view are far and
;;; keep a shoot or two; drawing each as all 32 and collapsing the rest
;;; grew sixteen times the blades anyone saw.  A tile's record is one word:
;;; its index in the window, and its live shoots above bit 18.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *grass*
    '((window :vec4)               ; first cell x, z, tiles per side, tile m
      (lattice :vec4)              ; 1/step x, 1/step z, height scale, samples
      (habitat :vec4)              ; window reach, density, 0, focal pixels
      (interaction :vec4)          ; the mover's position, footprint radius
      (stand-field :vec4)          ; have stand, 1 / period x, z, 0
      (bare :vec4)                 ; a floor's middle x, z, its length's x, z
      (bare-size :vec4             ; its half length, half width, 0, 0
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)))
      (yard :vec4)                 ; a barn's floor, as BARE
      (yard-size :vec4             ; as BARE-SIZE, and its trodden margin
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)))))
  (defparameter *grass-class*
    '((class :vec4))))             ; first record, 0, 0, 0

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
  (blade-tint :vec3) (heather :float))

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
         (holds (* standable cleared alpine (- 1.0 snow) ashore
                   (- 1.0 (* 0.85 (smoothstep 0.15 0.45 (swizzle plants :x))))
                   (- 1.0 (* 0.60 (smoothstep 0.15 0.45 (swizzle plants :w))))
                   (- 1.0 (* 0.70 (smoothstep 0.15 0.45 (swizzle more :z))))
                   ;; A fresh burn is bare until the fireweed comes.
                   (- 1.0 (* 0.75 (smoothstep 0.35 0.75 (swizzle scars :z))))
                   ;; Nothing roots on the bare rock but in its cracks.
                   (- 1.0 (* 0.92 (smoothstep 0.30 0.60 (swizzle bedrock :x))))))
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
         (ling-tint (ling-colour (ling-bloom rise (swizzle heath :y))
                                       0.5 0.55))
         (edge (mix 0.25 0.60 clump))
         (turf (* (smoothstep (- edge 0.05) (+ edge 0.05) holds)
                  (step 0.001 density)
                  (mix 0.38 1.0 cover)))
         (tint (turf-colour (smoothstep 0.08 0.62 moisture)
                            (swizzle scars :y))))
    (make-grass-medium
     ;; Ling holds its ground as a closed carpet wherever it roots.
     ;; Ling holds its ground as a closed carpet wherever it roots, a
     ;; little above where the grass gives out; the high fjäll's heath is
     ;; too wind-clipped to stand up, and none stands near the snow.
     :leaf-area (max (max turf (* 0.82 riparian (step 0.001 density)))
                     (* 0.95 ling
                        (smoothstep (- edge 0.05) (+ edge 0.05)
                                    (* standable cleared ashore
                                       (- 1.0 (smoothstep 0.58 0.72
                                                          rise))
                                       (- 1.0 (smoothstep 0.0 0.15
                                                          snow))))
                        (step 0.001 density)))
     :moisture moisture
     :forest-cover canopy
     :riparian riparian
     :clump clump
     :canopy-height (* 0.42 (+ 0.72 (* 0.22 moisture)) (+ 0.88 (* 0.12 clump))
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
                                (vec3 0.58 0.55 0.30)
                                (smoothstep 0.1 0.4 (swizzle more :z)))
                           (mix (mix (* (heath-colour (swizzle heath :x)
                                                            moisture 0.04)
                                        0.92)
                                     ling-tint (* 0.85 ling))
                                (vec3 0.80 0.52 0.15)
                                (* turned
                                   (smoothstep 0.1 0.4 (swizzle more :x))))
                           shrubs)
                      (vec3 0.50 0.46 0.24)
                      (* 0.6 (clamp (swizzle stand :y) 0.0 1.0)))
                  (vec3 0.46 0.14 0.13) (* 0.80 fireweed))
                  (vec3 0.30 0.52 0.12) (* 0.85 fen))
     :heather ling)))

;;; Meadow flowers arrive in single-species colonies, never as confetti:
;;; an 11-metre lattice, warped so no border runs straight, decides where a
;;; drift lies and which species it is, and a finer noise shapes its edge.
;;; Petal tints are display-space.
(define-shader-struct flower-drift
  (presence :float) (tint :vec3) (head :float) (stem :float) (species :float))

(define-shader-function read-flower-drift (xz moisture forest-cover leaf-area)
  (let* ((wander (value-noise (* xz 0.117)))
         (warped (+ xz (* (vec2 7.9 -6.1) (- wander 0.5))))
         (id (cell-identity (floor (/ warped 11.0))))
         (choice (plant-hash id (uint 29)))
         (rich (plant-hash id (uint 31)))
         (field (value-noise (* warped 0.22)))
         (colony (smoothstep (mix 0.70 0.36 rich) (mix 0.85 0.54 rich) field))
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
     :head (if (< choice 0.30) 0.026
               (if (< choice 0.56) 0.016 (if (< choice 0.80) 0.019 0.020)))
     :stem (if (< choice 0.30) 1.15
               (if (< choice 0.56) 0.95 (if (< choice 0.80) 1.02 1.08)))
     :species (if (< choice 0.30) 0.0
                  (if (< choice 0.56) 1.0 (if (< choice 0.80) 2.0 3.0))))))

;;; The chromaticity a drift keeps once its heads are too small to resolve.
(define-shader-function flower-wash (tint)
  (let* ((luma (dot tint (vec3 0.299 0.587 0.114))))
    (mix (vec3 luma luma luma) tint 0.55)))

(define-shader-function feature-pixels (metres focal distance)
  (/ (* metres focal) (max distance 0.5)))

(define-shader-function flower-resolved (pixels)
  (smoothstep 0.45 1.5 pixels))

(define-shader-function blade-pixels (focal distance)
  (/ (* 0.018 focal) (max distance 0.5)))

(define-shader-function blade-resolved (pixels)
  (smoothstep 0.16 0.95 pixels))

;;; Each world tile owns one phase for thinning its ordered shoots.
(define-shader-function lod-phase (cell)
  (plant-hash cell (uint #x51a7)))

(define-shader-function lod-shoots (wanted cell)
  (min (uint (* -1.0 (floor (* -1.0 (max (+ (- wanted (lod-phase cell)) 0.52)
                                         0.0)))))
       (uint 64)))

(define-shader-function lod-presence (wanted shoot cell)
  (let* ((threshold (+ (float shoot) (lod-phase cell))))
    (* (smoothstep (- threshold 0.52) (+ threshold 0.52) wanted)
       (smoothstep 0.0 0.52 wanted))))

(define-shader-function pad-local (xz frame)
  (let* ((d (- xz (swizzle frame :xy)))
         (axis (swizzle frame :zw)))
    (vec2 (abs (dot d axis))
          (abs (- (* (swizzle d :y) (swizzle axis :x))
                  (* (swizzle d :x) (swizzle axis :y)))))))

(define-shader-function yard-cover (xz house house-size barn barn-size)
  (let* ((zero-m (quantity 0.0 :quantity :distance :unit :metre))
         (eps-m (quantity 0.001 :quantity :distance :unit :metre))
         (hl (pad-local xz house))
         (hx (- (assume-quantity (swizzle hl :x)
                                 :quantity :distance :unit :metre)
                (swizzle house-size :x)))
         (hy (- (assume-quantity (swizzle hl :y)
                                 :quantity :distance :unit :metre)
                (swizzle house-size :y)))
         (bl (pad-local xz barn))
         (bx (- (assume-quantity (swizzle bl :x)
                                 :quantity :distance :unit :metre)
                (swizzle barn-size :x)))
         (by (- (assume-quantity (swizzle bl :y)
                                 :quantity :distance :unit :metre)
                (swizzle barn-size :y)))
         (ox (max bx zero-m))
         (oy (max by zero-m))
         (margin (swizzle barn-size :z))
         (outside-m (interpret (sqrt (+ (* ox ox) (* oy oy)))
                               :quantity :distance :unit :metre)))
    (* (step 0.0 (representation (max hx hy)))
       (step 0.0 (representation (max bx by)))
       (if (> margin zero-m)
           (mix 0.12 1.0 (representation
                          (smoothstep zero-m (max margin eps-m) outside-m)))
           1.0))))

;;; Coherent meadow wind field: broad directional gusts roll gracefully across
;;; the field (always predominantly downwind with elastic relaxation) instead
;;; of oscillating symmetrically or writhing along blade height.
(define-shader-function wind-gust (xz time)
  (let* ((wdir (vec2 0.83 0.56))
         (wperp (vec2 -0.56 0.83))
         (p0 (- (* xz 0.036) (* wdir (* time 0.11))))
         (p1 (- (* xz 0.095) (* wdir (* time 0.30))))
         (broad (value-noise p0))
         (wave (value-noise (+ p1 (* wperp (* 0.45 (- broad 0.5))))))
         (surge (clamp (+ 0.14 (* 0.56 broad) (* 0.36 wave)) 0.08 1.02))
         (eddy (* (- (value-noise (+ (* xz 0.075) (* wperp (* time 0.10))))
                     0.5)
                  0.24)))
    (vec2 surge eddy)))

(define-shader-function fern-clump-id (id clump)
  (uvec2 (+ (* (swizzle id :x) (uint 2654435761)) clump)
         (+ (* (swizzle id :y) (uint 2246822519))
            (* clump (uint 3266489917)))))

(define-shader-abstraction grass-live-limit () '(uint 131072))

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
             (w (swizzle clip :w))
             (margin (+ (* 1.25 w) (* 2.0 tile)))
             (inside (and (< horizontal (+ reach (* 0.75 tile)))
                          (> w (* -1.0 tile))
                          (< (abs (swizzle clip :x)) margin)
                          (< (abs (swizzle clip :y)) margin))))
        ;; Cull frustum/range before sampling 11 material textures per tile.
        (when inside
          (let* ((detail-uv (field-uv centre lattice))
                 (uv (+ detail-uv (/ (vec2 0.5 0.5) (swizzle lattice :w))))
                 (normal (normalize
                          (unpack-normal
                           (swizzle (sample-level normals linear-repeat uv 0.0)
                                    :xy))))
                 (near-road (road-nearest road-segments road-index centre
                                          (< horizontal 300.0)))
                 (verge (road-verge road-segments road-index centre near-road))
                 (land-sample (sample-level landscape linear-repeat uv 0.0))
                 (medium (read-grass-medium
                          centre land-sample
                          ;; The coarse trail lane does not clear a verge.
                          (* (sample-level ground linear-repeat uv 0.0)
                             (vec4 1.0 1.0 (- 1.0 (swizzle verge :y)) 1.0))
                          (swizzle normal :y)
                          (/ (- height (swizzle relief :x))
                             (max (swizzle relief :y) 1.0))
                          (swizzle habitat :y)
                          (read-stand closure litter linear-repeat centre
                                      (swizzle stand-field :x)
                                      (swizzle stand-field :yz)
                                      (swizzle land-sample :w))
                          (read-heath detail linear-repeat detail-uv)
                          (* (sample-level plants linear-repeat uv 0.0)
                             (- 1.0 (swizzle verge :y)))
                          (* (sample-level more-plants linear-repeat uv 0.0)
                             (vec4 (- 1.0 (swizzle verge :y))
                                   (- 1.0 (swizzle verge :y))
                                   (- 1.0 (swizzle verge :y)) 1.0))
                          (* (sample-level scars linear-repeat uv 0.0)
                             (vec4 (- 1.0 (swizzle verge :y)) 1.0 1.0 1.0))
                          (sample-level bedrock linear-repeat uv 0.0)))
                 (offset (- (vec3 (swizzle centre :x) height (swizzle centre :y))
                            eye))
                 (distance (sqrt (dot offset offset)))
                 (pixels (blade-pixels (swizzle habitat :w) distance))
                 (fade (- 1.0 (smoothstep (* 0.84 reach) (* 0.99 reach)
                                          horizontal)))
                 (leaf (grass-medium-leaf-area medium))
                 ;; A drift tile stays alive for its heads after its blades
                 ;; retire: each family prices itself by its own feature.
                 (drift (read-flower-drift centre (grass-medium-moisture medium)
                                           (grass-medium-forest-cover medium)
                                           (* leaf (- 1.0 (grass-medium-heather
                                                           medium)))))
                 (heads (* leaf (flower-resolved
                                 (feature-pixels (* 2.0 (flower-drift-head drift))
                                                 (swizzle habitat :w) distance))
                           (smoothstep 0.02 0.10 (flower-drift-presence drift))))
                 ;; Nothing roots on a road's bared batters, or its tread.
                 (faces (road-faces road-segments road-index centre height
                                    near-road))
                 (clear (* (- 1.0 (max (swizzle faces :x) (swizzle faces :y)))
                           (- 1.0 (swizzle verge :x))
                           (yard-cover centre bare bare-size yard yard-size)))
                 (wanted (* (max (* leaf (blade-resolved pixels)) heads)
                            fade 64.0 clear))
                 (identity (cell-identity cell))
                 (shoots (lod-shoots wanted identity)))
            (when (and (> wanted 0.0) (> shoots (uint 0)))
              (let* ((pool (atomic-add arguments (uint 40) (uint 1))))
                (when (< pool (grass-live-limit))
                  (let* ((wet (grass-medium-moisture medium))
                         (canopy (grass-medium-forest-cover medium))
                         (riparian (grass-medium-riparian medium))
                         (heather (grass-medium-heather medium))
                         (fern-base (* (max (smoothstep 0.12 0.44 canopy)
                                            (* 0.92 riparian))
                                       (smoothstep 0.12 0.40 wet)
                                       (- 1.0 heather)))
                         (fern-patch (only-where (and (< horizontal 46.5)
                                                      (> fern-base 0.01))
                                                 0.0
                                       (smoothstep 0.48 0.78
                                                   (value-noise
                                                    (+ (* centre 0.46)
                                                       (vec2 9.2 -4.7))))))
                         (fern-site (* fern-base fern-patch))
                         (g-now (wind-gust centre (swizzle camera-position :w)))
                         (g-prev (wind-gust centre (swizzle relief :z)))
                         (tint (grass-medium-blade-tint medium))
                         (base (* pool (uint 5))))
                    (set-buffer-element tile-data base
                                        (vec4 (swizzle cell :x)
                                              (swizzle cell :y)
                                              (float shoots) clear))
                    (set-buffer-element tile-data (+ base (uint 1))
                                        (vec4 leaf wet canopy riparian))
                    (set-buffer-element tile-data (+ base (uint 2))
                                        (vec4 (swizzle tint :x)
                                              (swizzle tint :y)
                                              (swizzle tint :z)
                                              (grass-medium-canopy-height
                                               medium)))
                    (set-buffer-element tile-data (+ base (uint 3))
                                        (vec4 heather (swizzle normal :x)
                                              (swizzle normal :z) fern-site))
                    (set-buffer-element tile-data (+ base (uint 4))
                                        (vec4 (swizzle g-now :x)
                                              (swizzle g-now :y)
                                              (swizzle g-prev :x)
                                              (swizzle g-prev :y)))
                    (let* ((class (grass-class shoots))
                           (slot (atomic-add arguments
                                             (+ (* class (uint 5)) (uint 1))
                                             (uint 1))))
                      (set-buffer-element tiles
                        (+ (* class (grass-live-limit)) slot) pool))
                    (when (and (< horizontal 46.5) (> fern-site 0.01))
                      ;; Each occupied six-shoot clump emits one rosette.
                      ;; Pack its tile and clump in the instance word.
                      (let-vars ((clump (uint 0)))
                        (while (< (* clump (uint 6)) shoots)
                          (when (< (plant-hash (fern-clump-id identity clump)
                                               (uint 2))
                                   (* 0.58 fern-site))
                            (let* ((slot (atomic-add arguments (uint 36)
                                                     (uint 1))))
                              (set-buffer-element tiles
                                (+ (* (uint 7) (grass-live-limit)) slot)
                                (+ (* pool (uint 16)) clump))))
                          (set-var clump (+ clump (uint 1))))))))))))))))

(define-shader-program grass-tiles
  :compute grass-tiles-compute)

;;; Calm coherent sway for a grass blade or flower vertex: pinned cleanly at
;;; the root (bend=0), bowing gracefully with passing wind billows plus a
;;; gentle individual tip breath.
(define-shader-function blade-sway-gust (root bend flutter time surge eddy)
  (let* ((rhash (+ (* (swizzle root :x) 1.73) (* (swizzle root :z) 2.31)))
         (breath (sin (+ (* time 1.85) rhash)))
         (lean (* 0.24 bend))
         (drift (* 0.055 flutter (+ 0.45 (* 0.55 surge))))
         (dx (+ (* 0.83 surge lean) (* -0.56 eddy lean)
                (* 0.65 breath drift)))
         (dz (+ (* 0.56 surge lean) (* 0.83 eddy lean)
                (* -0.55 breath drift)))
         ;; Arc-length preservation: bowing downwind lowers the tip naturally.
         (dy (* -0.26 surge surge lean)))
    (vec3 dx dy dz)))

(define-shader-function blade-sway (spine root bend flutter time)
  (let* ((g (wind-gust (swizzle root :xz) time)))
    (blade-sway-gust root bend flutter time (swizzle g :x) (swizzle g :y))))

(define-shader grass-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (blade-normal :vec3 :location 1)
               (albedo :vec3 :location 2)
               (exposure :float :location 3)
               (shade :float :location 4 :interpolation :flat)
               (here :vec4 :location 5)
               (then :vec4 :location 6)
               (petals :float :location 7)
               (blade :float :location 8 :interpolation :flat)
               (frond-uv :vec2 :location 9))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint)
                 (draw :uniform-block :binding 3 :members #.*grass-class*)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (tile-data :storage-buffer :binding 5 :element :vec4)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)))
  (let* ((entry (buffer-element tiles (+ (uint (swizzle class :x))
                                         instance-index)))
         (fern-pass (> (swizzle class :y) 0.5))
         (pool (if fern-pass (/ entry (uint 16)) entry))
         (base (* pool (uint 5)))
         (d0 (buffer-element tile-data base))
         (shoots (uint (+ (swizzle d0 :z) 0.5)))
         (shoot (+ (/ vertex-index (uint 10))
                   (if fern-pass (* (mod entry (uint 16)) (uint 6)) (uint 0)))))
    (set-output clip-position (vec4 0.0 0.0 2.0 1.0))
    (set-output world-position (vec3 0.0 0.0 0.0))
    (set-output blade-normal (vec3 0.0 1.0 0.0))
    (set-output albedo (vec3 0.0 0.0 0.0))
    (set-output exposure 0.0)
    (set-output shade 0.0)
    (set-output petals 0.0)
    (set-output blade 1.0)
    (set-output frond-uv (vec2 0.0 -1.0))
    (set-output here (vec4 0.0 0.0 0.0 1.0))
    (set-output then (vec4 0.0 0.0 0.0 1.0))
    ;; Opaque buckets and the final rosette can extend past the tile's LOD.
    (when (< shoot shoots)
      (let* ((cell (swizzle d0 :xy))
             (clear (swizzle d0 :w))
             (d1 (buffer-element tile-data (+ base (uint 1))))
             (d2 (buffer-element tile-data (+ base (uint 2))))
             (d3 (buffer-element tile-data (+ base (uint 3))))
             (d4 (buffer-element tile-data (+ base (uint 4))))
             (leaf-area (swizzle d1 :x))
             (wet (swizzle d1 :y))
             (canopy (swizzle d1 :z))
             (riparian (swizzle d1 :w))
             (blade-tint (swizzle d2 :xyz))
             (canopy-height (swizzle d2 :w))
             (heather (swizzle d3 :x))
             (ground-normal (normalize (unpack-normal (swizzle d3 :yz))))
             (fern-site (swizzle d3 :w))
             (id (cell-identity cell))
             (clump-id (fern-clump-id id (/ shoot (uint 6))))
             (fern (or fern-pass
                       (and (> fern-site 0.01)
                            (< (mod shoot (uint 6)) (uint 5))
                            (< (plant-hash clump-id (uint 2))
                               (* 0.58 fern-site))))))
        ;; Opaque grass skips shoots already assigned to a fern rosette.
        (when (or fern-pass (not fern))
          (let* ((corner (mod vertex-index (uint 10)))
                 (section (float (/ corner (uint 2))))
                 (right-edge (if (= (mod corner (uint 2)) (uint 1)) 1.0 -1.0))
                 (tile (swizzle window :w))
                 (identity (uvec2 (+ (* (swizzle id :x) (uint 73856093)) shoot)
                                  (+ (* (swizzle id :y) (uint 19349663))
                                     (* shoot (uint 83492791)))))
                 (tuft-id (uvec2 (+ (* (swizzle id :x) (uint 2654435761))
                                    (/ shoot (uint 4)))
                                 (+ (* (swizzle id :y) (uint 2246822519))
                                    (* (/ shoot (uint 4)) (uint 3266489917)))))
                 (tuft-pos (vec2 (+ 0.14 (* 0.72 (plant-hash tuft-id (uint 1))))
                                 (+ 0.14 (* 0.72 (plant-hash tuft-id (uint 2))))))
                 (blade-jit (vec2 (- (plant-hash identity (uint 1)) 0.5)
                                  (- (plant-hash identity (uint 2)) 0.5)))
                 (root-xz (+ (* cell tile)
                             (* (+ tuft-pos (* blade-jit 0.34)) tile)))
                 (clump-xz (+ (* cell tile)
                              (* (vec2 (+ 0.18 (* 0.64 (plant-hash clump-id (uint 3))))
                                       (+ 0.18 (* 0.64 (plant-hash clump-id (uint 4)))))
                                 tile)))
                 (plant-xz (if fern
                               (+ clump-xz (* blade-jit 0.06))
                               root-xz))
                 (plant-h (sample-ground-fine heights fine-heights plant-xz lattice))
                 (eye (swizzle camera-position :xyz))
                 (root (vec3 (swizzle plant-xz :x) plant-h (swizzle plant-xz :y)))
                 (offset (- root eye))
                 (distance (sqrt (dot offset offset)))
                 (focal (swizzle habitat :w))
                 (pixels (blade-pixels focal distance))
                 (resolved (blade-resolved pixels))
                 ;; Near-field (< 19 m) flowers use the 3D botanical pass, and
                 ;; resolved blades don't blend toward ensemble flower wash.
                 (need-drift (and (not fern)
                                  (or (> distance 19.0) (< resolved 0.99))))
                 (drift
                   (counted-fold (once (if need-drift (uint 1) (uint 0)) unused
                     (make-flower-drift :presence 0.0
                                        :tint (vec3 0.0 0.0 0.0)
                                        :head 0.02 :stem 1.0 :species 0.0))
                     (read-flower-drift root-xz wet canopy
                                        (* leaf-area (- 1.0 heather)))))
                 (flower (and (not fern)
                              (> distance 19.0)
                              (< (plant-hash identity (uint 3))
                                 (* 0.55 (flower-drift-presence drift)))))
                 (ling (and (not fern) (not flower)
                            (> heather 0.001)
                            (< (plant-hash identity (uint 7)) heather)))
                 (sedge (and (not fern) (not flower) (not ling)
                             (> riparian 0.22)
                             (< (plant-hash identity (uint 9)) (* 0.72 riparian))))
                 (crown (only-where ling (vec3 0.5 0.0 0.0)
                          (value-noise-gradient (* root-xz 1.35))))
                 (ling-old (only-where ling 0.0 (ling-age root-xz)))
                 (ling-young (- 1.0 (smoothstep 0.25 0.40 ling-old)))
                 (cushion (only-where ling 1.0
                            (ling-cushion (swizzle crown :x) ling-old)))
                 (bloom-rise (/ (- plant-h (swizzle relief :x))
                                (max (swizzle relief :y) 1.0)))
                 (head-pixels (feature-pixels (* 2.0 (flower-drift-head drift))
                                              focal distance))
                 (micro (smoothstep 1.5 4.0 pixels))
                 (reach (swizzle habitat :x))
                 (across-eye (- root-xz (swizzle eye :xz)))
                 (fade (- 1.0 (smoothstep (* 0.84 reach) (* 0.99 reach)
                                          (sqrt (dot across-eye across-eye)))))
                 (fern-fade (- 1.0 (smoothstep 28.0 44.0 distance)))
                 (presence (if fern (* fern-fade clear)
                               (lod-presence (* leaf-area
                                                (if flower (flower-resolved head-pixels)
                                                    resolved)
                                                (if ling (smoothstep 0.10 0.35 cushion)
                                                    1.0)
                                                fade clear 64.0)
                                             shoot id)))
                 (vigour (plant-hash identity (uint 4)))
                 (layer-r (plant-hash identity (uint 14)))
                 (is-grass (and (not fern) (not flower) (not ling) (not sedge)))
                 (lawny (and is-grass (< layer-r 0.52)))
                 (seed-stalk (and is-grass (> layer-r 0.87) (< canopy 0.42)))
                 (scale (* (sqrt presence)
                           (+ 0.60 (* 0.35 wet) (* 0.08 (- 1.0 canopy)))
                           (+ 0.65 (* 0.65 vigour vigour))
                           (if flower 1.0
                               (- 1.0 (* 0.32 (smoothstep 0.40 0.95 canopy))))))
                 (up (normalize (mix ground-normal (vec3 0.0 1.0 0.0)
                                     (if flower 0.85 (if ling 0.82 0.72)))))
                 (turn (if fern
                           (+ (* 6.2831853 (plant-hash clump-id (uint 5)))
                              (* (float (mod shoot (uint 6))) 1.256637)
                              (* 0.34 (- (plant-hash identity (uint 6)) 0.5)))
                           (+ (* 6.2831853 (plant-hash identity (uint 5)))
                              (* 0.55 (- (plant-hash identity (uint 6)) 0.5)))))
                 (sideways (normalize (+ (cross3 up (vec3 0.0 0.0 1.0))
                                         (vec3 0.001 0.0 0.0))))
                 (along (normalize (cross3 sideways up)))
                 (any-way (normalize (+ (* sideways (cos turn)) (* along (sin turn)))))
                 (downhill (vec3 (* -1.0 (swizzle crown :y)) 0.0
                                 (* -1.0 (swizzle crown :z))))
                 (fall (sqrt (dot downhill downhill)))
                 (out (if ling
                          (normalize (+ any-way
                                        (* (/ downhill (max fall 0.001)) 0.7
                                           (smoothstep 0.05 0.40 fall))))
                          any-way))
                 (spread (+ 0.78 (* 0.46 (plant-hash identity (uint 11)))))
                 (fern-size (* (+ 0.75 (* 0.50 (plant-hash clump-id (uint 6))))
                               (+ 0.85 (* 0.30 (plant-hash identity (uint 12))))
                               fern-fade))
                 (blade-reach (if fern (* 0.56 fern-size)
                                  (* scale (if flower 0.07
                                               (if ling (* 0.15 spread
                                                           (- 1.25 cushion))
                                                   (if sedge (* 0.34 spread)
                                                       (if lawny (* 0.11 spread)
                                                           (if seed-stalk (* 0.24 spread)
                                                               (* 0.19 spread)))))))))
                 (climb (if fern (* 0.52 fern-size)
                            (if flower
                                (* scale (flower-drift-stem drift)
                                   (+ 0.80 (* 0.30 (plant-hash identity (uint 12))))
                                   (mix 0.30 1.0 resolved))
                                (if ling
                                    (* scale 0.46 (+ 0.25 (* 0.75 cushion))
                                       (- 1.0 (* 0.40 ling-young))
                                       (- 1.0 (* 0.45 (smoothstep 0.45 0.80 bloom-rise)))
                                       (+ 0.85 (* 0.30 (plant-hash identity (uint 12)))))
                                    (* (sqrt presence) canopy-height
                                       (+ 0.62 (* 0.58 vigour vigour)) spread
                                       (if sedge 2.15
                                           (if lawny 0.74
                                               (if seed-stalk 1.88 1.32))))))))
                 (stem-width (* scale 0.010))
                 (far-w (mix 1.0 1.45 (smoothstep 6.0 24.0 distance)))
                 (width (if fern (* 0.175 fern-size)
                            (if flower
                                (* stem-width
                                   (clamp (/ 0.7 (max (feature-pixels (* 2.0 stem-width)
                                                                      focal distance)
                                                      0.05))
                                          1.0 3.5))
                                (* scale far-w
                                   (if ling 0.038
                                       (if sedge 0.017
                                           (if lawny 0.0085
                                               (if seed-stalk 0.0068 0.0105))))))))
                 (lift (if fern 1.46
                           (if (or flower ling) 1.0
                               (if sedge 1.38
                                   (if seed-stalk 1.30
                                       (if lawny 1.24 1.32))))))
                 (arch (if fern 0.82
                           (if flower 0.0
                               (if ling 0.06
                                   (if sedge 0.52
                                       (if seed-stalk 0.34
                                           (if lawny 0.32 0.36)))))))
                 (footprint (clamp (/ 1.35 (max head-pixels 0.05)) 1.0 2.4))
                 (head (* (flower-drift-head drift)
                          (+ 0.80 (* 0.35 (plant-hash identity (uint 13))))
                          (smoothstep 0.05 0.50 presence) footprint))
                 (head-tint (only-where flower (vec3 0.0 0.0 0.0)
                              (/ (* (mix (mix blade-tint
                                              (flower-wash (flower-drift-tint drift))
                                              0.85)
                                         (flower-drift-tint drift)
                                         (smoothstep 1.1 3.2 head-pixels))
                                    (+ 0.92 (* 0.16 (plant-hash identity (uint 29)))))
                                 footprint)))
                 (olive (- (plant-hash identity (uint 17)) 0.5))
                 (own (* (if flower (* blade-tint 0.88) blade-tint)
                         (vec3 (+ 1.0 (* 0.18 olive)) 1.0 (- 1.0 (* 0.16 olive)))
                         (+ 0.96 (* 0.11 (plant-hash identity (uint 19))))))
                 (ensemble (if (< resolved 0.99)
                               (mix blade-tint
                                    (* (flower-wash (flower-drift-tint drift)) 0.60)
                                    (min 0.32 (* 0.32 (flower-drift-presence drift))))
                               own))
                 (tint (if flower own (mix ensemble own resolved)))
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
                 (in-head (and flower (>= section 3.0)))
                 (t0 (if flower (min (* section 0.5) 1.0) (* section 0.25)))
                 (rise (- (* lift t0) (* arch t0 t0)))
                 (upper (* (smoothstep 0.0 0.58 t0) response))
                 (reach-t (if (or fern flower ling) t0 (expt (max t0 0.0001) 1.32)))
                 (stalk (- (+ root (* out (* blade-reach reach-t)) (* up (* climb rise))
                              (* (vec3 (swizzle away :x) 0.0 (swizzle away :y))
                                 (* 0.42 upper)))
                           (* up (* climb rise 0.72 response))))
                 (lower-edge (= section 3.0))
                 (facing (only-where in-head up
                           (normalize (+ up (* (normalize (- eye stalk)) 1.25)))))
                 (disc-r (only-where in-head (vec3 1.0 0.0 0.0)
                           (let* ((roll (* 6.2831853 (plant-hash identity (uint 41))))
                                  (axis-r (normalize (cross3 facing out)))
                                  (axis-u (cross3 axis-r facing)))
                             (+ (* axis-r (cos roll)) (* axis-u (sin roll))))))
                 (spine (if in-head
                            (let* ((roll (* 6.2831853 (plant-hash identity (uint 41))))
                                   (axis-r (normalize (cross3 facing out)))
                                   (axis-u (cross3 axis-r facing))
                                   (disc-u (- (* axis-u (cos roll)) (* axis-r (sin roll)))))
                              (+ stalk (* facing 0.012) (* up (* 0.30 head))
                                 (* disc-u (* head (if lower-edge -0.62 0.66)))))
                            stalk))
                 (plume (if seed-stalk
                            (+ 1.0 (* 1.35 (smoothstep 0.58 0.78 t0)
                                      (- 1.0 (smoothstep 0.80 1.0 t0))))
                            1.0))
                 (half-width (if in-head (* head (if lower-edge 0.98 0.80))
                                 (if fern
                                     (* width (+ 0.14 (* 0.86 (sin (* 3.1415927
                                                                      (expt (max t0 0.001)
                                                                            0.78))))))
                                     (if (and (not flower) (not ling) (>= t0 0.999)) 0.0
                                         (* width plume
                                            (if ling (- 1.0 (* 0.45 t0 t0))
                                                (if flower 1.0
                                                    (expt (max (- 1.0 (* 0.96 t0)) 0.0)
                                                          0.62))))))))
                 (side (normalize (cross3 out up)))
                 (face (if in-head facing
                           (normalize (+ up (* out (* 0.55 rise))
                                         (* side (* 0.12
                                                    (sin (+ (* 6.2831853
                                                               (plant-hash identity
                                                                           (uint 23)))
                                                            (* 2.2 t0)))))))))
                 (edge (if in-head disc-r (normalize (cross3 face out))))
                 (petal (if in-head 1.0 0.0))
                 (stiff (if ling 0.28 (if lawny 0.62 (if seed-stalk 1.25 0.95))))
                 (t2 (* t0 t0))
                 (bend (* stiff 0.62 t2))
                 (flutter (* stiff 0.22 t2 t0 micro (- 1.0 petal)))
                 (rest (+ spine (* edge (* half-width right-edge))))
                 (sway-now (if (> t0 0.001)
                               (blade-sway-gust root bend flutter
                                                (swizzle camera-position :w)
                                                (swizzle d4 :x) (swizzle d4 :y))
                               (vec3 0.0 0.0 0.0)))
                 (sway-prev (if (> t0 0.001)
                                (blade-sway-gust root bend flutter
                                                 (swizzle relief :z)
                                                 (swizzle d4 :z) (swizzle d4 :w))
                                (vec3 0.0 0.0 0.0)))
                 (current (+ rest sway-now))
                 (previous (+ rest sway-prev))
                 (light (if in-head 1.0
                            (mix 0.72 t0 (if flower 1.0
                                             (smoothstep 0.30 0.92 pixels)))))
                 (fern-tint (mix (vec3 0.19 0.34 0.11) (vec3 0.34 0.49 0.15)
                                 (clamp (+ (* 0.65 t0)
                                           (* 0.35 (plant-hash clump-id (uint 7))))
                                        0.0 1.0)))
                 (sedge-tint (mix (vec3 0.20 0.33 0.12) (vec3 0.46 0.45 0.18)
                                  (smoothstep 0.55 1.0 t0)))
                 (grass-tint (if lawny
                                 (* tint (vec3 0.88 0.98 0.86))
                                 (if seed-stalk
                                     (mix tint (vec3 0.68 0.56 0.26)
                                          (smoothstep 0.56 0.86 t0))
                                     tint)))
                 (section-tint (if in-head (* head-tint (if lower-edge 0.84 1.05))
                                   (if fern fern-tint
                                       (if sedge (mix blade-tint sedge-tint resolved)
                                           (if ling
                                               (mix blade-tint
                                                    (mix ling-leaf ling-spike
                                                         (smoothstep 0.55 1.0 t0))
                                                    resolved)
                                               grass-tint)))))
                 (alive (> presence 0.001))
                 (here-clip (* view-proj
                               (vec4 (- current (swizzle camera-position :xyz)) 1.0))))
            (set-output clip-position
                        (if alive (clip here-clip (swizzle temporal :zw))
                            (vec4 0.0 0.0 2.0 1.0)))
            (set-output world-position current)
            (set-output blade-normal face)
            (set-output albedo (srgb section-tint))
            (set-output exposure light)
            (set-output shade canopy)
            (set-output petals (if ling (* 0.8 (smoothstep 0.55 1.0 t0)) petal))
            (set-output blade (if (or flower fern) 0.0 1.0))
            (set-output frond-uv (if fern (vec2 right-edge t0) (vec2 0.0 -1.0)))
            (set-output here here-clip)
            (set-output then
                        (* previous-view-proj
                           (vec4 (- previous (swizzle previous-camera-position :xyz))
                                 1.0)))))))))

(define-shader-abstraction grass-fragment-body (fern-cutout)
  `(let* ,(when fern-cutout
            `((fu (abs (swizzle frond-uv :x)))
              (fv (swizzle frond-uv :y))))
     ,@(when fern-cutout
         `((let* ((pv (- (* fv 11.5) (* fu 1.35)))
                  (pf (* (abs (- (fract pv) 0.5)) 2.0))
                  (pinna-w (* (mix 0.78 0.16 fu)
                              (- 1.0 (smoothstep 0.84 1.0 fu))))
                  (on-stem (< fu 0.075))
                  (on-leaf (and (> fv 0.06) (< pf pinna-w))))
             (when (not (or on-stem on-leaf))
               (discard)))))
     (let* ((eye (swizzle camera-position :xyz))
            (to-fragment (- world-position eye))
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
            (resolvable (smoothstep 1.5 4.0 pixels))
            (petal (step 0.5 petals))
            (exp-t (clamp exposure 0.0 1.0))
            (root-ao (mix 0.50 1.20 (smoothstep 0.0 1.0 exp-t)))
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
            (albedo-here ,(if fern-cutout
                              `(* albedo-grad
                                  (mix 0.78 (+ 0.94 (* 0.16 fu))
                                       (smoothstep 0.06 0.16 fu)))
                              `albedo-grad))
            ;; The sun's shadow, four taps up close and single tap past 12 m,
            ;; combined with terrain horizons and canopy closure outside cascades.
            (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
            (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
            (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
            (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
            (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
            (opp-h (horizon-at ha hb (* -1.0 l)))
            (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                           world-gi))
            (shadow-sample (if (< distance 12.0)
                               (sun-lit-with-trust shadow-map shadow-compare
                                                   world-position (ground-shadow-bias distance 1.86) 0.5)
                               (sun-lit-once-with-trust shadow-map shadow-compare
                                                        world-position (ground-shadow-bias distance 1.86))))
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
                          resolved))
            (back (mix 0.30 (expt (max (dot (* -1.0 n) l) 0.0) 1.8) resolvable))
            (transmitted (mix (* (/ 0.14 3.2) cast)
                              (* back (exp (* -2.0 (- 1.0 exposure))) cast)
                              resolved))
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
                                    petal)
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
                         (mix 0.40 1.0 resolvable)
                         (+ 0.30 (* 0.70 exposure)) 2.4
                         (- 1.0 (* 0.78 petal))))))
       (set-output color (vec4 (hazed (+ lit glow sheen) world-position eye
                                      fog-color (swizzle sky-sun :xyz) relief)
                               1.0))
       (set-output motion (- (clip-uv then) (clip-uv here))))))

(define-shader grass-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (blade-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (exposure :float :location 3)
              (shade :float :location 4 :interpolation :flat)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (petals :float :location 7)
              (blade :float :location 8 :interpolation :flat)
              (frond-uv :vec2 :location 9))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (grass-fragment-body nil))

(define-shader grass-fern-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (blade-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (exposure :float :location 3)
              (shade :float :location 4 :interpolation :flat)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (petals :float :location 7)
              (blade :float :location 8 :interpolation :flat)
              (frond-uv :vec2 :location 9))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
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

(define-shader-program grass-fern
  :vertex grass-vertex
  :fragment grass-fern-fragment)

;;; -- the sward canopy -------------------------------------------------------
;;;
;;; As undergrowth.metal's mesoscale canopy: one sampled surface over the
;;; grass medium, not a coarser population of plants, rising where single
;;; blades cease to be repeatable and sinking back once the whole sward is
;;; subpixel.  SWARD-PATCHES keeps the 16-metre patches in view; each is an
;;; instance of a 4x4 grid lifted to the sward's height, whose fragments
;;; march a short ray down through the canopy volume and integrate its
;;; extinction front to back.  The terrain stays untouched below.  The
;;; grass block's habitat z is the ground texture scale, and its interaction
;;; lanes carry the projection's x and y scale for the patch cull.

(define-shader-function grass-gust (xz time)
  (swizzle (wind-gust xz time) :x))

(define-shader-function ensemble-axis (xz ground-normal time)
  (normalize (+ (mix (normalize ground-normal) (vec3 0.0 1.0 0.0) 0.72)
                (* (vec3 0.83 0.0 0.56) (* 0.15 (grass-gust xz time))))))

;;; The middle rung: what single blades no longer carry, while the sward's
;;; whole height still spans a pixel.
(define-shader-function canopy-fraction (pixels focal distance)
  (* (- 1.0 (blade-resolved pixels))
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
         (radius (+ (* 0.72 patch) 0.6))
         (across (- centre (swizzle camera-position :xz)))
         (height (sample-ground heights centre lattice))
         (clip (* view-proj
                  (vec4 (- (vec3 (swizzle centre :x) (+ height 0.3)
                                 (swizzle centre :y))
                           (swizzle camera-position :xyz))
                        1.0)))
         (w (swizzle clip :w))
         (visible (and (< index cells)
                       (< (sqrt (dot across across))
                          (+ (swizzle habitat :x) radius))
                       (> w (* -1.0 radius))
                       (< (abs (swizzle clip :x))
                          (+ w (* radius (swizzle interaction :x))))
                       (< (abs (swizzle clip :y))
                          (+ w (* radius (swizzle interaction :y))))))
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
     :resources ((grass :uniform-block :binding 1 :members #.*grass*)
                 (marks :storage-buffer :binding 2 :element :uint)
                 (tiles :storage-buffer :binding 3 :element :uint
                        :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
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
        ;; The ground under each of the patch's 5x5 vertices, refined where
        ;; the fine tiles are resident, as the terrain itself stands: the
        ;; draw has no texture slot left to read it there.
        (let-vars ((corner (uint 0)))
          (while (< corner (uint 25))
            (let* ((xz (* (+ cell (/ (vec2 (float (mod corner (uint 5)))
                                           (float (/ corner (uint 5))))
                                     4.0))
                          (swizzle window :w))))
              (set-buffer-element
               tiles (+ at (uint 2) corner)
               (bit-cast :uint (sample-ground-fine heights fine-heights xz
                                                   lattice))))
            (set-var corner (+ corner (uint 1)))))))))

(define-shader-program sward-patches
  :compute sward-patches-compute)

(define-shader sward-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (ground-position :vec3 :location 1)
               (ground-normal :vec3 :location 2)
               (sway-axis :vec3 :location 3)
               (tint :vec3 :location 4)
               (field-xz :vec2 :location 5)
               (medium :vec4 :location 6)
               (density-fraction :float :location 7)
               (here :vec4 :location 8)
               (then :vec4 :location 9))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint)
                 (heights :texture-2d :binding 0)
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
         (grass-here (read-grass-medium
                      xz (sample-level landscape linear-repeat uv 0.0)
                      (sample-level ground linear-repeat uv 0.0)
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
                      (read-heath detail linear-repeat detail-uv)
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
         (reach (swizzle habitat :x))
         (weight (* (canopy-fraction (blade-pixels focal distance) focal
                                     distance)
                    (- 1.0 (smoothstep (* 0.90 reach) (* 0.995 reach)
                                       (sqrt (dot across across))))))
         (lift (grass-medium-canopy-height grass-here))
         (axis (ensemble-axis xz normal (swizzle camera-position :w)))
         (previous-axis (ensemble-axis xz normal (swizzle relief :z)))
         (current (+ ground-point (vec3 (* (swizzle axis :x) lift 0.24) lift
                                        (* (swizzle axis :z) lift 0.24))))
         (previous (+ ground-point
                      (vec3 (* (swizzle previous-axis :x) lift 0.24) lift
                            (* (swizzle previous-axis :z) lift 0.24))))
         (here-clip (* view-proj
                       (vec4 (- current (swizzle camera-position :xyz)) 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position current)
    (set-output ground-position ground-point)
    (set-output ground-normal normal)
    (set-output sway-axis axis)
    (set-output tint (mix (grass-medium-blade-tint grass-here)
                          (* (flower-wash (flower-drift-tint drift)) 0.60)
                          (min 0.32 (* 0.32 (flower-drift-presence drift)))))
    (set-output field-xz xz)
    (set-output medium (vec4 (grass-medium-leaf-area grass-here)
                             (grass-medium-clump grass-here)
                             (grass-medium-forest-cover grass-here) lift))
    (set-output density-fraction weight)
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (- previous (swizzle previous-camera-position :xyz))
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
                                      column axis lift clump)
  (let* ((point (+ start (* view along)))
         (h (clamp (/ (dot (- point ground-point) normal) column) 0.0 1.0))
         (rest (- (swizzle point :xz) (* (swizzle axis :xz) (* lift h 0.24))))
         (basal (+ 0.62 (* 0.88 (- 1.0 h))))
         (upper (* 0.34 (smoothstep 0.48 0.82 h)))
         (warp (vec2 (* 3.7 h) (* -2.9 h)))
         (fine (value-noise-gradient (+ (* rest 1.35) warp)))
         (broad (value-noise (- (+ (* rest 0.31) (vec2 11.3 7.1))
                                (* warp 0.42))))
         (density (max (* (+ basal upper) (mix 0.72 1.28 (swizzle fine :x))
                          (mix 0.86 1.14 broad) (mix 0.94 1.06 clump))
                       0.02))
         (gradient (* (swizzle fine :yz) (* 1.35 (+ basal upper) 0.56))))
    (vec4 density gradient h)))

;;; What one sample adds before extinction: the canopy's radiance, shaded
;;; by height and by its clump's own facing.
(define-shader-function sward-source (radiance sample axis sun)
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
       (mix 1.08 0.86 (clamp (/ density 2.2) 0.0 1.0))
       (clamp (/ local reference) 0.68 1.32))))

;;; The canopy's mottle shares the terrain's: an octave near pixel scale
;;; across the whole traversal range.
(define-shader-function sward-grain (xz footprint)
  (let* ((fine-visible (- 1.0 (smoothstep 30.0 110.0 footprint)))
         (mid-visible (* (smoothstep 40.0 120.0 footprint)
                         (- 1.0 (smoothstep 400.0 900.0 footprint))))
         (broad-visible (smoothstep 250.0 700.0 footprint)))
    (* (+ 1.0 (* 0.44 (- (value-noise (+ (* xz 0.16) (vec2 31.7 8.3))) 0.5)))
       (+ 1.0 (* 0.36 (- (value-noise (* xz 1.9)) 0.5) fine-visible))
       (+ 1.0 (* 0.40 (- (value-noise (+ (* xz 0.31) (vec2 7.1 43.9))) 0.5)
             mid-visible))
       (+ 1.0 (* 0.32 (- (value-noise (+ (* xz 0.037) (vec2 11.3 71.7))) 0.5)
             broad-visible)))))

(define-shader sward-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (ground-position :vec3 :location 1)
              (ground-normal :vec3 :location 2)
              (sway-axis :vec3 :location 3)
              (tint :vec3 :location 4)
              (field-xz :vec2 :location 5)
              (medium :vec4 :location 6)
              (density-fraction :float :location 7)
              (here :vec4 :location 8)
              (then :vec4 :location 9))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (grass-texture :texture-2d :binding 2)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((leaf (swizzle medium :x))
         (clump (swizzle medium :y))
         (forest (swizzle medium :z))
         (lift (swizzle medium :w)))
    ;; Reject empty, bare, or blade-owned pixels before road search,
    ;; shadow taps, canopy marching, and detail noise.
    (when (or (< lift 0.006) (< leaf 0.001) (< density-fraction 0.001))
      (discard))
    (let* ((eye (swizzle camera-position :xyz))
           (to-fragment (- world-position eye))
           (distance (sqrt (dot to-fragment to-fragment)))
           (view (/ to-fragment (max distance 0.0001)))
           (axis (normalize sway-axis))
           ;; Nothing grows on a road's tread or its bared batters: the
           ;; canopy's vertices are metres apart, wider than the tread, so
           ;; each fragment asks for itself, as the blades' cull does.
           (road-found (road-nearest road-segments road-index field-xz
                                     (< distance 400.0)))
           (faces (road-faces road-segments road-index field-xz
                              (swizzle ground-position :y) road-found))
           (verge (road-verge road-segments road-index field-xz road-found))
           (open (* (yard-cover field-xz bare bare-size yard yard-size)
                    (- 1.0 (max (swizzle faces :x) (swizzle faces :y)))
                    (- 1.0 (swizzle verge :x))))
           ;; Beer-Lambert coverage of the upper leaves this rung owns.
           (fraction (* (clamp density-fraction 0.0 1.0) open))
           (extinction (sward-extinction leaf clump))
           (depth (* extinction fraction (sward-path axis view clump)))
           (coverage-limit (- 1.0 (exp (* -1.0 depth)))))
      (when (or (< fraction 0.001) (< coverage-limit 0.002))
        (discard))
      (let* ((l (swizzle sun-direction :xyz))
             (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                               (swizzle world-position :y) (swizzle relief :x)
                               (swizzle relief :y)))
             (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
             (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
             (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
             (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
             (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
             (opp-h (horizon-at ha hb (* -1.0 l)))
             (canopy-info (read-canopy-wall closure linear-repeat gi-uv
                                            gi-sample world-gi))
             (shadow-sample (sun-lit-with-trust shadow-map shadow-compare
                                                world-position (ground-shadow-bias distance 1.86) 0.5))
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
             (radiance (sward-radiance tint axis l view sun-light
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
             (total (* depth (mix 0.82 1.18 (value-noise (+ (* field-xz 0.57)
                                                             (vec2 19.7 3.1))))))
             (s0 (sward-sample world-position view (* path 0.125) ground-position
                               n column axis lift clump))
             (s1 (sward-sample world-position view (* path 0.375) ground-position
                               n column axis lift clump))
             (s2 (sward-sample world-position view (* path 0.625) ground-position
                               n column axis lift clump))
             (s3 (sward-sample world-position view (* path 0.875) ground-position
                               n column axis lift clump))
             (sum (+ (swizzle s0 :x) (swizzle s1 :x) (swizzle s2 :x)
                     (swizzle s3 :x)))
             (c0 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s0 :x)) sum)))))
             (c1 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s1 :x)) sum)))))
             (c2 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s2 :x)) sum)))))
             (c3 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s3 :x)) sum)))))
             (r1 (- 1.0 c0))
             (r2 (* r1 (- 1.0 c1)))
             (r3 (* r2 (- 1.0 c2)))
             (accumulated (+ (* (sward-source radiance s0 axis l) c0)
                             (* (sward-source radiance s1 axis l) (* r1 c1))
                             (* (sward-source radiance s2 axis l) (* r2 c2))
                             (* (sward-source radiance s3 axis l) (* r3 c3))))
             (coverage (- 1.0 (* r3 (- 1.0 c3))))
             ;; The ground texture's own grain, near and far, as detail.
             (uv (* field-xz (swizzle habitat :z)))
             (detail (mix (swizzle (sample grass-texture linear-repeat uv) :rgb)
                          (swizzle (sample grass-texture linear-repeat
                                           (+ (* uv 0.19) (vec2 0.13 0.71)))
                                   :rgb)
                          (smoothstep 40.0 350.0 distance)))
             (texture-gain (clamp (/ (dot detail (vec3 0.299 0.587 0.114)) 0.0902)
                                  0.62 1.55))
             ;; Tasteful wind-aligned impressionistic meadow brushwork on the
             ;; mid-distance sward canopy (warm sunlit strokes / cool shadows).
             (sw-stroke (- (value-noise
                             (vec2 (* (+ (* 0.83 (swizzle field-xz :x))
                                         (* 0.56 (swizzle field-xz :y))) 0.14)
                                   (* (+ (* -0.56 (swizzle field-xz :x))
                                         (* 0.83 (swizzle field-xz :y))) 0.48)))
                           0.5))
             (sw-brush-w (* (smoothstep 8.0 28.0 distance)
                            (- 1.0 (smoothstep 180.0 420.0 distance))))
             (sw-painterly (* (vec3 (+ 1.0 (* 0.16 sw-stroke sw-brush-w))
                                    (+ 1.0 (* 0.07 sw-stroke sw-brush-w))
                                    (- 1.0 (* 0.16 sw-stroke sw-brush-w)))
                              (+ 1.0 (* 0.11 sw-stroke sw-brush-w))))
             (shaded (* (/ accumulated (max coverage 0.001)) texture-gain
                        (sward-grain field-xz distance) sw-painterly)))
        (set-output color (vec4 (hazed shaded world-position eye fog-color
                                       (swizzle sky-sun :xyz) relief)
                                coverage))
        (set-output motion (- (clip-uv then) (clip-uv here)))))))

(define-shader-program sward
  :vertex sward-vertex
  :fragment sward-fragment)

;;; -- near-field true 3D botanical wildflowers -----------------------------
;;;
;;; Within 22 metres of the camera, meadow colonies (oxeye daisy, buttercup,
;;; harebell, red campion) and dappled woodland clearings (wood anemone) are
;;; culled on the GPU into five per-species indirect draws of sculpted 3D
;;; multi-petal meshes (moppe/render/flower_meshes.cc) -- zero flat flower
;;; quads anywhere in the near field.

(define-shader flower-cull-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (instances :storage-buffer :binding 2 :element :vec4
                            :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (plants :texture-2d :binding 5)
                 (more-plants :texture-2d :binding 4)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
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
                 (w (swizzle clip :w))
                 (pad (+ (* 0.85 tile) 0.55)))
            (when (and (> w (* -1.0 pad))
                       (< (abs (swizzle clip :x)) (+ w (* pad 1.8)))
                       (< (abs (swizzle clip :y)) (+ w (* pad 1.8))))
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
                     (medium (read-grass-medium
                              centre land flr (swizzle g-norm :y) rise
                              (swizzle habitat :y) stand (vec2 0.5 0.5)
                              (sample-level plants linear-repeat uv 0.0)
                              (sample-level more-plants linear-repeat uv 0.0)
                              (sample-level scars linear-repeat uv 0.0)
                              (sample-level bedrock linear-repeat uv 0.0)))
                     (road-found (road-nearest road-segments road-index
                                               centre (< horiz-dist 400.0)))
                     (faces (road-faces road-segments road-index centre h
                                        road-found))
                     (verge (road-verge road-segments road-index centre
                                        road-found))
                     (open (* (yard-cover centre bare bare-size yard yard-size)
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
                     (anem-pres (* anem-patch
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
                     (pres (* open (if use-anem anem-pres meadow-pres)))
                     (sp (if use-anem (uint 4)
                             (min (uint (+ (flower-drift-species drift) 0.5))
                                  (uint 3))))
                     (dist-fade (- 1.0 (smoothstep (- max-reach 4.5)
                                                   max-reach horiz-dist))))
                (when (and (> pres 0.08) (> dist-fade 0.02))
                  (let* ((cid (cell-identity cell))
                         (chance (* pres (if use-anem 0.95 1.15)))
                         (f0 (uvec2 (* (swizzle cid :x) (uint 1597334677))
                                    (* (swizzle cid :y) (uint 3812015801))))
                         (f1 (uvec2 (+ (* (swizzle cid :x) (uint 1597334677))
                                       (uint 374761393))
                                    (+ (* (swizzle cid :y) (uint 3812015801))
                                       (uint 668265263))))
                         (f2 (uvec2 (+ (* (swizzle cid :x) (uint 1597334677))
                                       (uint 749522786))
                                    (+ (* (swizzle cid :y) (uint 3812015801))
                                       (uint 1336530526))))
                         (ok0 (< (plant-hash f0 (uint 1)) chance))
                         (ok1 (< (plant-hash f1 (uint 1)) chance))
                         (ok2 (< (plant-hash f2 (uint 1)) chance))
                         (n0 (if ok0 (uint 1) (uint 0)))
                         (n1 (if ok1 (uint 1) (uint 0)))
                         (n2 (if ok2 (uint 1) (uint 0)))
                         (n (+ n0 n1 n2))
                         (arg-idx (+ (* sp (uint 5)) (uint 1))))
                    (when (and (> n (uint 0))
                               (< (buffer-element arguments arg-idx)
                                  (uint 8188)))
                      (let* ((base-slot (atomic-add arguments arg-idx n)))
                        (when (and ok0 (< base-slot (uint 8192)))
                          (let* ((pxz (+ (* cell tile)
                                         (* (vec2 (+ 0.10 (* 0.80 (plant-hash f0 (uint 2))))
                                                  (+ 0.10 (* 0.80 (plant-hash f0 (uint 3)))))
                                            tile)))
                                 (py (sample-ground-fine heights fine-heights
                                                         pxz lattice))
                                 (sz (* (+ 0.78 (* 0.52 (plant-hash f0 (uint 4))))
                                        dist-fade))
                                 (yaw (* 6.2831853 (plant-hash f0 (uint 5))))
                                 (hv (plant-hash f0 (uint 6)))
                                 (dst (* (+ (* sp (uint 8192)) base-slot)
                                         (uint 2))))
                            (set-buffer-element instances dst
                                                (vec4 (swizzle pxz :x) py
                                                      (swizzle pxz :y) sz))
                            (set-buffer-element instances (+ dst (uint 1))
                                                (vec4 yaw (swizzle g-norm :x)
                                                      (swizzle g-norm :z) hv))))
                        (when (and ok1 (< (+ base-slot n0) (uint 8192)))
                          (let* ((pxz (+ (* cell tile)
                                         (* (vec2 (+ 0.10 (* 0.80 (plant-hash f1 (uint 2))))
                                                  (+ 0.10 (* 0.80 (plant-hash f1 (uint 3)))))
                                            tile)))
                                 (py (sample-ground-fine heights fine-heights
                                                         pxz lattice))
                                 (sz (* (+ 0.78 (* 0.52 (plant-hash f1 (uint 4))))
                                        dist-fade))
                                 (yaw (* 6.2831853 (plant-hash f1 (uint 5))))
                                 (hv (plant-hash f1 (uint 6)))
                                 (dst (* (+ (* sp (uint 8192)) (+ base-slot n0))
                                         (uint 2))))
                            (set-buffer-element instances dst
                                                (vec4 (swizzle pxz :x) py
                                                      (swizzle pxz :y) sz))
                            (set-buffer-element instances (+ dst (uint 1))
                                                (vec4 yaw (swizzle g-norm :x)
                                                      (swizzle g-norm :z) hv))))
                        (when (and ok2 (< (+ base-slot n0 n1) (uint 8192)))
                          (let* ((pxz (+ (* cell tile)
                                         (* (vec2 (+ 0.10 (* 0.80 (plant-hash f2 (uint 2))))
                                                  (+ 0.10 (* 0.80 (plant-hash f2 (uint 3)))))
                                            tile)))
                                 (py (sample-ground-fine heights fine-heights
                                                         pxz lattice))
                                 (sz (* (+ 0.78 (* 0.52 (plant-hash f2 (uint 4))))
                                        dist-fade))
                                 (yaw (* 6.2831853 (plant-hash f2 (uint 5))))
                                 (hv (plant-hash f2 (uint 6)))
                                 (dst (* (+ (* sp (uint 8192))
                                            (+ base-slot n0 n1))
                                         (uint 2))))
                            (set-buffer-element instances dst
                                                (vec4 (swizzle pxz :x) py
                                                      (swizzle pxz :y) sz))
                            (set-buffer-element instances (+ dst (uint 1))
                                                (vec4 yaw (swizzle g-norm :x)
                                                      (swizzle g-norm :z) hv))))))))))))))))

(define-shader-program flower-cull
  :compute flower-cull-compute)

(define-shader flower-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (surface-normal :vec3 :location 1)
               (albedo :vec3 :location 2)
               (part-ao :vec2 :location 3)
               (here :vec4 :location 4)
               (then :vec4 :location 5))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (instances :storage-buffer :binding 2 :element :vec4)
                 (draw :uniform-block :binding 3 :members #.*grass-class*)
                 (meshes :storage-buffer :binding 5 :element :vec4)))
  (let* ((sp (uint (+ (swizzle class :x) 0.5)))
         (safe-inst (min instance-index (uint 8191)))
         (inst (* (+ (* sp (uint 8192)) safe-inst) (uint 2)))
         (i0 (buffer-element instances inst))
         (i1 (buffer-element instances (+ inst (uint 1))))
         (root (swizzle i0 :xyz))
         (scale (swizzle i0 :w))
         (yaw (swizzle i1 :x))
         (gx (swizzle i1 :y))
         (gz (swizzle i1 :z))
         (hue-v (swizzle i1 :w))
         (vbase (* vertex-index (uint 3)))
         (v0 (buffer-element meshes vbase))
         (v1 (buffer-element meshes (+ vbase (uint 1))))
         (v2 (buffer-element meshes (+ vbase (uint 2))))
         (lp (* (swizzle v0 :xyz) scale))
         (part (swizzle v0 :w))
         (ln (swizzle v1 :xyz))
         (ao (swizzle v1 :w))
         (col0 (swizzle v2 :xyz))
         (flex (swizzle v2 :w))
         (cy (cos yaw))
         (sy (sin yaw))
         (rx (- (* (swizzle lp :x) cy) (* (swizzle lp :z) sy)))
         (rz (+ (* (swizzle lp :x) sy) (* (swizzle lp :z) cy)))
         (rnx (- (* (swizzle ln :x) cy) (* (swizzle ln :z) sy)))
         (rnz (+ (* (swizzle ln :x) sy) (* (swizzle ln :z) cy)))
         ;; Gentle lean with terrain slope + organic individual tilt.
         (ly (swizzle lp :y))
         (lean-x (* (+ (* gx 0.28) (* (- hue-v 0.5) 0.16)) ly))
         (lean-z (* (+ (* gz 0.28) (* (- (fract (* hue-v 7.13)) 0.5) 0.16)) ly))
         (rest (+ root (vec3 (+ rx lean-x) ly (+ rz lean-z))))
         ;; Mover footsteps part flowers smoothly just like grass blades.
         (from-mover (- (swizzle root :xz) (swizzle interaction :xz)))
         (mover-d (sqrt (dot from-mover from-mover)))
         (m-rad (swizzle interaction :w))
         (push (if (> m-rad 0.0)
                   (* (- 1.0 (smoothstep (* 0.18 m-rad) m-rad mover-d)) flex)
                   0.0))
         (away (/ from-mover (max mover-d 0.08)))
         (parted (+ rest (vec3 (* (swizzle away :x) 0.34 push)
                               (* -0.45 ly push)
                               (* (swizzle away :y) 0.34 push))))
         (bend (* 0.42 flex))
         (flutter (* 0.14 flex))
         (current (+ parted (blade-sway parted root bend flutter
                                        (swizzle camera-position :w))))
         (previous (+ parted (blade-sway parted root bend flutter
                                         (swizzle relief :z))))
         (n-world (normalize (vec3 rnx (swizzle ln :y) rnz)))
         ;; Subtle per-blossom colour & luminance variety.
         (tint-var (if (> part 1.5)
                       (vec3 (+ 0.94 (* 0.12 hue-v))
                             (+ 0.95 (* 0.10 (fract (* hue-v 3.7))))
                             (+ 0.93 (* 0.14 (fract (* hue-v 5.3)))))
                       (vec3 (+ 0.92 (* 0.16 hue-v)) 1.0
                             (+ 0.92 (* 0.14 (- 1.0 hue-v))))))
         (here-clip (* view-proj
                       (vec4 (- current (swizzle camera-position :xyz)) 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position current)
    (set-output surface-normal n-world)
    (set-output albedo (srgb (* col0 tint-var)))
    (set-output part-ao (vec2 part ao))
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (- previous (swizzle previous-camera-position :xyz))
                         1.0)))))

(define-shader flower-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (part-ao :vec2 :location 3)
              (here :vec4 :location 4)
              (then :vec4 :location 5))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (to-frag (- world-position eye))
         (dist (max (sqrt (dot to-frag to-frag)) 0.001))
         (view (/ to-frag dist))
         (to-eye (* -1.0 view))
         (n0 (normalize surface-normal))
         ;; Two-sided petals and hollow bells light cleanly from both sides.
         (n (if (> (dot n0 view) 0.0) (* -1.0 n0) n0))
         (l (swizzle sun-direction :xyz))
         (part (swizzle part-ao :x))
         (ao (swizzle part-ao :y))
         (is-petal (and (> part 1.5) (< part 2.5)))
         (is-disc (> part 2.5))
         ;; Fine floret micro-grain on golden flower discs up close.
         (disc-grain (if is-disc
                         (+ 0.82 (* 0.34 (value-noise
                                          (* (swizzle world-position :xz) 210.0))))
                         1.0))
         (base-col (* albedo disc-grain))
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
         (opp-h (horizon-at ha hb (* -1.0 l)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         (shadow-sample (sun-lit-with-trust shadow-map shadow-compare
                                            world-position 0.65 0.5))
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
         (ndotl (if is-petal
                    (clamp (/ (+ (dot n l) 0.24) 1.24) 0.0 1.0)
                    (clamp (dot n l) 0.0 1.0)))
         ;; Silky backlit subsurface glow through thin flower petals!
         (toward (clamp (dot view l) 0.0 1.0))
         (back-n (clamp (/ (+ (dot (* -1.0 n) l) 0.35) 1.35) 0.0 1.0))
         (sss (if is-petal
                  (* (vec3 (sqrt (swizzle base-col :x))
                           (sqrt (swizzle base-col :y))
                           (sqrt (swizzle base-col :z)))
                     sun-light
                     (* cast ao (+ (* 0.58 (expt toward 2.4))
                                   (* 0.24 back-n))))
                  (vec3 0.0 0.0 0.0)))
         ;; Delicate waxy sheen on cupped petals (buttercup & daisy highlights).
         (half-v (normalize (+ l to-eye)))
         (spec (if is-petal
                   (* (swizzle sun-specular :xyz)
                      (* cast ao 0.16
                         (expt (clamp (dot n half-v) 0.0 1.0) 28.0)))
                   (vec3 0.0 0.0 0.0)))
         (lit (+ (* base-col (+ (* sky ao)
                                (* sun-light (* ndotl cast ao))
                                (lamp-light lamp lamp-color world-position n)))
                 sss spec)))
    (set-output color (vec4 (hazed lit world-position eye fog-color
                                   (swizzle sky-sun :xyz) relief)
                            1.0))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program flowers
  :vertex flower-vertex
  :fragment flower-fragment)

