;;; Near ground. Keep a small window of surveyed control vertices,
;;; then evaluate the finer skin in camera-relative metres. The window
;;; is selected by TreadTiles. All three uses (ordinary ribbon, camera
;;; detail and shadow) start from exactly the same parent triangles.
;;;
;;; Compute the survey at most once per control vertex. Almost all the
;;; work in that query belongs to cut and fill, competing alignments,
;;; and their grades. None of it needs repeating under each millimetre
;;; of a tread block.

(define-shader-abstraction floor-control (height)
  `(let* ((origin (swizzle window :xy))
          (offset (* coords (swizzle window :z)))
          (p (+ origin offset))
          (xz (+ (- origin (swizzle camera-position :xz)) offset))
          ;; Keep the survey to the mosaic's rim. The displaced mesh
          ;; and its surface material read the same triangle, even
          ;; beyond the 4.5 m reach of the actual relief.
          (sample (worn-way p t))
          (lane (tread-frame-location sample))
          (on (swizzle lane :x))
          (half (swizzle lane :z)))
     (make-ribbon-node
       :location (vec4 (swizzle xz :x)
                       (- ,height (swizzle camera-position :y))
                       (swizzle xz :y) 0.01)
       :lane (vec4 (swizzle lane :xyz) 0.0)
       ;; Negative shoulder distinguishes the ungraded patch. The
       ;; first lane records how much of a triangle belongs to a path.
       :measure (vec4 (step 0.01 half) on -1.0
                     (if (> half 0.0) (tread-frame-code sample)
                         0.0))
       :history (tread-frame-history sample))))

(define-shader-abstraction save-control (source)
  `(let* ((node ,source)
          (out (* (uint 4) (+ vertex-index (uint (swizzle grid :z))))))
     (set-buffer-element nodes out (ribbon-node-location node))
     (set-buffer-element nodes (+ out (uint 1)) (ribbon-node-lane node))
     (set-buffer-element nodes (+ out (uint 2)) (ribbon-node-measure node))
     (set-buffer-element nodes (+ out (uint 3)) (ribbon-node-history node))))

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *survey-resources*
    '((frame :uniform-block :binding 0 :members #.*frame*)
      (terrain :uniform-block :binding 1 :members #.*terrain*)
      (weather :uniform-block :binding 7 :members #.*rain*)
      (heights :texture-2d :binding 0)
      (normals :texture-2d :binding 1)
      (fine-heights :texture-2d :binding 2)
      (ground :texture-2d :binding 7)
      (snow-pack :texture-2d :binding 13)
      (linear-repeat :sampler :binding 1)
      (road-segments :storage-buffer :binding 3 :element :vec4)
      (road-index :storage-buffer :binding 4 :element :uint)
      (ribbon-instances :storage-buffer :binding 6 :element :vec4)
      (nodes :storage-buffer :binding 8 :element :vec4
             :access :read-write))))

(define-shader tread-survey-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources #.*survey-resources*)
  (let* ((vertex-index (swizzle invocation :x))
         (instance-index (* (swizzle invocation :y) (uint 2)))
         (grid (buffer-element ribbon-instances (+ instance-index (uint 1)))))
    (when (< vertex-index (uint (* (swizzle grid :x) (swizzle grid :y))))
      (save-control (ribbon-control)))))

(define-shader-program tread-survey
  :compute tread-survey-compute)

