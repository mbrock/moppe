;;; -- boulders ---------------------------------------------------------------
;;;
;;; Three nested icospheres share a sculpt in the rock's local frame.
;;; Each refinement begins on the previous hull, including its snow cap.
;;; Record rows are centre and radius,
;;; ground normal and moisture, then seed bits, bed strike and limestone.
;;; Dry chips worked out of a road carry a negative mineral source in
;;; place of moisture. They have no moss. Water still stains them.

(define-shader-function rock-pixels (radius delta cull)
  (/ (* radius 0.5 (swizzle cull :z) (swizzle cull :w))
     (max (sqrt (dot delta delta)) 0.6)))

;;; Non-overlapping bands. At most one generation of edges moves at once.
;;; The cull and the vertex pass use the same lens and the same centre.
(define-shader-function rock-levels (pixels)
  (vec2 (smoothstep 3.75 7.5 pixels) (smoothstep 11.0 21.0 pixels)))

;;; In the orthographic sun map the cost of dropping an edge depends on
;;; its size in shadow texels. Keep large silhouettes even outside the
;;; inset. Finish each split *before* the stone reaches the finer map, so
;;; the two shadow projections always share a complete hull in the overlap.
(define-shader-function rock-shadow-levels (clip radius cull window)
  (let* ((centre (* (- (swizzle window :xy) (vec2 0.5 0.5)) (vec2 2.0 -2.0)))
         (extent (/ (vec2 1.0 1.0) (swizzle window :zw)))
         (d (/ (- (abs (- (swizzle clip :xy) centre)) extent) (swizzle cull :xy)))
         (gap (- (max (swizzle d :x) (swizzle d :y)) (+ (* 2.1 radius) 0.1)))
         (texels (* 0.5 radius (swizzle cull :z) (swizzle cull :w))))
    (vec2 (if (> texels 3.75) 1.0 (- 1.0 (smoothstep 10.0 20.0 gap)))
          (if (> texels 11.0) 1.0 (- 1.0 (smoothstep 0.0 10.0 gap))))))

;;; Stay inside the guaranteed resident ring on both approach and retreat.
;;; Smaller members disappear first. Chips already settle at their own
;;; range in the scatter pass. Static worlds have no streaming boundary.
(define-shader-function rock-presence (delta radius reach)
  (let* ((d2 (dot delta delta))
         (end (* reach (mix 0.69 1.0 (smoothstep 0.6 3.8 radius)))))
    (if (> reach 0.0) (- 1.0 (smoothstep (* 0.55 end end) (* end end) d2))
        1.0)))

(define-shader-function settle-rock (raised radius amount)
  (- (* raised amount)
     (vec3 0.0 (* 0.40 radius (- 1.0 amount)) 0.0)))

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
             (bound (+ (* 2.1 radius) 0.1))
             (clip (* view (vec4 centre 1.0)))
             (w (swizzle clip :w))
             (inside (and (> w (* -1.0 bound))
                          (< (abs (swizzle clip :x))
                             (+ w (* bound (swizzle cull :x))))
                          (< (abs (swizzle clip :y))
                             (+ w (* bound (swizzle cull :y))))))
             (offset (- centre centre-of))
             (pixels (rock-pixels radius offset cull))
             (shadow (> (swizzle mode :x) 0.5)))
        (when (and inside
                   (or shadow
                       (and (> pixels 0.65)
                            (> (rock-presence offset radius (swizzle mode :w)) 0.0)
                            (not (hzb-occluded centre (* 1.15 bound)
                                               hzb-view hzb-eye
                                               hzb-cull hzb)))))
          ;; Classify in the light's view. Even an off-camera rock can
          ;; reach into the inset. Draw the same hull on both sides of
          ;; the shadow blend, allowing for rounding at a distant focus.
          (let* ((levels (if shadow
                             (rock-shadow-levels clip radius cull tree-window)
                             (rock-levels pixels)))
                 (fine (> (swizzle levels :y) 0.0))
                 (middle (> (swizzle levels :x) 0.0))
                 (class (if fine (uint 2) (if middle (uint 1) (uint 0))))
                 (slot (atomic-add arguments (+ (* class (uint 5)) (uint 1))
                                   (uint 1)))
                 (capacity (uint (swizzle (representation world) :w)))
                 (at (+ (* class capacity) slot)))
            (set-buffer-element candidates at index)))))))

(define-shader-program boulder-cull
  :compute boulder-cull-compute)

(defparameter *scree-fan*
  '((fan-grid :vec4)      ; side, slots per cell, first shape, first count
    (fan-options :vec4))) ; contacts, water sheet, rows of fans, fibre offset

;;; The level sheet cuts a horizontal line across a sloping bed.
(define-shader-abstraction stone-water-depth (xz bed live)
  `(only-where ,live 0.0
     (let* ((spacing (vec2 (swizzle scale :x) (swizzle scale :z)))
            (grid (/ ,xz spacing))
            (extent (swizzle size :xy)))
       (only-where (wet-cell heights water-levels grid extent) 0.0
         (- (* (swizzle (sheet-between water-levels grid extent) :x)
               (swizzle scale :y)) ,bed)))))

;;; The maximum in scree-occlusion ignores write order.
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

;;; A chip can dim the sky for 1.5 radii. Its hull can intercept
;;; sunlight for 2.8 radii when smaller than 125 mm. Both are less
;;; than the 375 mm pitch, so at most three rows by three columns.
;;; Reject even the corners when the disc misses the cell.
(define-shader-abstraction scree-occupy (point radius)
  `(let* ((side (swizzle fan-grid :x))
          (rel ,point)
          (p (scree-cell (swizzle rel :xz) side))
          (reach (* (if (< ,radius 0.125) 2.8 1.5)
                    ,radius (/ side 15.0)))
          (span (vec2 reach reach))
          (lo (floor (- p span)))
          (hi (floor (+ p span)))
          (shape (vec4 rel (/ 1.0 (* ,radius ,radius)))))
     (let-vars ((y (swizzle lo :y)))
       (while (<= y (swizzle hi :y))
         (let-vars ((x (swizzle lo :x)))
           (while (<= x (swizzle hi :x))
             (let* ((gap (- (abs (- p (vec2 (+ x 0.5) (+ y 0.5))))
                            (vec2 0.5 0.5))))
               (scree-stamp (uint (+ x (* side y))) shape gap (* reach reach)))
             (set-var x (+ x 1.0))))
         (set-var y (+ y 1.0))))))

