;;; A camera-local index over stone, timber and trunks. See
;;; contact_grid.hh. Relative coordinates keep the joints legible at 80 km.
;;; The grid only selects candidates. Measure at the actual surface point.

(define-shader-function contact-distance (position shape axes)
  (let* ((d (- (swizzle position :xz) (swizzle shape :xy)))
         (w (swizzle shape :z))
         (l (swizzle axes :z))
         (gap
           (if (> l 0.0)
               (let* ((axis (swizzle axes :xy))
                      (across (vec2 (- 0.0 (swizzle axis :y))
                                    (swizzle axis :x)))
                      (uv (vec2 (dot axis d) (dot across d)))
                      (q (- (abs uv) (vec2 l w)))
                      (outside (max q (vec2 0.0 0.0))))
                 (+ (sqrt (dot outside outside))
                    (min 0.0 (max (swizzle q :x) (swizzle q :y)))))
               (- (sqrt (dot d d)) w)))
         ;; A bearing or a culvert can end below the road. Retire
         ;; the section in 10 cm, before the wearing course begins.
         (above (- (swizzle position :y) (swizzle axes :w))))
    (if (= (swizzle shape :w) 0.0)
        (mix gap 0.6 (smoothstep 0.0 0.10 above))
        ;; A small stem ends within a few radii. Return the field to
        ;; the other solids outside the tuft and above the cap.
        (if (< (swizzle shape :w) 0.0)
            (mix gap 0.6 (smoothstep (* 2.5 w) (* 6.0 w)
                                     (max gap (abs above)))) gap))))

;;; A single read from the specimen's root plate. Its two 12-bit
;;; distances per float are in units of trunk radius. The table extends
;;; 2.5 radii beyond every tip. For a young tree the 60 cm band can
;;; reach further. Continue the distance outside the square.
(define-shader-abstraction root-contact (p shape axes)
  `(let* ((d (- ,p (swizzle ,shape :xy)))
          (r (swizzle ,shape :z))
          (turn (swizzle ,axes :xy))
          (fwd (vec2 (- 0.0 (swizzle turn :y)) (swizzle turn :x)))
          (local (/ (vec2 (dot d turn) (dot d fwd)) r))
          (extent (swizzle ,axes :w))
          (uv (+ (vec2 48.0 48.0) (* local (/ 48.0 extent))))
          (cell (clamp (floor uv) (vec2 0.0 0.0) (vec2 95.0 95.0)))
          (frac (clamp (- uv cell) (vec2 0.0 0.0) (vec2 1.0 1.0)))
          (x (uint (swizzle cell :x)))
          (base (uint (- 0.0 (swizzle ,axes :z))))
          (at (+ base (/ x (uint 2)) (* (uint 48) (uint (swizzle cell :y)))))
          (pair (buffer-element contacts at))
          (bits (if (= (mod x (uint 2)) (uint 0))
                    (swizzle pair :xy) (swizzle pair :zw)))
          (hi (floor (/ bits 4096.0)))
          (lo (- bits (* hi 4096.0)))
          (vertical (mix lo hi (swizzle frac :x)))
          (sample (mix (swizzle vertical :x) (swizzle vertical :y)
                       (swizzle frac :y)))
          (outside (max (- (abs local) (vec2 extent extent)) (vec2 0.0 0.0))))
     (* r (+ (- (/ sample 256.0) 2.0) (sqrt (dot outside outside))))))

;;; The dominant coordinate is the parameter along a ray from the
;;; stone's centre, with faces ordered +X -X +Y -Y +Z -Z. Read the
;;; plane up to 6 cm away, then interpolate the two outer fronts. Limit
;;; the tangent extension at grazing angles. See boulder_field.cc.
(define-shader-abstraction stone-contact (relative shape axes limit self)
  `(let* ((centre (vec3 (swizzle ,shape :x) (swizzle ,axes :w)
                        (swizzle ,shape :y)))
          (d (- ,relative centre))
          (r (swizzle ,shape :z))
          (reach (+ r ,limit))
          (r2 (dot d d))
          ,@(when self `((delta (- centre ,self)))))
     (only-where (and (> reach 0.0) (< r2 (* reach reach))
                      ,@(when self `((> (dot delta delta) 0.0001))))
         ,limit
       (let* ((ax (abs d))
              (m (max (swizzle ax :x) (max (swizzle ax :y) (swizzle ax :z))))
              (x (= m (swizzle ax :x)))
              (y (= m (swizzle ax :y)))
              (p (if x (swizzle d :yzx) (if y (swizzle d :zxy) d)))
              (face (+ (if x 0.0 (if y 2.0 4.0))
                       (if (< (swizzle p :z) 0.0) 1.0 0.0)))
              (side (swizzle ,axes :y))
              (start-row (swizzle ,axes :x))
              (weight (- (swizzle ,shape :w) 4.0))
              ;; Across a handoff interpolate the two signed distances,
              ;; not the coverage of two different edges. The second
              ;; table has BoulderWindow::coarse_cells intervals.
              (levels (if (> weight 0.0) (uint 2) (uint 1)))
              (gap
                (counted-fold (k levels first 0.0)
                  (let* ((other (> k (uint 0)))
                         (base (if other
                                   (+ start-row (* 6.0 (+ side 1.0)
                                                       (+ side 1.0)))
                                   start-row))
                         (side (if other 12.0 side))
                         (q (/ (swizzle p :xy) (max 1.0e-6 m)))
                         (uv (* (* 0.5 side) (+ (vec2 1.0 1.0) q)))
                         (cell (clamp (floor uv) (vec2 0.0 0.0)
                                      (* (- side 1.0) (vec2 1.0 1.0))))
                         (t0 (- uv cell))
                         (pitch (+ side 1.0))
                         (line (+ (* face pitch) (swizzle cell :y)))
                         (i (uint (+ base (* pitch line)
                                     (swizzle cell :x))))
                         (j (+ i (uint pitch)))
                         (a (mix (buffer-element contacts i)
                                 (buffer-element contacts (+ i (uint 1)))
                                 (swizzle t0 :x)))
                         (b (mix (buffer-element contacts j)
                                 (buffer-element contacts (+ j (uint 1)))
                                 (swizzle t0 :x)))
                         (sample (mix a b (swizzle t0 :y)))
                         (inv (/ 1.0 (swizzle sample :x)))
                         (skin (* inv (swizzle sample :y)))
                         (outer (/ (vec2 1.0 1.0) (swizzle sample :zw)))
                         (edge (min (+ skin (* 0.06 inv))
                                    (mix skin (swizzle outer :x) 0.6)))
                         (s (vec4 skin edge outer))
                         (start (swizzle s :xyz))
                         (f (/ (- (vec3 m m m) start)
                               (- (swizzle s :yzw) start)))
                         (gap (+ (* 0.06 (min 1.0 (swizzle f :x)))
                                 (* 0.16 (clamp (swizzle f :y) 0.0 1.0))
                                 (* 0.38 (max 0.0 (swizzle f :z))))))
                    (if other (mix first gap weight) gap)))))
         (max gap (- (sqrt r2) r))))))