;;; A group covers 8 x 8 control vertices. At a 4.88 m parent pitch
;;; they all read the same four elevations. Sample those nodes once,
;;; including cut, snow and tracks. One-to-one grids take a single
;;; height per vertex. Other refinements need at most 5 x 5 parents.
(define-shader field-survey-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id)
              (local :uint :built-in :local-invocation-index))
     :shared ((levels :float 64))
     :resources #.*survey-resources*)
  (let* ((window (buffer-element ribbon-instances (uint 0)))
         (grid (buffer-element ribbon-instances (uint 1)))
         (division (swizzle window :w))
         (single (= division 1.0))
         (x (swizzle invocation :x))
         (y (swizzle invocation :y))
         (coords (vec2 (float x) (float y)))
         (group (* 8.0 (floor (* 0.125 coords))))
         (first (floor (/ group division)))
         (span (if single (uint 8)
                   (uint (+ 1.0 (max 1.0 (floor (/ 8.0 division)))))))
         (pitch (* 0.25 (swizzle scale :x)))
         (base (floor (+ (/ (swizzle window :xy) pitch) (vec2 0.5 0.5)))))
    (when (< local (* span span))
      (let* ((p (vec2 (float (mod local span)) (float (/ local span))))
             (at (* 0.25 (+ base first p)))
             (h (survey-height at :floor)))
        (set-shared-element levels local h)))
    (workgroup-barrier)
    (when (and (< x (uint (swizzle grid :x)))
               (< y (uint (swizzle grid :y))))
      (let* ((vertex-index (+ x (* (uint (swizzle grid :x)) y)))
             (q (- (/ coords division) first))
             (u (uint (swizzle q :x)))
             (v (uint (swizzle q :y)))
             (a (+ u (* v span)))
             (b (+ a span))
             (level
               (only-where (not single) (shared-element levels a)
                 (on-lattice (shared-element levels a)
                   (shared-element levels (+ a (uint 1)))
                   (shared-element levels b)
                   (shared-element levels (+ b (uint 1))) (fract q)))))
        (save-control (floor-control level))))))

(define-shader-program field-survey
  :compute field-survey-compute)

;;; Each edge packs two step sizes in base 128. A 64-interval
;;; tile meeting a 16-interval tile retains every fourth edge vertex.
;;; Repeated indices describe degenerate triangles on the fine side.
(define-shader-function tile-tick (tick cross-tick limit pair)
  (let* ((back (floor (/ pair 128.0)))
         (front (- pair (* back 128.0)))
         (stride (if (= cross-tick 0.0) front
                     (if (= cross-tick limit) back 1.0))))
    (/ (* stride (floor (+ 0.5 (/ tick stride)))) limit)))