;;; Fans and roadside chips share a single hull draw, contact grid and
;;; capacity. Put a chip on its support before measuring its two gaps.
(define-shader-abstraction drop-chip (point fit radius rise salt damp)
  `(let* ((slot (atomic-add arguments (uint 5) (uint 1))))
     (when (< slot (uint (swizzle mode :z)))
       (let* ((dst (* slot (uint 3)))
              (xz ,point)
              (p ,fit)
              (r ,radius)
              (normal (normalize (vec3 (- 0.0 (swizzle p :y))
                                        1.0 (- 0.0 (swizzle p :z)))))
              (bed (swizzle p :x))
              (lift ,rise)
              (y (+ bed lift))
              (pos (vec3 (swizzle xz :x) y (swizzle xz :y)))
              (rel (- pos (swizzle camera-position :xyz)))
              (live (and (> (swizzle fan-options :x) 0.5)
                         (< (dot rel rel) 49.0)))
              (wet (stone-water-depth xz bed
                     (and live (> (swizzle fan-options :y) 0.5)))))
         (when live
           (scree-occupy rel r))
         (atomic-add arguments (uint 1) (uint 1))
         (set-buffer-element chips dst (vec4 pos r))
         (set-buffer-element chips (+ dst (uint 1)) (vec4 normal ,damp))
         (set-buffer-element chips (+ dst (uint 2))
                             (vec4 (bit-cast :float ,salt)
                                   (* lift (swizzle normal :y)) (- lift wet)
                                   (smoothstep 0.0 0.055 wet)))))))

;;; On an unsealed road the wheels throw stones onto the ridges, and
;;; the grader and the frost leave them along the foot of the turf. The
;;; big ones stay where no wheel strikes them, half in the ground.
(define-shader-function carriage-stones (way radius)
  (let* ((on (road-point-along way))
         (ac (road-point-across way))
         (hw (road-point-half-width way))
         (bed (roadbed-at on ac hw (road-point-shoulder way)
                          (road-point-ground way) (road-point-cover way)))
         (stone (roadbed-stone bed))
         (sod (roadbed-sod bed))
         (big (smoothstep 0.034 0.060 radius))
         (foot (bed-heap (/ (+ (roadbed-edge bed) 0.10) 0.40)))
         (small (* (+ 0.11 (* 0.88 (roadbed-loose bed)) (* 0.70 foot))
                   (- 1.0 (* 0.86 (roadbed-rut bed)))
                   (- 1.0 (* 0.75 sod))))
         ;; A walker kicks them out of the middle of a narrow path.
         (on-foot (bed-foot hw))
         (clear (smoothstep (mix 0.36 (* 0.30 hw) on-foot)
                            (mix 0.60 (* 0.62 hw) on-foot)
                            (wheel-offset on ac hw)))
         (heavy (* clear (+ 0.05 (* 2.1 stone stone) (* 0.9 foot stone)
                           (* 0.25 foot))
                   (- 1.0 (* 0.8 (roadbed-graded bed) (- 1.0 foot))))))
    (* (mix (* small (+ 0.35 (* 1.3 stone))) heavy big)
       ;; Only real till has rocks a wheel must go round.
       (mix 1.0 (smoothstep 0.45 0.75 stone) (smoothstep 0.13 0.17 radius))
       (smoothstep radius (* 2.0 radius)
                   (- (+ hw (road-point-shoulder way)) (abs ac))))))

;;; Repeated passage moves stones out of the worn strip. The rough lip
;;; catches them in pockets. A maintained way has less loose material.
(define-shader-function wayside-density (way spot radius)
  (let* ((ac (road-point-across way))
         (hw (road-point-half-width way))
         (passage (road-point-passage way))
         (shoulder (road-point-shoulder way))
         (path (> (road-point-footpath way) 0.5))
         (edge (if path
                   (+ (path-margin spot ac (road-point-along way) hw passage)
                      (min 0.085 (* 0.12 hw)))
                   (- (abs ac) hw (* 0.29 shoulder))))
         (span (if path (min 0.55 (* 0.64 hw)) (* 0.71 shoulder)))
         (band (- 1.0 (smoothstep (* 0.36 span) span (abs edge))))
         ;; A narrow walk can be almost all roots. Keep a clean line down
         ;; its centre and the whole stone inside a formed shoulder.
         (line (abs (wheel-line (road-point-along way) ac hw
                                (road-point-print-style way))))
         (clear (if path (smoothstep 0.12 0.45 line)
                    (smoothstep (* 0.39 hw) (* 0.65 hw) (abs ac))))
         ;; A few larger fragments remain just beneath the fines.
         (peeking (if path (* 0.12 (smoothstep -0.75 -0.37 edge)
                              (- 1.0 (smoothstep -0.36 -0.16 edge))) 0.0))
         (held (if (and path (< (road-point-bench way) 0.5)) 1.0
                   (smoothstep radius (* 2.0 radius)
                               (- (+ hw shoulder) (abs ac)))))
         (disturbed (mix (if path 0.45 0.77) 1.0 (swizzle passage :x)))
         (loose (- 1.0 (* 0.32 (swizzle passage :y))))
         ;; The crown catches the smaller stones swept off either
         ;; wheel track. Leave the hard-rolled band quiet.
         (middle (if (and path (> (road-point-print-style way) 1.5)
                          (< hw 2.01) (> hw 1.38) (< (abs ac) 0.70))
                     (* 0.78 (smoothstep 0.19 0.40 line)
                        (- 1.0 (smoothstep 0.025 0.060 radius))) 0.0)))
    (if (> (road-point-paved way) 0.5)
        ;; Traffic sweeps the sealed lane clean. Loose gravel stays
        ;; beyond the broken face. The largest pieces gather farther
        ;; out and sit well clear of the wheel line.
        (let* ((outer (- (abs ac) hw))
               (in (+ 0.052 radius (* 21.0 radius radius)))
               (kept (smoothstep in (+ in 0.11) outer)))
          (* 0.82 kept band held loose))
        (if path
            (* (max middle (max peeking band)) clear held disturbed loose)
            (carriage-stones way radius)))))

;;; An unformed walk follows the terrain triangles. On a bank or a
;;; built shoulder it is the ribbon that carries the stone. Leave the
;;; short transition between two supporting surfaces free of fragments.
(define-shader-abstraction wayside-plane (spot way hit)
  `(if (> (max (road-point-footpath ,way) (road-point-bench ,way)) 0.5)
       (if (> (road-point-bench ,way) 0.5)
           (vec4 (+ (bench-level ,spot ,way)
                    (way-relief ,spot (road-point-across ,way)
                                (road-point-along ,way) ,way))
                 (road-point-slope ,way) 0.0)
           (let* ((earth (sward-plane ,spot))
                  (d (- ,spot (swizzle camera-position :xz)))
                  (y (- (swizzle earth :x) (swizzle camera-position :y)))
                  (r2 (+ (dot d d) (* y y)))
                  (skin (only-where (and (> (swizzle road-batter :w) 0.0)
                                         (< r2 20.25)) 0.0
                          (* (- 1.0 (smoothstep 6.25 20.25 r2))
                             (path-bed ,spot (road-point-across ,way)
                               (road-point-along ,way)
                               (road-point-half-width ,way)
                               (road-point-passage ,way))))))
             (let* ((ac (road-point-across ,way))
                    (strip (cart-sod (road-point-along ,way) ac
                                    (road-point-half-width ,way)
                                    (road-point-print-style ,way)))
                    (axis (road-point-dir ,way))
                    (left (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
                    (on (if (> (swizzle road-batter :w) 0.0)
                            (- 1.0 (smoothstep 6.25 20.25 r2)) 0.0))
                    (layer (vec3 (swizzle strip :y)
                                 (* left (swizzle strip :z)))))
               (vec4 (+ earth (vec3 skin 0.0 0.0) (* on layer)) 0.0))))
       (let* ((shape (vec4 (road-point-half-width ,way)
                           (road-point-shoulder ,way)
                           (swizzle road-shape :zw)))
              (bed (road-section ,way shape))
              (apron (road-apron ,spot ,hit ,way bed t))
              (form (graded-apron-section apron)))
         (vec4 (+ bed (swizzle form :x)) (swizzle form :yz)
               (graded-apron-flare apron)))))

;;; Fit the flake to the notch under it. Sample across the diameter of
;;; a cobble, or at least six float steps each way at 80 km. The bed
;;; height itself stays at the centre, even on a narrow crown.
(define-shader-function wayside-slope (spot way radius)
  (let* ((dir (road-point-dir way))
         (left (vec2 (- 0.0 (swizzle dir :y)) (swizzle dir :x)))
         (span (max 0.046875 radius))
         (change
           (counted-fold (tap (uint 4) total (vec2 0.0 0.0))
             (let* ((side (if (= (mod tap (uint 2)) (uint 0)) 1.0 -1.0))
                    (axis (if (< tap (uint 2)) (vec2 side 0.0)
                              (vec2 0.0 side)))
                    (dx (* span axis))
                    (h (way-relief (+ spot dx)
                                   (+ (road-point-across way) (dot dx left))
                                   (+ (road-point-along way) (dot dx dir))
                                   way)))
               (+ total (* axis h))))))
    (/ change (* 2.0 span))))

;;; A pocket of till breaks into a cobble and a spray of much finer
;;; splinters. Keep the same survey segment across the pocket, but seat
;;; every splinter on its own patch of the worn bed. The largest stones
;;; are exposed caps. Little freshly broken flakes rest higher.
(define-shader-abstraction wayside-pocket (spot hit seed radius end source)
  `(let* ((number (uint (+ 1.0 (* 7.0 (tree-hash ,seed (uint 55))))))
          (angle (* 6.2831853 (tree-hash ,seed (uint 56)))))
     (let-vars ((piece (uint 0)))
       (while (< piece number)
         (let* ((first (= piece (uint 0)))
                (key (if first ,seed
                         (tree-mix (+ ,seed (* piece (uint 16777619))))))
                (u (tree-hash key (uint 57)))
                (v (tree-hash key (uint 58)))
                (sz (if first ,radius (+ 0.009 (* 0.016 v v))))
                (phi (+ angle (* 2.399963 (float piece)) (* 0.53 v)))
                (reach (if first 0.0 (+ ,radius 0.025 (* 0.115 u))))
                (place (+ ,spot (* reach (vec2 (cos phi) (sin phi)))))
                (limit (if first ,end (min ,end (+ 3.8 (* 180.0 sz)))))
                (offset (- place (swizzle camera-position :xz)))
                (d2 (dot offset offset)))
           (when (< d2 (* limit limit))
             (let* ((chip-way (road-point road-segments road-index place ,hit)))
               (when (or first (> (wayside-density chip-way place sz) 0.06))
                 (let* ((base (wayside-plane place chip-way ,hit))
                        (fit (swizzle base :xyz))
                        (dy (- (swizzle fit :x) (swizzle camera-position :y)))
                        (d (sqrt (+ d2 (* dy dy))))
                        (fade (smoothstep (* 0.72 limit) limit d))
                        (inner (- (road-point-half-width chip-way)
                                  (abs (road-point-across chip-way))))
                        (bury (+ (* 0.16 (tree-hash key (uint 59)))
                                 (* 0.20 (smoothstep 0.020 0.104 sz))
                                 (* 0.15 (smoothstep 0.18 0.48 inner))))
                        (rise (* sz (- 0.095 bury (* 0.89 fade)))))
                   ;; A graded corner takes over part of the old shoulder.
                   (when (and (< d limit)
                              (or (<= (swizzle base :w) 0.0)
                                  (< (+ inner (swizzle base :w) sz) -0.05)))
                     (let* ((bank (only-where
                                    (> (road-point-bench chip-way) 0.5)
                                    (vec2 0.0 0.0)
                                    (wayside-slope place chip-way sz)))
                            (seat (+ fit (vec3 0.0 bank))))
                       (drop-chip place seat sz rise key
                                  (- -1.0 ,source)))))))))
         (set-var piece (+ piece (uint 1)))))))

;;; One jittered pocket per 31 cm square, wrapping at the world seam.
;;; Only the small disc near the camera looks into the road buckets.
;;; An empty bucket does no searches.
(define-shader-abstraction wayside-chips (lane &optional broad)
  `(let* ((period (* (swizzle size :xy)
                     (vec2 (swizzle scale :x) (swizzle scale :z))))
          (steps (max (floor (+ (* period ,(if broad 0.95 3.2)) (vec2 0.5 0.5)))
                      (vec2 1.0 1.0)))
          (pitch (/ period steps))
          (eye-xz (swizzle camera-position :xz))
          (base (- (floor (/ eye-xz pitch)) (vec2 32.0 32.0)))
          (cell (+ base (vec2 (float (mod ,lane (uint 64)))
                              (float (/ ,lane (uint 64))))))
          (local (- cell (* steps (floor (/ cell steps)))))
          (id (cell-identity local))
          (seed (tree-mix (logxor (* (swizzle id :x) (uint #x9e3779b9))
                                  (* (swizzle id :y) (uint #x85ebca6b))
                                  (uint ,(if broad #x51c06b37 #x2fa73c91)))))
          (jitter (vec2 (tree-hash seed (uint 51))
                        (tree-hash seed (uint 52))))
          (spot (* pitch (+ cell jitter)))
          (delta (- spot eye-xz))
          (pick (tree-hash seed (uint 53)))
          (cobble (smoothstep 0.90 1.0 pick))
          ;; Stones too large to be swept aside carry farther.
          (radius ,(if broad
                       '(+ 0.046 (* 0.085 pick pick) (* 0.085 cobble cobble))
                       '(+ 0.014 (* 0.039 pick pick) (* 0.060 cobble cobble))))
          (end ,(if broad '(min 32.0 (* 330.0 radius))
                    '(min 9.5 (+ 5.2 (* 125.0 radius)))))
          (chance (tree-hash seed (uint 54)))
          (patch (value-noise (* local 0.16)))
          (pocket (mix 0.38 1.46 (smoothstep 0.26 0.71 patch))))
     (when (and (< (dot delta delta) (* end end)) (< chance pocket))
       (let* ((hit (road-search road-segments road-index spot t :paint)))
         (when (>= (swizzle hit :w) 0.0)
           (let* ((way (road-point road-segments road-index spot hit))
                  (turn (drive-sweep (swizzle hit :yz)))
                  (rolled (* (swizzle turn :x) (swizzle turn :y))))
             (when (and (> (road-point-found way) 0.5)
                        ,@(when broad
                            '((< (max (road-point-footpath way)
                                      (road-point-paved way)) 0.5)))
                        (< chance (* pocket (- 1.0 (* 0.96 rolled))
                                     (wayside-density way spot radius))))
               (let* ((bench (> (road-point-bench way) 0.5))
                      (support (road-nearest road-segments road-index
                                             spot bench))
                      (run (only-where bench -1.0
                             (road-run road-index (swizzle hit :w))))
                      (along (road-point-along way))
                      (blend (swizzle road-shape :w)))
                 (when (or (not bench)
                           (and (= (swizzle support :w) (swizzle hit :w))
                                (> (- (swizzle support :y)
                                      (swizzle support :x)) blend)
                                (or (<= run 0.0)
                                    (> (min along (- run along)) blend))))
                   (wayside-pocket spot hit seed radius end patch))))))))))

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
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (water-levels :texture-2d :binding 13)))
  ;; Each row of 64 groups expands one block of 64 parents.
  ;; Adjacent lanes evaluate adjacent chips, never an entire fan
  ;; serially in the only active lane of a distant tile.
  (let* ((x (swizzle invocation :x))
         (i (mod x (uint 64)))
         (row-id (swizzle invocation :y))
         (verge (= row-id (uint (swizzle fan-options :z))))
         (parent (+ (* row-id (uint 64)) (/ x (uint 64))))
         (stone (only-where (not verge) (uint 0) (rock-address parent))))
    (when verge
      (wayside-chips x)
      (wayside-chips x t)
      (when (> (swizzle fan-options :w) 0.0)
        (gather-roots x)))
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
                      (drop-chip (+ (swizzle centre :xz)
                                    (* offset (vec2 (cos phi) (sin phi))))
                                 (sward-plane xz) r
                                 (* r (- (* 0.98 keep) 0.76))
                                 child moist))))))))))))

