;;; -- water ------------------------------------------------------------------
;;;
;;; Sea, lakes, and running rivers are one water sheet (RG32F on the terrain
;;; grid: the surface in the heights' units, and the swell's amplitude),
;;; drawn over the terrain's own chunks with each vertex lifted to the water
;;; instead of the ground, so they share the terrain's levels of detail.
;;; Beside it lies the current (RGBA16F: metres a second along x and z, and
;;; then up), which the rivers carry and still water lacks.  It is the
;;; water's own pace (terrain/watercourse.hh): quick over a sill, slow
;;; through a pool, quicker in the deep middle than along the banks.
;;;
;;; The surface's detail rides the current by flow mapping: two copies of
;;; the ripple field, each dragged downstream for one cycle and snapped back
;;; while the other is at its strongest, so the pattern streams without ever
;;; tearing apart.  How fast the water descends is the head it sheds, which
;;; is what breaks it: rapids roughen the water and churn up foam, which
;;; drifts on below them.  Still water has the wind's ripples, and both lap
;;; at the shore.  The open sea also heaves under waves that move the
;;; surface itself (SEA-OFFSET, from terrain/sea_waves.hh, which the boat
;;; and the wading walker read too), whose crests break white in the
;;; shallows.
;;;
;;; Before the water is drawn the opaque scene's colour and depth are copied
;;; out (SCENE-COPY), so the water can look through itself and into its own
;;; reflection.  The bed is seen through the ripples, bent a little, and
;;; dimmed channel by channel over the distance the view travels under
;;; water, which also scatters its own green.  The reflection marches the
;;; mirrored ray across the copied depth to find the banks, trees, and hills
;;; on screen. Nearby boulders also reflect beyond the border. More distant
;;; misses see the horizon and sky. Foam is lit like the ground. The
;;; water's motion is the current's, so the temporal resolve follows the
;;; streaming pattern.

;;; A piece of granite can fill the reflection after the last visible
;;; pixel of the stone itself has passed the edge of the screen. Trace
;;; the portion that left the picture against the actual 320 faces.
;;; All positions are relative to the start of the mirrored ray.
(define-shader-function mirror-sphere (delta ray r limit)
  (let* ((d (- delta (* ray (clamp (dot delta ray) 0.0 limit)))))
    (<= (dot d d) (* r r))))

(define-shader-function mirror-triangle (a b c ray best)
  (let* ((e (- b a))
         (f (- c a))
         (n (cross3 e f))
         (det (dot n ray))
         (q (cross3 a ray))
         (u (dot f q))
         (v (- 0.0 (dot e q)))
         (flip (if (> det 0.0) 1.0 -1.0))
         (den (abs det))
         (t0 (/ (* flip (dot a n)) (max den 1e-10)))
         (inside (and (>= (* flip u) 0.0) (>= (* flip v) 0.0)
                      (<= (* flip (+ u v)) den))))
    (if (and inside (> den 1e-10) (> t0 0.001) (< t0 (swizzle best :w)))
        (vec4 (* (- 0.0 flip) n) t0) best)))

;;; Each patch comprises four little triangles sharing six vertices.
(define-shader-abstraction mirror-corner (base shift index)
  `(+ ,shift (swizzle (buffer-element contacts (+ ,base (uint ,index))) :xyz)))

(define-shader-abstraction mirror-patch (base shift ray indices last)
  `(let* ((mid (floor (* (swizzle ,indices :xyz) 0.00390625)))
          (v (- (swizzle ,indices :xyz) (* 256.0 mid)))
          (a (mirror-corner ,base ,shift (swizzle v :x)))
          (b (mirror-corner ,base ,shift (swizzle v :y)))
          (c (mirror-corner ,base ,shift (swizzle v :z)))
          (ab (mirror-corner ,base ,shift (swizzle mid :x)))
          (bc (mirror-corner ,base ,shift (swizzle mid :y)))
          (ca (mirror-corner ,base ,shift (swizzle mid :z)))
          (hit-a (mirror-triangle a ab ca ,ray ,last))
          (hit-b (mirror-triangle ab b bc ,ray hit-a))
          (hit-c (mirror-triangle ca bc c ,ray hit-b)))
     (mirror-triangle ab bc ca ,ray hit-c)))

;;; The mirror rows immediately precede the stone's distance field.
;;; Bounds on the 20 parents and 80 patches enclose the deformed
;;; corners. A plane from the distance field cannot bound a ray here.
(define-shader-abstraction mirror-hull (first topology shift ray limit)
  `(let* ((base ,first)
          (corners (+ base (uint 100))))
     (counted-fold (i (uint 20) old (vec4 0.0 0.0 0.0 ,limit))
       (let* ((parent (buffer-element contacts (+ base i)))
              (d (+ ,shift (swizzle parent :xyz))))
         (only-where (mirror-sphere d ,ray (swizzle parent :w) (swizzle old :w))
             old
           (counted-fold (j (uint 4) best old)
             (let* ((k (+ (* i (uint 4)) j))
                    (bound (buffer-element contacts (+ base (uint 20) k)))
                    (p (+ ,shift (swizzle bound :xyz))))
               (only-where (mirror-sphere p ,ray (swizzle bound :w)
                                           (swizzle best :w))
                   best
                 (let* ((ids (buffer-element contacts (+ ,topology k))))
                   (mirror-patch corners ,shift ,ray ids best))))))))))

(define-shader-function mirror-granite (hit tint ray sun sky light frozen)
  (let* ((n (normalize (swizzle hit :xyz)))
         (height (* (swizzle ray :y) (swizzle hit :w)))
         (dry (smoothstep 0.02 0.18 height))
         (snow (* frozen dry (smoothstep 0.02 0.61 (swizzle n :y))))
         (base (mix (* (srgb tint) (mix 0.28 0.79 dry))
                    (vec3 0.87 0.93 1.0) snow))
         (open (clamp (+ 0.48 (* 0.38 (swizzle n :y)) (* 0.17 dry)) 0.12 1.0)))
    (* base (+ (* open sky) (* sun (max 0.0 (dot n light)))))))

;;; The existing index includes shapes out to 60 cm beyond each cell.
;;; The cell at a segment's midpoint therefore covers every possible
;;; hit in 1.16 m. A second midpoint covers the next segment if needed.
(define-shader-abstraction mirror-bank (origin ray sky sun light frozen distant)
  `(let* ((header (buffer-element contacts (uint 0)))
          (side (swizzle header :y))
          (start ,origin)
          (dir ,ray))
     (counted-fold (part (uint 2) prior (vec4 ,distant 2.32)
                         :until (<= (swizzle prior :w) 1.16))
       (let* ((middle (+ start (* dir (+ 0.58 (* 1.16 (float part))))))
              (at (+ (* (swizzle middle :xz) (swizzle header :z))
                     (* (vec2 0.5 0.5) side)))
              (cell (floor at))
              (row (+ 1.0 (swizzle cell :x) (* side (swizzle cell :y))))
              (span (buffer-element contacts (uint row)))
              (table (uint (swizzle span :z)))
              (count (uint (swizzle span :w)))
              (first (uint (+ (swizzle span :x)
                              (* 2.0 (- (swizzle span :y) (swizzle span :w)))))))
         (counted-fold (k count nearest prior)
           (let* ((addr (+ first (* k (uint 2))))
                  (shape (buffer-element contacts addr))
                  (axes (buffer-element contacts (+ addr (uint 1))))
                  (centre (vec3 (swizzle shape :x) (swizzle axes :w)
                                (swizzle shape :y)))
                  (shift (- centre start))
                  (limit (swizzle nearest :w)))
             (only-where (mirror-sphere shift dir (swizzle shape :z) limit)
                 nearest
               (let* ((base-row (- (uint (swizzle axes :x)) (uint 263)))
                      (hit (mirror-hull base-row table shift dir limit)))
                 (only-where (< (swizzle hit :w) limit)
                     nearest
                   (let* ((tint (buffer-element contacts
                                   (+ base-row (uint 262))))
                          (lit (mirror-granite hit (swizzle tint :xyz) dir
                                               ,sun ,sky ,light ,frozen)))
                     (vec4 (mix ,distant lit (swizzle axes :z))
                           (swizzle hit :w))))))))))))


;;; The water level's rise across a sample, x and z, in the heights' units.
(define-shader-abstraction sheet-rise (sheet cell size)
  `(vec2 (- (swizzle (sheet-at ,sheet (+ ,cell (vec2 1.0 0.0)) ,size) :x)
            (swizzle (sheet-at ,sheet (- ,cell (vec2 1.0 0.0)) ,size) :x))
         (- (swizzle (sheet-at ,sheet (+ ,cell (vec2 0.0 1.0)) ,size) :x)
            (swizzle (sheet-at ,sheet (- ,cell (vec2 0.0 1.0)) ,size) :x))))

;;; The sea's waves (terrain/sea_waves.hh, which owns them and hands this
;;; block over each frame, and from which what floats reads the same
;;; surface): a few long-crested Gerstner trains running before the wind.
;;; Each train is its wavenumber along x and z, its amplitude, and its phase
;;; now; and its pace in radians a second, how far it carries the water to
;;; and fro, its wavelength, and its wavenumber.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *sea*
    (loop for i from 0 below 6
          for train = (intern (format nil "SEA-TRAIN-~D" i))
          for pace = (intern (format nil "SEA-PACE-~D" i))
          append
          `((,train :vec4
             :components ((:xy :quantity :wave-vector :unit ((:metre -1)))
                          (:z :quantity :wave-amplitude :unit :metre)
                          (:w :quantity :angle :unit :radian)))
            (,pace :vec4
             :components ((:x :quantity :wave-frequency :unit ((:second -1)))
                          (:y :quantity :wave-amplitude :unit :metre)
                          (:z :quantity :wavelength :unit :metre)
                          (:w :quantity :wave-number :unit ((:metre -1))))))))
  (defparameter *sea-lanes*
    '((sea-train-0 sea-pace-0) (sea-train-1 sea-pace-1)
      (sea-train-2 sea-pace-2) (sea-train-3 sea-pace-3)
      (sea-train-4 sea-pace-4) (sea-train-5 sea-pace-5))))

;;; How much of the full sea's waves a place carries: the sheet's wave lane
;;; (the sea one, a lake a tenth, a river none) squared, dying away over
;;; the last four metres of depth (sea_wave_scale).
(define-shader-function sea-share (lane depth)
  (* lane lane
     (representation
      (smoothstep (quantity 0.0 :quantity :distance :unit :metre)
                  (quantity 4.0 :quantity :distance :unit :metre)
                  depth))))

;;; One train's displacement of the water resting at XZ, LATER seconds on,
;;; faded out where the mesh's vertices, SPACING metres apart, would alias
;;; it.
(define-shader-function sea-train-offset (xz train pace later spacing)
  (let* ((k-vec (swizzle train :xy))
         (theta (+ (radians-from-unitless (dot k-vec xz))
                   (swizzle train :w)
                   (radians-from-unitless (* -1.0 (swizzle pace :x) later))))
         (along (/ k-vec (swizzle pace :w)))
         (resolved (smoothstep 4.5 9.0 (/ (swizzle pace :z) spacing)))
         (to-and-fro (* (swizzle pace :y) resolved (cos theta))))
    (vec3 (* to-and-fro (swizzle along :x))
          (* (swizzle train :z) resolved (sin theta))
          (* to-and-fro (swizzle along :y)))))

(define-shader-abstraction sea-offset (xz later spacing)
  `(+ ,@(loop for (train pace) in *sea-lanes*
              collect `(sea-train-offset ,xz ,train ,pace ,later ,spacing))))

;;; One train's part of the surface's shape at XZ, where it rests: its
;;; slope along x and z, the crests' sharpening, and its height, faded to
;;; nothing where a pixel of FOOTPRINT metres no longer resolves it.
(define-shader-function sea-train-shape (xz train pace footprint)
  (let* ((k-vec (swizzle train :xy))
         (theta (+ (radians-from-unitless (dot k-vec xz))
                   (swizzle train :w)))
         (resolved (- 1.0 (smoothstep 0.25 0.6 (/ footprint
                                                   (swizzle pace :z)))))
         (c (* (cos theta) resolved))
         (s (* (sin theta) resolved)))
    (vec4 (representation (interpret (* (swizzle train :z) (swizzle k-vec :x) c)
                                     :unit :one))
          (representation (interpret (* (swizzle train :z) (swizzle k-vec :y) c)
                                     :unit :one))
          (representation (interpret (* (swizzle pace :w) (swizzle pace :y) s)
                                     :unit :one))
          (representation (interpret (* (swizzle train :z) s)
                                     :quantity :wave-amplitude :unit :metre)))))

(define-shader-abstraction sea-shape (xz footprint)
  `(+ ,@(loop for (train pace) in *sea-lanes*
              collect `(sea-train-shape ,xz ,train ,pace ,footprint))))

(define-shader-abstraction sea-height ()
  `(+ ,@(loop for (train pace) in *sea-lanes*
              collect `(swizzle ,train :z))))

;;; How far apart the water's vertices stand DISTANCE metres from the
;;; camera, on a grid of CELL metres: a quarter cell near it, a cell from
;;; some sixty cells out, and from there the step doubling with the
;;; distance as the terrain's levels of detail do (game/terrain.cc).
(define-shader-function sea-spacing (distance cell)
  (let* ((cells (/ distance cell)))
    (* cell (max (+ 0.25 (* 0.75 (smoothstep 40.0 64.0 cells)))
                 (/ cells 192.0)))))

;;; On coarse LODs (stride > 1) a dry vertex may lie several cells inland past
;;; the 1-cell signed shoreline ring, where WATER-LEVELS stores ground height.
;;; Clamping such a dry vertex down to the lowest wet neighbor on the same
;;; coarse step keeps shore triangles flat at water level instead of lifting
;;; them up adjacent cliffs and hillsides.
(define-shader-function shore-candidate (water ground fallback)
  (if (> water ground) water fallback))