(define-shader-abstraction tile-surface ()
  `(let* ((tile (buffer-element tiles instance-index))
          (n (uint (swizzle grid :x)))
          (column (float (mod vertex-index n)))
          (row (float (/ vertex-index n)))
          (limit (- (swizzle grid :x) 1.0))
          (u (tile-tick column row limit (swizzle tile :z)))
          (v (tile-tick row column limit (swizzle tile :w)))
          ;; Fractional column bits mark real ends, forks or a
          ;; fallback to the unsplit mesh. Taper only those edges.
          (ends (* 4.0 (fract (swizzle tile :y))))
          (open-in (> (fract (* ends 0.5)) 0.25))
          (open-out (> ends 1.5))
          (join (* (if open-in (smoothstep 0.0 0.6 v) 1.0)
                   (if open-out (- 1.0 (smoothstep 0.4 1.0 v)) 1.0)))
          (tail (> (+ u v) 1.0))
          (a (uint (swizzle tile :x)))
          (b (+ a (uint 1)))
          (c (+ a (uint (swizzle tile :y))))
          (d (+ c (uint 1)))
          (first (* (uint 4) (if tail d a)))
          (second (* (uint 4) b))
          (third (* (uint 4) c))
          (weights (tile-weights u v))
          (site (tile-value first second third weights 0))
          (lane (tile-value first second third weights 1))
          (measure (tile-value first second third weights 2))
          (history (tile-value first second third weights 3))
          (relative (swizzle site :xyz))
          (r2 (dot relative relative))
          (here (+ (swizzle camera-position :xz) (swizzle relative :xz)))
          (field (> (swizzle grid :z) 0.5))
          (solid (and (> (swizzle site :w) 0.003)
                      (< (swizzle site :w) 0.5)))
          (survey (carried-tread relative lane measure history
                                  (and solid (< r2 36.0))))
          (reading (tread-frame-location survey))
          (along (swizzle reading :x))
          (side (swizzle reading :y))
          (half (swizzle reading :z))
          (trail (> half 0.01))
          (along (if trail along (swizzle lane :x)))
          (side (if trail side (swizzle lane :y)))
          (half (if trail half (swizzle lane :z)))
          (passage (swizzle (tread-frame-history survey) :zw))
          (code (tread-frame-code survey))
          (loose (or trail field (< (swizzle lane :w) 0.0)))
          (pavement
            (only-where (and solid (not trail)
                             (> (swizzle lane :w) 0.0) (< r2 64.0))
              0.0 (* (swizzle lane :w)
                     (wearing-relief relative along side half measure
                                     r2 (swizzle history :zw)))))
          ;; Between the survey's columns an unsealed bed has its exact
          ;; section. At a control vertex the two agree, so the finer
          ;; tiles close against the plain ribbon by themselves.
          (carriage (and solid (not field) (< (swizzle lane :w) 0.0)
                         (>= (swizzle measure :w) 0.0)))
          (bed
            (roadbed-where carriage (swizzle lane :x) (swizzle lane :y)
              (swizzle lane :z) (max 0.01 (swizzle measure :z))
              (only-where carriage (vec4 0.0 0.0 0.0 0.0)
                (carried-ground (swizzle measure :w) (swizzle lane :x)))
              (only-where carriage (vec2 0.0 0.0)
                (carried-cover (swizzle measure :w) (swizzle lane :x)))))
          (shape
            (only-where carriage 0.0
              (let* ((known
                       (+ (* (swizzle weights :x)
                             (unpack-bed-relief
                               (swizzle (buffer-element nodes
                                          (+ first (uint 3))) :z)))
                          (* (swizzle weights :y)
                             (unpack-bed-relief
                               (swizzle (buffer-element nodes
                                          (+ second (uint 3))) :z)))
                          (* (swizzle weights :z)
                             (unpack-bed-relief
                               (swizzle (buffer-element nodes
                                          (+ third (uint 3))) :z))))))
                (* (swizzle known :y)
                   ;; Farther off a root is narrower than a triangle, and
                   ;; would break into beads. Its shading is enough there.
                   (- (roadbed-height bed)
                      (* (roadbed-knot bed) (smoothstep 5.0 14.0 r2))
                      (swizzle known :x))))))
          (height
            (only-where (and solid loose (< r2 81.0)) 0.0
              (let* ((trace (tyre-contact relative 0.0 0.0 1.0))
                     (rut (only-where trail 0.0
                            (swizzle (old-rut here along side half
                                              (swizzle reading :w) code
                                              passage 0.0) :z)))
                     (rim (only-where trail (- (abs side) half
                                                (swizzle measure :z))
                            (path-margin here side along half passage)))
                     (bank (only-where trail 0.0
                            (swizzle (bank-section here side half passage rim)
                                     :x)))
                     ;; One metre of shattered gravel over finer sand.
                     ;; Both casts keep their solid volume below grade.
                     (grains
                       (only-where (and (< r2 36.0) (or trail (not field)))
                         0.0
                         (let* ((phase (grain-phase relative
                                       (swizzle camera-position :xyz)))
                                (lod (+ 0.8 (* 0.24 r2)))
                                (chips (grit-at phase lod))
                                (fines (sand-at phase (+ lod 2.0)))
                                (strip (cart-sod along side half
                                            (if trail (path-print code) 0.0)))
                                (median (swizzle strip :x))
                                (mixing (if trail
                                           (grit-share
                                             (abs (wheel-line along side half
                                                    (path-print code)))
                                             rim (swizzle passage :x))
                                           (roadbed-grit bed)))
                                (cover (- 1.0 (smoothstep 0.018 0.18 rim)))
                                (sod (if trail (max median (turf-layer rim))
                                         0.0))
                                (tuft (only-where (> sod 0.0) 0.0
                                        (turf-relief (turf-sample phase lod)))))
                           (+ (swizzle strip :y)
                              (* mixing (- 1.0 (* 0.77 median))
                                 (swizzle chips :z)
                                 (if trail 1.0 cover))
                              (* sod tuft)
                              (* 0.86 cover (swizzle fines :z))))))
                     (contact (+ grains rut (swizzle trace :w))))
                (if (or field (and trail (>= (swizzle measure :w) 0.0)))
                    (* (- 1.0 (smoothstep 6.25 20.25 r2))
                       (+ (* (tread-frame-support survey)
                             (+ bank grains rut))
                          (swizzle trace :w)))
                    (+ (* (- 1.0 (smoothstep 25.0 81.0 r2)) bank)
                       (* (- 1.0 (smoothstep 8.0 36.0 r2))
                          contact)))))))
     (make-ribbon-node :location
                       (+ site (vec4 0.0 (* join (+ pavement shape height)) 0.0 0.0))
                       :lane lane :measure measure :history history)))

(define-shader tread-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world :vec3 :location 0)
               (local-position :vec3 :location 1)
               (field-uv :vec2 :location 2)
               (here :vec4 :location 3)
               (then :vec4 :location 4)
               (lift :float :location 5 :clip-min 0.004)
               (paving :vec4 :location 6)
               (run-info :vec4 :location 7)
               (way :vec4 :location 8))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (ribbon :uniform-block :binding 2 :members #.*ribbon*)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (tiles :storage-buffer :binding 6 :element :vec4)
                 (nodes :storage-buffer :binding 8 :element :vec4)
                 (detail :texture-2d :binding 3)
                 (linear-repeat :sampler :binding 1)
                 (contacts :storage-buffer :binding 12 :element :vec4)))
  (project-ribbon (tile-surface)))

(define-shader-program tread
  :vertex tread-vertex :fragment road-ribbon-fragment)
(define-shader-program tread-guided
  :vertex tread-vertex :fragment road-ribbon-fragment-guided)
(define-shader-program tread-loose
  :vertex tread-vertex :fragment loose-fragment)
(define-shader-program tread-loose-guided
  :vertex tread-vertex :fragment loose-fragment-guided)
(define-shader-program tread-field
  :vertex tread-vertex :fragment field-fragment)
(define-shader-program tread-field-guided
  :vertex tread-vertex :fragment field-fragment-guided)
(define-shader-program tread-live
  :vertex tread-vertex :fragment road-ribbon-live-fragment)
(define-shader-program tread-live-guided
  :vertex tread-vertex :fragment road-ribbon-live-fragment-guided)

(define-shader tread-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (lift :float :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (ribbon :uniform-block :binding 2 :members #.*ribbon*)
                 (caster :uniform-block :binding 5 :members #.*caster*)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (tiles :storage-buffer :binding 6 :element :vec4)
                 (nodes :storage-buffer :binding 8 :element :vec4)
                 (detail :texture-2d :binding 3)
                 (linear-repeat :sampler :binding 1)
                 (contacts :storage-buffer :binding 12 :element :vec4)))
  (let* ((site (ribbon-node-location (tile-surface)))
         (offset (- (swizzle camera-position :xyz) (swizzle focus :xyz))))
    (set-output lift (swizzle site :w))
    (set-output clip-position
                (clip (* light-view
                         (vec4 (+ (swizzle site :xyz) offset) 1.0))
                      (vec2 0.0 0.0)))))

;;; Clip the shadow to the same exposed face as the colour pass.
(define-shader tread-shadow-fragment
    (:stage :fragment
     :inputs ((lift :float :location 0))
     :outputs ())
  (when (< lift 0.004) (discard)))

(define-shader-program tread-shadow
  :vertex tread-shadow-vertex
  :fragment tread-shadow-fragment)