(define-shader-program scree
  :compute scree-compute)

(define-shader-struct boulder-shape
  (centre :vec3) (up :vec3) (right :vec3) (forward :vec3) (radius :float)
  (stretch :vec3) (turn-x :vec3) (turn-y :vec3) (turn-z :vec3)
  (cleave-0 :vec4) (cleave-1 :vec4) (cleave-2 :vec4) (cleave-3 :vec4)
  (cleave-4 :vec4)
  (seed :uint) (bedded :float))

(define-shader-function rock-direction (seed lane)
  (let* ((z (- (* 2.0 (tree-hash seed lane)) 1.0))
         (a (* 6.2831853 (tree-hash seed (+ lane (uint 1)))))
         (s (sqrt (max (- 1.0 (* z z)) 0.0))))
    (vec3 (* s (cos a)) z (* s (sin a)))))

;;; Four widely spaced joints keep their broad faces even after
;;; tumbling. Leave room for a different bevel on each edge.
(define-shader-function cleave-plane (seed k fixed)
  (let* ((yaw (if fixed -0.30 (* 6.2831853 (tree-hash seed (uint 10)))))
         (angle (+ yaw (* 1.5707963 (float k))
                   (* (if fixed 0.60 0.67) (tree-hash seed (+ (uint 11) k)))))
         (tilt (+ 0.02 (* (if fixed 0.54 0.76)
                          (tree-hash seed (+ (uint 14) k)))))
         (face (normalize (vec3 (cos angle) tilt (sin angle))))
         (cut (tree-hash seed (+ (uint 20) k))))
    (vec4 face (if fixed (+ 0.64 (* 0.30 cut)) (+ 0.61 (* 0.36 cut))))))

