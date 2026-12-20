;;; -- boulders ---------------------------------------------------------------
;;;
;;; Two icospheres share a continuous sculpt in the rock's local frame.
;;; The 162-vertex mesh casts into the sun's fine inset and replaces
;;; the coarse mesh at 14 px in the eye. Record rows are centre and radius,
;;; ground normal and moisture, then the seed's bits.

;;; One-based rock number, or zero in the padded tail of a tile.
(define-shader-abstraction rock-address (item-index)
  `(let* ((lane ,item-index)
         (pooled (> (swizzle mode :y) 0.5))
         (block (if pooled (* (/ lane (uint 64)) (uint 2)) (uint 0)))
         (item (mod lane (uint 64)))
         (active (if pooled
                     (< item (buffer-element blocks (+ block (uint 1))))
                     (< lane (uint (swizzle (representation world) :z)))))
         (index (if pooled (+ (buffer-element blocks block) item) lane)))
     (if active (+ index (uint 1)) (uint 0))))

(define-shader boulder-cull-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((forest :uniform-block :binding 1 :members #.*forest*)
                 (rocks :storage-buffer :binding 2 :element :vec4)
                 (candidates :storage-buffer :binding 3 :element :uint
                             :access :read-write)
                 (arguments :storage-buffer :binding 4 :element :uint
                            :access :read-write)
                 (hzb-info :uniform-block :binding 5 :members #.*hzb-cull*)
                 (hzb :storage-buffer :binding 6 :element :float)
                 (blocks :storage-buffer :binding 7 :element :uint)))
  (let* ((stone (rock-address (swizzle invocation :x)))
         (index (- stone (uint 1))))
    (when (> stone (uint 0))
      (let* ((rock (buffer-element rocks (* index (uint 3))))
             (radius (swizzle rock :w))
             (centre-of-p (swizzle eye :xyz))
             (centre-of (representation centre-of-p))
             (centre (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                centre-of-p))
             (bound (* 1.45 radius))
             (clip (* view (vec4 centre 1.0)))
             (w (swizzle clip :w))
             (inside (and (> w (* -1.0 bound))
                          (< (abs (swizzle clip :x))
                             (+ w (* bound (swizzle cull :x))))
                          (< (abs (swizzle clip :y))
                             (+ w (* bound (swizzle cull :y))))))
             (offset (- centre centre-of))
             (pixels (/ (* radius 0.5 (swizzle cull :z) (swizzle cull :w))
                        (max (sqrt (dot offset offset)) 0.6)))
             (shadow (> (swizzle mode :x) 0.5)))
        (when (and inside
                   (or shadow
                       (and (>= pixels 0.75)
                            (not (hzb-occluded centre (* 1.15 bound)
                                               hzb-view hzb-eye
                                               hzb-cull hzb)))))
          ;; Classify in the light's view. Even an off-camera rock can
          ;; reach into the inset. Draw the same hull on both sides of
          ;; the shadow blend, allowing for rounding at a distant focus.
          (let* ((fine (if shadow
                           (reaches-shadow-inset clip (+ (* radius 2.1) 0.1)
                                                 cull tree-window)
                           (> pixels 14.0)))
                 (class (if fine (uint 1) (uint 0)))
                 (slot (atomic-add arguments (+ (* class (uint 5)) (uint 1))
                                   (uint 1)))
                 (capacity (uint (swizzle (representation world) :w)))
                 (at (+ (* class capacity) slot)))
            (set-buffer-element candidates at index)))))))

(define-shader-program boulder-cull
  :compute boulder-cull-compute)

(defparameter *scree-fan*
  '((fan-grid :vec4)      ; side, slots per cell, first shape, first count
    (fan-options :vec4))) ; contacts, water sheet

;;; The level sheet cuts a horizontal line across a sloping bed.
(define-shader-abstraction stone-water-depth (xz bed live)
  `(only-where ,live 0.0
     (let* ((spacing (vec2 (swizzle scale :x) (swizzle scale :z)))
            (grid (/ ,xz spacing))
            (extent (swizzle size :xy)))
       (only-where (wet-cell heights water-levels grid extent) 0.0
         (- (* (swizzle (sheet-between water-levels grid extent) :x)
               (swizzle scale :y)) ,bed)))))

;;; The largest chip is 24.7 cm in radius. Its sky shadow reaches
;;; 1.5 radii, just under half the pitch. Only the four bins touching
;;; the nearest grid corner can see it. Drop even those if the disc
;;; misses the bin. The maximum in scree-occlusion ignores write order.
(define-shader-abstraction scree-stamp (cell shape delta reach2)
  `(let* ((q (max ,delta (vec2 0.0 0.0))))
     (when (< (dot q q) ,reach2)
       (let* ((index ,cell)
              (n (atomic-add counts (+ (uint (swizzle fan-grid :w)) index)
                             (uint 1)))
              (limit (uint (swizzle fan-grid :y)))
              (base (uint (swizzle fan-grid :z)))
              (side (uint (swizzle fan-grid :x))))
         (when (< n limit)
           (set-buffer-element chips (+ base (* index limit) n) ,shape))
         (when (>= n limit)
           (let* ((extra (atomic-add counts (uint 4) (uint 1))))
             (set-buffer-element chips (+ base (* side side limit) extra)
                                 ,shape)))))))

(define-shader-abstraction scree-occupy (point radius)
  `(let* ((side (swizzle fan-grid :x))
          (rel ,point)
          (p (scree-cell (swizzle rel :xz) side))
          (base (floor (- p (vec2 0.5 0.5))))
          (cell (+ (uint (swizzle base :x))
                   (* (uint side) (uint (swizzle base :y)))))
          (r2 (* ,radius ,radius))
          (reach2 (* 4.0 r2))
          (shape (vec4 rel (/ 1.0 r2)))
          (d (- p (+ base (vec2 1.0 1.0)))))
     (scree-stamp cell shape d reach2)
     (scree-stamp (+ cell (uint 1)) shape (* d (vec2 -1.0 1.0)) reach2)
     (scree-stamp (+ cell (uint side)) shape (* d (vec2 1.0 -1.0)) reach2)
     (scree-stamp (+ cell (uint side) (uint 1)) shape (* -1.0 d) reach2)))