;;; A dry neighbor contributes the original ceiling. Keep the running minimum
;;; outside the conditional so lowering never duplicates the preceding taps.
(define-shader-abstraction coarse-shore-level (heights sheet grid extent
                                               stride fallback)
  (flet ((tap (x z)
           `(let* ((cell (+ ,grid (* ,stride (vec2 ,x ,z)))))
              (shore-candidate (swizzle (sheet-at ,sheet cell ,extent) :x)
                               (height-at ,heights cell ,extent) ,fallback))))
    `(min ,fallback
          (min (min (min ,(tap -1.0 0.0) ,(tap 1.0 0.0))
                    (min ,(tap 0.0 -1.0) ,(tap 0.0 1.0)))
               (min (min ,(tap -1.0 -1.0) ,(tap 1.0 -1.0))
                    (min ,(tap -1.0 1.0) ,(tap 1.0 1.0)))))))

;;; One workgroup per contiguous run of the same mesh. Test each patch
;;; against the opaque depth of THIS view. A shore on the far side of the
;;; ridge often accounts for thousands of otherwise invisible patches.
;;; The input boxes include dry vertices, the waves and the shore sink.
(define-shader-function projected-reach (edge centre)
  (abs (- (swizzle edge :xy) (* centre (swizzle edge :w)))))

(define-shader-abstraction water-visible (box reach)
  `(let* ((lo (swizzle ,box :z))
          (hi (swizzle ,box :w))
          (centre (vec3 (swizzle ,box :x) (* 0.5 (+ lo hi))
                        (swizzle ,box :y)))
          (p (* hzb-view (vec4 centre 1.0)))
          (a (* hzb-view (vec4 (swizzle ,reach :x) 0.0 0.0 0.0)))
          (b (* hzb-view (vec4 0.0 (* 0.5 (- hi lo)) 0.0 0.0)))
          (c (* hzb-view (vec4 0.0 0.0 (swizzle ,reach :y) 0.0)))
          (extent (+ (abs a) (abs b) (abs c)))
          (near-w (- (swizzle p :w) (swizzle extent :w))))
     ;; At NDC n, a clip-space offset (d,dw) moves the projected
     ;; point by (d - n*dw)/(w + dw). Sum the absolute numerators
     ;; over all three half-axes and divide by the nearest possible w.
     (only-where (> near-w 0.5) (uint 1)
       (let* ((n (/ (swizzle p :xy) (swizzle p :w)))
              (span (+ (projected-reach a n) (projected-reach b n)
                       (projected-reach c n)))
              (uv (+ (vec2 0.5 0.5) (* n (vec2 0.5 -0.5))))
              (pad (+ (* span (/ 0.5 near-w)) (vec2 0.001 0.001)))
              (lower (clamp (- uv pad) (vec2 0.0 0.0) (vec2 1.0 1.0)))
              (upper (clamp (+ uv pad) (vec2 0.0 0.0) (vec2 1.0 1.0)))
              (closest (/ (+ (swizzle p :z) (swizzle extent :z)) near-w))
              ;; A wide strip along the horizon can be only a few
              ;; pixels high. Probe two levels finer than tree crowns.
              (farthest (hzb-farthest (swizzle lower :x) (swizzle upper :x)
                                       (swizzle lower :y) (swizzle upper :y)
                                       hzb 3.0)))
         (if (< closest (* 0.992 farthest)) (uint 0) (uint 1))))))

(define-shader water-cull-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id)
              (local :uint :built-in :local-invocation-index))
     :shared ((seen :uint 64))
     :resources ((hzb-info :uniform-block :binding 0 :members #.*hzb-cull*)
                 (hzb :storage-buffer :binding 1 :element :float)
                 (batches :storage-buffer :binding 2 :element :vec4)
                 (bounds :storage-buffer :binding 3 :element :vec4)
                 (patches :storage-buffer :binding 4 :element :vec4)
                 (visible :storage-buffer :binding 5 :element :vec4
                          :access :read-write)
                 (arguments :storage-buffer :binding 6 :element :uint
                            :access :read-write)))
  (let* ((group (/ (swizzle invocation :x) (uint 64)))
         (at (* group (uint 2)))
         (batch (buffer-element batches at))
         (reach (swizzle (buffer-element batches (+ at (uint 1))) :xy))
         (start (uint (swizzle batch :x)))
         (count (uint (swizzle batch :y)))
         (i (+ start local))
         (keep (if (< local count)
                   (let* ((box (buffer-element bounds i)))
                     (water-visible box reach))
                   (uint 0))))
    ;; Stable compaction matters at overlapping translucent edges.
    ;; Keep firstInstance zero so every backend can consume the draw.
    (set-shared-element seen local keep)
    (workgroup-barrier)
    (when (or (> keep (uint 0)) (= local (- count (uint 1))))
      (let* ((slot (counted-fold (j local n (uint 0))
                     (+ n (shared-element seen j)))))
        (when (> keep (uint 0))
          (set-buffer-element visible (+ start slot)
                              (buffer-element patches i)))
        (when (= local (- count (uint 1)))
          (let* ((arg (* group (uint 5))))
            (set-buffer-element arguments arg (uint (swizzle batch :z)))
            (set-buffer-element arguments (+ arg (uint 1)) (+ slot keep))
            (set-buffer-element arguments (+ arg (uint 2)) (uint 0))
            (set-buffer-element arguments (+ arg (uint 3)) (uint 0))
            (set-buffer-element arguments (+ arg (uint 4)) (uint 0))))))))

(define-shader-program water-cull
  :compute water-cull-compute)

(define-shader water-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-rel :vec3 :location 0)
               (still-y :float :location 1)
               (swell :float :location 2)
               (here :vec4 :location 3)
               (rest :vec2 :location 4)
               (waves :float :location 5)
               (lag :vec3 :location 6))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (sea :uniform-block :binding 3 :members #.*sea*)
                 (patches :storage-buffer :binding 4 :element :vec4)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (water-levels :texture-2d :binding 11)))
  (let* ((row-length (uint (swizzle placement :w)))
         (stride (swizzle placement :z))
         (patch (buffer-element patches (+ (uint (swizzle placement :x))
                                           instance-index)))
         (grid (+ (swizzle patch :xy)
                  (* (vec2 (float (mod vertex-index row-length))
                           (float (/ vertex-index row-length)))
                     stride)))
         (extent (swizzle size :xy))
         ;; All but the subdivided grid land on integer samples. An
         ;; integer tap needs no interpolation and, beyond the fine
         ;; window, reads exactly the ground that defines sheet-wet.
         (native (>= stride 1.0))
         (coarse (and native (not (inside-fine-window grid extent
                                                       fine-window))))
         (ground (if coarse (height-at heights grid extent)
                     (ground-height-between heights fine-heights grid extent)))
         (sheet (if native (sheet-at water-levels grid extent)
                    (sheet-between water-levels grid extent)))
         (raw-water (swizzle sheet :x))
         (water (only-where (and (<= raw-water ground) (> stride 1.0))
                    raw-water
                  (coarse-shore-level heights water-levels grid extent
                                      stride raw-water)))
         (xz (+ (* grid (vec2 (swizzle scale :x) (swizzle scale :z)))
                (swizzle patch :zw)))
         (still (vec3 (swizzle xz :x) (* water (swizzle scale :y))
                      (swizzle xz :y)))
         (deep (* (- water ground) (swizzle scale :y)))
         ;; The waves carry the water resting here up and down and to and
         ;; fro, as far as the vertices can follow them; where the camera
         ;; was a frame ago the same water stood displaced by the waves of
         ;; then.
         (share (sea-share (swizzle sheet :y)
                           (assume-quantity deep :quantity :distance :unit :metre)))
         (from-camera (- xz (swizzle camera-position :xz)))
         (xz-m (assume-quantity xz :quantity :plan-displacement :unit :metre))
         (spacing (sea-spacing
                   (assume-quantity (sqrt (dot from-camera from-camera))
                                    :quantity :distance :unit :metre)
                   (assume-quantity (swizzle scale :x)
                                    :quantity :distance :unit :metre)))
         (interval (clamp (- (swizzle camera-position :w) (swizzle relief :z))
                          0.0 0.1))
         (now-s (quantity 0.0 :quantity :duration :unit :second))
         (then-s (assume-quantity (- 0.0 interval)
                                  :quantity :duration :unit :second))
         (moved (only-where (> share 0.0) (vec3 0.0 0.0 0.0)
                  (* (representation (sea-offset xz-m now-s spacing)) share)))
         (moved-then (only-where (> share 0.0) (vec3 0.0 0.0 0.0)
                       (* (representation (sea-offset xz-m then-s spacing))
                          share)))
         (level (+ still moved))
         ;; Dry ground carries the sheet at its own height.  Sunk below it,
         ;; there the sheet fails the depth test before any shading, rather
         ;; than tying with the terrain and discarding after; the sinking
         ;; grows with distance, where the terrain's levels of detail part
         ;; from the sheet's.
         ;; The shore clamp only lowers raw-water. If a coarse tap
         ;; clears the ground, this very corner proves wet-cell.
         (dry (if (or coarse (<= water ground)) (<= water ground)
                  (not (wet-cell heights water-levels grid extent))))
         (to-eye (- (swizzle camera-position :xyz) level))
         (sink (if dry (+ 0.05 (* 0.003 (sqrt (dot to-eye to-eye)))) 0.0))
         (position (- level (vec3 0.0 sink 0.0)))
         (current (* view-proj
                     (vec4 (- position (swizzle camera-position :xyz)) 1.0))))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output world-rel (* -1.0 to-eye))
    (set-output still-y (swizzle still :y))
    (set-output swell (swizzle sheet :y))
    (set-output here current)
    (set-output rest xz)
    (set-output waves share)
    (set-output lag (- moved-then moved))))

;;; Value noise and its gradient over an integer hash, which stays exact
;;; kilometres from the origin, where a sine hash grows coarse.
(define-shader-function wave-noise-at (p origin lane)
  (let* ((i (+ (floor p) origin))
         (f (fract p))
         (u (* f f f (+ (* f (- (* f 6.0) (vec2 15.0 15.0)))
                        (vec2 10.0 10.0))))
         (du (* f f (+ (* f (- f (vec2 2.0 2.0))) (vec2 1.0 1.0)) 30.0))
         (a (plant-hash (cell-identity i) lane))
         (b (plant-hash (cell-identity (+ i (vec2 1.0 0.0))) lane))
         (c (plant-hash (cell-identity (+ i (vec2 0.0 1.0))) lane))
         (d (plant-hash (cell-identity (+ i (vec2 1.0 1.0))) lane))
         (k1 (- b a))
         (k2 (- c a))
         (k3 (+ (- a b c) d)))
    (vec3 (+ a (* k1 (swizzle u :x)) (* k2 (swizzle u :y))
             (* k3 (swizzle u :x) (swizzle u :y)))
          (* (swizzle du :x) (+ k1 (* k3 (swizzle u :y))))
          (* (swizzle du :y) (+ k2 (* k3 (swizzle u :x)))))))

(define-shader-function wave-noise (p lane)
  (wave-noise-at p (vec2 0.0 0.0) lane))

;;; Six centimetres along the wind and two across it. Transform whole
;;; metres and the local offset separately so the small crystals keep
;;; their shape in the last kilometres of the world.
(define-shader-function rime-grid (xz)
  (vec2 (dot xz (vec2 16.0 9.0)) (dot xz (vec2 -24.0 41.0))))

;;; A piecewise planar stress field. Its zero contours run straight
;;; across a plate and kink at the next joint, with none of the fat
;;; loops of an isocontour of smooth noise. Return stress and gradient.
(define-shader-function ice-stress (p lane)
  (let* ((skew (vec2 (+ (swizzle p :x) (* 0.50 (swizzle p :y)))
                     (* 0.866 (swizzle p :y))))
         (above (> (dot (fract skew) (vec2 1.0 1.0)) 1.0))
         (side (if above -1.0 1.0))
         (i (if above (+ (floor skew) (vec2 1.0 1.0)) (floor skew)))
         (a (plant-hash (cell-identity i) lane))
         (b (plant-hash (cell-identity (+ i (vec2 side 0.0))) lane))
         (c (plant-hash (cell-identity (+ i (vec2 0.0 side))) lane))
         (gradient (* side (vec2 (- b a) (- c a)))))
    (vec3 (+ (- a 0.50) (dot gradient (- skew i)))
          (swizzle gradient :x)
          (dot gradient (vec2 0.50 0.866)))))

;;; Signed distance to the joint and its coverage normal to the crack.
;;; Keep long glancing fractures fine instead of blurring across them.
(define-shader-function ice-joint (field frequency dx dy)
  (let* ((gradient (swizzle field :yz))
         (slope (sqrt (max 0.0001 (dot gradient gradient))))
         (normal (/ gradient slope))
         (span (+ (abs (dot normal dx)) (abs (dot normal dy))))
         (d (/ (swizzle field :x) (* frequency (max 0.12 slope)))))
    (vec3 d (clamp (* 0.50 span) 0.001 0.12)
          (smoothstep 0.066 0.19 slope))))

(define-shader-function ice-seam (joint width)
  (let* ((radius (+ width (swizzle joint :y))))
    (* (- 1.0 (smoothstep 0.0 radius (abs (swizzle joint :x))))
       (/ width radius) (swizzle joint :z))))

;;; Flattened lenses of air trapped at the freezing front. Each larger
;;; lens has a fine bright rim and a smaller bubble trailing underneath.
(define-shader-function frozen-bubbles (xz footprint)
  (let* ((p (* xz 3.2))
         (cell (cell-identity (floor p)))
         (ab (vec2 (plant-hash cell (uint 102))
                   (plant-hash cell (uint 103))))
         (offset (- (fract p) (+ (vec2 0.20 0.20) (* ab 0.60))))
         (r (plant-hash cell (uint 104)))
         (radius (+ 0.023 (* 0.105 r r)))
         (feather (max 0.01 (* 1.7 footprint)))
         (d (sqrt (dot offset offset)))
         (small (- offset (* radius (vec2 1.32 0.62))))
         (lens (- 1.0 (smoothstep (- radius feather) (+ radius feather) d)))
         (rim (smoothstep (* radius 0.44) radius d))
         (second (- 1.0 (smoothstep 0.0 (+ (* radius radius 0.23)
                                             (* feather feather))
                                    (dot small small)))))
    (* (+ (* lens (+ 0.49 (* 0.51 rim))) (* second 0.65))
       (- 1.0 (smoothstep 0.009 0.037 footprint)))))

;;; One octave of ripples: the slope of noise at FREQUENCY cycles a metre,
;;; its lattice turned by the angle whose cosine and sine are C and S so
;;; the octaves never line up.  Its height falls as its frequency rises, so
;;; every octave is equally steep.  XY is the resolved slope; Z keeps the
;;; slope variance retired by filtering, rather than making distant water
;;; optically flat.  Quintic value noise over independent uniform corners
;;; has E[|gradient|^2] = 1810/4851; scaling a slope by R keeps R^2 of it.
(define-shader-function ripple-octave (xz frequency c s lane footprint)
  (let* ((turned (vec2 (- (* c (swizzle xz :x)) (* s (swizzle xz :y)))
                       (+ (* s (swizzle xz :x)) (* c (swizzle xz :y)))))
         (g (swizzle (wave-noise (* turned frequency) lane) :yz))
         (resolved (- 1.0 (smoothstep 0.25 0.6 (* frequency footprint)))))
    (vec3 (* (+ (* c (swizzle g :x)) (* s (swizzle g :y))) resolved)
          (* (- (* c (swizzle g :y)) (* s (swizzle g :x))) resolved)
          (* 0.373119 (+ (* c c) (* s s))
             (- 1.0 (* resolved resolved))))))

;;; Independent slopes add; their variances take the square of the weight.
;;; The flow phases' contrast correction therefore keeps the same variance
;;; budget as one phase, even halfway through their crossfade.
(define-shader-function ripple-weight (ripple weight)
  (* ripple (vec3 weight weight (* weight weight))))

;;; In a sheltered basin the banks return part of the wave field.
;;; Let two independent sets of crests rise and fall in place. The
;;; quadrature weights keep their combined slope variance steady.
;;; Only the travelling part follows the wind. Neither is a current.
(define-shader-function sheltered-ripples (xz time footprint)
  (let* ((a (ripple-octave xz 1.38 0.96 -0.28 (uint 81) footprint))
         (b (ripple-octave xz 1.38 0.28 0.96 (uint 82) footprint))
         (phase (* 2.73 time)))
    (+ (ripple-weight a (cos phase)) (ripple-weight b (sin phase)))))

;;; A running surface: slow boils a few metres across under a finer chop
;;; that CHOP, the rapids, sharpens.
(define-shader-function river-ripples (xz chop footprint)
  (+ (ripple-weight
       (ripple-octave xz 0.32 0.80 0.60 (uint 11) footprint) 0.55)
     (ripple-weight
       (ripple-octave xz 0.85 0.28 0.96 (uint 12) footprint)
       (+ 0.40 (* 0.25 chop)))
     (ripple-weight
       (ripple-octave xz 2.10 -0.70 0.71 (uint 13) footprint)
       (+ 0.28 (* 0.45 chop)))
     (ripple-weight
       (ripple-octave xz 4.90 0.96 -0.28 (uint 14) footprint)
       (+ 0.16 (* 0.50 chop)))))

;;; Isotropic little pores. The three nearest vertices of the triangle
;;; each carry a smooth, compact disc that goes to zero at the opposite
;;; edge. There is no horizontal or vertical ledge in a line of bubbles.
(define-shader-function foam-disc (corner p origin lane)
  (let* ((d (- p corner))
         (r (vec2 (- (swizzle d :x) (* 0.5 (swizzle d :y)))
                  (* 0.8660254 (swizzle d :y))))
         (k (max 0.0 (- 0.75 (dot r r))))
         (v (- (plant-hash (cell-identity (+ corner origin)) lane) 0.5)))
    (* v k k k)))

(define-shader-function froth-at (p origin lane)
  (let* ((a (floor p))
         (ab (+ a (vec2 1.0 1.0)))
         (split (fract p))
         (c (+ a (if (> (swizzle split :x) (swizzle split :y))
                     (vec2 1.0 0.0) (vec2 0.0 1.0)))))
    (* 2.85 (+ (foam-disc a p origin lane)
               (foam-disc ab p origin lane)
               (foam-disc c p origin lane)))))

(define-shader-function foam-froth (point lane)
  (froth-at (vec2 (+ (swizzle point :x) (* 0.5773503 (swizzle point :y)))
                  (* 1.1547005 (swizzle point :y)))
            (vec2 0.0 0.0) lane))

;;; For drifting rafts, use the closest integer basis at 12 pores
;;; per metre. The two coefficients in Z give equilateral triangles
;;; to within one percent and keep whole cells exact across a rebase.
(define-shader-function pore-grid (p)
  (vec2 (dot p (vec2 12.0 7.0)) (* 14.0 (swizzle p :y))))

(define-shader-function bubble-grid (p frequency)
  (vec2 (dot p frequency)
        (- (* (swizzle p :x) (swizzle frequency :y))
           (* (swizzle p :y) (swizzle frequency :x)))))

;;; One displaced disc, glassy at its centre with a brighter rim.
;;; One hash contains two seven-bit offsets and a ten-bit radius.
(define-shader-function bubble-at (cell q width lane)
  (let* ((seed (plant-hash (cell-identity cell) lane))
         (offset (- (fract (* seed (vec2 1.0 128.0))) (vec2 0.5 0.5)))
         (size (fract (* seed 16384.0)))
         (d0 (- q (* 0.74 offset)))
         (d (sqrt (dot d0 d0)))
         (r (+ 0.068 (* size size 0.298)))
         (glass (- 1.0 (smoothstep (- r width) (+ r width) d)))
         (rim (smoothstep (- (* 0.70 r) width) (+ (* 0.70 r) width) d)))
    (* glass (+ 0.57 (* 0.43 rim)))))

;;; The closest omitted centre is at least 0.63 cells away. The
;;; largest bubble plus its filter reaches 0.626. Blend to mean
;;; coverage before a pixel outgrows this neighbourhood.
(define-shader-function bubble-film (p origin frequency pixel lane)
  (let* ((width (* 0.56 pixel (sqrt (dot frequency frequency)))))
    (only-where (< width 0.26) 0.089
      (let* ((site (bubble-grid p frequency))
             (cell (+ (floor site) (bubble-grid origin frequency)))
             (f (fract site))
             (x (vec2 1.0 0.0))
             (y (vec2 0.0 1.0))
             (xy (vec2 1.0 1.0))
             (w (max 0.011 width))
             (a (bubble-at cell f w lane))
             (b (bubble-at (+ cell x) (- f x) w lane))
             (c (bubble-at (+ cell y) (- f y) w lane))
             (d (bubble-at (+ cell xy) (- f xy) w lane)))
        (mix (max (max a b) (max c d)) 0.089
             (smoothstep 0.14 0.26 width))))))

(define-shader-function even-metres (xz)
  (* 2.0 (floor (* 0.5 xz))))

;;; Work in whole pairs of metres for the 3.5 cycles/m envelope.
;;; Apply the same shift to the pores, gradient and two sets of
;;; bubbles. Only at the last step add the integer cell addresses.
(define-shader-function foam-raft (base local shift pixel)
  (let* ((jump (even-metres shift))
         (origin (+ base jump))
         (xz (+ local (- shift jump)))
         (coast (swizzle (wave-noise (* (+ origin xz) 0.09) (uint 81)) :x))
         (raft (wave-noise-at (* xz 3.5) (* origin 3.5) (uint 82)))
         (centre (* (smoothstep 0.61 0.80 coast)
                    (smoothstep 0.60 0.925 (swizzle raft :x)))))
    (only-where (> centre 0.001) 0.0
      (let* ((fringe (froth-at (pore-grid xz) (pore-grid origin) (uint 83)))
             (patch (clamp (+ centre (* 1.20 fringe)) 0.0 1.0))
             (p (+ xz (* 0.023 (swizzle raft :yz))))
             (big (bubble-film p origin (vec2 26.0 7.0) pixel (uint 84)))
             (small (bubble-film p origin (vec2 -19.0 56.0) pixel (uint 87)))
             (fizz (+ big (* (- 1.0 big) 0.86 small))))
        (* (smoothstep 0.0 0.37 centre) (+ 0.13 (* 0.87 patch))
           (+ (* 0.125 patch) (* 0.98 fizz)))))))

;;; The broken white of the foam: noise, 0 to 1, whose middle contours are
;;; the lace that foam first gathers along (X).  The broad noise also makes
;;; a low billow: Y its height, ZW its analytic gradient, filtered to flat
;;; before it becomes subpixel.  Coverage has its own mean-coverage fade.
(define-shader-function foam-pattern (xz footprint)
  (let* ((broad (wave-noise (* xz 1.5) (uint 21)))
         ;; Fold the finer scales around the billows. Opposed
         ;; rotations keep the lace off the axes of the noise grid.
         (fold (+ xz (* 0.058 (swizzle broad :yz))))
         (turned (vec2 (dot fold (vec2 0.81 -0.59))
                       (dot fold (vec2 0.59 0.81))))
         (fine (wave-noise (* turned 4.1) (uint 22)))
         (froth (foam-froth (+ (* fold 10.1) (* (swizzle fine :yz) 0.27))
                             (uint 23)))
         (fizz (only-where (< footprint 0.035) 0.0
                (* (foam-froth (* turned 25.0) (uint 70))
                   (- 1.0 (smoothstep 0.012 0.035 footprint)))))
         (resolved (- 1.0 (smoothstep 0.25 0.6 (* 1.3 footprint)))))
    (vec4 (+ (* 0.37 (swizzle broad :x))
             (* 0.32 (swizzle fine :x))
             (* 0.31 (+ 0.5 froth)) (* 0.32 fizz))
          (+ 0.5 (* resolved (- (swizzle broad :x) 0.5)))
          (* (+ (swizzle broad :yz)
                (* 0.82 (vec2 (dot (swizzle fine :yz) (vec2 0.81 0.59))
                              (dot (swizzle fine :yz) (vec2 -0.59 0.81))))
                (* (vec2 -1.6 1.1) fizz)) (* 2.2 resolved)))))

;;; How much of a place foam covers, from how much the water there sheds
;;; (SOURCE) and the foam's noise: organic aerated froth along middle contours
;;; first, then blotches over its higher half that join into white water
;;; still holed and streaked with dark.  AGE is this flow copy's phase, not
;;; stored history: its holes open as it ages, and it resets at zero weight.
(define-shader-function foam-cover (source pattern age)
  (let* ((amount (* source (- 1.0 (* 0.3 age))))
         (lace (- 1.0 (abs (- (* 2.0 pattern) 1.0))))
         (laced (smoothstep (- 0.96 (* 0.42 amount)) (- 1.12 (* 0.40 amount))
                            lace))
         (threshold (- 0.80 (* 0.40 amount)))
         (blotched (* (smoothstep threshold (+ threshold 0.16) pattern)
                      (smoothstep 0.32 0.58 amount))))
    (* (smoothstep 0.002 0.11 source)
       (max laced blotched) (mix 0.51 0.94 amount))))

;;; White water drawn out along the current, at a heading of ANGLE radians.
;;; Turning the world's coordinates by an angle that varies from place to
;;; place would shear the pattern apart kilometres from the origin, so it is
;;; laid down at eight fixed headings around the half turn and the two
;;; either side of the current's blended.
(define-shader-function streak-at (xz bin)
  (let* ((angle (* bin 0.3926991))
         (c (cos angle))
         (s (sin angle))
         (along (+ (* c (swizzle xz :x)) (* s (swizzle xz :y))))
         (across (- (* c (swizzle xz :y)) (* s (swizzle xz :x))))
         (lane (+ (uint 51) (mod (uint bin) (uint 8)))))
    (+ (* 0.5 (swizzle (wave-noise (vec2 (* along 0.49) (* across 2.2)) lane)
                       :x))
       (* 0.3 (swizzle (wave-noise (vec2 (* along 1.37) (* across 5.5))
                                   (+ lane (uint 8)))
                       :x))
       (* 0.2 (swizzle (wave-noise (vec2 (* along 3.49) (* across 13.0))
                                   (+ lane (uint 16)))
                       :x)))))

;;; The heading of a direction in the plane, in radians: a polynomial
;;; arctangent, good to a few thousandths of a radian.
(define-shader-function heading-of (d)
  (let* ((ax (abs (swizzle d :x)))
         (ay (abs (swizzle d :y)))
         (a (/ (min ax ay) (max (max ax ay) 1e-6)))
         (q (* a a))
         (r (+ a (* a q (+ -0.327622764
                           (* q (+ 0.15931422 (* q -0.0464964749)))))))
         (octant (if (> ay ax) (- 1.5707963 r) r))
         (half (if (< (swizzle d :x) 0.0) (- 3.1415927 octant) octant)))
    (if (< (swizzle d :y) 0.0) (- 0.0 half) half)))

(define-shader-function streaks (xz angle)
  (let* ((bins (/ (- angle (* 3.1415927 (floor (/ angle 3.1415927))))
                 0.3926991))
         (first (floor bins)))
    (mix (streak-at xz first) (streak-at xz (+ first 1.0))
         (- bins first))))

;;; How broken the water is that descends DESCENT metres a second: a riffle
;;; from six centimetres, a cascade at half a metre.
(define-shader-function rapid (descent)
  (smoothstep 0.06 0.5 descent))

;;; How hard it churns: its rapids, and the plunge below a fall.
(define-shader-function churn (descent)
  (+ (* 0.85 (rapid descent)) (smoothstep 0.9 2.6 descent)))

;;; The same attenuation looking into the water or out from within it:
;;; red goes first, leaving peaty green; silt and aeration shorten the view.
(define-shader-function water-extinction (running rapids)
  (* (vec3 0.42 0.17 0.24) (+ (mix 1.0 1.7 running) (* 3.0 rapids))))

;;; Near the upstream face a short standing wave carries broken foam.
;;; Shorter ripples cross its lip. The wetting meniscus remains when
;;; the river slows. Return the slope and the source for the foam map.
(define-shader-function water-lip (obstacle gap facing running lively
                                  shore xz time footprint)
  (let* ((strength (swizzle obstacle :z)))
    (only-where (> strength 0.0) (vec3 0.0 0.0 0.0)
      (let* ((d (max 0.0 gap))
             (front (max 0.0 (- 0.0 facing)))
             (pressure (* front front lively))
             (grain (swizzle (wave-noise (+ (* xz 3.2)
                                            (* time (vec2 0.37 0.28)))
                                         (uint 93)) :x))
             (edge (+ 0.029 (* 0.069 grain) (* 0.14 pressure)))
             (lace (* (+ 0.038 (* shore 0.26) (* running 0.16)
                         (* lively 0.13) (* pressure 0.38))
                      (- 1.0 (smoothstep 0.0 edge d))))
             (resolved (- 1.0 (smoothstep 0.012 0.044 footprint)))
             (wet (* -0.31 (exp (* -58.0 d))))
             (bow (* pressure (sin (+ (* d 23.0) (* grain 1.7))) 0.12))
             (ripple (* (+ 0.009 (* 0.046 running) (* 0.035 shore))
                        (sin (+ (* d 47.0) (* time -6.9) (* 5.3 grain)))))
             (turn (+ wet (* (exp (* -6.8 d)) (+ bow ripple)))))
        (* strength (vec3 (* (swizzle obstacle :xy) turn resolved) lace))))))

;;; A block pierces the sheet. Wind scours one side and packs grains
;;; against the other. The top lip and the foot of the fracture have
;;; different outlines. Follow the refracted view into the ice for the
;;; latter, including where the submerged part of the block flares out.
;;; Return snow cover, the crushed rim, open seam and buried shadow.
(define-shader-abstraction ice-foot (relative gap obstacle wind shift xz
                                    grain chip footprint)
  `(let* ((power (swizzle ,obstacle :z)))
     (only-where (> power 0.0) (vec4 0.0 0.0 0.0 0.0)
       (let* ((away (swizzle ,obstacle :xy))
              (lee (smoothstep -0.58 0.76 (dot away ,wind)))
              (d (max 0.0 ,gap))
              (inside (contact-at (- ,relative
                                    (vec3 (swizzle ,shift :x) 0.126
                                          (swizzle ,shift :y)))))
              (under (swizzle inside :x))
              (buried (- 1.0 (smoothstep -0.021 0.15 under)))
              (scuff (swizzle (wave-noise (+ (* ,xz 8.7) ,chip)
                                           (uint 105)) :x))
              (eye (swizzle camera-position :xz))
              (resolved (- 1.0 (smoothstep 0.003 0.024 ,footprint)))
              (local (+ (swizzle ,relative :xz) (fract eye)))
              (fine (only-where (> resolved 0.0) (vec3 0.5 0.0 0.0)
                      (wave-noise-at (rime-grid local) (rime-grid (floor eye))
                                     (uint 106))))
              (lint (mix 0.5 (swizzle fine :x) resolved))
              (drift (swizzle (wave-noise (* ,xz 2.67) (uint 109)) :x))
              (grit (+ (* 0.12 ,grain) (* 0.29 scuff) (* 0.24 lint)
                       (* 0.35 drift)))
              (width (+ 0.025 (* 0.085 lee) (* 0.104 grit)))
              (packed (+ (* 0.29 lee) (* 0.66 grit)
                         (* 0.37 (- 1.0 (smoothstep 0.0 width d)))))
              (seam (+ 0.008 (* 0.039 grit)))
              (split (- d seam))
              (feather (max 0.003 (* 0.56 ,footprint)))
              (bare (- 1.0 (smoothstep 0.0 (+ 0.014 feather) (abs split))))
              (lip (- 1.0 (smoothstep 0.0 (+ 0.013 feather)
                                      (abs (- split 0.018)))))
              (crush (* (smoothstep 0.19 0.75 scuff) lip
                        (/ 0.013 (+ 0.013 feather))))
              (patch (* (smoothstep 0.66 0.80 packed)
                        (- 1.0 (smoothstep (* 0.58 width) width d))
                        (smoothstep 0.0 0.016 split)
                        (+ 0.33 (* 0.56 lint))))
              (crease (* bare (/ 0.014 (+ 0.014 feather))))
              (shade (+ (* 0.59 (exp (* -21.0 d))) (* 0.40 buried)
                        (* 0.28 patch resolved (swizzle fine :z)))))
         (* power (vec4 patch crush crease shade))))))

;;; Wet-cell protects dry hollows in the finer terrain. At a bank fine
;;; ground can dip under the sheet all the way to a cell edge. Carry
;;; the wet corners' bilinear weights to zero there, rather than chopping
;;; the water off in a straight line. The four tests are the same.
(define-shader-abstraction wet-support (grid size)
  `(let* ((site (floor ,grid))
          (local (fract ,grid))
          (a (if (sheet-wet heights water-levels site ,size) 1.0 0.0))
          (b (if (sheet-wet heights water-levels (+ site (vec2 1.0 0.0)) ,size)
                 1.0 0.0))
          (c (if (sheet-wet heights water-levels (+ site (vec2 0.0 1.0)) ,size)
                 1.0 0.0))
          (d (if (sheet-wet heights water-levels (+ site (vec2 1.0 1.0)) ,size)
                 1.0 0.0)))
     (mix (mix a b (swizzle local :x)) (mix c d (swizzle local :x))
          (swizzle local :y))))

;;; Intersect an oriented hull approximation with the local water plane.
;;; Estimate the level at the *rock*, so a sloping rapid does not cut a
;;; different section at every fragment downstream. The ellipse gradient
;;; gives the outward normal even for an oblique, flattened slab.
(define-shader-function rock-stream (point down grade time a b)
  (let* ((d (- (swizzle point :xz) (swizzle a :xy)))
         (dy (+ (- (swizzle point :y) (swizzle a :z)) (dot d grade)))
         (h (/ dy (max 0.05 (swizzle a :w))))
         (slice (sqrt (max 0.10 (- 1.0 (* 0.82 h h)))))
         (axis (swizzle b :xy))
         (perp (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
         (radii (max (vec2 0.04 0.04) (* slice (swizzle b :zw))))
         (q (/ (vec2 (dot axis d) (dot perp d)) radii))
         (ell (/ q radii))
         (g (+ (* axis (swizzle ell :x)) (* perp (swizzle ell :y))))
         (n (/ g (sqrt (max 0.00001 (dot g g)))))
         (inc (dot down n))
         (r2 (max 1.0 (dot q q)))
         ;; Match the CPU bin extent, going to zero before a bin can
         ;; drop this rock. Deep, drowned stones have no surface wake.
         (size (max (swizzle b :z) (swizzle b :w)))
         (band (min (* 5.0 size) (+ 4.0 size)))
         (fade (* (- 1.0 (smoothstep 0.76 1.08 (abs h)))
                  (- 1.0 (smoothstep (* 0.74 band) band (sqrt (dot d d))))))
         ;; Zero normal current at the skin. Accelerate past the two
         ;; shoulders, then recover with inverse square distance.
         (turn (/ (- (* 0.55 down) (* 1.55 inc n)) r2))
         (across (vec2 (- 0.0 (swizzle down :y)) (swizzle down :x)))
         (radius (max 0.16 (* size slice)))
         (along (/ (dot d down) radius))
         (crossing (/ (dot d across) radius))
         (eddy (sin (- (* 3.4 along) (* 4.3 time))))
         (lane (abs (- crossing (* 0.13 eddy))))
         (lee (* (smoothstep 0.26 0.95 along)
                 (- 1.0 (smoothstep 1.3 4.9 along))))
         (wake (* lee (- 1.0 (smoothstep 0.22 0.96 lane))))
         (bow (+ (* (- 1.0 (smoothstep 0.0 0.6 inc))
                    (- 1.0 (smoothstep 1.0 1.62 (sqrt r2))))
                 (* lee 0.60 (- 1.0 (smoothstep 0.0 0.46 (abs (- lane 0.8))))))))
    (* fade (vec4 (+ turn (* wake (- (* 0.17 eddy across) (* 0.31 down))))
                  bow wake))))

;;; One spatial lookup shared by foam, normals and motion vectors on
;;; all quality settings. Leave standing water and distant pixels alone.
(define-shader-abstraction river-obstruction (point flow dx dy time footprint running)
  `(let* ((header (buffer-element river-rocks (uint 0)))
          (side (swizzle header :x))
          (p (swizzle ,point :xz))
          (reach (swizzle header :w))
          (limit (swizzle header :z))
          (range (sqrt (dot ,point ,point)))
          (weight (* ,running (- 1.0 (smoothstep 0.10 0.36 ,footprint))
                     (- 1.0 (smoothstep (* 0.77 limit) (max 0.01 limit) range))))
          (on (and (> side 0.0) (and (< (dot p p) (* reach reach))
                                     (> weight 0.001))))
          (empty (vec4 0.0 0.0 0.0 0.0)))
     (only-where on empty
       (let* ((cell (+ (* p (swizzle header :y)) (* side (vec2 0.5 0.5))))
              (ix (clamp (floor (swizzle cell :x)) 0.0 (- side 1.0)))
              (iz (clamp (floor (swizzle cell :y)) 0.0 (- side 1.0)))
              (row (if on (uint (+ 1.0 ix (* iz side))) (uint 0)))
              (span (buffer-element river-rocks row))
              (plane (cross3 ,dx ,dy))
              (ny (swizzle plane :y))
              (grade (* (swizzle plane :xz) (/ ny (max 1.0e-20 (* ny ny)))))
              (sum
                (counted-fold (k (uint (swizzle span :y)) acc empty)
                  (let* ((j (+ (uint (swizzle span :x)) (* k (uint 2))))
                         (a (buffer-element river-rocks j))
                         (b (buffer-element river-rocks (+ j (uint 1))))
                         (effect (rock-stream ,point ,flow grade ,time a b)))
                    (vec4 (+ (swizzle acc :xy) (swizzle effect :xy))
                          (max (swizzle acc :zw) (swizzle effect :zw))))))
              (correction (swizzle sum :xy)))
         (* weight (vec4 (/ correction (sqrt (max 1.0 (dot correction correction))))
                         (swizzle sum :zw)))))))

;;; A bubble only follows the strongly deflected current while it
;;; passes the stone. Integrate the local perturbation over a short
;;; distance, preserving its instantaneous speed at peak visibility.
;;; Extrapolating it through a full 3.7 s cycle stretches a tiny eddy
;;; into a many-metre smear across the river.
(define-shader-function past-rock (base local speed dt)
  (let* ((d (* speed dt 1.65))
         (nearby (/ dt (sqrt (+ 1.0 (* d d))))))
    (+ (* base dt) (* local nearby))))

(define-overlay-fragment water-fragment
    (:stage :fragment
     :inputs ((world-rel :vec3 :location 0)
              (still-y :float :location 1)
              (swell :float :location 2)
              (here :vec4 :location 3)
              (rest :vec2 :location 4)
              (waves :float :location 5)
              (lag :vec3 :location 6)
              (front :bool :built-in :front-facing)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (river-rocks :storage-buffer :binding 7 :element :vec4)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (sea :uniform-block :binding 3 :members #.*sea*)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (horizon-a :texture-2d :binding 5)
                 (horizon-b :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (water-levels :texture-2d :binding 11)
                 (flow :texture-2d :binding 12)
                 (beneath :texture-2d :binding 13)
                 (beneath-depth :texture-2d :binding 14)
                 (shore-surf :texture-2d :binding 15)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (nearest-clamp :sampler :binding 2)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (time (swizzle camera-position :w))
         (world (+ eye world-rel))
         (xz (swizzle world :xz))
         (to-eye (* -1.0 world-rel))
         (distance (sqrt (dot to-eye to-eye)))
         (view (/ to-eye (max distance 0.001)))
         (light (swizzle sun-direction :xyz))
         ;; How many metres of water one pixel spans here, longer when the
         ;; view grazes the surface.
         (pixel (/ (* 2.0 (sqrt (dot (swizzle view-up :xyz)
                                     (swizzle view-up :xyz))))
                   (swizzle temporal :y)))
         (footprint (/ (* distance pixel)
                       (sqrt (max (abs (swizzle view :y)) 0.02))))
         ;; True water depth and sheet height at full terrain resolution, so
         ;; coarse-LOD shore triangles never paint ghost water or lapping
         ;; foam over dry hillsides or above a lower body of water.
         (cell (vec2 (swizzle scale :x) (swizzle scale :z)))
         (extent (swizzle size :xy))
         (rest-grid (/ rest cell))
         (true-ground (ground-height-between heights fine-heights rest-grid
                                             extent))
         (true-sheet (sheet-between water-levels rest-grid extent))
         (true-water-y (* (swizzle true-sheet :x) (swizzle scale :y)))
         (depth (- true-water-y (* true-ground (swizzle scale :y))))
         (above-sheet (- still-y true-water-y))
         ;; The current, and where it came from a few metres upstream.
         (uv (/ (+ (/ xz cell) (vec2 0.5 0.5)) extent))
         (moving (water-current uv extent))
         (stream (swizzle moving :xy))
         (speed (sqrt (dot stream stream)))
         (descent (max (- 0.0 (swizzle moving :z)) 0.0))
         (downstream (/ stream (max speed 0.001)))
         (drift (/ downstream (* cell extent)))
         (upstream-near
           (- 0.0 (swizzle (water-current (- uv (* drift 5.0)) extent) :z)))
         (upstream-far
           (- 0.0 (swizzle (water-current (- uv (* drift 13.0)) extent) :z)))
         ;; Water with any current to speak of is the river's: its ripples
         ;; are the current's, not the wind's, which would send them one
         ;; way across every pool whichever way the river ran.
         (running (smoothstep 0.02 0.12 speed))
         (lively (smoothstep 0.15 0.9 speed))
         (stream-flow (smoothstep 0.30 0.95 speed))
         ;; Geometric slope of the rendered water sheet itself: flat lakes and
         ;; sea have ~0 slope, rivers a gentle grade, while perched wet cells
         ;; draped over hillsides tilt noticeably and violate water's gravity.
         ;; Differentiate the interpolated camera-relative position. At
         ;; 70 km a world-space float skips whole pixels of horizontal
         ;; travel, so a perfectly flat lake grew pinholes of open water.
         (w-dx (derivative-x world-rel))
         (w-dy (derivative-y world-rel))
         (w-hx (sqrt (+ (* (swizzle w-dx :x) (swizzle w-dx :x))
                        (* (swizzle w-dx :z) (swizzle w-dx :z)))))
         (w-hy (sqrt (+ (* (swizzle w-dy :x) (swizzle w-dy :x))
                        (* (swizzle w-dy :z) (swizzle w-dy :z)))))
         (sheet-slope (max (/ (abs (swizzle w-dx :y)) (max w-hx 0.001))
                           (/ (abs (swizzle w-dy :y)) (max w-hy 0.001))))
         ;; Still lakes above the seasonal freeze line lock into solid
         ;; glacial lake ice (blankis) with pressure cracks and wind-blown
         ;; snow patches.  Gate strictly to truly level basins so steep alpine
         ;; seepage or snow-slope cells never render as tilted cyan aprons.
         (water-rise (/ (- (swizzle world :y) (swizzle relief :x))
                        (max 1.0 (swizzle relief :y))))
         (flat-basin (- 1.0 (smoothstep 0.018 0.055 sheet-slope)))
         ;; A continuous inlet opens the ice. A lone current on a flat
         ;; lake stays under it. Ease the footprint through the cell,
         ;; using the same field as WaterView::holds_ice. Use
         ;; the spare lane in the sparse current pages, only on cold water.
         (cold (max (smoothstep 0.598 0.62 water-rise)
                    (* (swizzle ambient :w)
                       (step 0.001 (- true-water-y (swizzle relief :x))))))
         (stir (only-where (and (> cold 0.0) (> (swizzle moving :w) 0.02))
                  0.0
                  (let* ((site (/ xz cell))
                         (part (fract site))
                         (blend (* part part (- (vec2 3.0 3.0) (* 2.0 part))))
                         (ice-uv (/ (+ (floor site) blend (vec2 0.5 0.5)) extent)))
                    (swizzle (water-current ice-uv extent) :w))))
         ;; A stationary fringe of fractured plates, confined to the
         ;; transition. Keep the centre of the edge at the skating limit.
         (splits
           (only-where (and (> stir 0.08) (< stir 0.22)) 0.0
             (let* ((mass (wave-noise (* xz 0.72) (uint 109)))
                    (chips (wave-noise (+ (* xz 3.8) (* 0.6 (swizzle mass :yz)))
                                       (uint 110))))
               (+ (* 0.066 (- (swizzle mass :x) 0.5))
                  (* 0.032 (- (swizzle chips :x) 0.5))))))
         (ice-margin (+ stir splits))
         (frozen (* cold
                    (- 1.0 (smoothstep 0.136 0.164 ice-margin))
                    flat-basin
                    (smoothstep 0.018 0.15 depth)))
         ;; The pace the eye is shown.  A pool creeps at centimetres a
         ;; second, which the ripples' short cycle would show as nothing at
         ;; all, so the pattern never drifts slower than a stroll; faster
         ;; water moves at its own pace.  The current already runs as the
         ;; root of the depth at each sample; between samples the last of
         ;; the shallows lags a little.
         ;; The shore field points down the travel-time gradient.
         ;; Carry the foam with the arriving water, then draw it back
         ;; more slowly, before the next breaker catches it.
         (coast (only-where (and (> swell 0.8) (< depth 8.0))
                    (vec4 0.0 0.0 0.0 0.0) (shore-field xz)))
         (coast-mask (sqrt (dot (swizzle coast :zw) (swizzle coast :zw))))
         (coast-gate (* coast-mask (smoothstep 0.8 0.97 swell)
                        (- 1.0 running)))
         (arrival (shore-time xz coast coast-mask))
         (coast-wave (shore-cycle arrival time))
         (runup (* (swizzle coast :zw) (- 1.0 running)
                   (smoothstep 0.8 0.97 swell)
                   (- 1.0 (smoothstep 0.8 3.2 depth))))
         (foot (contact-at world-rel))
         (gap-to-bank (swizzle foot :x))
         (obstacle (contact-edge foot w-dx w-dy (derivative-x gap-to-bank)
                                   (derivative-y gap-to-bank) footprint))
         (away (swizzle obstacle :xy))
         (incident (dot downstream away))
         (deflection (river-obstruction world-rel downstream w-dx w-dy
                                        time footprint lively))
         (pace (* (max speed 0.3) (mix 0.6 1.0 (smoothstep 0.02 0.25 depth))))
         (velocity (* (+ downstream (swizzle deflection :xy)) pace))
         ;; At close range the sculpted contact field can further
         ;; project the residual flow onto individual facets.
         (hold (* (swizzle obstacle :z) running
                  (exp (* -8.0 (max 0.0 gap-to-bank)))))
         (diversion (* hold (- (* 0.18 velocity)
                               (* 1.18 (dot velocity away) away))))
         (background (+ (* downstream pace)
                        (* runup (+ 0.22 (* 0.61 (swizzle coast-wave :x))))))
         (turned (+ (* pace (swizzle deflection :xy)) diversion))
         (current (+ background turned))
         ;; Any genuinely flowing stream descending a noticeable grade breaks
         ;; into directional riffles and aerated rapids rather than looking
         ;; like a tilted sheet of flat lake glass.
         (rapids (max (rapid descent)
                      (* running (smoothstep 0.035 0.16 sheet-slope))))
         ;; Flow mapping.  Each copy's cycle starts at a place's own time,
         ;; so no two reaches pulse together, and jumps to fresh noise when
         ;; it snaps back unseen.
         (cycle 1.15)
         (stagger (swizzle (wave-noise (* xz 0.06) (uint 31)) :x))
         (age (+ (/ time cycle) stagger))
         (phase-a (fract age))
         (phase-b (fract (+ age 0.5)))
         (weight-a (- 1.0 (abs (- (* 2.0 phase-a) 1.0))))
         (weight-b (- 1.0 weight-a))
         (contrast (/ 1.0 (sqrt (+ (* weight-a weight-a)
                                   (* weight-b weight-b)))))
         (at-a (+ (- xz (past-rock background turned speed (* cycle (- phase-a 0.5))))
                  (* (vec2 7.31 3.17) (floor age))))
         (at-b (+ (- xz (past-rock background turned speed (* cycle (- phase-b 0.5))))
                  (* (vec2 4.13 8.29) (floor (+ age 0.5)))))
         (flowing (only-where (> running 0.0) (vec3 0.0 0.0 0.0)
                    (ripple-weight
                      (+ (ripple-weight (river-ripples at-a rapids footprint)
                                         weight-a)
                         (ripple-weight (river-ripples at-b rapids footprint)
                                         weight-b))
                      contrast)))
         ;; Still water: the wind's ripples, two trains crossing.
         (wind (vec2 0.43 0.21))
         ;; Multi-octave rotated gusts break up the open sea into organic
         ;; wind-slicks and cat's-paws with zero world-XZ grid alignment.
         (g-p0 (vec2 (+ (* 0.80 (swizzle xz :x)) (* -0.60 (swizzle xz :y)))
                     (+ (* 0.60 (swizzle xz :x)) (* 0.80 (swizzle xz :y)))))
         (g-p1 (vec2 (+ (* 0.58 (swizzle xz :x)) (* 0.81 (swizzle xz :y)))
                     (+ (* -0.81 (swizzle xz :x)) (* 0.58 (swizzle xz :y)))))
         (g-p2 (vec2 (+ (* 0.94 (swizzle xz :x)) (* -0.34 (swizzle xz :y)))
                     (+ (* 0.34 (swizzle xz :x)) (* 0.94 (swizzle xz :y)))))
         (g-n0 (swizzle (wave-noise (- (* g-p0 0.0062)
                                       (* wind (* 0.003 time)))
                                    (uint 45)) :x))
         (g-n1 (swizzle (wave-noise (+ (* g-p1 0.0175)
                                       (* (vec2 0.002 -0.003) time))
                                    (uint 48)) :x))
         (g-n2 (swizzle (wave-noise (- (* g-p2 0.0430)
                                       (* wind (* 0.006 time)))
                                    (uint 49)) :x))
         (gust-fbm (+ (* 0.52 g-n0) (* 0.32 g-n1) (* 0.16 g-n2)))
         (gusts (mix 0.38 1.22 (smoothstep 0.28 0.76 gust-fbm)))
         ;; The short wind lines still glitter in the lee of the
         ;; longer waves. Retire their variance above a few cm.
         (catspaw
           (only-where (and (> swell 0.12) (< footprint 0.045))
               (vec3 0.0 0.0 0.0)
             (ripple-weight
               (ripple-octave (+ xz (* (vec2 -0.17 0.14) time))
                              14.7 0.67 -0.74 (uint 78) footprint)
               (* 0.29 swell (- 1.0 (smoothstep 0.025 0.045 footprint))))))
         (breeze
           (only-where (< running 1.0) (vec3 0.0 0.0 0.0)
             (+ catspaw (ripple-octave (- xz (* wind time)) 1.10 0.80 0.60
                               (uint 41) footprint)
                (ripple-weight
                  (ripple-octave (+ xz (* (vec2 0.17 -0.36) time))
                                 2.70 -0.40 0.92 (uint 42) footprint) 0.7)
                (ripple-weight
                  (ripple-octave (- xz (* wind (* 1.6 time))) 6.0
                                 0.20 0.98 (uint 43) footprint) 0.4))))
         ;; The sea's waves under them: their slope where the water at this
         ;; fragment rests, steepened toward the sharpened crests, and how
         ;; near a crest it lies, -1 in a trough to 1 on one.
         (shape (only-where (> swell 0.0) (vec4 0.0 0.0 0.0 0.0)
                  (sea-shape (assume-quantity rest
                                              :quantity :plan-displacement
                                              :unit :metre)
                             (assume-quantity footprint
                                              :quantity :distance
                                              :unit :metre))))
         (crest (representation
                 (interpret
                  (/ (assume-quantity (swizzle shape :w)
                                      :quantity :wave-amplitude :unit :metre)
                     (sea-height))
                  :unit :one)))
         ;; Broad non-periodic ocean swell normal at high-altitude / far
         ;; footprints to break up the regular crossed-grid interference of
         ;; the six periodic Gerstner trains and keep distant sun glints lively.
         (macro-swell
           (only-where (and (> swell 0.25) (> footprint 0.20)) (vec2 0.0 0.0)
             (let* ((sw-p0 (vec2 (+ (* 0.83 (swizzle xz :x))
                                    (* -0.56 (swizzle xz :y)))
                                 (+ (* 0.56 (swizzle xz :x))
                                    (* 0.83 (swizzle xz :y)))))
                    (sw-p1 (vec2 (+ (* 0.48 (swizzle xz :x))
                                    (* 0.88 (swizzle xz :y)))
                                 (+ (* -0.88 (swizzle xz :x))
                                    (* 0.48 (swizzle xz :y)))))
                    (sw-a (swizzle (wave-noise (- (* sw-p0 0.024)
                                                  (* wind (* 0.14 time)))
                                               (uint 46)) :yz))
                    (sw-b (swizzle (wave-noise (+ (* sw-p1 0.068)
                                                  (* (vec2 0.11 -0.19) time))
                                               (uint 47)) :yz))
                    (sw-vis (* (smoothstep 0.20 1.4 footprint)
                               (- 1.0 (smoothstep 12.0 42.0 footprint))
                               swell)))
               (* (+ (* sw-a 0.036) (* sw-b 0.028)) sw-vis))))
         (heave (+ (/ (* (swizzle shape :xy) waves)
                      (max (- 1.0 (* (swizzle shape :z) waves)) 0.3))
                   macro-swell))
         ;; Down a cascade the sheet itself slopes: central differences at
         ;; the cell's corners, bilinear between them so the slope turns
         ;; smoothly from cell to cell.
         (grid (/ xz cell))
         (tilt
           (only-where (> descent 0.15) (vec2 0.0 0.0)
             (let* ((corner (floor grid))
                    (within (fract grid))
                    (rise (mix (mix (sheet-rise water-levels corner extent)
                                    (sheet-rise water-levels
                                                (+ corner (vec2 1.0 0.0))
                                                extent)
                                    (swizzle within :x))
                               (mix (sheet-rise water-levels
                                                (+ corner (vec2 0.0 1.0))
                                                extent)
                                    (sheet-rise water-levels
                                                (+ corner (vec2 1.0 1.0))
                                                extent)
                                    (swizzle within :x))
                               (swizzle within :y)))
                    (gradient (/ (* rise (swizzle scale :y)) (* 2.0 cell)))
                    (steepness (sqrt (dot gradient gradient))))
               (* gradient (/ (min steepness 1.5)
                              (max steepness 0.0001))))))
         ;; A gentle breeze ripples even calm river pools so autumn canopy
         ;; reflections shimmer in horizontal golden streaks; fast reaches
         ;; grow livelier before they break.
         ;; A protected bay carries fine wavelets with long quiet
         ;; stretches between them. The sea retains its full wind.
         (inland (* (- 1.0 (smoothstep 0.16 0.70 swell)) (- 1.0 running)))
         ;; A fringe of shelter in the shallows. Small ripples survive
         ;; in the wind lanes, leaving quieter mirrors in between.
         (calm (* inland (mix 1.0 0.48 (smoothstep 0.65 4.5 depth))
                          (mix 1.0 0.83 (smoothstep 0.65 0.92 gusts))))
         (lee (only-where (> calm 0.001) (vec3 0.0 0.0 0.0)
                (sheltered-ripples xz time footprint)))
         (still (+ (ripple-weight breeze (- 1.0 (* 0.76 inland)))
                   (ripple-weight lee (* 0.75 inland))))
         (wind-strength (* (+ 0.015 (* 0.038 gusts) (* 0.079 swell))
                           (- 1.0 (* 0.87 calm))))
         (flow-strength (+ (mix 0.072 0.165 lively) (* 0.30 rapids)))
         (ripples (+ (ripple-weight still (* wind-strength
                                             (- 1.0 (* 0.65 running))))
                     (ripple-weight flowing (* flow-strength running))))
         ;; Long fronts follow the depth-timed coast, not one wind bearing
         ;; through every bay. This is a small normal ripple and a foam
         ;; source, never a second displacement/buoyancy model.
         ;; A trough in the swell opens the same gap in the
         ;; reflected sky as in the band of white water.
         (lift (smoothstep -0.10 0.44
                 (+ crest (* 0.41 (- stagger 0.5)))))
         (roll (+ 1.0 (* 0.74 (swizzle coast-wave :x))))
         (coast-slope (* (swizzle coast :zw)
                         (* 0.135 roll (+ 0.27 (* 0.73 lift))
                            (smoothstep 0.8 0.97 swell)
                            (- 1.0 running)
                            (- 1.0 (smoothstep 1.5 8.0 depth))
                            (sin (* 1.208305 (+ time arrival))))))
         ;; A frozen sheet stays still, even in strong wind. A slight
         ;; buckle breaks the reflection at the edges of the plates.
         (ice-tilt (only-where (> frozen 0.005) (vec2 0.0 0.0)
                     (* (swizzle (wave-noise (* xz 0.55) (uint 59)) :yz)
                        0.005 (- 1.0 (smoothstep 0.15 0.75 footprint)))))
         (lip (water-lip obstacle gap-to-bank incident running lively
                         coast-gate xz time footprint))
         (chop (+ (swizzle ripples :xy) coast-slope))
         (across (* 0.74 hold (dot away chop) away))
         (slope (mix (+ (- chop across) (swizzle lip :xy)) ice-tilt frozen))
         (n (normalize (vec3 (* -1.0 (+ (swizzle slope :x) (swizzle tilt :x)
                                        (swizzle heave :x)))
                             1.0
                             (* -1.0 (+ (swizzle slope :y)
                                        (swizzle tilt :y)
                                        (swizzle heave :y))))))
         ;; A locally linear normal has this variance over a square pixel.
         ;; Take derivatives here, after the conditional ripple/tilt work
         ;; has rejoined, never inside a divergent flow or reflection loop.
         (normal-dx (derivative-x n))
         (normal-dy (derivative-y n))
         (support (wet-support rest-grid extent))
         (sheet-limit (mix 0.28 1.6 running)))
    ;; The derivatives above need the entire quad. After them a dry
    ;; bank, perched sheet or distant back face can retire before the
    ;; shadow, reflection and refraction searches.
    (when (or (< depth 0.004) (> above-sheet sheet-limit)
              (<= support 0.0)
              (and (not front)
                   (or (> (- (swizzle eye :y) (swizzle world :y)) 2.0)
                       (> distance 120.0))))
      (discard))
    (let*
        ((normal-variance (* 0.0833333 (+ (dot normal-dx normal-dx)
                                         (dot normal-dy normal-dy))))
         ;; Convert isotropic XZ slope variance to angular normal variance;
         ;; a tilted cascade turns less for the same added ripple slope.
         (up2 (* (swizzle n :y) (swizzle n :y)))
         (ripple-variance (* (swizzle ripples :z) 0.5 up2 (+ 1.0 up2)))
         ;; The sun's shadow and mountain horizons fall across water alike.
         (gi-uv (* xz (swizzle world-gi :xy)))
         (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z) 0.0))
         (canopy-here (* (sample-level closure linear-repeat gi-uv 0.0)
                         (swizzle world-gi :w)))
         (closure-here (swizzle canopy-here :z))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (sky-open (world-sky-open gi-sample closure-here
                                   (swizzle world-gi :z)
                                   (swizzle world-gi :w) overcast 0.0))
         (lit (* (sun-lit-once shadow-map shadow-compare world 1.0) h-lit))
         (visibility (mix 0.08 1.0 lit))
         (sun-light (* (swizzle sun-diffuse :xyz) visibility))
         (sky-light (* (swizzle ambient :xyz) (mix 0.35 1.0 sky-open)))
         ;; Ripples too fine to resolve still roughen the water: at a
         ;; grazing angle their facets turn toward the eye, so gusts darken
         ;; a distant lake between its bright slicks.
         (roughness (mix wind-strength flow-strength running))
         (unresolved (* (smoothstep 0.1 0.9 footprint)
                        (clamp (* roughness 7.0) 0.0 1.0)))
         ;; This fragment's place on the copied scene, and its depth there
         ;; (reversed: the nearer, the larger).
         (screen (/ (swizzle fragment :xy) (swizzle temporal :xy)))
         (surface-z (/ (swizzle here :z) (swizzle here :w)))
         (facing (mix (max (dot n view) 0.0)
                      (max (dot n view) 0.28) unresolved))
         (fresnel (+ 0.02 (* 0.98 (expt (max (- 1.0 facing) 0.0) 5.0))))
         (reflected (- (* 2.0 (if front facing (dot n view)) n) view))
         ;; Under the sheet the reflected ray goes back into the water.
         ;; Reuse the guarded scene march for nearby submerged banks; the
         ;; skyward clamp belongs only to the surface seen from above.
         (mirrored (normalize
                     (if front
                         (vec3 (swizzle reflected :x)
                               (max (swizzle reflected :y) 0.002)
                               (swizzle reflected :z))
                         reflected)))
         ;; Off screen, the sky above the terrain horizon, and surrounding
         ;; mountains, shore tree lines, or stream banks below it.
         (sky (water-sky mirrored (swizzle sky-sun :xyz)
                         (swizzle fog-color :xyz)
                         (swizzle sun-direction :w) (swizzle relief :w)))
         (ref-horizon (* (horizon-at ha hb mirrored) (swizzle world-gi :z)))
         (ref-xz (vec2 (swizzle mirrored :x) (swizzle mirrored :z)))
         (ref-hl (max (sqrt (dot ref-xz ref-xz)) 0.0001))
         (ref-dir (/ ref-xz ref-hl))
         (tc-near (* (sample-level closure linear-repeat
                                   (+ gi-uv (* ref-dir 28.0
                                               (swizzle world-gi :xy)))
                                   0.0)
                     (swizzle world-gi :w)))
         (tc-far (* (sample-level closure linear-repeat
                                  (+ gi-uv (* ref-dir 85.0
                                              (swizzle world-gi :xy)))
                                  0.0)
                    (swizzle world-gi :w)))
         (th-near (* (swizzle tc-near :y) 48.0))
         (th-far (* (swizzle tc-far :y) 48.0))
         (ts-near (* (/ th-near (sqrt (+ (* th-near th-near) 784.0)))
                     (swizzle tc-near :z)))
         (ts-far (* (/ th-far (sqrt (+ (* th-far th-far) 7225.0)))
                    (swizzle tc-far :z)))
         (tree-sin (max ts-near ts-far))
         (tree-warmth (if (>= ts-near ts-far) (swizzle tc-near :w)
                          (swizzle tc-far :w)))
         (tree-horizon (min (+ ref-horizon tree-sin) 0.98))
         (hill-hit (* (- 1.0 (smoothstep (- ref-horizon 0.03)
                                         (+ ref-horizon 0.04)
                                         (swizzle mirrored :y)))
                      (smoothstep 0.015 0.06 ref-horizon)))
         (tree-hit (* (- 1.0 (smoothstep (- tree-horizon 0.04)
                                         (+ tree-horizon 0.05)
                                         (swizzle mirrored :y)))
                      (smoothstep 0.04 0.18 tree-sin)))
         (hill-facing (clamp (+ 0.35 (* -0.65 (dot ref-dir
                                                   (vec2 (swizzle light :x)
                                                         (swizzle light :z)))))
                             0.0 1.0))
         (hill-albedo (mix (srgb (vec3 0.14 0.19 0.11))
                           (srgb (vec3 0.26 0.29 0.22))
                           (smoothstep 0.08 0.35 ref-horizon)))
         (tree-albedo (mix (srgb (vec3 0.10 0.19 0.09))
                           (srgb (vec3 0.56 0.38 0.11))
                           tree-warmth))
         (hill-radiance (* (mix hill-albedo
                                 (srgb (vec3 0.68 0.76 0.85)) frozen)
                           (+ sky-light
                              (* (swizzle sun-diffuse :xyz) hill-facing
                                 (max (swizzle light :y) 0.0) 0.55))))
         (tree-radiance (* tree-albedo
                           (+ sky-light
                              (* (swizzle sun-diffuse :xyz) hill-facing
                                 (smoothstep -0.02 0.25 (swizzle light :y))
                                 0.65))))
         (bank (* (srgb (vec3 0.13 0.17 0.09))
                  (+ sky-light (* sun-light
                                  (* 0.6 (max (swizzle light :y) 0.0))))))
         (banked (max (* (- 1.0 (smoothstep 0.0 (mix 0.06 0.25 running)
                                            (swizzle mirrored :y)))
                         (mix 0.22 0.60 running))
                      (* 0.70 closure-here
                         (- 1.0 (smoothstep 0.0 0.45 (swizzle mirrored :y))))))
         ;; A duller sky in sheltered water and a soft, hazy band
         ;; as the wind ripples disappear into the distant sea.
         (soft-sky (mix sky (* (swizzle fog-color :xyz) 1.08)
                        (* (- 1.0 frozen)
                           (max (* 0.28 calm) (* 0.39 swell
                                (smoothstep 0.1 2.0 footprint))))))
         (beyond (mix (mix (mix soft-sky hill-radiance hill-hit)
                           tree-radiance tree-hit)
                      bank (* banked (- 1.0 frozen))))
         ;; On screen: march the mirrored ray out in strides that double,
         ;; from a stride as fine as the water's distance allows out past
         ;; three kilometres, until it passes behind the scene,
         ;; then halve the last stride down onto the surface it met.
         ;; Looking steeply down the water reflects too little to be worth
         ;; the march.
         ;; Ice reflects appreciably even when looking down into it.
         (worth (max (smoothstep 0.035 0.06 fresnel)
                     (* (smoothstep 0.1 0.9 frozen)
                        (- 1.0 (smoothstep 0.67 0.92 facing)))))
         ;; In the first few metres, a doubling stride skips the skater's
         ;; boots and leaves holes between the legs and their reflection.
         ;; Use short strides on the nearby mirror and let them grow
         ;; geometrically again beyond the skater.
         (close-ice (and (> frozen 0.5) (< distance 9.0)))
         ;; A 40–80 cm first stride misses a pebble and even the
         ;; underside of a leaning block. Start up to four octaves
         ;; earlier at the waterline. Keep the distant probes unchanged.
         (local-steps
           (if (and (< gap-to-bank 0.52) (> (swizzle foot :w) 0.0))
               (if (< gap-to-bank 0.12)
                   (if (< gap-to-bank 0.055) (uint 4) (uint 3))
                   (if (< gap-to-bank 0.26) (uint 2) (uint 1)))
               (uint 0)))
         ;; A near lake can mirror a trunk only a few pixels wide.
         ;; Staggering adjacent probes by a whole octave interleaves
         ;; hits on the trunk and the sky in a fixed screen pattern.
         ;; Step by half octaves through the first hundred metres of
         ;; that mirror and reduce the phase difference there. Keep
         ;; the probes at the waterline and the far end of the walk.
         (mirror (* inland (- 1.0 frozen)
                    (- 1.0 (smoothstep 35.0 85.0 distance))))
         (extra (uint (+ 0.999 (* 8.0 mirror))))
         (dither (mix (interleaved-noise (swizzle fragment :xy)) 0.5
                      (* 0.88 mirror)))
         (scene-uv-scale (swizzle scene-extent :xy))
         (scene-uv-max (- (vec2 1.0 1.0) (/ (vec2 0.5 0.5) (swizzle temporal :xy))))
         (march
           (counted-fold (i (if (> worth 0.0)
                                (if close-ice (uint 20)
                                    (+ (uint 14) local-steps extra))
                                (uint 0))
                          state (vec3 0.0 0.0 0.0)
                          :until (> (swizzle state :z) 0.5))
             (let* ((step-no (+ (float i) dither))
                    (octave (- step-no (float local-steps)))
                    (refine (* mirror (clamp (* 0.5 octave) 0.0 8.0)))
                    (reach (if close-ice
                               (if (< step-no 10.0)
                                   (* (+ 0.075 (* 0.023 step-no)) (+ step-no 0.65))
                                   (* 3.25 (expt 2.0 (- step-no 10.0))))
                               (* (max 0.4 (* 0.012 distance))
                                  (expt 2.0 (- octave refine)))))
                    (c (* view-proj
                          (vec4 (+ world-rel (* mirrored reach)) 1.0)))
                    (w (max (swizzle c :w) 0.0001))
                    (at (scene-uv c (swizzle temporal :zw)))
                    (off (or (<= (swizzle c :w) 0.0)
                             (> (max (abs (- (swizzle at :x) 0.5))
                                     (abs (- (swizzle at :y) 0.5)))
                                0.5)))
                    (ray-z (/ (swizzle c :z) w))
                    (scene-z (swizzle (sample-level beneath-depth nearest-clamp
                                                    (* (clamp at (vec2 0.0 0.0)
                                                              scene-uv-max)
                                                       scene-uv-scale)
                                                    0.0)
                                      :x))
                    (gap (* w (- 1.0 (/ ray-z (max scene-z 1e-7)))))
                    (hit (and (> scene-z ray-z)
                              (< gap (max (* 0.6 reach) 0.3)))))
               (if off
                   (vec3 (swizzle state :x) reach 2.0)
                   (if hit
                       (vec3 (swizzle state :x) reach 1.0)
                       (vec3 reach reach 0.0))))))
         (found (if (and (> (swizzle march :z) 0.5)
                         (< (swizzle march :z) 1.5))
                    1.0 0.0))
         (bracket
           (counted-fold (j (if (> found 0.0) (uint 5) (uint 0))
                          span (swizzle march :xy))
             (let* ((middle (* 0.5 (+ (swizzle span :x) (swizzle span :y))))
                    (c (* view-proj
                          (vec4 (+ world-rel (* mirrored middle)) 1.0)))
                    (at (scene-uv c (swizzle temporal :zw)))
                    (ray-z (/ (swizzle c :z) (max (swizzle c :w) 0.0001)))
                    (scene-z (swizzle (sample-level beneath-depth nearest-clamp
                                                    (* (clamp at (vec2 0.0 0.0)
                                                              scene-uv-max)
                                                       scene-uv-scale)
                                                    0.0)
                                      :x)))
               (if (> scene-z ray-z)
                   (vec2 (swizzle span :x) middle)
                   (vec2 middle (swizzle span :y))))))
         (end-ray (* view-proj
                     (vec4 (+ world-rel (* mirrored (swizzle bracket :y))) 1.0)))
         (met (scene-uv end-ray (swizzle temporal :zw)))
         ;; At the silhouette a ray may first cross behind a boot or an
         ;; arm long after it left the skater. Thin those streaks out.
         (confidence
           (only-where (and close-ice (> found 0.0)) 1.0
             (let* ((d (swizzle (sample-level beneath-depth nearest-clamp
                                (* (clamp met (vec2 0.0 0.0) scene-uv-max)
                                   scene-uv-scale) 0.0) :x))
                    (gap (- (swizzle end-ray :w)
                            (/ (swizzle end-ray :z) (max 1e-7 d))))
                    (size (max 0.15 (* 0.28 (swizzle bracket :y)))))
               (- 1.0 (smoothstep size (* 2.0 size) gap)))))
         (border (min (min (swizzle met :x) (- 1.0 (swizzle met :x)))
                      (min (swizzle met :y) (- 1.0 (swizzle met :y)))))
         (trust (* found worth confidence (smoothstep 0.0 0.07 border)))
         (seen (swizzle (sample-level beneath linear-clamp
                                      (* (clamp met (vec2 0.0 0.0) scene-uv-max)
                                         scene-uv-scale)
                                      0.0)
                        :xyz))
         ;; Keep the screen sample where it has both colour and
         ;; depth. A stone outside the picture may still cover the sky.
         (trace (and front (> (swizzle foot :z) 0.0) (< distance 14.0)
                     (< trust 0.999) (> worth 0.0)))
         (bank-ray (only-where trace (vec4 beyond 2.32)
                     (mirror-bank world-rel mirrored sky-light sun-light
                                  light frozen beyond)))
         (smooth-edge (* worth (- 1.0 (smoothstep 10.0 14.0 distance))
                         (- 1.0 (smoothstep 1.62 2.32 (swizzle bank-ray :w)))))
         ;; A ray can also skip a thin part of an on-screen silhouette.
         ;; If the face projects to matching opaque depth, recover the
         ;; actual minerals, moss and lighting of that point. A nearer
         ;; occluder or the sky cannot lend it their colour.
         (face
           (only-where (> smooth-edge 0.0) (swizzle bank-ray :xyz)
             (let* ((hit (+ world-rel (* mirrored (swizzle bank-ray :w))))
                    (c (* view-proj (vec4 hit 1.0)))
                    (uv0 (scene-uv c (swizzle temporal :zw)))
                    (uv (* (clamp uv0 (vec2 0.0 0.0) scene-uv-max)
                           scene-uv-scale))
                    (extent (abs (- uv0 (vec2 0.5 0.5))))
                    (edge (max (swizzle extent :x) (swizzle extent :y)))
                    (z (swizzle (sample-level beneath-depth nearest-clamp
                                               uv 0.0) :x))
                    (gap (abs (- (swizzle c :w)
                                 (/ (swizzle c :z) (max z 1e-7)))))
                    (w (* (step 0.0 (swizzle c :w))
                          (- 1.0 (smoothstep 0.025 0.11 gap))
                          (- 1.0 (smoothstep 0.464 0.496 edge))))
                    (color (sample-level beneath linear-clamp uv 0.0)))
               (mix (swizzle bank-ray :xyz) (swizzle color :xyz) w))))
         (behind (mix beyond face smooth-edge))
         (reflection (mix behind seen trust))
         ;; Through the water: the bed a little displaced by the ripples
         ;; (unless that would show something standing in front of the
         ;; water), and the distance the view travels down to it, from the
         ;; ratio of the two depths along one ray.
         (bend (* slope (* 0.05 (min depth 1.5)) (/ 8.0 (+ distance 8.0))))
         (bent (+ screen bend))
         (bent-z (swizzle (sample-level beneath-depth nearest-clamp
                                        (* (clamp bent (vec2 0.0 0.0)
                                                  scene-uv-max)
                                           scene-uv-scale)
                                        0.0)
                          :x))
         (under (if (< bent-z surface-z) bent screen))
         (under-tex (* (clamp under (vec2 0.0 0.0) scene-uv-max)
                       scene-uv-scale))
         (bed-z (swizzle (sample-level beneath-depth nearest-clamp under-tex
                                       0.0)
                         :x))
         (ground (swizzle (sample-level beneath linear-clamp under-tex 0.0)
                          :xyz))
         (below (clamp (* distance (- (/ surface-z (max bed-z 1e-7)) 1.0))
                       0.0 80.0))
         ;; Whatever the ground above water grows, under it lies warm wet silt
         ;; and river stones visible softly through shallow clear margins.
         (grey (dot ground (vec3 0.2126 0.7152 0.0722)))
         (bed (* (mix (vec3 grey grey grey) ground 0.42)
                 (srgb (vec3 0.84 0.75 0.59))))
         ;; Light reaches the bed down through the water before it rises
         ;; back along the view.  Clear water takes red first and blue
         ;; after, leaving a peaty green; a river's silt and most of all
         ;; white water take more.
         (sunk (* below (abs (swizzle view :y))))
         (path (+ below (/ sunk (max (swizzle light :y) 0.3))))
         (extinction (water-extinction running rapids))
         (through (exp (* extinction (- 0.0 below))))
         (lit-through (exp (* extinction (- 0.0 path))))
         (tint (mix (srgb (vec3 0.05 0.10 0.075))
                    (srgb (vec3 0.13 0.135 0.086)) (max running inland)))
         (body (* (mix tint (srgb (vec3 0.30 0.36 0.34)) (* 0.6 rapids))
                  (+ sky-light (* sun-light (max (swizzle light :y) 0.0)))))
         (scattered (* body (- (vec3 1.0 1.0 1.0) through)))
         ;; For the power lobe cos(theta)^P, small-angle total variance is
         ;; 2/P.  Add both the resolved pixel's normal spread and the slopes
         ;; retired by filtering, plus a coarse-footprint floor so distant
         ;; inland water facets never explode into alternating black/white
         ;; mirror triangles.
         (half-way (normalize (+ light view)))
         (far-calm (smoothstep 0.6 6.0 footprint))
         (base-shine (mix (mix 560.0 130.0 far-calm)
                          150.0 (max rapids (* 0.5 swell))))
         (facet-floor (* 0.008 far-calm (- 1.0 swell)))
         (shine (/ 2.0 (+ (/ 2.0 base-shine)
                          (min (+ normal-variance ripple-variance facet-floor)
                               0.14))))
         (glint-fresnel (+ 0.02 (* 0.98 (expt (max (- 1.0 (max (dot half-way
                                                               view)
                                                          0.0))
                                                   0.0)
                                              5.0))))
         (glint (* sun-light glint-fresnel
                   (* (/ (+ shine 8.0) 25.0)
                      (expt (max (dot n half-way) 0.0) shine))
                   (smoothstep 0.0 0.1 (swizzle light :y))))
         (surface-light (+ (* fresnel reflection)
                           (* (- 1.0 fresnel) scattered)
                           glint))
         ;; Foam: the rapids' churn, and what it shed upstream drifting on;
         ;; a fringe where a current runs over the shallows; where still
         ;; water laps a shore, on the sea as each crest comes in; the
         ;; sea's crests breaking as they run into the shallows; and the odd
         ;; whitecap out on the open sea.
         ;; Weight upstream rapid foam by running current so foam fades
         ;; organically when a river enters a calm lake instead of snapping
         ;; off along a sharp flow-grid cell boundary.
         (trail (* running
                   (max (* 0.75 (churn upstream-near))
                        (* 0.45 (churn upstream-far)))))
         (fringe (* (- 1.0 (smoothstep 0.01 0.07 depth))
                    (smoothstep 0.25 0.7 speed) 0.3))
         (open-sea (* swell swell))
         (shore-crest (mix crest (swizzle coast-wave :x) coast-gate))
         (reach (+ 0.07 (* 0.06 (mix (sin (+ (* time 1.1) (* 9.0 stagger)))
                                     shore-crest open-sea))
                   (* 0.12 open-sea (max shore-crest 0.0))))
         ;; The true bed is triangulated. At grazing angles a tiny
         ;; difference from the analytic depth moves a waterline by
         ;; metres. Let the moving fringe follow the actual contact.
         (wash-depth (min depth (* below (max 0.08 (abs (swizzle view :y))))))
         (rim (- 1.0 (smoothstep 0.0 0.16 wash-depth)))
         (shore-grain (only-where (and (or (> rim 0.0) (< support 0.15))
                                        (< footprint 0.2))
                         0.5
                        (swizzle (wave-noise (* xz 2.1) (uint 73)) :x)))
         (lacy-edge (* 0.025 rim (- 1.0 frozen) (- 1.0 shore-grain)))
         (lap (* (- 1.0 (smoothstep 0.008 (max 0.02 reach)
                                    (+ wash-depth lacy-edge))) (- 1.0 running)
                 (+ 0.23 (* 0.48 swell))))
         ;; The travel field supplies a front, the physical swell
         ;; supplies the water to break. Only a section lifting
         ;; into a crest can throw a thick white lip.
         (breaker (mix 1.0 (+ 0.19 (* 0.81 lift)) coast-gate))
         (surf (* open-sea (- 1.0 running) breaker
                  (- 1.0 (smoothstep 0.4 3.0 depth))
                  (+ (* 0.63 (smoothstep 0.51 0.98 shore-crest))
                     (* 0.16 coast-gate (swizzle coast-wave :y)))))
         (whitecap (* open-sea (smoothstep 0.6 0.95 crest) 0.35))
         (post (swizzle lip :z))
         (aerated (clamp (max (max (max (churn descent) trail)
                                    (max fringe (max post lap)))
                               (max surf whitecap))
                          0.0 0.82))
         (source (* (- 1.0 frozen)
                    (min 0.96 (+ (* aerated (- 1.0 (* 0.84 (swizzle deflection :w))))
                                 (* 0.5 (swizzle deflection :z))))))
         ;; Fast water draws its foam out into streaks along the current.
         (heading (heading-of current))
         ;; A steep run tumbles. Keep holes in the froth even at full
         ;; speed, and bend each streak around the billow that carries it.
         (drawn (* (smoothstep 0.8 2.4 speed) (mix 0.95 0.53 rapids)))
         (crisp (- 1.0 (smoothstep 0.3 1.2 footprint)))
         ;; Erode each flow copy before blending coverage, so its lace
         ;; opens rather than merely dimming.  Keep the billow belonging to
         ;; the covered part; an uncovered copy must not shade its creases.
         (foam-detail
           (only-where (and (> source 0.002) (> crisp 0.0))
               (vec4 0.0 0.5 0.0 0.0)
             (let* ((a (foam-pattern at-a footprint))
                    (b (foam-pattern at-b footprint))
                    (p-a (+ at-a (* 0.045 (swizzle a :zw))))
                    (p-b (+ at-b (* 0.045 (swizzle b :zw))))
                    (pattern-a (mix (swizzle a :x) (streaks p-a heading) drawn))
                    (pattern-b (mix (swizzle b :x) (streaks p-b heading) drawn))
                    (cover-a (* weight-a
                                (foam-cover source pattern-a phase-a)))
                    (cover-b (* weight-b
                                (foam-cover source pattern-b phase-b)))
                    (covered (+ cover-a cover-b))
                    (form (/ (+ (* cover-a (swizzle a :yzw))
                                (* cover-b (swizzle b :yzw)))
                             (max covered 0.0001))))
               (vec4 covered form))))
         ;; Any current carries specks of foam and bubbles, gathered into
         ;; drifting rafts, which show which way it runs.  Specks keep a
         ;; longer cycle than the ripples, so each drifts metres before it
         ;; fades.
         (specks
           (only-where (and (> running 0.0) (> crisp 0.0)) 0.0
             (let* ((speck-age (+ (/ time 3.7) stagger))
                    (speck-phase-a (fract speck-age))
                    (speck-phase-b (fract (+ speck-age 0.5)))
                    (speck-weight-a (- 1.0 (abs (- (* 2.0 speck-phase-a)
                                                   1.0))))
                    ;; At 70 km one float step is wider than a bubble.
                    (base (even-metres (swizzle eye :xz)))
                    (local (+ (swizzle world-rel :xz)
                              (- (swizzle eye :xz) base)))
                    (speck-a (foam-raft base
                                (- local (past-rock background turned speed
                                           (* 3.7 (- speck-phase-a 0.5))))
                                (* (vec2 5.17 2.93) (floor speck-age))
                                footprint))
                    (speck-b (foam-raft base
                                (- local (past-rock background turned speed
                                           (* 3.7 (- speck-phase-b 0.5))))
                                (* (vec2 3.71 6.43) (floor (+ speck-age 0.5)))
                                footprint)))
               (* (+ (* speck-weight-a speck-a)
                     (* (- 1.0 speck-weight-a) speck-b))
                  0.78 running crisp))))
         ;; Coverage says where the bubbles are; optical thickness says
         ;; how much water still shows through them.  The two phase ages
         ;; average to 1/2 under their weights, leaving 0.85 of the source.
         ;; Unresolved lace becomes its mean, never a solid white contour.
         (foam-coverage (max (mix (* 0.51 source)
                                  (swizzle foam-detail :x) crisp) specks))
         (foam-amount (max (* 0.85 source) (* 0.5 specks)))
         (foam-dense (smoothstep 0.18 0.60 foam-amount))
         (billow (mix 0.5 (swizzle foam-detail :y) crisp))
         (foam-thickness (* (+ 0.35 (* 7.0 foam-amount foam-amount))
                             (mix 0.85 1.15 billow)))
         (foam (* foam-coverage (- 1.0 (exp (- 0.0 foam-thickness)))))
         ;; A few centimetres of relief, only on thick foam, and a little
         ;; shade in the hollows.  Its analytic gradient remains legal
         ;; inside the flow branch and dies away with the footprint.
         (foam-slope (* (swizzle foam-detail :zw) 0.10 foam-dense crisp))
         (foam-normal (normalize (- n (vec3 (swizzle foam-slope :x) 0.0
                                            (swizzle foam-slope :y)))))
         (foam-crease (- 1.0 (* 0.14 foam-dense crisp
                                (- 1.0 (smoothstep 0.2 0.65 billow)))))
         ;; Thin lace takes the water's green/peat tint and transmits the
         ;; shaded water beneath; dense whitewater is diffuse, not emissive.
         (foam-albedo (* (srgb (vec3 0.86 0.89 0.88))
                         (mix (mix (vec3 0.62 0.82 0.75)
                                    (vec3 0.72 0.80 0.60) running)
                              (vec3 1.0 1.0 1.0) foam-dense)))
         (foam-color (* foam-albedo foam-crease
                        (+ (* sky-light 1.1)
                           (* sun-light (max (+ (* 0.6 (swizzle light :y))
                                                (* 0.4 (dot foam-normal light)))
                                             0.0)))))
         (whole (+ (* foam foam-color) (* (- 1.0 foam) surface-light)))
         ;; Haze over the surface as over any other; the bed seen through it
         ;; is already hazed for its own distance, and only dimmed here.
         (haze (hazed (vec3 0.0 0.0 0.0) world eye fog-color
                      (swizzle sky-sun :xyz) relief))
         (clear (- (hazed (vec3 1.0 1.0 1.0) world eye fog-color
                          (swizzle sky-sun :xyz) relief)
                   haze))
         (hazy (+ haze (* whole clear)
                  (* bed lit-through clear
                     (* (- 1.0 foam) (- 1.0 fresnel)))))
         ;; Frozen alpine lake ice (blankis), clear blue
         ;; ice revealing submerged stones in the shallows, mirror-sharp sky
         ;; and peak reflections, 3D parallax pressure cracks (sprickor), and
         ;; crisp fractured white-rimmed shelf ice (isflak) hugging the shore.
         (ice-hazy
           (only-where (> frozen 0.005) hazy
             (let* ((wx (vec2 0.86 0.51))
                    (wz (vec2 -0.51 0.86))
                    (u-wind (dot xz wx))
                    (v-wind (dot xz wz))
                    ;; Internal cloudy turquoise ice strata & trapped air bubbles.
                    (cloud-a (swizzle (wave-noise (* xz 0.055) (uint 51)) :x))
                    (cloud-b (swizzle (wave-noise (* xz 0.19) (uint 52)) :x))
                    (ice-cloud (clamp (+ (* 0.62 cloud-a) (* 0.38 cloud-b))
                                      0.0 1.0))
                    ;; Domain-warped fine crystalline pressure cracks on the top
                    ;; surface and parallax-shifted deeper inside the ice sheet.
                    (warp (vec2 (swizzle (wave-noise (* xz 0.08) (uint 53)) :x)
                                (swizzle (wave-noise (* xz 0.08) (uint 54)) :x)))
                    ;; The prevailing wind polishes the sheet in broad
                    ;; swathes and leaves long, broken streaks of rime.
                    (wind (vec2 u-wind v-wind))
                    (drift (+ (* wind (vec2 0.63 2.43)) (* 2.9 warp)))
                    (grains (wave-noise drift (uint 100)))
                    (near (- 1.0 (smoothstep 0.023 0.092 footprint)))
                    (streak (only-where (> near 0.0) (vec3 0.5 0.0 0.0)
                              (wave-noise (+ (* wind (vec2 2.8 12.6))
                                             (* warp 8.5)
                                             (* 0.72 (swizzle grains :yz)))
                                          (uint 101))))
                    (grain (swizzle grains :x))
                    (rime (* (smoothstep 0.47 0.92 grain)
                             (mix 0.24 (smoothstep 0.38 0.91
                                       (swizzle streak :x)) near)))
                    ;; Short offset branches die out as they leave the
                    ;; stress band. A broken bright lip sits over a dark
                    ;; face. Displace the deeper edge by the ray *inside*
                    ;; ice so that the offset stays finite at the horizon.
                    (chip (+ (* 0.003 near (swizzle streak :yz))
                             (* 0.005 (swizzle grains :yz))))
                    (c-uv (+ (* xz 0.16) (* warp 0.46) chip))
                    (c-uv2 (+ (* wind 0.47) (* warp 0.32) chip))
                    (dx (swizzle w-dx :xz))
                    (dy (swizzle w-dy :xz))
                    (a (ice-stress c-uv (uint 55)))
                    (b (ice-stress c-uv2 (uint 56)))
                    (j (ice-joint a 0.16 dx dy))
                    (k (ice-joint b 0.47 (vec2 (dot dx wx) (dot dx wz))
                                           (vec2 (dot dy wx) (dot dy wz))))
                    (crack-fade (- 1.0 (smoothstep 0.065 0.58 footprint)))
                    (fracture-a (ice-seam j (+ 0.004 (* 0.012 cloud-b))))
                    (fracture-b (ice-seam k 0.005))
                    (broken (smoothstep 0.34 0.78
                              (+ (* 0.64 cloud-b) (* 0.36 grain))))
                    (branch (+ (* 0.44 broken)
                               (* 0.56 (- 1.0 (smoothstep 0.04 0.58
                                                   (abs (swizzle j :x)))))))
                    (surface-crack (* (max (* 0.79 fracture-a)
                                           (* 0.61 fracture-b branch))
                                      crack-fade))
                    (inner-shift (* (swizzle view :xz)
                                    (/ 0.126 (sqrt (+ 0.72 (* (swizzle view :y)
                                                              (swizzle view :y)))))))
                    (inner-uv (- c-uv (* inner-shift 0.16)))
                    (inside (ice-joint (ice-stress inner-uv (uint 55)) 0.16 dx dy))
                    (inner-crack (* (ice-seam inside 0.022) crack-fade 0.42))
                    (through (* (swizzle j :z) crack-fade
                                (smoothstep 0.0 0.002
                                  (* -1.0 (swizzle j :x) (swizzle inside :x)))))
                    ;; Narrow broken shore shelf-ice plates (isflak) hugging
                    ;; only the very shallowest edge (< 0.42 m), leaving clear
                    ;; luminous turquoise mirror ice reaching almost to shore.
                    (plate-a (swizzle (wave-noise
                                       (vec2 (* u-wind 0.045) (* v-wind 0.095))
                                       (uint 57)) :x))
                    (plate-b (swizzle (wave-noise
                                       (vec2 (* u-wind 0.16) (* v-wind 0.28))
                                       (uint 58)) :x))
                    (plate-noise (+ (* 0.62 plate-a) (* 0.38 plate-b)))
                    (shelf-zone (- 1.0 (smoothstep 0.03 0.42 depth)))
                    (shelf-field (+ (* 0.56 shelf-zone) (* 0.62 plate-noise)))
                    (shelf-plate (smoothstep 0.78 0.84 shelf-field))
                    (shelf-rim (* (smoothstep 0.72 0.80 shelf-field)
                                  (- 1.0 (smoothstep 0.82 0.89 shelf-field))))
                    ;; Snow collects in the lee of broken edges.
                    ;; Keep the mirror open between long feathered drifts.
                    (plume (+ (* 0.63 plate-noise) (* 0.20 grain)
                              (* 0.10 (swizzle streak :x)) (* 0.07 cloud-b)))
                    (wind-snow (* (+ (* 0.54 (smoothstep 0.612 0.753 plume))
                                     (* 0.21 rime (smoothstep 0.32 0.7 plate-noise)))
                                  (smoothstep 0.10 0.45 depth)))
                    (joint (ice-foot world-rel gap-to-bank obstacle wx
                                     inner-shift xz grain chip footprint))
                    ;; Short secondary fractures break off the trapped
                    ;; edge. Respect the projected pixel width across
                    ;; each hairline even in glancing light.
                    (splinter
                      (only-where (> (swizzle obstacle :z) 0.0) 0.0
                        (let* ((split (ice-stress (+ (* xz 3.15) (* chip 1.4))
                                                  (uint 108)))
                               (line (ice-joint split 3.15 dx dy)))
                          (* (swizzle obstacle :z)
                             (ice-seam line 0.0038)
                             (smoothstep 0.33 0.8 grain)))))
                    (snow-on-ice (clamp (max (max shelf-plate wind-snow)
                                             (swizzle joint :x)) 0.0 1.0))
                    (plate-slope (only-where (> snow-on-ice 0.025) (vec2 0.0 0.0)
                                   (* (sastrugi-slope xz footprint) snow-on-ice 0.75)))
                    (ice-slope (+ ice-tilt plate-slope
                                  (* -0.46 (swizzle joint :x) away)
                                  (* near 0.021 rime (swizzle streak :yz))))
                    (ice-n (normalize (vec3 (* -1.0 (swizzle ice-slope :x))
                                            1.0
                                            (* -1.0 (swizzle ice-slope :y)))))
                    (ice-fresnel (+ 0.06 (* 0.92 (expt (max (- 1.0 (max (dot ice-n view) 0.0)) 0.0) 4.0))))
                    ;; A shallow snow bed is bright enough to swamp the
                    ;; reflected rock. Attenuate its light on both legs
                    ;; through the water and the refracting slab itself.
                    (glacial-through (exp (* (vec3 -0.64 -0.28 -0.17)
                                             (min path 14.0))))
                    (bed-glow (* ground glacial-through
                                 (srgb (vec3 0.55 0.77 0.86))))
                    (deep-share (smoothstep 0.18 2.6 depth))
                    (shallow-ice (mix (srgb (vec3 0.09 0.32 0.42))
                                      (srgb (vec3 0.27 0.59 0.64))
                                      ice-cloud))
                    (deep-ice (mix (srgb (vec3 0.045 0.18 0.23))
                                   (srgb (vec3 0.15 0.48 0.53))
                                   ice-cloud))
                    ;; Long scuffed ribbons and small blooms of frost.
                    ;; Reuse the two wind fields that place the shore shelf.
                    (pockets (* (smoothstep 0.29 0.83 plate-a)
                                (smoothstep 0.33 0.82 plate-b)))
                    (pearls (only-where (< footprint 0.037) 0.0
                              (frozen-bubbles (- xz (* 0.33 inner-shift))
                                              footprint)))
                    (frost (+ (* 0.48 pockets)
                              (* 0.23 rime) (* 0.078 grain)
                              (* 0.70 pearls (smoothstep 0.22 0.82 grain))))
                    (ice-base (mix (mix shallow-ice deep-ice deep-share)
                                   (srgb (vec3 0.59 0.82 0.87))
                                   (min 0.85 frost)))
                    (ice-cracked (mix (* ice-base (- 1.0 (* 0.48 through)))
                                      (srgb (vec3 0.47 0.85 0.88))
                                      inner-crack))
                    (ice-albedo (mix ice-cracked (srgb (vec3 0.96 0.99 1.0))
                                     (max (max (swizzle joint :y) splinter)
                                          (max surface-crack (* 0.95 shelf-rim)))))
                    (ice-sun-dot (max (dot ice-n light) 0.0))
                    (ice-fill (+ (* sky-light (vec3 0.86 0.98 1.16))
                                 (* sun-light (+ 0.18 (* 1.18 ice-sun-dot)))))
                    ;; Crisp glassy sun highlight + mirror-bright peak/sky reflection.
                    (ice-half (normalize (+ light view)))
                    (ice-spec (* sun-light (+ 0.08 (* 0.92 ice-fresnel))
                                 (* 4.0 (expt (max (dot ice-n ice-half) 0.0) 160.0))
                                 (- 1.0 (* 0.92 snow-on-ice))
                                 (smoothstep 0.0 0.08 (swizzle light :y))))
                    (transmitted-ice (+ (* ice-albedo ice-fill
                                           (- 1.0 (* 0.48 (- 1.0 deep-share))))
                                        (* bed-glow (- 1.0 deep-share) 0.78)))
                    (mirror (* (+ 0.12 (* 0.86 ice-fresnel))
                               (- 1.0 (* 0.33 frost))))
                    (shade (max 0.0 (swizzle joint :w)))
                    (transmission (mix (- 1.0 mirror)
                                       (- 1.0 (* 0.65 ice-fresnel)) deep-share))
                    (bare-ice-lit (+ (* transmitted-ice transmission
                                        (- 1.0 shade))
                                     (* reflection mirror) ice-spec))
                    ;; Crisp HDR sunlit snow-crusted ice plates match alpine snow
                    ;; with cool sky-blue lee shadows and bright white crests.
                    (snow-wrap (clamp (/ (+ (dot ice-n light) 0.12) 1.12) 0.0 1.0))
                    (snow-patch-lit (* (srgb (vec3 0.95 0.98 1.0))
                                       (+ (* sky-light (vec3 0.72 0.90 1.24) 1.12)
                                          (* sun-light (* 1.72 snow-wrap)))))
                    (rim-frost (* (smoothstep 0.112 0.148 ice-margin)
                                  (+ 0.28 (* 0.59 grain))))
                    (patch (mix bare-ice-lit snow-patch-lit
                                (max rim-frost snow-on-ice)))
                    (bruise (clamp (+ (* 0.74 shade)
                                       (* 0.52 (swizzle joint :z))) 0.0 0.90))
                    (ice-surface (* patch (mix (vec3 1.0 1.0 1.0)
                                               (vec3 0.035 0.11 0.23) bruise))))
               (+ haze (* ice-surface clear)))))
         (top-hazy (mix hazy ice-hazy frozen))
         ;; From below, Snell's window admits the sky. Beyond its critical
         ;; angle the surface reflects the dark water, not the sky's
         ;; upside-down horizon. Nearby opaque objects retain the guarded
         ;; screen-space refraction; this is not a second scene render.
         ;; Use the drawn face, not altitude: looking uphill at a sloping
         ;; river can see its top even though that fragment is above the eye.
         (underside
           (only-where (not front) (vec3 0.0 0.0 0.0)
             (let* ((incidence (clamp (- 0.0 (dot n view)) 0.0 1.0))
                    (sine2 (* 1.777778 (- 1.0 (* incidence incidence))))
                    (window (- 1.0 (smoothstep 0.97 1.03 sine2)))
                    (outward (normalize
                               (+ (* 1.333333 (- (* -1.0 view)
                                                  (* n incidence)))
                                  (* n (sqrt (max (- 1.0 sine2) 0.0))))))
                    (sky (water-sky outward (swizzle sky-sun :xyz)
                                     (swizzle fog-color :xyz)
                                     (swizzle sun-direction :w)
                                     (swizzle relief :w)))
                    (above (mix sky ground (step 0.000001 bed-z)))
                    (transmitted (* above
                                    (- 1.0 (* 0.7 (expt (- 1.0 incidence)
                                                        5.0)))))
                    (water-body (* (mix (vec3 0.025 0.07 0.05)
                                        (vec3 0.04 0.065 0.035) running)
                                    (+ sky-light (* sun-light 0.4))))
                    (return-through
                      (exp (* extinction
                              (- 0.0 (min (swizzle bracket :y) 80.0)))))
                    (returned (+ (* seen return-through)
                                 (* water-body (- (vec3 1.0 1.0 1.0)
                                                  return-through))))
                    (inside (mix water-body returned trust)))
               (* (mix inside transmitted window)
                  (- 1.0 (* 0.65 foam))))))
         (hazy (contact-view foot (if front top-hazy underside) footprint))
         ;; The waterline: feather the edge softly using both analytic sheet
         ;; depth and true scene-depth clearance so shorelines never cut hard
         ;; binary lines, and suppress steep zero-flow perched water smears on
         ;; dry cliffs and convex snow ridges.
         (depth-alpha (mix (smoothstep 0.004 0.06 depth)
                           (smoothstep 0.008 0.12 depth) frozen))
         (scene-soft (if front
                         (smoothstep 0.004
                           (mix 0.09 (mix 0.20 0.045 (swizzle obstacle :z))
                                frozen)
                           below)
                         1.0))
         ;; Respect gravity without carving square grid holes out of deep lakes
         ;; or river mouths: suppress only shallow, non-flowing perched smears
         ;; creeping onto steep hillsides.
         (shallow-smear (- 1.0 (smoothstep 0.14 0.48 depth)))
         (perched-cull (if (and (< swell 0.15) (< running 0.35))
                           (mix 1.0 (- 1.0 (smoothstep 0.10 0.24 sheet-slope))
                                shallow-smear)
                           1.0))
         (damp-rim (mix 1.0
                        (smoothstep 0.0 (+ 0.035 (* 2.5 lacy-edge)) wash-depth)
                        (* open-sea (- 1.0 running))))
         (bank (smoothstep (* 0.023 shore-grain)
                           (+ 0.047 (* 0.048 shore-grain)) support))
         (alpha (* depth-alpha scene-soft damp-rim perched-cull bank))
         ;; The pattern last frame lay upstream by the current's drift.
         (interval (clamp (- time (swizzle relief :z)) 0.0 0.1))
         (before (+ world (* (- 1.0 frozen)
                             (- lag (* (vec3 (swizzle current :x) 0.0
                                            (swizzle current :y)) interval)))))
         (then (* previous-view-proj
                  (vec4 (- before (swizzle previous-camera-position :xyz))
                        1.0))))
      (when (< alpha 0.008)
        (discard))
      (set-output color (vec4 (* hazy alpha) alpha))
      (set-output motion (- (clip-uv then) (clip-uv here))))))

(define-shader-program water
  :vertex water-vertex
  :fragment water-fragment)
(define-shader-program water-overlay
  :vertex water-vertex
  :fragment water-fragment-overlay)

;;; -- waterfalls -------------------------------------------------------------
;;;
;;; A nickpoint's curtain (game/waterfall_surface.cc): the water sheet cannot
;;; hold a vertical fall, so each is a draped mesh streamed like a draw list,
;;; whose uv runs across the fall (0 to 1) and down it in metres, its colour's
;;; green the water's depth and its alpha the curtain's edges.  The water
;;; leaves the lip at the river's pace and gravity speeds it, so the pattern
;;; is laid out not by distance but by the time the water has been falling:
;;; streaks lengthen as they drop, and break into spray at the foot.

;;; Seconds a drop has fallen to come DOWN metres from a lip it left at
;;; START metres a second.
(define-shader-function fall-time (down start)
  (/ (- (sqrt (+ (* start start) (* 19.62 (max down 0.0)))) start) 9.81))

;;; Raised pools sit above the terrain water field. UV measures metres
;;; from the closest jet; fade the wave before the next sector starts.
(define-shader-function fountain-pool (uv time view light sunlight fill sun fog day clouds)
  (let* ((r (sqrt (dot uv uv)))
         (noise (wave-noise (+ (* uv 28.0) (* time (vec2 2.1 -3.7))) (uint 67)))
         (phase (+ (- (* r 44.0) (* time 13.0)) (swizzle noise :x)))
         (crest (* (cos phase) (- 1.0 (smoothstep 0.04 0.49 r))))
         (slope (+ (* uv (/ (* 0.19 crest) (max r 0.01)))
                   (* 0.048 (swizzle noise :yz))))
         (normal (normalize (vec3 (swizzle slope :x) 1.0 (swizzle slope :y))))
         (nv (max 0.0 (dot normal view)))
         (ray (- (* 2.0 nv normal) view))
         (sky (water-sky ray sun fog day clouds))
         (fresnel (+ 0.09 (* 0.91 (expt (- 1.0 nv) 4.0))))
         (glint (* sunlight 2.4 (expt (max 0.0 (dot ray light)) 150.0)))
         (foam (- 1.0 (smoothstep 0.02 0.16 (+ r (* 0.09 (- (swizzle noise :x) 0.5))))))
         (lit (+ fill (* 0.6 sunlight)))
         (pool (* (vec3 0.036 0.22 0.23) lit (+ 0.92 (* 0.27 crest))))
         (color (mix (+ (mix pool sky fresnel) glint) lit foam)))
    (vec4 color (mix 0.61 1.0 (max foam fresnel)))))

(define-overlay-fragment waterfall-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (uv :vec2 :location 2)
              (tint :vec4 :location 3)
              (shading :vec4 :location 4)
              (here :vec4 :location 5)
              (then :vec4 :location 6))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (time (swizzle camera-position :w))
         (light (swizzle sun-direction :xyz))
         (to-eye (- eye world))
         (distance (sqrt (dot to-eye to-eye)))
         (view (/ to-eye (max distance 0.001)))
         (n (normalize (+ surface-normal (vec3 0.0 0.00001 0.0))))
         (facing (if (< (dot n view) 0.0) (* -1.0 n) n))
         (across (swizzle uv :x))
         (down (swizzle uv :y))
         (falling (fall-time down 2.0))
         ;; A few fast chutes carry most of the foam. Let the narrower
         ;; threads split and wander as they accelerate over the rocks.
         (travel (- falling time))
         (chute (wave-noise (vec2 (* 6.0 across)
                                  (+ (* travel 3.8) (* across 1.7))) (uint 60)))
         (column (+ (* across 17.0) (* 2.1 (swizzle chute :x))
                    (* 0.56 (swizzle chute :z))))
         (crossing (vec2 column (+ (* travel 8.0) (* across 2.6))))
         (braid (wave-noise crossing (uint 61)))
         (lace (wave-noise (+ (* crossing (vec2 3.4 2.1))
                              (* 0.42 (swizzle braid :yz))) (uint 62)))
         (streak (+ (* 0.56 (swizzle braid :x)) (* 0.44 (swizzle lace :x))))
         ;; Lower down the sheet tears and thins into spray.
         (torn (smoothstep 0.6 2.4 falling))
         (body (mix (smoothstep 0.25 0.7 streak)
                    (* 0.7 (smoothstep 0.4 0.8 streak))
                    torn))
         (edge (swizzle tint :w))
         (foam (smoothstep 0.22 0.75 (+ (* 0.66 body)
                                        (* 0.34 (swizzle chute :x)))))
         (cover (* edge (mix 0.04 0.84 foam)))
         (lit (sun-lit-once shadow-map shadow-compare world 1.0))
         (visibility (mix 0.25 1.0 lit))
         ;; Aerated water scatters nearly white; light through the sheet
         ;; from behind glows where it thins.
         (front (max (dot facing light) 0.0))
         (behind (* (max (- 0.0 (dot facing light)) 0.0) (- 1.0 body)))
         (sun-light (* (swizzle sun-diffuse :xyz) visibility))
         (white (srgb (mix (vec3 0.36 0.59 0.60) (vec3 0.89 0.93 0.94) foam)))
         (shaded (* white (+ (* (swizzle ambient :xyz) 1.15)
                             (* sun-light (+ (* 0.75 front) (* 0.35 behind)
                                             0.15)))
                    (+ 0.72 (* 0.36 streak))))
         (water (if (< (swizzle tint :x) 0.5)
                    (fountain-pool uv time view light sun-light (swizzle ambient :xyz)
                                   (swizzle sky-sun :xyz) (swizzle fog-color :xyz)
                                   (swizzle sun-direction :w) (swizzle relief :w))
                    (vec4 shaded cover)))
         (hazy (hazed (swizzle water :xyz) world eye fog-color
                      (swizzle sky-sun :xyz) relief)))
    (when (< (swizzle water :w) 0.01)
      (discard))
    (set-output color (vec4 hazy (swizzle water :w)))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program waterfall
  :vertex uber-vertex
  :fragment waterfall-fragment)