;;; The body: half-way between plumb and the ground normal, turned about its
;;; own axis, and split along a tilted crown and four flanks.
(define-shader-function shape-boulder (rock ground identity centre chip)
  (let* ((seed (bit-cast :uint (swizzle identity :x)))
         ;; A chip reuses these lanes for distances to its support.
         (strike (swizzle identity :yz))
         (fixed (and (not chip) (> (dot strike strike) 0.5)))
         ;; A loose flake settles on its broad face. The larger stones
         ;; sit deeper, with just their worn crown exposed.
         (wayside (and chip (< (swizzle ground :w) 0.0)))
         (up (if wayside (swizzle ground :xyz)
                 (normalize (+ (vec3 0.0 1.0 0.0) (swizzle ground :xyz)))))
         (yaw (* 6.2831853 (tree-hash seed (uint 1))))
         (heading (if fixed (vec3 (swizzle strike :x) 0.0 (swizzle strike :y))
                            (vec3 (cos yaw) 0.0 (sin yaw))))
         (right (normalize (- heading (* up (dot heading up)))))
         (elongation (if wayside (+ 0.87 (* 0.48 (tree-hash seed (uint 2))))
                         (+ 0.77 (* 0.49 (tree-hash seed (uint 2))))))
         (thickness (tree-hash seed (uint 3)))
         (axis (rock-direction seed (uint 4)))
         (angle (* 6.2831853 (tree-hash seed (uint 6))))
         (c (cos angle))
         (s (sin angle))
         (k (- 1.0 c))
         (x (swizzle axis :x))
         (y (swizzle axis :y))
         (z (swizzle axis :z))
         (crown (rock-direction seed (uint 8)))
         (cap (tree-hash seed (uint 19))))
    (make-boulder-shape
     :centre centre :up up :right right :forward (cross3 right up)
     :radius (swizzle rock :w)
     :stretch (if fixed (vec3 (+ 1.06 (* 0.19 (tree-hash seed (uint 2)))) 0.81 0.85)
                  (vec3 elongation
                        (if wayside (+ 0.43 (* 0.35 thickness))
                            (* 0.7 (+ 0.85 (* 0.39 thickness))))
                        (/ (if wayside 0.91 1.0) (sqrt elongation))))
     :turn-x (vec3 (+ (* k x x) c) (+ (* k x y) (* s z)) (- (* k x z) (* s y)))
     :turn-y (vec3 (- (* k x y) (* s z)) (+ (* k y y) c) (+ (* k y z) (* s x)))
     :turn-z (vec3 (+ (* k x z) (* s y)) (- (* k y z) (* s x)) (+ (* k z z) c))
     :cleave-0 (vec4 (normalize (+ (vec3 0.0 1.0 0.0)
                                   (* crown (if fixed 0.48 0.65))))
                     (if fixed (+ 0.76 (* 0.11 cap)) (+ 0.72 (* 0.23 cap))))
     :cleave-1 (cleave-plane seed (uint 1) fixed)
     :cleave-2 (cleave-plane seed (uint 2) fixed)
     :cleave-3 (cleave-plane seed (uint 3) fixed)
     :cleave-4 (cleave-plane seed (uint 4) fixed)
     :seed seed :bedded (if fixed 1.0 0.0))))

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
;;; surface holds more material than the original sphere. All meshes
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
         (fixed (> (boulder-shape-bedded b) 0.5))
         (angular (if fixed 0.78 (+ 0.25 (* 0.73 (tree-hash seed (uint 32))))))
         (lobe (+ (* 0.12 (sin p0) (cos p1))
                  (* 0.091 (cos p2) (sin (+ p0 p1)))))
         (crag (* 0.078 (abs (sin (+ (* p0 1.4) (* p2 0.9))))
                  (cos (+ (* p1 2.4) (* p0 1.3)))))
         (rad (+ (mix 0.998 block angular) lobe crag))
         (lean (- (tree-hash seed (uint 44)) 0.5))
         (y (swizzle turned :y))
         (taper (- 1.06 (* (if fixed 0.23 0.31) (smoothstep -0.36 1.0 y))))
         (block-p (* turned (vec3 taper 1.0 taper)))
         (shear (* (vec3 lean 0.0 (- (tree-hash seed (uint 45)) 0.5))
                   (* (if fixed 0.39 0.55) y)))
         (p (boulder-cleave b (* (+ block-p shear) rad)))
         ;; A weathered face also recedes across a cleavage plane.
         (p (if fixed (* p (+ 1.0 (* 0.62 lobe) (* 0.75 crag))) p)))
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

;;; Both the eye and the sun see the blanket on top of a rock.
;;; The floor sets the snow line. A moist ledge below that line
;;; supports a shallower pillow of moss.
(define-shader-abstraction boulder-snow (rock ground)
  `(let* ((altitude (/ (- (swizzle ,rock :y) (swizzle relief :x))
                       (max (swizzle relief :y) 1.0))))
     (only-where (> (max altitude (swizzle ambient :w)) 0.50) 0.0
       (settled-powder (swizzle ambient :w) altitude (swizzle ,ground :xyz)
         (sample-level floor-sheet linear-repeat
                       (/ (swizzle ,rock :xz)
                          (representation (swizzle world :xy))) 0.0)))))

(define-shader-function boulder-top
    (offset radial radius salt normal detail moist snow)
  (let* ((cap (* snow (smoothstep -0.05 0.64 (swizzle radial :y))
                 (min 0.15 (* 0.20 radius))))
         (moss (only-where (and (> detail 0.0) (> moist 0.15) (< snow 1.0)
                                (> (swizzle normal :y) 0.46)) 0.0
                 (* detail (smoothstep 0.46 0.94 (swizzle normal :y))
                    (smoothstep 0.55 0.84 (stone-noise (* (+ offset salt) 2.7)))
                    (smoothstep 0.15 0.66 moist)
                    (- 1.0 snow)
                    (min 0.048 (* 0.048 radius))))))
    (+ offset (* (+ cap moss) (+ (vec3 0.0 0.82 0.0) (* 0.18 radial))))))

;;; The midpoint of two sculpted endpoints is generally well inside the
;;; surface at the bisecting direction. Carry the actual endpoints through
;;; the split, including their interpolated normals and settled powder.
(define-shader-struct rock-corner
  (point :vec3)
  (radial :vec3)
  (raised :vec3))

(define-shader-function rock-endpoint (b p snow)
  (let* ((off (boulder-offset b p))
         (n (normalize off)))
    (make-rock-corner
     :point p :radial n
     :raised (boulder-top off n (boulder-shape-radius b) n n 0.0 0.0 snow))))

(define-shader-function rock-split (a b target weight)
  (make-rock-corner
   :point (mix (* 0.5 (+ (rock-corner-point a) (rock-corner-point b)))
               (rock-corner-point target) weight)
   :radial (mix (* 0.5 (+ (rock-corner-radial a) (rock-corner-radial b)))
                (rock-corner-radial target) weight)
   :raised (mix (* 0.5 (+ (rock-corner-raised a) (rock-corner-raised b)))
                (rock-corner-raised target) weight)))

;;; Vertex IDs persist across subdivisions. Only the newest generation
;;; needs its parent directions, and only while that edge is moving.
(define-shader-abstraction rock-morph (b corner target levels snow)
  `(let* ((fine (= (swizzle class :y) 1.0))
          (middle (= (swizzle class :y) 0.5))
          (new-edge (>= vertex-index (if fine (uint 42) (uint 12))))
          (weight (if new-edge
                      (if middle (swizzle ,levels :x)
                          (if fine (swizzle ,levels :y) 1.0))
                      1.0))
          (edge (uint (swizzle ,corner :w)))
          (a (only-where (< weight 1.0) (rock-corner-point ,target)
               (let* ((i (mod edge (uint 256)))
                      (dir (swizzle (buffer-element corners i) :xyz)))
                 (boulder-sculpt ,b (normalize dir)))))
          (c (only-where (< weight 1.0) (rock-corner-point ,target)
               (let* ((j (/ edge (uint 256)))
                      (dir (swizzle (buffer-element corners j) :xyz)))
                 (boulder-sculpt ,b (normalize dir))))))
     (rock-split (rock-endpoint ,b a ,snow) (rock-endpoint ,b c ,snow)
                 ,target weight)))

;;; Powder carried by a coarse triangle must interpolate
;;; its three corners. Sampling a fresh drift directly at the foot
;;; can miss the snow surface by over ten centimetres.
(define-shader-function boulder-mantle (xz spacing snow)
  (only-where (> snow 0.001) 0.0
    (let* ((span (* 0.25 spacing))
           (grid (/ xz span))
           (base (* (floor grid) span)))
      (* snow (on-lattice
               (swizzle (drift-profile base) :x)
               (swizzle (drift-profile (+ base (vec2 (swizzle span :x) 0.0))) :x)
               (swizzle (drift-profile (+ base (vec2 0.0 (swizzle span :y)))) :x)
               (swizzle (drift-profile (+ base span)) :x)
               (fract grid))))))