;;; x signed metres to the closest solid, y material, z view, w fade.
;;; For sculpted stones carry up to one metre of bound above kind 4.
;;; A cobble closes less sky than a wall at the same distance.
;;; An empty view binds just row zero. Keep it a valid address even on a
;;; backend that speculates both branches of a selection.
;;; For a query from a stone, omit its own entry. Both centres are
;;; relative to this eye. Allow one centimetre for the periodic image
;;; at the far end of an 80 km world.
(define-shader-abstraction contact-near (relative self)
  `(let* ((at (buffer-element contacts (uint 0)))
          (position ,relative)
          (p (swizzle position :xz))
          (radius2 (dot p p))
          (side (swizzle at :y))
          (on (and (> side 0.0) (< radius2 (* side side)))))
     (only-where on (vec4 1.0 0.0 (swizzle at :x) 0.0)
       (let* ((cell (+ (* p (swizzle at :z)) (* side (vec2 0.5 0.5))))
              (last (max 0.0 (- side 1.0)))
              (ix (clamp (floor (swizzle cell :x)) 0.0 last))
              (iz (clamp (floor (swizzle cell :y)) 0.0 last))
              (i (+ ix (* side iz)))
              (row (if on (uint (+ 1.0 i)) (uint 0)))
              (span (buffer-element contacts row))
              ;; Trunks and built sections still end at 24 m. The
              ;; sculpted volumes occupy the tail of each cell.
              (n (swizzle span :y))
              (skip (if (> radius2 576.0) (- n (swizzle span :w)) 0.0))
              (base (+ (swizzle span :x) (* 2.0 skip)))
              (near (counted-fold (k (uint (- n skip))
                                     best (vec3 (swizzle at :w) 0.0 1.0))
                      (let* ((j (+ (uint base) (* k (uint 2))))
                             (shape (buffer-element contacts j))
                             (axes (buffer-element contacts (+ j (uint 1))))
                             (rock (> (swizzle shape :w) 3.5))
                             (d (if rock
                                    (stone-contact position shape axes
                                                   (swizzle best :x) ,self)
                                    (if (< (swizzle axes :z) 0.0)
                                        (root-contact p shape axes)
                                        (contact-distance position
                                                          shape axes))))
                             (fade (if rock (swizzle axes :z) 1.0))
                             ;; Small stems carry minus their radius,
                             ;; so the receiver can scale the crease.
                             (tag (swizzle shape :w))
                             (kind (if rock (+ 4.0 (min 1.0 (swizzle shape :z)))
                                       (if (< tag 0.0)
                                           (- 0.0 (swizzle shape :z))
                                           (if (= tag 0.0) 3.0 tag)))))
                        (if (< d (swizzle best :x))
                            (vec3 d kind fade) best)))))
         (vec4 (swizzle near :xy) (swizzle at :x)
               (* (swizzle near :z)
                  (- 1.0 (if (> (swizzle near :y) 3.5)
                             (smoothstep 2916.0 3600.0 radius2)
                             (smoothstep 324.0 576.0 radius2)))))))))

(define-shader-abstraction contact-at (relative)
  `(contact-near ,relative nil))