(define-shader-program waterfall-overlay
  :vertex uber-vertex
  :fragment waterfall-fragment-overlay)

;;; -- inside local water ----------------------------------------------------
;;;
;;; The surface is transparent and does not write scene depth. Grade the
;;; opaque ray only as far as it travels under water, rather than fogging
;;; the sky behind the interface as if it lay kilometres below the sea.
;;; All of this precedes temporal resolve, including the near-plane split.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *submersion*
    '((surface :vec4
       :components ((:x :quantity :height :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)))))) ; local camera level, near, far, 0

;;; Level and depth at a world point. Invert the same six Gerstner trains
;;; as the CPU query; fresh water uses its own sheet, not the sea datum.
;;; The near-plane query is only needed while the lens crosses the surface.
(define-shader-abstraction local-water (xz)
  `(let* ((at ,xz)
          (grid (/ at (vec2 (swizzle scale :x) (swizzle scale :z))))
          (extent (swizzle size :xy))
          (sheet (sheet-between water-levels grid extent))
          (level (* (swizzle sheet :x) (swizzle scale :y)))
          (depth (- level (* (ground-height-between bottom-heights fine-heights
                                                    grid extent)
                             (swizzle scale :y))))
          (share (sea-share (swizzle sheet :y)
                            (assume-quantity depth
                                             :quantity :distance :unit :metre)))
          (rest (counted-fold (i (if (> share 0.0) (uint 6) (uint 0))
                                rest at)
                  (- at (* (swizzle
                            (representation
                             (sea-offset
                              (assume-quantity rest
                                               :quantity :plan-displacement
                                               :unit :metre)
                              (quantity 0.0 :quantity :duration :unit :second)
                              (quantity 0.01 :quantity :distance :unit :metre)))
                            :xz)
                           share))))
          (height (only-where (> share 0.0) 0.0
                    (* (swizzle
                        (representation
                         (sea-offset
                          (assume-quantity rest
                                           :quantity :plan-displacement
                                           :unit :metre)
                          (quantity 0.0 :quantity :duration :unit :second)
                          (quantity 0.01 :quantity :distance :unit :metre)))
                        :y)
                       share))))
     (vec2 (+ level height) (+ depth height))))

(define-shader underwater-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (submersion :uniform-block :binding 2
                             :members #.*submersion*)
                 (sea :uniform-block :binding 3 :members #.*sea*)
                 (image :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (bottom-heights :texture-2d :binding 2)
                 (fine-heights :texture-2d :binding 3)
                 (water-levels :texture-2d :binding 11)
                 (flow :texture-2d :binding 12)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (nearest-clamp :sampler :binding 2)))
  (let* ((eye (swizzle camera-position :xyz))
         (forward (swizzle view-forward :xyz))
         ;; Undo the scene's NDC jitter, as the sky's view ray does.
         (looking (- (vec2 (- (* 2.0 (swizzle uv :x)) 1.0)
                            (- 1.0 (* 2.0 (swizzle uv :y))))
                      (swizzle temporal :zw)))
         (ray (normalize (+ forward
                             (* (swizzle view-right :xyz)
                                (swizzle looking :x))
                             (* (swizzle view-up :xyz)
                                (swizzle looking :y)))))
         (along (max (dot ray forward) 0.01))
         (near-m (swizzle surface :y))
         (far-m (swizzle surface :z))
         (near (representation near-m))
         (water-y (swizzle surface :x))
         (camera-depth (representation
                        (- water-y
                           (assume-quantity (swizzle eye :y)
                                            :quantity :height :unit :metre))))
         (lens (+ eye (* ray (/ near along))))
         (lens-water
           (only-where (< (abs camera-depth) 1.5)
               (vec2 (representation water-y) 1.0)
             (local-water (swizzle lens :xz))))
         (lens-depth (- (swizzle lens-water :x) (swizzle lens :y)))
         (wet (* (smoothstep -0.025 0.025 lens-depth)
                  (smoothstep 0.0 0.025 (swizzle lens-water :y))))
         (tex-uv (* uv (swizzle scene-extent :xy)))
         (z (swizzle (sample-level scene-depth nearest-clamp tex-uv 0.0) :x))
         (distance (min 80.0
                        (/ (representation (view-depth z near-m far-m)) along)))
         ;; One refinement of the upward exit against the local, wavy
         ;; sheet. A downward ray ends at opaque geometry (or extinction),
         ;; not at the far-plane depth of an absent surface fragment.
         (exit-distance
           (only-where (> (swizzle ray :y) 0.02) 80.0
             (let* ((first (clamp (/ camera-depth (swizzle ray :y))
                                  0.0 80.0))
                    (at (+ eye (* ray first)))
                    (water (local-water (swizzle at :xz))))
               (clamp (/ (- (swizzle water :x) (swizzle eye :y))
                          (swizzle ray :y))
                       0.0 80.0))))
         (entry (max 0.0 (/ (- 0.0 camera-depth)
                            (max (- 0.0 (swizzle ray :y)) 0.001))))
         (path (max 0.0 (- (min distance exit-distance) entry)))
         (field-uv (/ (+ (/ (swizzle lens :xz)
                            (vec2 (swizzle scale :x) (swizzle scale :z)))
                         (vec2 0.5 0.5))
                      (swizzle size :xy)))
         (moving (water-current field-uv (swizzle size :xy)))
         (speed (sqrt (dot (swizzle moving :xy) (swizzle moving :xy))))
         (running (smoothstep 0.02 0.12 speed))
         (rapids (rapid (max (- 0.0 (swizzle moving :z)) 0.0)))
         (through (exp (* (water-extinction running rapids) (- 0.0 path))))
         (light (swizzle sun-direction :xyz))
         (down-light (exp (/ (* -0.12 (max camera-depth 0.0))
                             (max (swizzle light :y) 0.3))))
         ;; A restrained forward-scattering lobe (HG, g = 0.35) gives the
         ;; murk a direction toward the light rather than a flat green
         ;; screen. Ambient remains isotropic; this also follows the moon.
         (phase (+ 0.5 (* 0.5 (/ 0.8775
                                  (expt (max 0.4225
                                             (- 1.1225 (* 0.7 (dot ray light))))
                                         1.5)))))
         (scatter (* (mix (vec3 0.015 0.055 0.035)
                            (vec3 0.025 0.06 0.026) running)
                      (+ (* (swizzle ambient :xyz) 1.4)
                         (* (swizzle sun-diffuse :xyz) down-light phase
                            (max (swizzle light :y) 0.0)))))
         (seen (swizzle (sample-level image linear-clamp tex-uv 0.0) :xyz))
         (submerged (+ (* seen through)
                        (* scatter (- (vec3 1.0 1.0 1.0) through)))))
    (set-output color (vec4 (mix seen submerged wet) 1.0))))

(define-shader-program underwater
  :vertex present-vertex
  :fragment underwater-fragment)