;;; Measure two different gaps. Soil follows the same sloped, road-cut
;;; triangle as the grasses. A water stain follows the level sheet even
;;; on a leaning stone. Work once per near vertex, then interpolate.
(define-shader-abstraction boulder-bed (relative snow)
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
              (mantle (boulder-mantle xz (swizzle scale :xz) ,snow))
              (gap (/ (- height bed mantle)
                      (sqrt (+ 1.0 (dot gradient gradient)))))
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

;;; Different fragments of the same gravel pocket tend to be related.
;;; Dark mica-rich gneiss gives way to feldspar and pale quartz. Use a
;;; common degree of iron staining, but a fresh fracture for each piece.
(define-shader-function wayside-mineral (seed source)
  (let* ((silica (mix source (tree-hash seed (uint 61)) 0.78))
         (iron (* (smoothstep 0.19 0.87 source)
                  (tree-hash seed (uint 62))))
         (gneiss (vec3 0.466 0.433 0.392))
         (spar (mix (vec3 0.631 0.588 0.515)
                    (vec3 0.668 0.498 0.369) iron))
         (quartz (vec3 0.807 0.767 0.693)))
    (mix (mix gneiss spar (smoothstep 0.09 0.55 silica))
         quartz (smoothstep 0.62 0.94 silica))))

(define-shader boulders-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (relative :vec3 :location 0)
               (albedo :vec3 :location 1 :interpolation :flat)
               (moisture :float :location 2 :interpolation :flat)
               (support :vec4 :location 3)
               (here :vec4 :location 4)
               (then :vec4 :location 5)
               (crown :vec4 :location 6)
               (smooth-normal :vec3 :location 7)
               (slab :vec4 :location 8)
               (joint :vec4 :location 9 :interpolation :flat)
               (bed-gaps :vec4 :location 10)
               (centre-rel :vec4 :location 11 :interpolation :flat))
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
         (wayside (and (> (swizzle class :y) 1.5) (< (swizzle ground :w) 0.0)))
         (b (shape-boulder rock ground identity
                           (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                      (assume-quantity
                                       (swizzle camera-position :xyz)
                                       :quantity :world-position :unit :metre))
                           (> (swizzle class :y) 1.5)))
         (origin (- (boulder-shape-centre b) (swizzle camera-position :xyz)))
         (pixels (rock-pixels (swizzle rock :w) origin cull))
         (levels (rock-levels pixels))
         (fine (= (swizzle class :y) 1.0))
         (detail (if fine (swizzle levels :y) 0.0))
         (corner (buffer-element corners vertex-index))
         (unit (normalize (swizzle corner :xyz)))
         (full (boulder-sculpt b unit))
         (off (boulder-offset b full))
         (seed (boulder-shape-seed b))
         (salt (* (vec3 17.1 21.3 13.6) (tree-hash seed (uint 36))))
         ;; A radius on a flattened flake lies almost tangent to its
         ;; broad face. Transform the normal by the inverse stretch.
         (n (normalize
              (only-where wayside off
                (let* ((stretch (boulder-shape-stretch b)))
                  (boulder-offset b (/ full (* stretch stretch)))))))
         (target-n (only-where fine n (rock-surface-normal b unit off n)))
         (snow (boulder-snow rock ground))
         (moist (swizzle ground :w))
         (target (make-rock-corner
                  :point full :radial n
                  :raised (boulder-top off n (swizzle rock :w) salt target-n
                                       detail moist snow)))
         (split (rock-morph b corner target levels snow))
         (p (rock-corner-point split))
         (offset (boulder-offset b p))
         (radial (rock-corner-radial split))
         (keep (if (> (swizzle class :y) 1.5) 1.0
                   (* (rock-presence origin (swizzle rock :w) (swizzle mode :w))
                      (smoothstep 0.65 1.28 pixels))))
         (raised (settle-rock (rock-corner-raised split) (swizzle rock :w) keep))
         (sculpt-n (mix radial target-n detail))
         (rel (+ origin raised))
         (fixed (> (boulder-shape-bedded b) 0.5))
         (hue (* (if fixed 0.32 1.0) (- (tree-hash seed (uint 30)) 0.5)))
         (value (+ 0.97 (* (if fixed 0.08 0.26)
                           (- (tree-hash seed (uint 31)) 0.5))))
         (stone (if fixed (+ (vec3 0.51 0.49 0.47)
                             (* (vec3 0.14 0.14 0.10) (swizzle identity :w)))
                          (vec3 0.54 0.52 0.49)))
         (here-clip (* view-proj
                       (vec4 rel 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output relative rel)
    (set-output albedo
      (srgb (if wayside (wayside-mineral seed (- -1.0 moist))
                (* (+ stone (* hue (vec3 0.08 0.0 -0.08))) value))))
    (set-output moisture moist)
    ;; A chip carries both planes from the scatter. Its radius is small
    ;; enough to use that triangle across the whole stone.
    (set-output bed-gaps
      (only-where (> (swizzle class :y) 1.5) (boulder-bed rel snow)
        (vec4 (+ (swizzle identity :y) (dot raised (swizzle ground :xyz)))
              (+ (swizzle identity :z) (swizzle raised :y))
              (swizzle identity :w)
              (* (swizzle class :z)
                 (- 1.0 (smoothstep 20.25 42.25 (dot rel rel)))))))
    (set-output centre-rel (vec4 origin (boulder-shape-bedded b)))
    (set-output slab (vec4 offset (swizzle rock :w)))
    (set-output joint (vec4 salt (tree-hash seed (uint 35))))
    (set-output crown (vec4 radial snow))
    (set-output support
      (vec4 (swizzle ground :xyz)
            (+ (* (swizzle p :y) (swizzle (boulder-shape-stretch b) :y))
               (if fixed (- -0.09 (* 0.34 (tree-hash seed (uint 46))))
                         (if (> (swizzle class :y) 1.5) 0.22 0.4)))))
    (set-output smooth-normal sculpt-n)
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (+ (- (boulder-shape-centre b)
                               (swizzle previous-camera-position :xyz))
                            raised) 1.0)))))

(define-shader-struct moss-hit
  (tint :vec3)
  (mask :float)
  (height :float)
  (rim :float)
  (shift :vec3))

(define-shader-function boulder-moss
    (wp n-base view radius seed area detail fine rock-mode
     a b grain speck incision damp upward film)
  (let* ((patches (swizzle a :w))
         (moss-tuft (swizzle b :w))
         ;; A pillow is thickest where a wet shelf, the lower lip
         ;; of a crack and the cushion raised by the mesh coincide.
         ;; Let the stone break through its roots at the margin.
         (root (+ (* 0.035 (- patches 0.55))
                  (* 0.018 (- moss-tuft 0.51))
                  (* 0.010 (- grain 0.5))
                  (* 0.0040 (- speck 0.5))
                  (* 0.013 incision)
                  (* 0.009 (- (fract (* seed 21.67)) 0.61))
                  (* 0.024 (- damp 0.765))
                  (* 0.031 (- upward 0.61))
                  (* -0.035 film)
                  (* -0.015 (- 1.0 (smoothstep 0.045 0.30 radius)))))
         ;; At boot height the curved side of the moss mat hides the
         ;; stone behind. In its tangent plane h^2 = k (root + h slope).
         ;; Use the positive root, with the smaller pores at the hit.
         (root-g (+ (* 0.0945 (swizzle a :xzy))
                    (* 0.1476 (swizzle b :xzy))))
         (nv (max 0.0 (dot n-base view)))
         (pom (if (and (> rock-mode 1.5) (< rock-mode 3.5))
                  (* detail (smoothstep 0.05 0.32 nv)) 0.0))
         (ray (* view (/ pom (max nv 0.33))))
         (g (- root-g (* n-base (dot root-g n-base))))
         (s (clamp (dot ray g) -0.46 0.46))
         (mid-h (* 0.0027 s))
         (hit (max 0.0 (+ mid-h (sqrt (max 0.0 (+ (* mid-h mid-h)
                                                    (* 0.0054 root)))))))
         (leaf-p (+ wp (* hit ray)))
         (tips (only-where (and (> fine 0.001) (> root -0.009)) 0.5
                 (mix 0.5 (stone-noise (* leaf-p 389.0)) fine)))
         (cushion (+ root (* s hit) (* 0.0038 (- tips 0.5))))
         (aa (clamp (* 0.72 area) 0.0005 0.012))
         (moss-mask (smoothstep (- 0.0 aa) aa cushion))
         (moss-h (sqrt (max 0.0 (* 0.0054 cushion))))
         (rim (- 1.0 (smoothstep aa (+ aa 0.0023) (abs cushion))))
         (tuft (+ (* 0.28 grain) (* 0.29 speck) (* 0.52 tips)
                  (* 0.28 (- moss-tuft 0.5))))
         (moss-dome (smoothstep 0.26 0.85 tuft))
         (russet (smoothstep 0.41 0.91 (+ moss-tuft (* 0.27 (- seed 0.5)))))
         (shoot (mix (srgb (vec3 0.33 0.371 0.155))
                     (srgb (vec3 0.383 0.351 0.169)) russet))
         (moss-col (* (mix (srgb (vec3 0.127 0.15 0.069)) shoot moss-dome)
                      (+ 0.69 (* 0.41 moss-tuft)
                         (* 0.68 (- tips 0.5))))))
    (make-moss-hit :tint moss-col :mask moss-mask :height moss-h
                   :rim rim :shift (* ray (* hit moss-mask)))))

(define-shader-struct gneiss
  (tint :vec3)
  (quartz :float)
  (mica :float)
  (feldspar :float))