;;; Scatter fans of broken stone at the base of larger rocks. A parent
;;; outside the frustum can still contribute fragments. A stable hash
;;; places them on the actual drawn triangle, even on a steep face.
(define-shader scree-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (rocks :storage-buffer :binding 2 :element :vec4)
                 (chips :storage-buffer :binding 3 :element :vec4
                        :access :read-write)
                 (arguments :storage-buffer :binding 4 :element :uint
                            :access :read-write)
                 (blocks :storage-buffer :binding 5 :element :uint)
                 (terrain :uniform-block :binding 6 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 7 :element :vec4)
                 (road-index :storage-buffer :binding 8 :element :uint)
                 (counts :storage-buffer :binding 9 :element :uint
                         :access :read-write)
                 (fan :uniform-block :binding 10 :members #.*scree-fan*)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (water-levels :texture-2d :binding 13)))
  ;; Each row of 64 groups expands one block of 64 parents.
  ;; Adjacent lanes evaluate adjacent chips, never an entire fan
  ;; serially in the only active lane of a distant tile.
  (let* ((x (swizzle invocation :x))
         (i (mod x (uint 64)))
         (parent (+ (* (swizzle invocation :y) (uint 64)) (/ x (uint 64))))
         (stone (rock-address parent)))
    (when (> stone (uint 0))
      (let* ((row (* (- stone (uint 1)) (uint 3)))
             (rock (buffer-element rocks row))
             (radius (swizzle rock :w))
             (centre (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                (swizzle eye :xyz)))
             (v (- centre (swizzle camera-position :xyz)))
             (altitude (/ (- (swizzle rock :y) (swizzle relief :x))
                          (max (swizzle relief :y) 1.0))))
        (when (and (> radius 0.34) (< altitude 0.65)
                   (< (dot v v) 1024.0))
          (let* ((reach (+ 0.85 (* 2.4 radius)))
                 (clip (* view (vec4 centre 1.0)))
                 (w (swizzle clip :w)))
            (when (and (> w (* -1.0 reach))
                       (< (abs (swizzle clip :x))
                          (+ w (* reach (swizzle cull :x))))
                       (< (abs (swizzle clip :y))
                          (+ w (* reach (swizzle cull :y)))))
              (let* ((id (buffer-element rocks (+ row (uint 2))))
                     (seed (bit-cast :uint (swizzle id :x)))
                     (moist (swizzle (buffer-element rocks (+ row (uint 1))) :w))
                     (bearing (* 6.2831853 (tree-hash seed (uint 51))))
                     (fans (min 1.0 (* 0.81 radius)))
                     ;; Reject a whole fan if it could spill onto the tread.
                     (dist (sqrt (dot v v)))
                     (xz (swizzle centre :xz))
                     (found (road-nearest road-segments road-index xz
                                          (< dist 32.0)))
                     (rd (road-point road-segments road-index xz found))
                     (edge (- (abs (road-point-across rd))
                              (road-point-half-width rd)
                              (road-point-shoulder rd)))
                     (clear (or (< (max (road-point-found rd)
                                       (road-point-deck rd)) 0.5)
                                (> edge (+ (* radius 1.32) 1.12))))
                     (n (if clear (uint (+ 11.0 (* 42.0 fans))) (uint 0)))
                     (buried (- 1.0 (smoothstep 0.51 0.65 altitude))))
                (when (< i n)
                  (let* ((child (tree-mix (+ seed (* (uint 16777619) i))))
                         (u (tree-hash child (uint 1)))
                         (v0 (tree-hash child (uint 2)))
                         (broad (< (mod i (uint 5)) (uint 3)))
                         (around (+ (* (float i) 2.399963) (* u 0.8)))
                         (phi (+ bearing (if broad around (* 2.7 (- u 0.5)))))
                         (offset (+ (* radius (+ 0.85 (* 0.47 v0)))
                                    (* 0.93 v0 v0)))
                         (pick (tree-hash child (uint 3)))
                         (r (* (+ 0.027 (* 0.17 pick pick pick))
                               (+ 0.72 (* 0.42 fans)) (- 1.1 (* 0.58 v0))))
                         (end (min 32.0 (+ 7.0 (* r 200.0))))
                         (keep (* buried (- 1.0 (smoothstep (* end 0.60)
                                                            end dist)))))
                    (when (> (* r keep) 0.011)
                      (let* ((slot (atomic-add arguments (uint 5) (uint 1))))
                        (when (< slot (uint (swizzle mode :z)))
                          (let* ((dst (* slot (uint 3)))
                                 (xz (+ (swizzle centre :xz)
                                        (* offset (vec2 (cos phi)
                                                        (sin phi)))))
                                 (p (sward-plane xz))
                                 (normal (normalize
                                          (vec3 (- 0.0 (swizzle p :y))
                                                1.0 (- 0.0 (swizzle p :z)))))
                                 (bed (swizzle p :x))
                                 (lift (* r (- (* 0.98 keep) 0.76)))
                                 (y (+ bed lift))
                                 (rel (- (vec3 (swizzle xz :x) y
                                               (swizzle xz :y))
                                         (swizzle camera-position :xyz)))
                                 (live (and (> (swizzle fan-options :x) 0.5)
                                            (< (dot rel rel) 49.0)))
                                 (wet (stone-water-depth xz bed
                                        (and live (> (swizzle fan-options :y)
                                                     0.5)))))
                            (when live
                              (scree-occupy rel r))
                            (atomic-add arguments (uint 1) (uint 1))
                            (set-buffer-element
                              chips dst (vec4 (swizzle xz :x) y
                                              (swizzle xz :y) r))
                            (set-buffer-element
                              chips (+ dst (uint 1)) (vec4 normal moist))
                            (set-buffer-element
                              chips (+ dst (uint 2))
                              (vec4 (bit-cast :float child)
                                    (* lift (swizzle normal :y)) (- lift wet)
                                    (smoothstep 0.0 0.055 wet)))))))))))))))))

(define-shader-program scree
  :compute scree-compute)

(define-shader-struct boulder-shape
  (centre :vec3) (up :vec3) (right :vec3) (forward :vec3) (radius :float)
  (stretch :vec3) (turn-x :vec3) (turn-y :vec3) (turn-z :vec3)
  (cleave-0 :vec4) (cleave-1 :vec4) (cleave-2 :vec4) (cleave-3 :vec4)
  (cleave-4 :vec4)
  (seed :uint))

(define-shader-function rock-direction (seed lane)
  (let* ((z (- (* 2.0 (tree-hash seed lane)) 1.0))
         (a (* 6.2831853 (tree-hash seed (+ lane (uint 1)))))
         (s (sqrt (max (- 1.0 (* z z)) 0.0))))
    (vec3 (* s (cos a)) z (* s (sin a)))))

;;; Four widely spaced joints keep their broad faces even after
;;; tumbling. Leave room for a different bevel on each edge.
(define-shader-function cleave-plane (seed k)
  (let* ((yaw (* 6.2831853 (tree-hash seed (uint 10))))
         (angle (+ yaw (* 1.5707963 (float k))
                   (* 0.67 (tree-hash seed (+ (uint 11) k)))))
         (tilt (+ 0.02 (* 0.76 (tree-hash seed (+ (uint 14) k)))))
         (face (normalize (vec3 (cos angle) tilt (sin angle)))))
    (vec4 face (+ 0.61 (* 0.36 (tree-hash seed (+ (uint 20) k)))))))

;;; The body: half-way between plumb and the ground normal, turned about its
;;; own axis, and split along a tilted crown and four flanks.
(define-shader-function shape-boulder (rock ground identity centre)
  (let* ((seed (bit-cast :uint (swizzle identity :x)))
         (up (normalize (+ (vec3 0.0 1.0 0.0) (swizzle ground :xyz))))
         (yaw (* 6.2831853 (tree-hash seed (uint 1))))
         (heading (vec3 (cos yaw) 0.0 (sin yaw)))
         (right (normalize (- heading (* up (dot heading up)))))
         (elongation (+ 0.77 (* 0.49 (tree-hash seed (uint 2)))))
         (axis (rock-direction seed (uint 4)))
         (angle (* 6.2831853 (tree-hash seed (uint 6))))
         (c (cos angle))
         (s (sin angle))
         (k (- 1.0 c))
         (x (swizzle axis :x))
         (y (swizzle axis :y))
         (z (swizzle axis :z))
         (crown (rock-direction seed (uint 8))))
    (make-boulder-shape
     :centre centre :up up :right right :forward (cross3 right up)
     :radius (swizzle rock :w)
     :stretch (vec3 elongation
                    (* 0.7 (+ 0.85 (* 0.39 (tree-hash seed (uint 3)))))
                    (/ 1.0 (sqrt elongation)))
     :turn-x (vec3 (+ (* k x x) c) (+ (* k x y) (* s z)) (- (* k x z) (* s y)))
     :turn-y (vec3 (- (* k x y) (* s z)) (+ (* k y y) c) (+ (* k y z) (* s x)))
     :turn-z (vec3 (+ (* k x z) (* s y)) (- (* k y z) (* s x)) (+ (* k z z) c))
     :cleave-0 (vec4 (normalize (+ (vec3 0.0 1.0 0.0) (* crown 0.65)))
                     (+ 0.72 (* 0.23 (tree-hash seed (uint 19)))))
     :cleave-1 (cleave-plane seed (uint 1))
     :cleave-2 (cleave-plane seed (uint 2))
     :cleave-3 (cleave-plane seed (uint 3))
     :cleave-4 (cleave-plane seed (uint 4))
     :seed seed)))

(define-shader-function cleave-by (p plane)
  (let* ((reach (- (dot p (swizzle plane :xyz)) (swizzle plane :w))))
    (- p (* (swizzle plane :xyz) (max 0.0 reach) 0.963))))

(define-shader-function boulder-cleave (b p)
  (let* ((a (cleave-by p (boulder-shape-cleave-0 b)))
         (c (cleave-by a (boulder-shape-cleave-1 b)))
         (d (cleave-by c (boulder-shape-cleave-2 b)))
         (e (cleave-by d (boulder-shape-cleave-3 b))))
    (cleave-by e (boulder-shape-cleave-4 b))))

;;; A rounded block before breaking. At the edges a fourth-power
;;; surface holds more material than the original sphere. Both meshes
;;; and the shadow evaluate this same field on their shared directions.
(define-shader-function boulder-sculpt (b unit)
  (let* ((turned (+ (* (boulder-shape-turn-x b) (swizzle unit :x))
                    (* (boulder-shape-turn-y b) (swizzle unit :y))
                    (* (boulder-shape-turn-z b) (swizzle unit :z))))
         (seed (boulder-shape-seed b))
         (p0 (+ (* (swizzle turned :x) 2.3) (* 6.28 (tree-hash seed (uint 41)))))
         (p1 (+ (* (swizzle turned :y) 2.7) (* 6.28 (tree-hash seed (uint 42)))))
         (p2 (+ (* (swizzle turned :z) 2.1) (* 6.28 (tree-hash seed (uint 43)))))
         (square (* turned turned))
         (block (/ 1.0 (sqrt (sqrt (dot square square)))))
         (angular (+ 0.25 (* 0.73 (tree-hash seed (uint 32)))))
         (lobe (+ (* 0.12 (sin p0) (cos p1))
                  (* 0.091 (cos p2) (sin (+ p0 p1)))))
         (crag (* 0.078 (abs (sin (+ (* p0 1.4) (* p2 0.9))))
                  (cos (+ (* p1 2.4) (* p0 1.3)))))
         (rad (+ (mix 0.998 block angular) lobe crag))
         (lean (- (tree-hash seed (uint 44)) 0.5))
         (y (swizzle turned :y))
         (taper (- 1.06 (* 0.31 (smoothstep -0.36 1.0 y))))
         (block-p (* turned (vec3 taper 1.0 taper)))
         (shear (* (vec3 lean 0.0 (- (tree-hash seed (uint 45)) 0.5))
                   (* 0.55 y)))
         (p (boulder-cleave b (* (+ block-p shear) rad))))
    (if (< (swizzle p :y) 0.0)
        (vec3 (swizzle p :x) (* (swizzle p :y) 1.65) (swizzle p :z))
        p)))

;;; Differentiate in the stone's own frame. Near the outer edge of
;;; an 80 km map, adding a radius to the centre first can make two
;;; samples identical. A zero normal then poisons the temporal history.
(define-shader-function boulder-offset (b p)
  (let* ((local (* p (boulder-shape-stretch b) (boulder-shape-radius b))))
    (+ (* (boulder-shape-right b) (swizzle local :x))
       (* (boulder-shape-up b) (swizzle local :y))
       (* (boulder-shape-forward b) (swizzle local :z)))))

(define-shader-function boulder-normal (v fallback)
  (if (> (dot v v) 1.0e-20) (normalize v) fallback))

;;; One continuous mineral field through the volume. A 2D
;;; projection here stretches into long stripes on a matching face.
(define-shader-function stone-noise (p)
  (let* ((i (floor p))
         (f (fract p))
         (u (* f f (- (vec3 3.0 3.0 3.0) (* 2.0 f))))
         (a (cell-identity (swizzle i :xz)))
         (b (+ a (uvec2 (uint 1) (uint 0))))
         (c (+ a (uvec2 (uint 0) (uint 1))))
         (d (+ a (uvec2 (uint 1) (uint 1))))
         (j (uint (int (swizzle i :y))))
         (k (+ j (uint 1)))
         (x (swizzle u :x))
         (z (swizzle u :z)))
    (mix (mix (mix (plant-hash a j) (plant-hash b j) x)
              (mix (plant-hash c j) (plant-hash d j) x) z)
         (mix (mix (plant-hash a k) (plant-hash b k) x)
              (mix (plant-hash c k) (plant-hash d k) x) z)
         (swizzle u :y))))

(define-shader-function rock-surface-normal (b unit offset radial)
  ;; Analytic tangent finite-difference normal on the sculpted rock.
  (let* ((ref (if (< (abs (swizzle unit :y)) 0.90)
                  (vec3 0.0 1.0 0.0) (vec3 1.0 0.0 0.0)))
         (t1 (normalize (cross3 ref unit)))
         (t2 (normalize (cross3 unit t1)))
         (eps 0.045)
         (s1 (boulder-offset b (boulder-sculpt b (normalize (+ unit (* t1 eps))))))
         (s2 (boulder-offset b (boulder-sculpt b (normalize (+ unit (* t2 eps))))))
         (raw-n (boulder-normal (cross3 (- s1 offset) (- s2 offset)) radial)))
    (if (< (dot raw-n radial) 0.0) (* -1.0 raw-n) raw-n)))

;;; Measure two different gaps. Soil follows the same sloped, road-cut
;;; triangle as the grasses. A water stain follows the level sheet even
;;; on a leaning stone. Work once per near vertex, then interpolate.
(define-shader-abstraction boulder-bed (relative)
  `(let* ((d (swizzle ,relative :xz))
          (d2 (dot d d))
          (live (and (> (swizzle class :z) 0.5) (< d2 576.0)
                     (< (swizzle class :y) 1.5)
                     (>= (swizzle rock :w) 0.12))))
     (only-where live (vec4 0.0 0.0 0.0 0.0)
       (let* ((point (+ (swizzle camera-position :xyz) ,relative))
              (xz (swizzle point :xz))
              (fit (sward-plane xz))
              (bed (swizzle fit :x))
              (gradient (swizzle fit :yz))
              (height (swizzle point :y))
              (gap (/ (- height bed) (sqrt (+ 1.0 (dot gradient gradient)))))
              (water (stone-water-depth xz bed (> (swizzle class :w) 0.5)))
              (wet (smoothstep 0.0 0.055 water)))
         (vec4 gap (- height bed water) wet
               (- 1.0 (smoothstep 324.0 576.0 d2)))))))

;;; Chips arrive already compacted. The eye and both sun maps must
;;; read the same list, without fetching a candidate for these.
(define-shader-abstraction boulder-row (instance)
  `(let* ((at (+ (uint (swizzle class :x)) ,instance))
          (index (only-where (< (swizzle class :y) 1.5) ,instance
                   (buffer-element candidates at))))
     (* index (uint 3))))

(define-shader boulders-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (relative :vec3 :location 0)
               (albedo :vec3 :location 1 :interpolation :flat)
               (moisture :float :location 2 :interpolation :flat)
               (rise :float :location 3)
               (here :vec4 :location 4)
               (then :vec4 :location 5)
               (crown :vec4 :location 6)
               (smooth-normal :vec3 :location 7)
               (slab :vec4 :location 8)
               (joint :vec4 :location 9 :interpolation :flat)
               (bed-gaps :vec4 :location 10)
               (centre-rel :vec3 :location 11 :interpolation :flat))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (rocks :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (corners :storage-buffer :binding 5 :element :vec4)
                 (terrain :uniform-block :binding 6 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 7 :element :vec4)
                 (road-index :storage-buffer :binding 8 :element :uint)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (floor-sheet :texture-2d :binding 7)
                 (water-levels :texture-2d :binding 13)
                 (linear-repeat :sampler :binding 1)))
  (let* ((row (boulder-row instance-index))
         (rock (buffer-element rocks row))
         (ground (buffer-element rocks (+ row (uint 1))))
         (identity (buffer-element rocks (+ row (uint 2))))
         (b (shape-boulder rock ground identity
                           (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                      (assume-quantity
                                       (swizzle camera-position :xyz)
                                       :quantity :world-position :unit :metre))))
         ;; Shared 2-level icosphere (162 vertices, 320 triangles) for fine
         ;; boulders; vertices 0..11 are the coarse icosahedron corners.
         (unit (normalize (swizzle (buffer-element corners vertex-index) :xyz)))
         (p (boulder-sculpt b unit))
         (offset (boulder-offset b p))
         (seed (boulder-shape-seed b))
         (salt (* (vec3 17.1 21.3 13.6) (tree-hash seed (uint 36))))
         (stone (+ offset salt))
         (radial (normalize offset))
         (sculpt-n (only-where (= (swizzle class :y) 1.0) radial
                     (rock-surface-normal b unit offset radial)))
         (altitude (/ (- (swizzle rock :y) (swizzle relief :x))
                      (max (swizzle relief :y) 1.0)))
         (snow (only-where (> altitude 0.50) 0.0
                 (settled-powder altitude (swizzle ground :xyz)
                   (sample-level floor-sheet linear-repeat
                                 (/ (swizzle rock :xz)
                                    (representation (swizzle world :xy))) 0.0))))
         ;; A little depth on the moist shelves. The mineral pattern
         ;; below continues across bare patches of the crown.
         (moist (swizzle ground :w))
         (moss-patch (only-where (and (= (swizzle class :y) 1.0)
                                     (> moist 0.15)) 0.0
                        (stone-noise (* stone 2.7))))
         (moss-lift (* (smoothstep 0.46 0.94 (swizzle sculpt-n :y))
                       (smoothstep 0.55 0.84 moss-patch)
                       (smoothstep 0.15 0.66 moist)
                       (- 1.0 snow)
                       (min 0.048 (* 0.048 (swizzle rock :w)))))
         (cap (* snow (smoothstep -0.05 0.64 (swizzle radial :y))
                 (min 0.15 (* 0.20 (swizzle rock :w)))))
         (raised (+ offset
                    (* (+ cap moss-lift)
                       (+ (vec3 0.0 0.82 0.0) (* 0.18 radial)))))
         (origin (- (boulder-shape-centre b) (swizzle camera-position :xyz)))
         (rel (+ origin raised))
         (hue (- (tree-hash seed (uint 30)) 0.5))
         (value (+ 0.84 (* 0.26 (tree-hash seed (uint 31)))))
         (here-clip (* view-proj
                       (vec4 rel 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output relative rel)
    (set-output albedo (srgb (* (vec3 (+ 0.54 (* 0.08 hue)) 0.52
                                      (- 0.49 (* 0.08 hue)))
                                value)))
    (set-output moisture moist)
    ;; A chip carries both planes from the scatter. Its radius is small
    ;; enough to use that triangle across the whole stone.
    (set-output bed-gaps
      (only-where (> (swizzle class :y) 1.5) (boulder-bed rel)
        (vec4 (+ (swizzle identity :y) (dot raised (swizzle ground :xyz)))
              (+ (swizzle identity :z) (swizzle raised :y))
              (swizzle identity :w)
              (* (swizzle class :z)
                 (- 1.0 (smoothstep 20.25 42.25 (dot rel rel)))))))
    (set-output centre-rel origin)
    (set-output slab (vec4 offset (swizzle rock :w)))
    (set-output joint (vec4 salt (tree-hash seed (uint 35))))
    (set-output crown (vec4 radial snow))
    (set-output rise (+ (* (swizzle p :y) (swizzle (boulder-shape-stretch b) :y))
                        (if (> (swizzle class :y) 1.5) 0.22 0.4)))
    (set-output smooth-normal sculpt-n)
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (+ (- (boulder-shape-centre b)
                               (swizzle previous-camera-position :xyz))
                            raised) 1.0)))))

