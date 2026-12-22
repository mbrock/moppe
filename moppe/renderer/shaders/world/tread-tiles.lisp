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
          ;; Beyond 4.5 m plus one diagonal of a control quad the
          ;; signed section cannot reach any displaced vertex.
          (reach (+ 4.51 (* 1.415 (swizzle window :z))))
          (sample (worn-way p (< (dot xz xz) (* reach reach))))
          (lane (tread-frame-location sample))
          (on (swizzle lane :x))
          (half (swizzle lane :z)))
     (make-ribbon-node
       :location (vec4 (swizzle xz :x)
                       (- ,height (swizzle camera-position :y))
                       (swizzle xz :y) 0.01)
       :lane (vec4 (swizzle lane :xyz) 0.0)
       :measure (vec4 0.0 on 0.0
                     (if (> half 0.0) (- -1.0 (tread-frame-faint sample))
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
      (save-control (ribbon-control t)))))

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

;;; The diagonal runs from top-right to bottom-left, as in the
;;; triangle strip of the ribbon. Interpolate from just three corners.
(define-shader-abstraction tile-value (first second third weights channel)
  `(let* ((p (buffer-element nodes (+ ,first (uint ,channel))))
          (q (buffer-element nodes (+ ,second (uint ,channel))))
          (s (buffer-element nodes (+ ,third (uint ,channel)))))
     (+ (* p (swizzle ,weights :x))
        (* q (swizzle ,weights :y))
        (* s (swizzle ,weights :z)))))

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
          (weights (if tail (vec3 (- (+ u v) 1.0) (- 1.0 v) (- 1.0 u))
                           (vec3 (- 1.0 u v) u v)))
          (site (tile-value first second third weights 0))
          (lane (tile-value first second third weights 1))
          (measure (tile-value first second third weights 2))
          (history (tile-value first second third weights 3))
          (relative (swizzle site :xyz))
          (r2 (dot relative relative))
          (here (+ (swizzle camera-position :xz) (swizzle relative :xz)))
          (field (> (swizzle grid :z) 0.5))
          (trail (and (< (swizzle measure :w) -0.5)
                      (> (swizzle lane :z) 0.01)))
          (along (swizzle lane :x))
          (side (swizzle lane :y))
          (half (swizzle lane :z))
          (passage (swizzle history :zw))
          (faint (step 1.5 (- 0.0 (swizzle measure :w))))
          (solid (and (> (swizzle site :w) 0.003)
                      (< (swizzle site :w) 0.5)))
          (loose (or trail field (< (swizzle lane :w) 0.0)))
          (pavement
            (only-where (and solid (> (swizzle lane :w) 0.0) (< r2 64.0))
              0.0 (* (swizzle lane :w)
                     (wearing-relief relative along side half measure
                                     r2 passage))))
          (height
            (only-where (and solid loose (< r2 81.0)) 0.0
              (let* ((trace (tyre-contact relative 0.0 0.0 1.0))
                     (rut (only-where trail 0.0
                            (swizzle (old-rut here along side half
                                              (swizzle measure :y) faint
                                              passage 0.0) :z)))
                     (rim (only-where trail (- (abs side) half
                                                (swizzle measure :z))
                            (path-margin here side along half faint passage)))
                     (bed (only-where trail 0.0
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
                                (mixing (if trail
                                           (grit-share
                                             (abs (wheel-line along side half))
                                             rim (swizzle passage :x))
                                           (road-grit along side half
                                             (swizzle measure :w))))
                                (cover (- 1.0 (smoothstep 0.018 0.18 rim)))
                                (sod (if trail (turf-layer rim) 0.0))
                                (tuft (only-where (> sod 0.0) 0.0
                                        (turf-relief (turf-sample phase lod)))))
                           (+ (* mixing (swizzle chips :z)
                                 (if trail 1.0 cover))
                              (* sod tuft)
                              (* 0.86 cover (swizzle fines :z))))))
                     (contact (+ grains rut (swizzle trace :w))))
                (if field
                    (* (- 1.0 (smoothstep 6.25 20.25 r2))
                       (+ bed contact))
                    (+ (* (- 1.0 (smoothstep 25.0 81.0 r2)) bed)
                       (* (- 1.0 (smoothstep 8.0 36.0 r2))
                          contact)))))))
     (make-ribbon-node :location
                       (+ site (vec4 0.0 (* join (+ pavement height)) 0.0 0.0))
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

;;; The ungraded section keeps all the ordinary ground material,
;;; down to its cover and wetness. Only the sampled surface changes.
(define-shader tread-floor-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world :vec3 :location 0)
               (local-position :vec3 :location 1)
               (field-uv :vec2 :location 2)
               (here :vec4 :location 3)
               (then :vec4 :location 4))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (ribbon :uniform-block :binding 2 :members #.*ribbon*)
                 (tiles :storage-buffer :binding 6 :element :vec4)
                 (nodes :storage-buffer :binding 8 :element :vec4)
                 (detail :texture-2d :binding 3)
                 (linear-repeat :sampler :binding 1)
                 (contacts :storage-buffer :binding 12 :element :vec4)))
  (let* ((rel (swizzle (ribbon-node-location (tile-surface)) :xyz))
         (eye (swizzle camera-position :xyz))
         (previous (swizzle previous-camera-position :xyz))
         (position (+ rel eye))
         (current (* view-proj (vec4 rel 1.0)))
         (period (* (swizzle size :xy) (swizzle scale :xz))))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output world position)
    (set-output local-position rel)
    (set-output field-uv (/ (swizzle position :xz) period))
    (set-output here current)
    (set-output then (* previous-view-proj (vec4 (+ rel (- eye previous)) 1.0)))))

(define-shader-program tread-floor
  :vertex tread-floor-vertex :fragment terrain-fragment)
(define-shader-program tread-floor-guided
  :vertex tread-floor-vertex :fragment terrain-fragment-guided)
(define-shader-program tread-floor-live
  :vertex tread-floor-vertex :fragment terrain-live-fragment)
(define-shader-program tread-floor-live-guided
  :vertex tread-floor-vertex :fragment terrain-live-fragment-guided)