;;; Mica is dark and streaked along the beds. One seam of
;;; coarser quartz cuts across this grain and pinches out.
(define-shader-function boulder-gneiss
    (albedo radius seed bedded area detail run down sheet patches moss-tuft
     grain speck chips crack)
  (let* ((fold-w (smoothstep 0.21 0.86 (fract (* seed 35.19))))
         ;; Books of mica stretch along the strike and pinch out
         ;; down dip. Cut through a volume rather than repeating a
         ;; stripe at every tenth of a metre. Tilt, pigment and polish
         ;; follow one lens, filtered before it falls below a pixel.
         (focus (- 1.0 (smoothstep 0.007 0.035 area)))
         (ink (* fold-w detail
                 (only-where (and (> focus 0.0) (> fold-w 0.0)) 0.085
                   (let* ((slice (+ sheet (* 0.026 run) (* 0.014 down)))
                          (p (vec3 (+ (* 1.91 run) (* 43.0 seed))
                                   (* slice (mix 16.0 29.0 seed))
                                   (+ (* 4.7 down) (* 17.0 seed))))
                          (mica (+ (stone-noise p) (* 0.22 (- grain 0.5))
                                   (* 0.17 (- moss-tuft 0.5))))
                          (lens (smoothstep 0.63 0.89 mica)))
                     (mix 0.085 lens focus)))))
         (quartz-gap (+ sheet (* radius (- (fract (* seed 9.11)) 0.5))
                        (* 0.041 run) (* 0.092 down)
                        (* 0.004 (- speck 0.5))))
         (width (* (+ 0.0025 (* 0.013 grain grain))
                   (smoothstep 0.041 0.19 radius)))
         (quartz-lens
           (* (- 1.0 (smoothstep (- width area) (+ width (max area 0.0011))
                                  (abs quartz-gap)))
              (smoothstep 0.11 0.55 patches)
              (smoothstep 0.19 0.49 (fract (* seed 16.97)))
              (smoothstep 0.02 0.107 radius) detail))
         (feldspar (smoothstep 0.58 0.87 (+ speck (* 0.36 (- grain 0.5)))))
         (biotite (- 1.0 (smoothstep 0.12 0.33
                          (+ chips (* 0.36 (- speck 0.50))))))
         (warmth (* (smoothstep 0.23 0.88 moss-tuft)
                    (smoothstep 0.15 0.72 seed)))
         (feldspar-col (mix (srgb (vec3 0.75 0.72 0.65))
                            (srgb (vec3 0.76 0.49 0.36)) warmth))
         (cool (mix (vec3 0.92 0.97 1.02) (vec3 1.27 1.01 0.83)
                    (* warmth (- 1.0 (* 0.77 bedded)))))
         (smoke (mix (mix 0.42 0.93 (smoothstep 0.02 0.97
                                      (fract (* seed 10.83)))) 0.77 bedded))
         (groundmass
           (* (mix (* albedo cool smoke) feldspar-col (* 0.41 feldspar))
              (- 1.0 (* 0.57 biotite))
              (- 1.0 (* 0.67 ink))
              (+ 0.92 (* 0.43 (- patches 0.5))
                 (* 0.49 (- grain 0.5)) (* 0.40 (- speck 0.5))
                 (* 0.64 (- chips 0.5)))))
         (stringer (* (vec3 0.62 0.57 0.51)
                      (+ 0.60 (* 0.41 speck) (* 0.38 chips))))
         (stone-base (* (mix groundmass stringer (* 0.86 quartz-lens))
                        (- 1.0 (* 0.79 crack)))))
    (make-gneiss :tint stone-base :quartz quartz-lens
                 :mica ink :feldspar feldspar)))

;;; The same band cuts across adjoining faces. A cross-joint opens
;;; where water has worked down through the stone. Bleached lips,
;;; rusty streaks and a shaded recess share a single worn edge.
;;; Register the metre-scale pattern on the formation, keeping small
;;; displacements and all derivatives local even on an 80 km map.
(define-shader-function bed-weather (origin local patches tuft grain area)
  (let* ((incline (vec3 0.099 0.884 0.056))
         (joint (vec3 0.507 -0.073 0.248))
         (section (+ (fract (dot origin incline)) (dot local incline)))
         (split (+ (fract (dot origin joint)) (dot local joint)))
         (p (+ local (* 32.0 (fract (* origin 0.03125)))))
         (rind (swizzle (stone-grain (* p (vec3 1.0 0.5 1.0)) (uint 15)) :w))
         (warp (+ (* 0.26 (- rind 0.5)) (* 0.085 (- patches 0.5))
                  (* 0.036 (- tuft 0.5)) (* 0.008 (- grain 0.5))))
         (band (- (fract (+ section warp)) 0.5))
         (crack (* 1.7 (abs (- (fract (- split (* 0.68 warp))) 0.5))))
         (width (+ 0.020 (* 0.32 (min area 0.10))))
         (lip (* (smoothstep 0.32 0.64 (+ rind (* 0.27 (- patches 0.5))))
                 (- 1.0 (smoothstep width (+ width 0.044) (abs band)))))
         (slit (* (- 1.0 (smoothstep 0.44 0.74 rind))
                  (- 1.0 (smoothstep (* 0.29 width) (+ width 0.018) crack))))
         (cut (* (max lip slit) (- 1.0 (smoothstep 0.008 0.101 area))))
         (stain (smoothstep 0.47 0.73 (+ rind (* 0.19 (- patches 0.5)))))
         (iron (mix (vec3 0.85 0.90 0.94) (vec3 1.20 1.02 0.84) stain))
         (edge (* 0.37 cut (smoothstep 0.0 0.054 band)))
         (tint (* iron (+ 1.0 (* 0.85 (- rind 0.5)) edge)
                  (- 1.0 (* 0.60 cut)))))
    (vec4 tint (+ (* -0.031 cut) (* 0.043 (- rind 0.5))))))