(define-surface-fragment boulders-fragment
    (:stage :fragment
     :inputs ((relative :vec3 :location 0)
              (albedo :vec3 :location 1 :interpolation :flat)
              (moisture :float :location 2 :interpolation :flat)
              (rise :float :location 3)
              (here :vec4 :location 4)
              (then :vec4 :location 5)
              (crown :vec4 :location 6)
              (smooth-normal :vec3 :location 7)
              (slab :vec4 :location 8)
              (joint :vec4 :location 9 :interpolation :flat)
              (bed-gaps :vec4 :location 10)
              (centre-rel :vec3 :location 11 :interpolation :flat))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (scree-counts :storage-buffer :binding 13 :element :uint)
                 (scree-shapes :storage-buffer :binding 14 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (world-position (+ eye relative))
         (to-eye (* -1.0 relative))
         (dist (max (sqrt (dot to-eye to-eye)) 0.001))
         (view (/ to-eye dist))
         (light (swizzle sun-direction :xyz))
         (dx (derivative-x relative))
         (dy (derivative-y relative))
         (facet-raw (boulder-normal (cross3 dx dy) smooth-normal))
         (facet-n (if (< (dot facet-raw view) 0.0) (* -1.0 facet-raw) facet-raw))
         (sn0 (boulder-normal smooth-normal facet-n))
         (sn (if (< (dot sn0 view) 0.0) (* -1.0 sn0) sn0))
         (n-base (boulder-normal (mix sn facet-n 0.67) sn))
         (local (swizzle slab :xyz))
         (radius (swizzle slab :w))
         (wp (+ local (swizzle joint :xyz)))
         (seed (swizzle joint :w))
         (area (sqrt (max (dot dx dx) (dot dy dy))))
         (detail (- 1.0 (smoothstep 0.004 0.021 area)))
         (patches (stone-noise (* wp 2.7)))
         (moss-tuft (stone-noise (* wp 8.2)))
         (grain (stone-noise (* wp 22.0)))
         (speck (only-where (> detail 0.001) 0.5
                  (mix 0.5 (stone-noise (* wp 72.0)) detail)))
         (chips (only-where (> detail 0.001) 0.5
                  (mix 0.5 (stone-noise (* wp 162.0)) detail)))
         ;; An inclined joint, displaced a little where it passes a
         ;; different mineral. Its edge turns down into the dark seam.
         (bearing (* 6.2831853 (fract (* seed 4.81))))
         (slope (mix -1.32 1.45 (fract (* seed 12.79))))
         (plane (normalize (vec3 (cos bearing) slope (sin bearing))))
         (vein (+ (dot local plane)
                  (* radius 0.81 (- (fract (* seed 3.11)) 0.51))
                  (* 0.041 (- patches 0.5))
                  (* 0.023 (- moss-tuft 0.5))
                  (* 0.006 (- grain 0.5))))
         (gap (abs vein))
         (exposed (* (smoothstep 0.21 0.55 radius)
                     (smoothstep 0.09 0.46 (fract (* 5.29 seed)))
                     (smoothstep 0.14 0.42 moss-tuft)))
         (crack (* exposed (- 1.0 (smoothstep 0.001 0.011 gap))))
         (incision (* exposed (- 1.0 (smoothstep 0.0 0.028 gap))))
         ;; A thin polished lip at the water, with dampness drawn up
         ;; along joints and a broken edge through the mineral grains.
         (near-bed (swizzle bed-gaps :w))
         (soil-height (swizzle bed-gaps :x))
         (water-height (swizzle bed-gaps :y))
         (shore (* near-bed (swizzle bed-gaps :z)))
         (wick (+ 0.035 (* 0.082 patches) (* 0.055 moss-tuft)
                  (* 0.066 incision) (* 0.041 (- grain 0.5))
                  (* 0.015 (- speck 0.5))))
         (wash (* shore (- 1.0 (smoothstep (- wick 0.033)
                                           (+ wick 0.037) water-height))))
         (film (* shore (- 1.0 (smoothstep 0.005 0.047 water-height))))
         (damp (max (* wash 0.87) (smoothstep 0.16 0.82 moisture)))
         (upward (swizzle n-base :y))
         (moss-h (+ (* 0.49 patches) (* 0.27 moss-tuft)
                    (* 0.24 grain) (* 0.24 (- speck 0.5))
                    (* 0.142 damp) (* 0.12 (- seed 0.5))))
         (shelf (smoothstep 0.24 0.80 upward))
         (moss-mask (* shelf (smoothstep 0.612 0.705 moss-h)
                       (mix 0.25 1.0 damp) (- 1.0 (* 0.93 film))))
         (moss-dome (smoothstep 0.21 0.87
                                (+ (* 0.53 moss-tuft) (* 0.38 speck)
                                   (* 0.23 grain))))
         (moss-col (* (mix (srgb (vec3 0.15 0.16 0.063))
                           (srgb (vec3 0.40 0.414 0.149)) moss-dome)
                      (+ 0.68 (* 0.63 chips))))
         ;; Granitic light feldspar, ink-dark biotite and amber grains.
         (feldspar (smoothstep 0.55 0.84 (+ speck (* 0.18 (- grain 0.5)))))
         (biotite (- 1.0 (smoothstep 0.145 0.416 chips)))
         (warmth (* (smoothstep 0.35 0.85 moss-tuft)
                    (smoothstep 0.26 0.67 seed)))
         (feldspar-col (mix (srgb (vec3 0.88 0.81 0.71))
                            (srgb (vec3 0.86 0.59 0.38)) warmth))
         (cool (mix (vec3 1.06 1.01 0.92) (vec3 1.29 1.05 0.89) warmth))
         (stone-base (* (mix (* albedo cool) feldspar-col
                              (* 0.62 feldspar))
                        (- 1.0 (* 0.67 biotite))
                        (+ 0.85 (* 0.50 (- patches 0.5))
                           (* 0.57 (- grain 0.5)) (* 0.48 (- speck 0.5)))
                        (- 1.0 (* 0.79 crack))))
         ;; Lichen grows on both the sunlit face and the shelves.
         (scab (stone-noise (+ (* wp 11.6) (vec3 2.3 13.2 49.0))))
         (lichen (+ (* 0.61 scab) (* 0.28 (- 1.0 moss-tuft))
                    (* 0.11 grain)
                    (* 0.19 (- speck 0.5)) (* 0.11 (- chips 0.5))))
         (colony (* (smoothstep 0.64 0.69 lichen)
                    (smoothstep -0.64 0.21 upward)
                    (mix (smoothstep 0.0 0.42 rise)
                         (smoothstep 0.003 0.15 soil-height) near-bed)
                    (- 1.0 (* 0.87 wash))))
         (crust (- 1.0 (smoothstep 0.66 0.74 lichen)))
         (lichen-color (mix (srgb (vec3 0.69 0.69 0.54))
                            (srgb (vec3 0.85 0.64 0.31))
                            (smoothstep 0.66 0.81 patches)))
         (rock-lichen (mix stone-base
                           (* lichen-color (+ 0.72 (* 0.57 crust)
                                              (* 0.57 (- speck 0.5))))
                           (* 0.89 colony)))
         (old-wet (* (smoothstep 0.34 0.82 moisture)
                     (- 1.0 (smoothstep 0.06 0.49 rise))))
         ;; Shade the walls of a joint on both sides. A chip on the
         ;; bank can sit in the shadow of a much larger neighbour.
         (neighbour (contact-near relative centre-rel))
         (joint-gap (swizzle neighbour :x))
         (pinch (- 1.0 (smoothstep -0.01 0.067 joint-gap)))
         (pool (clamp (- 1.0 (* 3.65 joint-gap)) 0.0 1.0))
         (side-shadow (* (swizzle neighbour :w)
                         (+ (* 0.31 pinch) (* 0.69 pool pool))))
         (chips-ao (scree-occlusion relative centre-rel))
         (depth (clamp (* radius 0.27) 0.015 0.39))
         (seat (smoothstep -0.014 depth soil-height))
         (contact (mix (smoothstep -0.03 0.41 rise) seat near-bed))
         (wicked (* damp 0.74 (- 1.0 contact)))
         (wet-collar (max wash (mix old-wet wicked near-bed)))
         (surface (* (mix rock-lichen moss-col moss-mask)
                     (mix 1.0 (mix 0.44 0.28 wash) wet-collar)
                     (mix (mix 0.36 0.51 near-bed) 1.0 contact)
                     (- 1.0 (* 0.33 side-shadow))
                     (- 1.0 (* 0.26 chips-ao))))
         ;; Height in metres. Convert its two screen differences back
         ;; to a tangent gradient; the determinant can vanish on a
         ;; silhouette. All differences stay in the local frame.
         (relief-h (+ (* 0.012 (- patches 0.5)) (* -0.011 incision)
                      (* 0.004 (- grain 0.5)) (* 0.0012 (- speck 0.5))
                      (* 0.0007 (- chips 0.5)) (* 0.0018 colony)
                      (* 0.011 moss-mask)))
         (tangent-x (cross3 dy n-base))
         (tangent-y (cross3 n-base dx))
         (d (dot dx tangent-x))
         (slope-n (* (+ (* (derivative-x relief-h) tangent-x)
                        (* (derivative-y relief-h) tangent-y))
                     (/ d (max 1.0e-18 (* d d)))))
         (bump-fade (- 1.0 (smoothstep 0.03 0.12 area)))
         (bump (* slope-n (/ bump-fade
                             (sqrt (+ 1.0 (* 1.4 (dot slope-n slope-n)))))))
         (n (boulder-normal (- n-base bump) sn))
         ;; Snow hangs over the rock with a thin, cool lip. Leave a
         ;; sliver of shade below it where granite shows through. The
         ;; fractures and lichen underneath cannot darken the crown.
         (round (boulder-normal (swizzle crown :xyz) sn))
         (level (+ (* 0.69 (swizzle round :y)) (* 0.31 (swizzle n :y))
                   (* 0.18 (- patches 0.5))
                   (* bump-fade (+ (* 0.091 (- moss-tuft 0.5))
                                   (* 0.061 (- grain 0.5))))))
         (settled (swizzle crown :w))
         (cap (* settled (smoothstep 0.178 0.32 level)))
         (lip (* settled (smoothstep 0.07 0.185 level)
                 (- 1.0 (smoothstep 0.21 0.40 level))))
         (cold (smoothstep 0.25 0.66 level))
         (drift (+ (mix (vec3 0.57 0.71 0.83) (vec3 0.88 0.929 0.96) cold)
                   (* (vec3 0.09 0.065 0.035) (- patches 0.5))))
         (surface (mix (* surface (- 1.0 (* 0.42 lip))) drift cap))
         (powder-n (boulder-normal (+ round (vec3 0.0 0.48 0.0)
                                     (* -0.21 bump)) round))
         (n (boulder-normal (mix n powder-n cap) sn))
         (rock-mode (swizzle sky-pole :w))
         (bare (* (- 1.0 cap) (- 1.0 moss-mask)
                  (smoothstep 0.16 0.60 radius)))
         (skin (read-stone wp n-base view light area dist bare rock-mode))
         (fissure (stone-hit-recess skin))
         (surface (* surface (mix (vec3 1.0 1.0 1.0)
                                  (stone-hit-mineral skin) 0.46)
                     (- 1.0 (* 0.53 fissure))))
         (n (if (> rock-mode 1.5)
                (boulder-normal (+ n (stone-hit-tilt skin)) sn) n))
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z) 0.0))
         (opp-h (horizon-at ha hb (* -1.0 light)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         ;; Keep the receiver in the eye frame. At boot height the old
         ;; inset bias alone could clear a whole pebble. Use the actual
         ;; supporting face, not the pitted mineral normal, for a small
         ;; displacement out of the triangle under a raking sun.
         (graze (- 1.0 (max 0.0 (dot facet-n light))))
         (close (- 1.0 (smoothstep 9.0 21.0 dist)))
         (receiver (+ relative (* facet-n (* 0.021 close graze))))
         (bias (mix 0.5 (+ 0.081 (* 0.12 graze)) close))
         (lit (* (sun-lit-relative shadow-map shadow-compare receiver
                                   world-position bias 0.5)
                 h-lit))
         (visibility (* (mix 0.05 1.0 lit) (stone-hit-light skin)))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (sun-light (swizzle sun-diffuse :xyz))
         (indirect (world-sky-indirect (swizzle ambient :xyz) sun-light light
                                       (swizzle sky-sun :xyz) overcast n
                                       gi-sample (swizzle canopy-info :y)
                                       (swizzle canopy-info :z)
                                       (swizzle world-gi :z)
                                       (swizzle world-gi :w) h-lit opp-h
                                       (default-bounce-albedo world-position
                                                              relief)
                                       lit 0.0))
         ;; Glossy wet riverside sheen, subtle granite quartz/mica sparkle on
         ;; dry sunlit facets, and soft velvety rim glow on sunlit moss cushions.
         (half-v (boulder-normal (+ light view) light))
         (ndoth (max (dot n half-v) 0.0))
         (wet-spec (* (swizzle sun-specular :xyz)
                      (expt ndoth 54.0)
                      wet-collar (- 1.0 moss-mask) (- 1.0 cap)
                      visibility 0.52))
         (mica-glint (* (swizzle sun-specular :xyz)
                        (expt ndoth 96.0)
                        (smoothstep 0.72 0.94 speck)
                        (- 1.0 moss-mask) (- 1.0 cap)
                        (- 1.0 overcast) visibility 0.24))
         (moss-sheen (* sun-light moss-col
                        (expt (clamp (- 1.0 (max (dot n view) 0.0)) 0.0 1.0)
                              2.2)
                        moss-mask (- 1.0 cap) visibility 0.34))
         (crevice-ao (- 1.0 (* 0.48 crack (- 1.0 moss-mask) (- 1.0 cap))))
         (lambert (clamp (dot n light) 0.0 1.0))
         (response (snow-light cap 0.0 0.0 n light view
                               lambert visibility overcast))
         (ao (* (mix (mix 0.58 0.22 near-bed) 0.96 contact) crevice-ao
                (- 1.0 (* 0.67 side-shadow)) (- 1.0 (* 0.51 fissure))
                (- 1.0 (* 0.78 chips-ao))))
         (diffuse (+ (* sun-light (swizzle response :w) crevice-ao)
                     (* indirect ao (swizzle response :xyz))
                     (lamp-light lamp lamp-color world-position n)))
         (polish (max (* 0.65 feldspar)
                      (smoothstep 0.04 0.34 (dot (stone-hit-tilt skin)
                                                 (stone-hit-tilt skin)))))
         (dry (mix (mix 0.74 0.42 polish) 0.95 (max colony fissure)))
         (rough (mix (mix dry (mix 0.21 0.10 film) wet-collar)
                     0.92 (max moss-mask cap)))
         (nx (derivative-x n))
         (ny (derivative-y n))
         (variance (min (* 0.5 (+ (dot nx nx) (dot ny ny))) 0.18))
         (seen (sqrt (sqrt (+ (* rough rough rough rough) variance))))
         (sky-open (world-sky-open gi-sample (swizzle canopy-info :y)
                                   (swizzle world-gi :z)
                                   (swizzle world-gi :w) overcast 0.0))
         (shaded
           (+ moss-sheen
              (if (> rock-mode 0.5)
                  (swizzle
                    (material-light surface (vec4 0.0 seen 0.0 0.0)
                                    n view light diffuse
                                    (* (swizzle sun-specular :xyz) visibility)
                                    (swizzle ambient :xyz)
                                    (swizzle sky-sun :xyz)
                                    (swizzle fog-color :xyz)
                                    (swizzle sun-direction :w)
                                    (swizzle relief :w)
                                    (* sky-open ao (- 1.0 (* 0.75 rough)))
                                    1.0 0.0)
                    :xyz)
                  (+ (* surface diffuse) wet-spec mica-glint)))))
    (set-output color
      (vec4 (scree-view
             (contact-view
              (if (and (> near-bed 0.0)
                       (< (mix soil-height water-height shore) joint-gap))
                  (vec4 (mix soil-height water-height shore)
                        (if (> shore 0.5) 1.0 2.0)
                        (swizzle neighbour :z) near-bed)
                  neighbour)
              (stone-view
                (hazed shaded world-position eye fog-color
                       (swizzle sky-sun :xyz) relief)
                skin rock-mode)
              area)
             (swizzle neighbour :z) chips-ao)
            1.0))
    (surface-motion (stone-motion here then skin previous-view-proj)
                    surface n (if (> rock-mode 0.5) seen
                                   (mix 0.81 0.39 wet-collar)))))

(define-shader-program boulders
  :vertex boulders-vertex
  :fragment boulders-fragment)
(define-shader-program boulders-guided
  :vertex boulders-vertex
  :fragment boulders-fragment-guided)

(define-shader boulders-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((caster :uniform-block :binding 0 :members #.*caster*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (rocks :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (corners :storage-buffer :binding 5 :element :vec4)))
  (let* ((row (boulder-row instance-index))
         (rock (buffer-element rocks row))
         (b (shape-boulder rock (buffer-element rocks (+ row (uint 1)))
                           (buffer-element rocks (+ row (uint 2)))
                           (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                      (assume-quantity
                                       (swizzle focus :xyz)
                                       :quantity :world-position :unit :metre)))))
    (let* ((unit (normalize (swizzle (buffer-element corners vertex-index) :xyz)))
           (offset (boulder-offset b (boulder-sculpt b unit)))
           (rel (- (boulder-shape-centre b) (swizzle focus :xyz))))
      (set-output clip-position
                  (clip (* light-view (vec4 (+ rel offset) 1.0))
                        (vec2 0.0 0.0))))))

(define-shader-program boulders-shadow
  :vertex boulders-shadow-vertex)