;;; One living stool per planting cell. ScatterGrid shares the existing
;;; chip count binding, after the last bin. The 65 cm lattice is fixed in
;;; the world. Store only eye-relative millimetres, including elevation
;;; so a root below a bridge never prints through to the deck.
(define-shader-function stool-index (cell side base)
  (+ base (* (uint 2) (+ (uint (swizzle cell :x))
                         (* side (uint (swizzle cell :y)))))))

(define-shader-function stool-origin (eye tile side)
  (- (floor (/ eye tile)) (* 0.5 (vec2 side side))))

(define-shader-function stool-pack (a b)
  (+ (uint (floor (+ 32768.5 (* a 1000.0))))
     (* (uint 65536) (uint (floor (+ 32768.5 (* b 1000.0)))))))

(define-shader-function stool-unpack (word)
  (* 0.001 (- (vec2 (float (mod word (uint 65536)))
                    (float (/ word (uint 65536))))
              (vec2 32768.0 32768.0))))

;;; The nearest grid vertex sees all four possible neighbours. Every
;;; other shoot is at least (0.5 + 0.1) * 65 cm away (shoot-root).
;;; The largest stool plus its litter fringe ends at 36 cm.
(define-shader-abstraction stool-contact (relative eye solid)
  `(let* ((position ,relative)
          (p (swizzle position :xz))
          (radius2 (dot p p))
          (width (buffer-element scree-counts (uint 5))))
     (only-where (and (> width (uint 0)) (< radius2 576.0)
                      (> (swizzle ,solid :x) 0.0)) ,solid
       (let* ((base (buffer-element scree-counts (uint 6)))
              (tile (* 0.001 (float (buffer-element scree-counts (uint 7)))))
              (origin (stool-origin (swizzle ,eye :xz) tile (float width)))
              (local (+ p (- (swizzle ,eye :xz) (* origin tile))))
              (lo (floor (- (/ local tile) (vec2 0.5 0.5))))
              (hit
                (counted-fold (k (uint 4) best 0.19)
                  (let* ((offset (vec2 (float (mod k (uint 2)))
                                       (float (/ k (uint 2)))))
                         (i (stool-index (+ lo offset) width base))
                         (xz (buffer-element scree-counts i)))
                    (only-where (> xz (uint 0)) best
                      (let* ((yr (stool-unpack
                                   (buffer-element scree-counts
                                                   (+ i (uint 1)))))
                             (delta (- p (stool-unpack xz)))
                             (dy (max 0.0 (- (abs (- (swizzle position :y)
                                                    (swizzle yr :x))) 0.13)))
                             (gap (- (sqrt (+ (dot delta delta) (* dy dy)))
                                     (swizzle yr :y))))
                        (min best gap))))))
              (fade (* (- 1.0 (smoothstep 324.0 576.0 radius2))
                       (- 1.0 (smoothstep 0.105 0.19 hit)))))
         (if (< hit (min 0.19 (swizzle ,solid :x)))
             (vec4 hit 1.0 (swizzle ,solid :z) fade) ,solid)))))

;;; Outward direction across the receiving sheet, on water, soil or snow.
;;; Recover the gap gradient from its two screen differences and the
;;; corresponding world-space steps. A submerged ledge nearly parallel
;;; to the sheet has too little horizontal gradient to deflect it.
(define-shader-function contact-edge (foot dx dy gap-x gap-y footprint)
  (let* ((d (swizzle foot :x))
         (det (- (* (swizzle dx :x) (swizzle dy :z))
                 (* (swizzle dy :x) (swizzle dx :z)))))
    (only-where (and (< d 0.53) (> (abs det) 1.0e-12)) (vec3 0.0 0.0 0.0)
      (let* ((g (/ (vec2 (- (* gap-x (swizzle dy :z))
                             (* gap-y (swizzle dx :z)))
                          (- (* gap-y (swizzle dx :x))
                             (* gap-x (swizzle dy :x))))
                   det))
             (length (sqrt (dot g g)))
             (weight (* (swizzle foot :w) (smoothstep 0.12 0.72 length)
                        (- 1.0 (smoothstep 0.018 0.085 footprint))
                        (- 1.0 (smoothstep 0.26 0.53 d)))))
        (vec3 (/ g (max length 0.001)) weight)))))

;;; The individual shoot and the distant sward read the same opening.
;;; Don't reject a whole 44 cm patch because one foot crosses it.
(define-shader-function contact-cover (hit)
  (let* ((d (swizzle hit :x))
         (edge (if (< (swizzle hit :y) 1.5) 0.026 0.036)))
    (mix 1.0 (smoothstep edge (+ edge 0.056) d) (swizzle hit :w))))

;;; A narrow competition between litter and turf. Resolve the edge with
;;; the existing grain and the footprint of this pixel. Leave the snow.
(define-shader-function contact-soil (base hit xz micro pixel snow)
  (only-where (< (swizzle hit :x) 0.5) (vec4 base 0.0)
    (let* ((d (swizzle hit :x))
           (bark (< (swizzle hit :y) 1.5))
           (h (value-noise (* xz 9.0)))
           ;; Red holds the loose grain. Alpha is the cellular stone
           ;; mosaic and would leave a bright net between the pebbles.
           (grain (swizzle micro :x))
           (fray (+ (* 0.19 (- h 0.5)) (* 0.27 (- grain 0.5))))
           (block (max 0.0 (- (swizzle hit :y) 4.0)))
           (width (if bark 0.157 (+ 0.082 (* 0.059 block))))
           (scale (if (< (swizzle hit :y) 0.0)
                      (* -6.0 (swizzle hit :y)) 1.0))
           (signed (- d (* scale (+ width fray))))
           (aa (clamp pixel 0.007 0.065))
           (soil (* (- 1.0 (smoothstep (- 0.0 aa) aa signed))
                    (- 1.0 snow) (swizzle hit :w)))
           (moss (smoothstep (- 0.58 aa) (+ 0.63 aa)
                             (+ (* 0.75 h) (* 0.37 grain) (* 0.39 d))))
           (loam (if bark (vec3 0.068 0.031 0.012)
                          (vec3 0.056 0.045 0.028)))
           (tint (mix loam (vec3 0.098 0.128 0.034)
                      (* moss (if bark 1.0 (* 0.57 block)))))
           (fleck (+ 0.42 (* 0.48 h) (* 0.88 grain))))
      (vec4 (mix base (* (+ (* 0.21 base) (* 0.79 tint)) fleck) soil)
            soil))))

;;; Sky loss at the foot of a wall of height h falls as the cosine
;;; of its horizon angle approaches one. Limit this model to the inner
;;; band. The narrow crease also catches light below the shadow map's
;;; bias, but only on the side facing away from the sun.
(define-shader-function contact-light (hit edge sun)
  (only-where (< (swizzle hit :x) 0.55) (vec2 1.0 1.0)
    (let* ((d (max 0.0 (swizzle hit :x)))
           (kind (swizzle hit :y))
           (block (max 0.0 (- kind 4.0)))
           (h (if (> block 0.0) (* 0.32 block)
                  (if (< kind 0.0) (* -2.7 kind)
                      (if (< kind 1.5) 0.137 0.083))))
           (wall (- 1.0 (/ d (sqrt (+ (* d d) (* h h))))))
           (fade (* (swizzle hit :w) (- 1.0 (smoothstep 0.31 0.55 d))))
           (crease (- 1.0 (smoothstep 0.0 (if (< kind 0.0) (* -1.6 kind)
                                               0.087) d)))
           (sky (* (- 1.0 (* 0.49 wall)) (- 1.0 (* 0.61 crease))))
           (into (- 0.0 (dot (swizzle edge :xy) (swizzle sun :xz))))
           (shade (* (smoothstep 0.0 0.38 into) (swizzle edge :z)
                     (- 1.0 (smoothstep 0.0 0.14 d)))))
      (vec2 (mix 1.0 sky fade) (- 1.0 (* 0.86 shade))))))

;;; A diagnostic every ten centimetres. Same contour across wet and dry.
(define-shader-function contact-view (hit lit footprint)
  (only-where (and (> (swizzle hit :z) 1.5) (< (swizzle hit :x) 0.55))
      lit
    (let* ((d (swizzle hit :x))
           (width (max 0.04 (* 7.0 footprint)))
           (period (abs (- (fract (+ (* 10.0 d) 0.5)) 0.5)))
           (line (* (- 1.0 (smoothstep 0.0 width period))
                    (- 1.0 (smoothstep 0.02 0.06 footprint))))
           (tint (if (> (swizzle hit :y) 3.5)
                     (vec3 0.13 0.32 1.0)
                     (if (< (swizzle hit :y) 1.5)
                         (vec3 0.025 0.56 0.47) (vec3 0.99 0.27 0.039))))
           (fill (mix (* tint (if (< d 0.0) 0.23 1.0))
                      (vec3 1.0 1.0 0.82) line)))
      (mix lit fill (* 0.87 (swizzle hit :w)
                       (- 1.0 (smoothstep 0.4 0.55 d)))))))

;;; Smaller than the sculpted tables. The GPU already placed every
;;; loose chip on a triangle. Read its short-range sky obstruction from
;;; the same frame's scatter. Query one bin of the 15 m square around
;;; the eye. The scatter has visited every bin touched by each shadow.
(define-shader-function scree-cell (p side)
  (+ (* p (/ side 15.0)) (* 0.5 (vec2 side side))))

;;; The second channel looks along the sunlight ray. A chip is flatter
;;; than a ball. Test the nearest approach to its ellipsoidal hull in
;;; scaled space, then soften the penumbra before the end of the bin.
;;; The boulder pass reads only sky exposure and excludes the stone
;;; on which this shader is running.
(define-shader-abstraction scree-occlusion (relative self)
  `(let* ((position ,relative)
          (xz (swizzle position :xz))
          (d2 (dot position position))
          (side (buffer-element scree-counts (uint 0)))
          (on (and (> side (uint 0)) (< d2 42.25))))
     (only-where on (vec2 0.0 0.0)
       (let* ((axis (vec3 1.0 1.54 1.0))
              (sun-ray (* axis (swizzle sun-direction :xyz)))
              (ray (/ sun-ray (max 0.001 (sqrt (dot sun-ray sun-ray)))))
              (p (floor (scree-cell xz (float side))))
              (cell (+ (uint (swizzle p :x))
                       (* side (uint (swizzle p :y)))))
              (limit (buffer-element scree-counts (uint 1)))
              (base (buffer-element scree-counts (uint 2)))
              (start (+ base (* cell limit)))
              (head (+ cell (buffer-element scree-counts (uint 3))))
              ;; Crowded cells include the entire overflow. No marks
              ;; outside a chip's radius survive and max is idempotent.
              (local (buffer-element scree-counts head))
              (extra (if (> local limit)
                         (buffer-element scree-counts (uint 4)) (uint 0)))
              (end (+ (min limit local) extra))
              (spill (+ base (* side side limit)))
              (shade
                (counted-fold (i end largest (vec2 0.0 0.0))
                  (let* ((row (if (< i limit) (+ start i)
                                  (+ spill (- i limit))))
                         (shape (buffer-element scree-shapes row))
                         (centre (swizzle shape :xyz))
                         ,@(when self `((delta (- centre ,self))))
                         (d (* (- position centre) axis))
                         (inv (swizzle shape :w))
                         (q (* (dot d d) inv))
                         (inside (- 1.0 (smoothstep 0.29 2.25 q)))
                         (along (max 0.0 (- 0.0 (dot d ray))))
                         (miss (- q (* along along inv)))
                         (end2 (if (> inv 64.0) 7.84 2.25))
                         (umbra (* (- 1.0 (smoothstep 0.31 1.03 miss))
                                   (- 1.0 (smoothstep 0.73 end2 q)))))
                    (max largest
                         ,(if self
                              '(vec2 (if (> (dot delta delta) 0.00006)
                                          inside 0.0) 0.0)
                              '(vec2 inside umbra)))))))
         (* shade (- 1.0 (smoothstep 20.25 42.25 d2)))))))

;;; Magenta in the contact survey distinguishes loose chips from
;;; the blue contours of the large stones that shed them.
(define-shader-function scree-view (lit mode shade)
  (if (> mode 1.5)
      (mix lit (vec3 1.0 0.045 0.40) (smoothstep 0.01 0.82 shade))
      lit))