(define-surface-fragment boulders-fragment
    (:stage :fragment
     :inputs ((relative :vec3 :location 0)
              (albedo :vec3 :location 1 :interpolation :flat)
              (moisture :float :location 2 :interpolation :flat)
              (support :vec4 :location 3)
              (here :vec4 :location 4)
              (then :vec4 :location 5)
              (crown :vec4 :location 6)
              (smooth-normal :vec3 :location 7)
              (slab :vec4 :location 8)
              (joint :vec4 :location 9 :interpolation :flat)
              (bed-gaps :vec4 :location 10)
              (centre-rel :vec4 :location 11 :interpolation :flat))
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
         (wayside (< moisture 0.0))
         (dx (derivative-x relative))
         (dy (derivative-y relative))
         (facet-raw (boulder-normal (cross3 dx dy) smooth-normal))
         (facet-n (if (< (dot facet-raw view) 0.0) (* -1.0 facet-raw) facet-raw))
         (sn0 (boulder-normal smooth-normal facet-n))
         ;; Follow broad worn faces through triangle boundaries.
         ;; A true cleavage keeps its facet normal. Never turn a
         ;; back-facing interpolant inside out at a grazing angle.
         (sn (boulder-normal (mix facet-n sn0
                                (smoothstep -0.02 0.23 (dot sn0 view)))
                             facet-n))
         (edge (- 1.0 (smoothstep 0.72 0.97 (dot sn facet-n))))
         (n-base (boulder-normal
                   (mix sn facet-n (mix (if wayside 0.48 0.20) 0.79 edge)) sn))
         (local (swizzle slab :xyz))
         (radius (swizzle slab :w))
         (rise (swizzle support :w))
         (wp (+ local (swizzle joint :xyz)))
         (seed (swizzle joint :w))
         (area (sqrt (max (dot dx dx) (dot dy dy))))
         (detail (- 1.0 (smoothstep 0.004 0.021 area)))
         (rock-mode (swizzle sky-pole :w))
         ;; XZ is the hash plane in stone-noise. Carry the gradient
         ;; along with exactly the same samples as the vertex lift.
         (a (stone-grain (* (swizzle wp :xzy) 2.7) (uint #xffffffff)))
         (b (stone-grain (* (swizzle wp :xzy) 8.2) (uint #xffffffff)))
         (patches (swizzle a :w))
         (moss-tuft (swizzle b :w))
         ;; Every tumbled block has its own strike and dip. The same
         ;; warped section guides bands of mica, elongated crystals
         ;; and the stone's principal joint.
         (bearing (* 6.2831853 (fract (* seed 4.81))))
         (slope (mix -1.32 1.45 (fract (* seed 12.79))))
         (plane (normalize (vec3 (cos bearing) slope (sin bearing))))
         (strike (vec3 (- 0.0 (sin bearing)) 0.0 (cos bearing)))
         (dip (cross3 plane strike))
         (run (dot local strike))
         (down (dot local dip))
         (bed (+ (dot local plane) (* 0.083 (- patches 0.5))
                 (* 0.021 (- moss-tuft 0.5))))
         (fold (+ (vec3 run bed down) (swizzle joint :xyz)))
         (grain (stone-noise (* fold (vec3 15.0 56.0 26.0))))
         (sheet (+ bed (* 0.009 (- grain 0.5))))
         (mid (- 1.0 (smoothstep 0.002 0.009 area)))
         (fine (- 1.0 (smoothstep 0.0007 0.0039 area)))
         (flint (+ fold (* (- grain 0.5) (vec3 0.011 0.004 0.0035))))
         (speck (only-where (> mid 0.001) 0.5
                  (mix 0.5 (stone-noise (* flint (vec3 69.0 168.0 93.0)))
                       mid)))
         (chips (only-where (> fine 0.001) 0.5
                  (mix 0.5 (stone-noise (* flint (vec3 264.0 426.0 351.0)))
                       fine)))
         (vein (+ (dot local plane)
                  (* radius 0.81 (- (fract (* seed 3.11)) 0.51))
                  (* 0.041 (- patches 0.5))
                  (* 0.023 (- moss-tuft 0.5))
                  (* 0.006 (- grain 0.5))))
         (gap (abs vein))
         (exposed (* (smoothstep 0.13 0.44 radius)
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
         (upward (swizzle (mix sn0 facet-n 0.17) :y))
         (moss (boulder-moss wp n-base view radius seed area detail fine
                             rock-mode a b grain speck incision damp upward film))
         (moss-mask (moss-hit-mask moss))
         (moss-col (moss-hit-tint moss))
         (rim (moss-hit-rim moss))
         (moss-h (moss-hit-height moss))
         (bedded (swizzle centre-rel :w))
         (gneiss (boulder-gneiss albedo radius seed bedded area detail
                                  run down sheet patches moss-tuft grain
                                  speck chips crack))
         (weather (only-where (> bedded 0.5) (vec4 1.0 1.0 1.0 0.0)
                    (bed-weather (+ eye (swizzle centre-rel :xyz)) local
                                 patches moss-tuft grain area)))
         (quartz-lens (gneiss-quartz gneiss))
         (ink (gneiss-mica gneiss))
         (feldspar (gneiss-feldspar gneiss))
         ;; A fracture through a small stone is fresh and pale. Retain
         ;; the mineral grain, with ochre soil packed around the root.
         (stone-base (* (gneiss-tint gneiss) (swizzle weather :xyz)))
         (stone-base
           (only-where wayside stone-base
             (let* ((grains (+ 0.98 (* 0.22 (- grain 0.5))
                               (* 0.39 (- speck 0.5)) (* 0.25 (- chips 0.5))
                               (* 0.22 quartz-lens) (* -0.24 ink)))
                    (fresh (mix stone-base (* grains albedo) 0.78))
                    (h (/ soil-height radius))
                    (dust (- 0.62 (* 0.52 (smoothstep 0.0 0.29 h)))))
               (mix fresh (* grains (vec3 0.195 0.127 0.076)) dust))))
         ;; Pale growing tips surround a darker, pitted centre.
         ;; Keep the colonies separate from the water stain.
         (scab (stone-noise (+ (* wp 11.6) (vec3 2.3 13.2 49.0))))
         (lichen (+ (* 0.60 scab) (* 0.24 (- 1.0 moss-tuft))
                    (* 0.15 grain) (* 0.21 (- speck 0.5))
                    (* 0.19 (- chips 0.5))))
         (margin (+ 0.023 (* 0.085 (smoothstep 0.002 0.021 area))))
         (outside (smoothstep (- 0.681 margin) (+ 0.681 margin) lichen))
         (mature (smoothstep 0.69 0.79 lichen))
         (pits (smoothstep 0.12 0.33 (+ chips (* 0.42 (- speck 0.5)))))
         (colony (* (if wayside 0.0 outside) (mix 1.0 pits mature)
                    (smoothstep -0.48 0.30 upward)
                    (mix (smoothstep 0.0 0.42 rise)
                         (smoothstep 0.003 0.15 soil-height) near-bed)
                    (- 1.0 (* 0.92 wash)) (- 1.0 (* 0.83 crack))))
         (ochre (smoothstep 0.66 0.83 patches))
         (lichen-color (mix (srgb (vec3 0.58 0.604 0.499))
                            (srgb (vec3 0.76 0.513 0.193))
                            ochre))
         (rock-lichen (mix stone-base
                           (* lichen-color (+ 1.11 (* -0.47 mature)
                                              (* 0.48 (- speck 0.5))
                                              (* 0.74 (- chips 0.5))))
                           (* 0.91 colony)))
         (old-wet (* (smoothstep 0.34 0.82 moisture)
                     (- 1.0 (smoothstep 0.06 0.49 rise))))
         ;; Shade the walls of a joint on both sides. A chip on the
         ;; bank can sit in the shadow of a much larger neighbour.
         (neighbour (contact-near relative (swizzle centre-rel :xyz)))
         (joint-gap (swizzle neighbour :x))
         (pinch (- 1.0 (smoothstep -0.01 0.067 joint-gap)))
         (pool (clamp (- 1.0 (* 3.65 joint-gap)) 0.0 1.0))
         (side-shadow (* (swizzle neighbour :w)
                         (+ (* 0.31 pinch) (* 0.69 pool pool))))
         (chips-ao (swizzle (scree-occlusion relative
                               (swizzle centre-rel :xyz)) :x))
         (depth (clamp (* radius 0.27) 0.015 0.39))
         (seat (smoothstep -0.014 depth soil-height))
         (contact (if wayside
                      (smoothstep (* -0.08 radius) (* 0.26 radius) soil-height)
                      (mix (smoothstep -0.03 0.41 rise) seat near-bed)))
         (wicked (* damp 0.74 (- 1.0 contact)))
         (wet-collar (max wash (mix old-wet wicked near-bed)))
         (surface (* (mix rock-lichen moss-col moss-mask)
                     (mix 1.0 (mix 0.44 0.28 wash) wet-collar)
                     (mix (mix 0.36 0.51 near-bed) 1.0 contact)
                     (- 1.0 (* 0.33 side-shadow))
                     (- 1.0 (* 0.26 chips-ao))
                     (- 1.0 (* 0.31 rim detail))))
         ;; Height in metres. Convert its two screen differences back
         ;; to a tangent gradient; the determinant can vanish on a
         ;; silhouette. All differences stay in the local frame.
         (relief-h (+ (* 0.010 (- patches 0.5)) (* -0.011 incision)
                      (* 0.0026 (- grain 0.5)) (* 0.00068 (- speck 0.5))
                      (* 0.00036 (- chips 0.5)) (* 0.0015 colony)
                      (* 0.67 moss-h) (* 0.0016 quartz-lens)
                      (* -0.0014 ink) (swizzle weather :w)))
         (tangent-x (cross3 dy n-base))
         (tangent-y (cross3 n-base dx))
         (d (dot dx tangent-x))
         (slope-n (* (+ (* (derivative-x relief-h) tangent-x)
                        (* (derivative-y relief-h) tangent-y))
                     (/ d (max 1.0e-18 (* d d)))))
         (bump-fade (- 1.0 (smoothstep 0.03 0.12 area)))
         (texture-scale (if wayside (mix 0.26 0.65
                                       (smoothstep 0.009 0.092 radius)) 1.0))
         (bump (* texture-scale slope-n (/ bump-fade
                             (sqrt (+ 1.0 (* 1.4 (dot slope-n slope-n)))))))
         (n (boulder-normal (- n-base bump) sn))
         ;; Snow follows the broad supporting face. A flake lodged in a
         ;; joint should not turn into a long stripe of white granite.
         (round (boulder-normal (swizzle crown :xyz) sn))
         (settled (swizzle crown :w))
         (edge-width (+ 0.006 (* 1.3 area)))
         (level (+ (* (min radius 1.36)
                      (+ (* 0.74 (swizzle round :y)) (* 0.26 (swizzle sn0 :y))
                         (* 0.094 (- patches 0.5)) (* 0.051 (- moss-tuft 0.5))
                         (- (* 0.22 settled) 0.47)))
                   (* bump-fade (+ (* 0.028 (- scab 0.5))
                                   (* 0.012 (- grain 0.5))))
                   (* detail (+ (* 0.019 (- speck 0.5))
                                (* 0.008 (- chips 0.5))))))
         (top (* settled (smoothstep (- 0.0 edge-width) edge-width level)))
         (lip (* settled (smoothstep -0.063 0.0 level)
                 (- 1.0 (smoothstep 0.0 0.088 level))))
         (cold (smoothstep 0.0 0.116 level))
         (drift (* (mix (vec3 0.42 0.62 0.79) (vec3 0.884 0.937 0.98) cold)
                   (+ 1.0 (* 0.11 (- patches 0.5))
                      (* 0.07 (- scab 0.5)) (* 0.14 detail (- chips 0.5)))))
         (surface (mix (* surface (- 1.0 (* 0.48 lip))) drift top))
         (powder-n (boulder-normal
                     (+ (mix round sn0 0.25)
                        (vec3 0.0 (- 0.51 (* 1.03 lip)) 0.0)
                        (* -0.128 bump)
                        (* -0.047 (swizzle b :xzy))) round))
         ;; The cap has the same crystals as the ground around it.
         ;; Look at them along the cap's own axis, so none stretch. A cap
         ;; turns away faster than the ground, so its grain blurs sooner.
         (side (abs round))
         (over (> (swizzle side :y) 0.62))
         (cap-u (if (or over (> (swizzle side :z) (swizzle side :x)))
                    (vec3 1.0 0.0 0.0) (vec3 0.0 0.0 1.0)))
         (cap-v (if over (vec3 0.0 0.0 1.0) (vec3 0.0 1.0 0.0)))
         (cap-phase (stone-phase relative eye))
         (snow-phase (vec2 (dot cap-phase cap-u) (dot cap-phase cap-v)))
         (crystals (only-where (> top 0.01) (vec3 0.0 0.0 1.0)
                     (+ (snow-grain snow-phase area)
                        (vec3 (snow-crust snow-phase area) 0.0))))
         (powder-n (- powder-n (* 0.8 (- 1.0 (smoothstep 0.007 0.026 area))
                                      (+ (* cap-u (swizzle crystals :x))
                                         (* cap-v (swizzle crystals :y))))))
         (n (boulder-normal (mix n powder-n top) sn))
         ;; At the foot the same drift turns up the face. The wet
         ;; edge remains level where the bank gives way to water.
         (bed-n (swizzle support :xyz))
         (wall (swizzle sn0 :xz))
         (outward (/ wall (max 0.22 (sqrt (dot wall wall)))))
         (at-foot (* settled near-bed (- 1.0 shore)
                     (smoothstep 0.57 0.84 (swizzle bed-n :y))
                     (- 1.0 (smoothstep 0.018 0.085 area))))
         (bank (snow-bank (swizzle world-position :xz) outward 0.0
                          (+ soil-height (* 0.011 (- speck 0.5)))
                          at-foot bed-n view area))
         (skirt (bank-hit-cover bank))
         (cap (max skirt top))
         (bank-gap (bank-hit-gap bank))
         (drifts (only-where (> skirt 0.002) (vec2 0.0 0.0)
                   (swizzle (drift-profile (swizzle world-position :xz)) :yz)))
         (slope (+ drifts (bank-hit-slope bank)))
         (bank-n (boulder-normal
                   (- bed-n (vec3 (swizzle slope :x) 0.0 (swizzle slope :y))
                      (* 0.106 bump)) round))
         (bank-color (* (vec3 0.94 0.977 1.0) (bank-tint bank-gap)
                        (+ 1.0 (* 0.08 (- moss-tuft 0.5))
                           (* 0.14 detail (- chips 0.5)))))
         (surface (mix surface bank-color skirt))
         (n (boulder-normal (mix n bank-n skirt) sn))
         (bare (* (- 1.0 cap) (- 1.0 moss-mask)
                  (smoothstep 0.11 0.40 radius)))
         (skin (read-stone wp n-base view light area dist bare rock-mode 0.0))
         (fissure (stone-hit-recess skin))
         (surface (* surface (mix (vec3 1.0 1.0 1.0)
                                  (stone-hit-mineral skin) 0.46)
                     (- 1.0 (* 0.53 fissure))))
         (n (if (> rock-mode 1.5)
                (boulder-normal (+ n (stone-hit-tilt skin)) sn) n))
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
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
         ;; A rounded cap has no flat faces. Its smooth normal can
         ;; face the sun long after a supporting triangle turns away.
         ;; Move the receiver towards the convex envelope, in the
         ;; direction of the continuous normal across each edge.
         (facing (dot round light))
         (cap-graze (- 1.0 (max 0.0 facing)))
         (rim-offset (* round cap-graze (min 0.15 (* 0.132 radius))))
         (rim-light (mix 1.0 (smoothstep -0.29 0.18 facing) top))
         (receiver (+ relative
                      (* close (mix (* facet-n (* 0.021 graze)) rim-offset top))
                      (* view (bank-hit-travel bank))))
         (bias (mix 0.5 (+ 0.081 (* 0.12 graze)) close))
         (lit (* (sun-lit-relative shadow-map shadow-compare receiver
                                   world-position bias 0.5)
                 h-lit))
         (visibility (* (mix 0.05 1.0 lit) rim-light (stone-hit-light skin)))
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
                        moss-mask (- 1.0 cap) visibility 0.60))
         (powder-round (mix sn0 round 0.75))
         (crevice-ao (- 1.0 (* 0.48 crack (- 1.0 moss-mask) (- 1.0 cap))))
         (lambert (clamp (dot n light) 0.0 1.0))
         (response (snow-light cap 0.0 0.0 n light view
                               lambert visibility overcast 1.0))
         (foot-ao (if wayside (mix 0.67 1.0 contact)
                      (mix (mix 0.58 0.22 near-bed) 0.96 contact)))
         (ao (* (mix foot-ao
                       (mix 0.34 1.0 (smoothstep -0.012 0.065 bank-gap))
                       skirt) crevice-ao
                (- 1.0 (* 0.67 side-shadow)) (- 1.0 (* 0.51 fissure))
                (- 1.0 (* 0.78 chips-ao)) (- 1.0 (* 0.45 rim detail))))
         ;; At a centimetre off the bed the lower hemisphere is mostly
         ;; sunlit soil. Use the same diffuse return as the trail, with
         ;; more of the warm scattered light on the flanks.
         (fill (only-where wayside indirect
                 (let* ((facing (max 0.0 (dot n bed-n)))
                        (tint (mix (vec3 1.17 1.0 0.76)
                                   (vec3 1.04 1.0 0.92) facing)))
                   (ground-fill (* indirect tint) sun-light
                                (swizzle sky-sun :y) (* facing lit) h-lit
                                0.90 (swizzle bed-n :y) cap 1.0 0.0))))
         (diffuse (+ (* sun-light (snow-response-sun response) crevice-ao)
                     (* (snow-skylight fill cap) ao
                        (snow-response-sky response))
                     (lamp-light lamp lamp-color world-position n)))
         (tilt (stone-hit-tilt skin))
         (polish (max (max quartz-lens (stone-hit-polish skin))
                      (max (max (* 0.77 feldspar) (* 0.86 ink))
                           (smoothstep 0.04 0.34 (dot tilt tilt)))))
         (dry (mix (mix 0.74 0.42 polish) 0.95 (max colony fissure)))
         (dry (if wayside (mix 0.87 0.68 polish) dry))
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
              (* (swizzle sun-specular :xyz) 3.2
                 (snow-flash snow-phase area
                             (vec2 (dot dx cap-u) (dot dx cap-v))
                             (vec2 (dot dy cap-u) (dot dy cap-v))
                             top 0.0 visibility overcast powder-round light
                             view))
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
                                    (* sky-open ao (- 1.0 (* 0.75 rough))
                                       (if wayside (mix 0.34 0.8 lit) 1.0))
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
    (surface-motion
      (stone-motion here
        (+ then (* previous-view-proj
                   (vec4 (+ (* (moss-hit-shift moss) (- 1.0 cap))
                            (* view (bank-hit-travel bank))) 0.0)))
        skin previous-view-proj)
      surface n (if (> rock-mode 0.5) seen (mix 0.81 0.39 wet-collar)))))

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
                 (corners :storage-buffer :binding 5 :element :vec4)
                 (frame :uniform-block :binding 6 :members #.*frame*)
                 (floor-sheet :texture-2d :binding 7)
                 (linear-repeat :sampler :binding 1)))
  (let* ((row (boulder-row instance-index))
         (rock (buffer-element rocks row))
         (ground (buffer-element rocks (+ row (uint 1))))
         (b (shape-boulder rock ground (buffer-element rocks (+ row (uint 2)))
                           (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                      (assume-quantity
                                       (swizzle focus :xyz)
                                       :quantity :world-position :unit :metre))
                           (> (swizzle class :y) 1.5))))
    (let* ((corner (buffer-element corners vertex-index))
           (unit (normalize (swizzle corner :xyz)))
           (p (boulder-sculpt b unit))
           (offset (boulder-offset b p))
           (radial (normalize offset))
           (seed (boulder-shape-seed b))
           (salt (* (vec3 17.1 21.3 13.6) (tree-hash seed (uint 36))))
           (moist (swizzle ground :w))
           (snow (boulder-snow rock ground))
           (fine (= (swizzle class :y) 1.0))
           (centre (boulder-shape-centre b))
           (levels (rock-shadow-levels (* view (vec4 centre 1.0))
                                       (swizzle rock :w) cull tree-window))
           (normal (only-where (and fine (> moist 0.15) (< snow 1.0))
                       radial
                     (rock-surface-normal b unit offset radial)))
           (target (make-rock-corner
                    :point p :radial radial
                    :raised (boulder-top offset radial (swizzle rock :w)
                                         salt normal
                                         (if fine (swizzle levels :y) 0.0)
                                         moist snow)))
           (split (rock-morph b corner target levels snow))
           (delta (- centre (swizzle camera-position :xyz)))
           (keep (rock-presence delta (swizzle rock :w) (swizzle mode :w)))
           (raised (settle-rock (rock-corner-raised split) (swizzle rock :w) keep))
           (rel (- centre (swizzle focus :xyz))))
      (set-output clip-position
                  (clip (* light-view (vec4 (+ rel raised) 1.0))
                        (vec2 0.0 0.0))))))

(define-shader-program boulders-shadow
  :vertex boulders-shadow-vertex)

