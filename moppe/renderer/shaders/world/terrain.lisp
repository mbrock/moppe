;;; -- terrain --------------------------------------------------------------

;;; Heights (R32F) and normals (RG16 snorm: x and z) follow the terrain grid;
;;; the world is periodic, so lattice reads wrap.  A chunk is a grid of
;;; vertices at a step of source samples; near the camera the step is a
;;; quarter sample.  Past its morph start a vertex slides onto the exact
;;; surface of the next coarser level, so levels meet without cracks.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *terrain*
    ;; Step x, height scale, step z, inverse flow rows (0 dense, -1 absent).
    `((scale :vec4)
      (fields :vec4)               ; have materials, have stand, 1 / period
      (size :vec4)                 ; terrain samples x,z; surf samples x,z
      (roads :vec4)                ; ribbon reach, buckets x, z, have roads
      (road-shape :vec4)           ; half width, shoulder, crown, blend
      (road-batter :vec4)          ; cut, fill, tyre grid row, local tile reach
      (tread-window :vec4          ; offset from eye, nodes/metre, first node
       :components ((:xy :quantity :plan-displacement :unit :metre)
                    (:z :quantity :inverse-length :unit ((:metre -1)))))
      (snow-window :vec4           ; origin x,z, inverse span, relief metres
       :components ((:xy :quantity :plan-position :unit :metre)
                    (:z :quantity :inverse-length :unit ((:metre -1)))
                    (:w :quantity :distance :unit :metre)))
      ;; Per hearth: centre and reciprocal thaw radius (zero if cold).
      ,@(loop for name in *thaw-slots* collect
          `(,name :vec4
            :components ((:xy :quantity :plan-position :unit :metre)
                         (:z :quantity :inverse-length :unit ((:metre -1))))))
      (fine-window :vec4)          ; origin tx, tz, tile coarse (64), window (8 or 0)
      (fine-mask :vec4))))         ; four 16-bit row masks for slots (sz*8+sx)

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *chunk*
    '((placement :vec4)            ; first instance (water), 0, step, row size
      (morph :vec4))))             ; start, end, parent step, 0

(define-shader-function wrap (cell size)
  (- cell (* size (floor (/ cell size)))))

(define-shader-abstraction height-at (heights cell size)
  `(swizzle (texel-load ,heights (uvec2 (wrap ,cell ,size))) :x))

(define-shader-function unpack-normal (nxz)
  (vec3 (swizzle nxz :x)
        (sqrt (max (- 1.0 (dot nxz nxz)) 0.0))
        (swizzle nxz :y)))

(define-shader-abstraction normal-at (normals sampler cell size)
  `(unpack-normal (swizzle (sample-level ,normals ,sampler
                                         (/ (+ ,cell (vec2 0.5 0.5)) ,size)
                                         0.0)
                           :xy)))

;;; Bilinear height inside a source cell, for the sub-sample near field.
(define-shader-abstraction height-between (heights grid size)
  `(let* ((between-size ,size)
          (between-grid ,grid)
          (between-cell (floor between-grid))
          (between-f (fract between-grid)))
     (mix (mix (height-at ,heights between-cell between-size)
               (height-at ,heights (+ between-cell (vec2 1.0 0.0))
                          between-size)
               (swizzle between-f :x))
          (mix (height-at ,heights (+ between-cell (vec2 0.0 1.0))
                          between-size)
               (height-at ,heights (+ between-cell (vec2 1.0 1.0))
                          between-size)
               (swizzle between-f :x))
          (swizzle between-f :y))))

;;; A value on the triangle surface a coarser level draws: its strips split
;;; each cell along the bottom-left to top-right diagonal.
(define-shader-function on-lattice (v00 v10 v01 v11 f)
  (if (<= (+ (swizzle f :x) (swizzle f :y)) 1.0)
      (+ v00 (* (swizzle f :x) (- v10 v00)) (* (swizzle f :y) (- v01 v00)))
      (+ v11 (* (- 1.0 (swizzle f :y)) (- v10 v11))
         (* (- 1.0 (swizzle f :x)) (- v01 v11)))))

;;; Shared by the water surface, dry grass and aquatic plants.
(define-shader-abstraction sheet-at (sheet cell size)
  `(swizzle (texel-load ,sheet (uvec2 (wrap ,cell ,size))) :xy))

;;; Both lanes of the water sheet, bilinear inside a source cell.
(define-shader-abstraction sheet-between (sheet grid size)
  `(let* ((between-size ,size)
          (between-grid ,grid)
          (between-cell (floor between-grid))
          (between-f (fract between-grid)))
     (mix (mix (sheet-at ,sheet between-cell between-size)
               (sheet-at ,sheet (+ between-cell (vec2 1.0 0.0)) between-size)
               (swizzle between-f :x))
          (mix (sheet-at ,sheet (+ between-cell (vec2 0.0 1.0)) between-size)
               (sheet-at ,sheet (+ between-cell (vec2 1.0 1.0)) between-size)
               (swizzle between-f :x))
          (swizzle between-f :y))))

;;; Sparse currents keep all three components at the sheet's resolution.
;;; A directory entry addresses eight consecutive 3x3 patches of cells.
;;; Rank within its byte mask locates the patch's 4x4 bilinear footprint,
;;; with a complete row and column of neighbours even at the world seam.
;;; See compact_flow in water_flow.hh. Small and dense sheets are direct.
(define-shader-function flow-rank (bits)
  (let* ((pairs (- bits (logand (shift-right bits (uint 1)) (uint 85))))
         (fours (+ (logand pairs (uint 51))
                   (logand (shift-right pairs (uint 2)) (uint 51)))))
    (logand (+ fours (shift-right fours (uint 4))) (uint 15))))

(define-shader-abstraction water-current (uv extent)
  `(let* ((flow-uv ,uv)
          (dy (swizzle scale :w)))
     (if (<= dy 0.0)
         (sample-level flow linear-repeat flow-uv 0.0)
         (let* ((grid (- (* flow-uv ,extent) (vec2 0.5 0.5)))
                (cell (wrap (floor grid) ,extent))
                (bx (/ (uint (swizzle cell :x)) (uint 3)))
                (by (/ (uint (swizzle cell :y)) (uint 3)))
                (cols (/ (+ (uint (swizzle ,extent :x)) (uint 2)) (uint 3)))
                (page (+ bx (* by cols)))
                (group (shift-right page (uint 3)))
                (info (texel-load flow (uvec2 (logand group (uint 2047))
                                              (shift-right group (uint 11)))))
                (mask (uint (swizzle info :z)))
                (bit (shift-left (uint 1) (logand page (uint 7)))))
           (only-where (> (logand mask bit) (uint 0)) (vec4 0.0 0.0 0.0 0.0)
             (let* ((rank (flow-rank (logand mask (- bit (uint 1)))))
                    (slot (+ (uint (swizzle info :x)) rank))
                    (tile (vec2 (float (logand slot (uint 511)))
                                (+ (swizzle info :y)
                                   (float (shift-right slot (uint 9))))))
                    (local (- cell (* 3.0 (vec2 (float bx) (float by)))))
                    (at (+ (* 4.0 tile) local (fract grid) (vec2 0.5 0.5))))
               (sample-level flow linear-repeat
                             (* at (vec2 (/ 1.0 2048.0) dy)) 0.0)))))))

;;; Whether the sheet stands over the coarse ground at a sample.  Dry
;;; samples carry the coarse ground's own height, so where the fine terrain
;;; near the camera dips below the coarse one the sheet would stand over
;;; dry hollows; water may show only beside a sample that is truly wet.
(define-shader-abstraction sheet-wet (heights sheet cell size)
  `(> (swizzle (sheet-at ,sheet ,cell ,size) :x)
      (height-at ,heights ,cell ,size)))

;;; Whether any corner of the source cell holding GRID is wet.
(define-shader-abstraction wet-cell (heights sheet grid size)
  `(let* ((wc-size ,size)
          (wc-cell (floor ,grid)))
     (or (or (sheet-wet ,heights ,sheet wc-cell wc-size)
             (sheet-wet ,heights ,sheet (+ wc-cell (vec2 1.0 0.0)) wc-size))
         (or (sheet-wet ,heights ,sheet (+ wc-cell (vec2 0.0 1.0)) wc-size)
             (sheet-wet ,heights ,sheet (+ wc-cell (vec2 1.0 1.0)) wc-size)))))

(define-shader-function field-uv (xz lattice)
  (/ (* xz (swizzle lattice :xy)) (swizzle lattice :w)))

;;; Whether coarse tile (TX, TZ) is inside the active toroidal fine window and
;;; holds a refined tile.  MASK packs two 8-bit rows per float lane (0..65535).
(define-shader-function fine-slot-valid (tx tz extent fine-win mask)
  (let* ((wside (swizzle fine-win :w))
         (tiles (/ extent (max (swizzle fine-win :z) 1.0)))
         (rx (wrap (- tx (swizzle fine-win :x)) (swizzle tiles :x)))
         (rz (wrap (- tz (swizzle fine-win :y)) (swizzle tiles :y)))
         (inside (and (> wside 0.5) (< rx wside) (< rz wside)))
         (sx (uint (wrap tx wside)))
         (sz (uint (wrap tz wside)))
         (word (if (< sz (uint 2))
                   (uint (swizzle mask :x))
                   (if (< sz (uint 4))
                       (uint (swizzle mask :y))
                       (if (< sz (uint 6))
                           (uint (swizzle mask :z))
                           (uint (swizzle mask :w))))))
         (bit (+ (* (mod sz (uint 2)) (uint 8)) sx)))
    (and inside (> (logand (shift-right word bit) (uint 1)) (uint 0)))))

;;; Smooth 0..1 weight inside the active toroidal fine window AND against any
;;; unrefined neighboring tile inside the window, tapering over 35% of a tile
;;; width so fine tiles never snap against unready neighbors or coarse terrain.
(define-shader-function fine-window-weight (grid extent fine-win mask)
  (let* ((wside (swizzle fine-win :w))
         (tile (max (swizzle fine-win :z) 1.0))
         (tiles (/ extent tile))
         (span (* wside tile))
         (origin (* (swizzle fine-win :xy) tile))
         (rel (wrap (- grid origin) extent))
         (margin (max 4.0 (* 0.42 tile)))
         ;; A fully resident axis wraps onto itself without a coarse edge.
         (dx (if (>= span (swizzle extent :x)) margin
                 (min (swizzle rel :x) (- span (swizzle rel :x)))))
         (dz (if (>= span (swizzle extent :y)) margin
                 (min (swizzle rel :y) (- span (swizzle rel :y)))))
         (win-w (smoothstep 0.0 margin (min dx dz)))
         (gwrap (wrap grid extent))
         (tx (floor (/ (swizzle gwrap :x) tile)))
         (tz (floor (/ (swizzle gwrap :y) tile)))
         (lx (- (swizzle gwrap :x) (* tx tile)))
         (lz (- (swizzle gwrap :y) (* tz tile)))
         (nm (max 4.0 (* 0.35 tile)))
         (tx-m (wrap (- tx 1.0) (swizzle tiles :x)))
         (tx-p (wrap (+ tx 1.0) (swizzle tiles :x)))
         (tz-m (wrap (- tz 1.0) (swizzle tiles :y)))
         (tz-p (wrap (+ tz 1.0) (swizzle tiles :y)))
         (wl (if (fine-slot-valid tx-m tz extent fine-win mask)
                 1.0 (smoothstep 0.0 nm lx)))
         (wr (if (fine-slot-valid tx-p tz extent fine-win mask)
                 1.0 (smoothstep 0.0 nm (- tile lx))))
         (wb (if (fine-slot-valid tx tz-m extent fine-win mask)
                 1.0 (smoothstep 0.0 nm lz)))
         (wt (if (fine-slot-valid tx tz-p extent fine-win mask)
                 1.0 (smoothstep 0.0 nm (- tile lz)))))
    (if (> wside 0.5)
        (* win-w (min (min wl wr) (min wb wt)))
        0.0)))

;;; Outside the active window fine-window-weight is zero, independent
;;; of slot residency. Test this before looking up any fine samples.
(define-shader-function inside-fine-window (grid extent win)
  (let* ((span (* (swizzle win :z) (swizzle win :w)))
         (origin (* (swizzle win :xy) (swizzle win :z)))
         (rel (wrap (- grid origin) extent)))
    (and (> (swizzle win :w) 0.5)
         (< (swizzle rel :x) span) (< (swizzle rel :y) span))))

;;; Bilinear height from the streamed 4x fine height atlas when all four
;;; bilinear corner texels sit inside valid refined tiles, blended smoothly
;;; into the coarse height grid along the fine window's outer border.  Aligned
;;; with sample_coarse_bicubic's centroid offset (fine = 4 * grid + 1.5).
(define-shader-abstraction ground-height-between (heights fine-heights grid
                                                  size)
  `(let* ((ghb-size ,size)
          (ghb-grid ,grid)
          (ghb-wside (swizzle fine-window :w))
          (ghb-coarse (height-between ,heights ghb-grid ghb-size)))
     (if (> ghb-wside 0.5)
         (let* ((ghb-tile-fine (* (swizzle fine-window :z) 4.0))
                (ghb-fine-extent (* ghb-size 4.0))
                (ghb-fine (wrap (+ (* ghb-grid 4.0) (vec2 1.5 1.5))
                                ghb-fine-extent))
                (ghb-f0 (floor ghb-fine))
                (ghb-frac (fract ghb-fine))
                (ghb-f1 (wrap (+ ghb-f0 (vec2 1.0 1.0)) ghb-fine-extent))
                (ghb-tx0 (floor (/ (swizzle ghb-f0 :x) ghb-tile-fine)))
                (ghb-tz0 (floor (/ (swizzle ghb-f0 :y) ghb-tile-fine)))
                (ghb-tx1 (floor (/ (swizzle ghb-f1 :x) ghb-tile-fine)))
                (ghb-tz1 (floor (/ (swizzle ghb-f1 :y) ghb-tile-fine)))
                (ghb-ok (and (fine-slot-valid ghb-tx0 ghb-tz0 ghb-size
                                              fine-window fine-mask)
                             (fine-slot-valid ghb-tx1 ghb-tz0 ghb-size
                                              fine-window fine-mask)
                             (fine-slot-valid ghb-tx0 ghb-tz1 ghb-size
                                              fine-window fine-mask)
                             (fine-slot-valid ghb-tx1 ghb-tz1 ghb-size
                                              fine-window fine-mask))))
           (if ghb-ok
               (let* ((ghb-atlas (* ghb-wside ghb-tile-fine))
                      (ghb-ax0 (uint (wrap (swizzle ghb-f0 :x) ghb-atlas)))
                      (ghb-az0 (uint (wrap (swizzle ghb-f0 :y) ghb-atlas)))
                      (ghb-ax1 (uint (wrap (swizzle ghb-f1 :x) ghb-atlas)))
                      (ghb-az1 (uint (wrap (swizzle ghb-f1 :y) ghb-atlas)))
                      (ghb-h00 (swizzle (texel-load ,fine-heights
                                                    (uvec2 ghb-ax0 ghb-az0))
                                        :x))
                      (ghb-h10 (swizzle (texel-load ,fine-heights
                                                    (uvec2 ghb-ax1 ghb-az0))
                                        :x))
                      (ghb-h01 (swizzle (texel-load ,fine-heights
                                                    (uvec2 ghb-ax0 ghb-az1))
                                        :x))
                      (ghb-h11 (swizzle (texel-load ,fine-heights
                                                    (uvec2 ghb-ax1 ghb-az1))
                                        :x))
                      (ghb-fine-h (mix (mix ghb-h00 ghb-h10 (swizzle ghb-frac :x))
                                       (mix ghb-h01 ghb-h11 (swizzle ghb-frac :x))
                                       (swizzle ghb-frac :y)))
                      (ghb-w (fine-window-weight ghb-grid ghb-size
                                                 fine-window fine-mask)))
                 (mix ghb-coarse ghb-fine-h ghb-w))
               ghb-coarse))
         ghb-coarse)))

;;; Surface unit normal from the 4x fine height atlas via central differences
;;; when all four stencil taps lie inside valid refined tiles, blended smoothly
;;; into the coarse normal texture along the fine window's outer border.
(define-shader-abstraction ground-normal-at (heights fine-heights normals
                                             sampler grid size)
  `(let* ((gna-size ,size)
          (gna-grid ,grid)
          (gna-wside (swizzle fine-window :w))
          (gna-coarse (normal-at ,normals ,sampler gna-grid gna-size)))
     (if (> gna-wside 0.5)
         (let* ((gna-tile-fine (* (swizzle fine-window :z) 4.0))
                (gna-fine-extent (* gna-size 4.0))
                (gna-fm (wrap (+ (* (- gna-grid (vec2 0.25 0.25)) 4.0)
                                 (vec2 1.5 1.5))
                              gna-fine-extent))
                (gna-fp (wrap (+ (* (+ gna-grid (vec2 0.25 0.25)) 4.0)
                                 (vec2 1.5 1.5))
                              gna-fine-extent))
                (gna-tx0 (floor (/ (swizzle gna-fm :x) gna-tile-fine)))
                (gna-tz0 (floor (/ (swizzle gna-fm :y) gna-tile-fine)))
                (gna-tx1 (floor (/ (swizzle gna-fp :x) gna-tile-fine)))
                (gna-tz1 (floor (/ (swizzle gna-fp :y) gna-tile-fine)))
                (gna-ok (and (fine-slot-valid gna-tx0 gna-tz0 gna-size
                                              fine-window fine-mask)
                             (fine-slot-valid gna-tx1 gna-tz0 gna-size
                                              fine-window fine-mask)
                             (fine-slot-valid gna-tx0 gna-tz1 gna-size
                                              fine-window fine-mask)
                             (fine-slot-valid gna-tx1 gna-tz1 gna-size
                                              fine-window fine-mask))))
           (if gna-ok
               (let* ((gna-hx0 (ground-height-between
                                ,heights ,fine-heights
                                (- gna-grid (vec2 0.25 0.0)) gna-size))
                      (gna-hx1 (ground-height-between
                                ,heights ,fine-heights
                                (+ gna-grid (vec2 0.25 0.0)) gna-size))
                      (gna-hz0 (ground-height-between
                                ,heights ,fine-heights
                                (- gna-grid (vec2 0.0 0.25)) gna-size))
                      (gna-hz1 (ground-height-between
                                ,heights ,fine-heights
                                (+ gna-grid (vec2 0.0 0.25)) gna-size))
                      (gna-dhdx (/ (* (- gna-hx1 gna-hx0) (swizzle scale :y))
                                   (* 0.5 (swizzle scale :x))))
                      (gna-dhdz (/ (* (- gna-hz1 gna-hz0) (swizzle scale :y))
                                   (* 0.5 (swizzle scale :z))))
                      (gna-fine-n (normalize (vec3 (* -1.0 gna-dhdx) 1.0
                                                   (* -1.0 gna-dhdz))))
                      (gna-w (fine-window-weight gna-grid gna-size
                                                 fine-window fine-mask)))
                 (normalize (mix gna-coarse gna-fine-n gna-w)))
               gna-coarse))
         gna-coarse)))

;;; The ground's height under a world point, bilinear between samples.
(define-shader-abstraction sample-ground (heights xz lattice)
  `(* (height-between ,heights
                      (* ,xz (swizzle ,lattice :xy))
                      (vec2 (swizzle ,lattice :w) (swizzle ,lattice :w)))
      (swizzle ,lattice :z)))

;;; The ground's height under a world point, using the streamed fine atlas when
;;; resident.
(define-shader-abstraction sample-ground-fine (heights fine-heights xz lattice)
  `(* (ground-height-between ,heights ,fine-heights
                             (* ,xz (swizzle ,lattice :xy))
                             (vec2 (swizzle ,lattice :w)
                                   (swizzle ,lattice :w)))
      (swizzle ,lattice :z)))

;;; -- the roads ------------------------------------------------------------
;;;
;;; The built roads exactly (terrain/roads.hh's RoadSurface), finer than the
;;; height field: three rows a segment, (ax az bx bz), (height at a, at b,
;;; distance along at a, 0 road, 1 footpath, 2 a bridge's deck, 3 paved),
;;; and (tangents of half the bends at a and b, half-width, shoulder), via
;;; a grid of buckets that each list the segments passing near them.  The
;;; ground's footing in physics reads the same segments, so what is drawn
;;; near the camera is what the wheels meet.

(define-shader-function road-seam (delta period)
  (- delta (* period (floor (+ (/ delta period) 0.5)))))

;;; How far along a segment a point lies, 0 to 1, between the mitres at its
;;; ends (RoadSurface's mitred): ON metres along it and ASIDE to its left,
;;; LENGTH long, bending by BENDS' half-tangents at its start and end.  Both
;;; segments at a bend give a point on their mitre the same height; on the
;;; outside of the bend each ends square and the wedge between is level.
(define-shader-function road-mitred (on aside length bends)
  (let* ((a (clamp aside -6.5 6.5))
         (cut-a (max (* a (swizzle bends :x)) 0.0))
         (cut-b (max (* a (swizzle bends :y)) 0.0))
         (span (max (- length cut-a cut-b) (* 0.1 length))))
    (clamp (/ (- on cut-a) (max span 1.0e-6)) 0.0 1.0)))

;;; Ease the resampled survey line without growing the segment buffers.
;;; The cubic passes through both stations. Its derivative at either end
;;; is the bisector of the two chords. This is the same frame used by
;;; RoadSurface::nearest, the near ribbon, field, grass and shadow.
(define-shader-function road-can-bow (len bends kind)
  (let* ((bend (max (abs (swizzle bends :x)) (abs (swizzle bends :y)))))
    (and (> bend 0.0005)
         (if (= kind 1.0)
             (let* ((low (min (abs (swizzle bends :x)) (abs (swizzle bends :y))))
                    (bow (+ (* 0.25 low) (* (/ 4.0 27.0) (- bend low)))))
               (and (< bend 0.45) (>= len 0.25) (< (* bow len) 0.37)))
             (and (< kind 6.0) (< bend 0.18) (>= len 2.25)
                  (< (* bend len) 2.0))))))

(define-shader-function road-arc (len bends fraction)
  (let* ((a (swizzle bends :x))
         (b (swizzle bends :y))
         (bend (mix a b fraction))
         (bow (* fraction (- 1.0 fraction))))
    (vec2 (* -1.0 len bow bend)
          (- (* (- (* 2.0 fraction) 1.0) bend) (* bow (- b a))))))

;;; Refine a station between the two mitres by projecting on its tangent.
;;; Past either end keep measuring to that endpoint, not an infinite line.
(define-shader-function road-coordinates (on side len bends kind)
  (let* ((curved (road-can-bow len bends kind))
         (share (if curved
                    (let* ((a (swizzle bends :x))
                           (span (max (* 0.25 len)
                                      (- len (* side (+ a (swizzle bends :y))))))
                           (s (clamp (/ (- on (* side a)) span) 0.0 1.0))
                           (first (road-arc len bends s))
                           (k (swizzle first :y))
                           (advance (/ (+ (- on (* len s))
                                          (* (- side (swizzle first :x)) k))
                                       (+ 1.0 (* k k)))))
                      (clamp (+ s (/ advance len)) 0.0 1.0))
                    (road-mitred on side len bends)))
         (arc (if curved (road-arc len bends share) (vec2 0.0 0.0)))
         (x (- on (if curved (* len share) (clamp on 0.0 len))))
         (y (- side (swizzle arc :x))))
    (vec3 share (* (- (* 2.0 (step 0.0 y)) 1.0)
                   (sqrt (+ (* x x) (* y y))))
          (swizzle arc :y))))

;;; A drive starts at the public way. Keep its threshold even where the
;;; stronger through road wins. Use the first chord as the tangent frame
;;; for both turns. A paired print also occurs on the graded rally loop.
(define-shader-abstraction drive-start (index)
  `(only-where (and (= kind 1.0) (= (swizzle more :z) 0.0)
                    (< (dot pa pa) 121.0)) 0.0
     (let* ((word (buffer-element ,index (+ (road-data s) (uint 3)))))
       (* 0.03125 (float (shift-right word (uint 24)))))))

;;; Bring the turning circle to the edge of a wider road. The
;;; tangent in a cart track runs straight through its centre.
(define-shader-function drive-frame (pa dir len2 start)
  (let* ((unit (/ dir (sqrt (max len2 1.0e-6))))
         (axis (vec2 (- 0.0 (swizzle unit :y)) (swizzle unit :x)))
         (shift (clamp (- start 2.12) -1.75 4.0)))
    (vec2 (dot axis pa) (- (dot unit pa) shift))))

;;; The nearest segment to XZ within the bucket's reach, a built road before
;;; any footpath. The index is negative when there's no match. Only the
;;; terrain mesh needs the distance beyond the nearest deck and its height
;;; in the middle lanes. A triangle can overlap the deck even when some
;;; other segment wins at a vertex. See RoadSurface::nearest.
(define-shader-abstraction road-nearest (segments index xz want)
  `(road-search ,segments ,index ,xz ,want nil))

(define-shader-abstraction road-search
    (segments index xz want mode &optional axis)
  `(let* ((road-period (* (swizzle size :xy)
                          (vec2 (swizzle scale :x) (swizzle scale :z))))
          (road-p (- ,xz (* road-period (floor (/ ,xz road-period)))))
          ;; The buckets divide the period evenly.
          (road-cell (/ road-period (max (swizzle roads :yz) (vec2 1.0 1.0))))
          (road-bx (min (floor (/ (swizzle road-p :x) (swizzle road-cell :x)))
                        (- (swizzle roads :y) 1.0)))
          (road-bz (min (floor (/ (swizzle road-p :y) (swizzle road-cell :y)))
                        (- (swizzle roads :z) 1.0)))
          (road-slot (* (uint 2) (uint (+ (* road-bz (swizzle roads :y))
                                          road-bx))))
          (road-looking (and ,want (> (swizzle roads :w) 0.5)))
          (parent-offset (if road-looking
                           (buffer-element ,index road-slot)
                           (uint 0)))
          ;; On the large map a single bucket can contain a whole
          ;; garden. Dropping later arms leaves a square cut at its
          ;; edge. As on the CPU, visit the full list for this cell.
          (parent-count (if road-looking
                          (buffer-element ,index (+ road-slot (uint 1)))
                          (uint 0)))
          ;; Dense parents point to 4 x 4 shorter lists, in the same
          ;; order. Only those lists need an extra indirection.
          (child (only-where (= parent-count (uint #x80000000))
                   (uvec2 parent-offset parent-count)
                   (let* ((local (- (/ road-p road-cell) (vec2 road-bx road-bz)))
                          (cell (clamp (floor (* local 4.0))
                                       (vec2 0.0 0.0) (vec2 3.0 3.0)))
                          (at (+ parent-offset
                                 (* (uint 2) (uint (+ (swizzle cell :x)
                                                      (* 4.0 (swizzle cell :y))))))))
                     (uvec2 (buffer-element ,index at)
                            (buffer-element ,index (+ at (uint 1)))))))
          (road-offset (swizzle child :x))
          (road-count (swizzle child :y)))
     (counted-fold (k road-count best ,(if (eq mode :bench)
                                          '(vec2 0.0 0.0)
                                          '(vec4 1.0e6 1.0e6 0.0 -1.0)))
       (let* ((s (buffer-element ,index (+ road-offset k)))
              (ends (buffer-element ,segments (* s (uint 3))))
              (more (buffer-element ,segments (+ (* s (uint 3)) (uint 1))))
              (pa (vec2 (road-seam (- (swizzle road-p :x) (swizzle ends :x))
                                   (swizzle road-period :x))
                        (road-seam (- (swizzle road-p :y) (swizzle ends :y))
                                   (swizzle road-period :y))))
              (dir (- (swizzle ends :zw) (swizzle ends :xy)))
              (len2 (dot dir dir))
              (lon (dot pa dir))
              (at-t (clamp (/ lon (max len2 1.0e-6)) 0.0 1.0))
              (off (- pa (* dir at-t)))
              (dist (sqrt (dot off off)))
              ;; Kind: 0 a road on its own formation, 1 a path that
              ;; follows the hill, 2 bridge deck, 3 paved, 6 tunnel.
              ;; Match RoadSurface::reach. Outside it even a solitary
              ;; candidate is invalid. The next bucket may not include
              ;; that road, leaving sharp wedges in the cut and fill.
              (is-path (- 1.0 (min (abs (- (swizzle more :w) 1.0)) 1.0)))
              ;; Match RoadSurface::nearest at shared corridors. An
              ;; unpaved shortcut can run right along a bridge, often
              ;; in reverse. Its earthwork must stop at the abutments.
              (kind (swizzle more :w))
              ;; The painted climb can cross a racing bench. Keep the
              ;; raised profile out to the foot of the bank, like
              ;; RoadSurface::nearest. Paint meets at the tread edge.
              (bank
                (only-where (and (= kind 1.0) (< dist 11.5)) 0.0
                  (let* ((shape (buffer-element ,segments (+ (* s (uint 3))
                                                             (uint 2))))
                         (half (swizzle shape :z))
                         (extent ,(if (eq mode :paint) 'half
                                      '(+ half (swizzle shape :w)
                                          (* 1.6 (swizzle road-shape :w))))))
                    (if (> (buffer-element ,index (+ (road-data s)
                                                      (uint 2))) (uint 0))
                        (if (and (> half 2.0) (<= dist extent)) extent 0.0)
                        ;; A worn walk crossing a formed trail leaves all
                        ;; of its bank intact. Only the paint can win.
                        ,(if (eq mode :paint) 0.0
                             '(if (< half 2.0) -6.0 0.0))))))
              (priority
                (only-where (or (= kind 2.0) (= kind 3.0) (= kind 6.0)) bank
                  (let* ((span (buffer-element ,segments (+ (* s (uint 3))
                                                            (uint 2))))
                         (lat (- (* (swizzle dir :x) (swizzle pa :y))
                                 (* (swizzle dir :y) (swizzle pa :x))))
                         (lo (min 0.0 (* lat (swizzle span :x))))
                         (hi (- len2 (min 0.0 (* lat (swizzle span :y))))))
                    (if (and (>= lon lo) (<= lon hi)
                             (<= dist (+ (swizzle span :z) (swizzle span :w))))
                        (if (or (= kind 2.0) (= kind 6.0)) 24.0 12.0) 0.0))))
              ;; The carriageway owns the formation through its batter.
              ;; Dirt and grass meet at its actual shoulder. Compare the
              ;; two treads there by distance to their respective edges
              ;; so a narrow path cannot bite a slot out of a wide drive.
              (rank (if (> dist 11.5) 1.0e6
                        ,(if (eq mode :paint)
                           `(let* ((widths (buffer-element ,segments
                                              (+ (* s (uint 3)) (uint 2))))
                                   (edge (- dist (swizzle widths :z)))
                                   (lip (- edge (* 0.75 (swizzle widths :w)))))
                              (if (> is-path 0.5)
                                  (- edge bank)
                                  (- lip priority (if (<= lip 0.0) 8.0 0.0))))
                           '(- (+ dist (* 7.0 is-path)) priority)))))
         ,(cond
            ((eq mode :paint)
             ;; Y/Z are free here. Keep the nearest private turn-in
             ;; without making a second trip through the bucket.
             `(let* ((start (drive-start ,index))
                     (prev (swizzle best :yz))
                     (frame
                       (only-where (> start 0.0) prev
                         (let* ((here (drive-frame pa dir len2 start)))
                           (if (< (dot here here) (dot prev prev))
                               here prev)))))
                (vec4 (min rank (swizzle best :x)) frame
                      (if (< rank (swizzle best :x)) (float s)
                          (swizzle best :w)))))
            ((eq mode :partner)
             ;; Choose the other arm. The two adjoining segments of one
             ;; curve often lie in this bucket too.
             `(let* ((d (dot ,axis dir))
                     (take (and (= kind 3.0) (< dist 11.5)
                                (< (* d d) (* 0.96 len2))
                                (< dist (swizzle best :x)))))
                (if take (vec4 dist 0.0 0.0 (float s)) best)))
            ((eq mode :bench)
             ;; Accumulate the profiles of all arms of a walking junction,
             ;; regardless of which one won the paint or direction query.
             `(if (and (> is-path 0.5) (< dist 3.75))
                  (let* ((shape (buffer-element ,segments (+ (* s (uint 3)) (uint 2))))
                         (slopes (buffer-element ,index (+ (road-data s) (uint 2))))
                         (len (sqrt (max len2 1.0e-6)))
                         (side (/ (- (* (swizzle dir :x) (swizzle pa :y))
                                     (* (swizzle dir :y) (swizzle pa :x))) len))
                         (frame (road-coordinates (/ lon len) side len
                                                  (swizzle shape :xy) kind))
                         (t0 (swizzle frame :x))
                         (half (swizzle shape :z))
                         (tilt (apron-pair slopes))
                         (fall (- 1.0 (smoothstep 0.0 3.75 dist)))
                         (w (if (and (> slopes (uint 0)) (<= half 2.0))
                                (* fall fall) 0.0))
                         (h (+ (mix (swizzle more :x) (swizzle more :y) t0)
                               (* (mix (swizzle tilt :x) (swizzle tilt :y) t0)
                                  (clamp (swizzle frame :y) (- 0.0 half) half)))))
                    (+ best (* w (vec2 h 1.0))))
                  best))
            ((eq mode :deck)
              `(let* ((deck
                        (only-where (and (or (= kind 2.0) (= kind 6.0))
                                         (<= dist 11.5))
                            (swizzle best :yz)
                          (let* ((span (buffer-element ,segments
                                           (+ (* s (uint 3)) (uint 2))))
                                 (dx (swizzle dir :x))
                                 (dz (swizzle dir :y))
                                 ;; Six adjacent triangles with edges in x, z
                                 ;; and the (+x,-z) diagonal. Project one cell
                                 ;; along and across the span.
                                 (span-xy (max (max (abs dx) (abs dz)) 1.0e-6))
                                 ;; A portal needs the same cut at its
                                 ;; threshold only, never along the bore.
                                 (past
                                   (only-where (= kind 6.0)
                                     (max 0.0 (max (- 0.0 lon) (- lon len2)))
                                     (let* ((flags (shift-right
                                                     (buffer-element ,index
                                                       (+ (road-data s) (uint 2)))
                                                     (uint 30))))
                                       (min (if (> (logand flags (uint 1)) (uint 0))
                                                (abs lon) 1.0e6)
                                            (if (> flags (uint 1))
                                                (abs (- lon len2)) 1.0e6)))))
                                 (side (- (abs (- (* dx (swizzle pa :y))
                                                  (* dz (swizzle pa :x))))
                                          (* (sqrt len2) (+ (swizzle span :z)
                                                            (if (= kind 6.0) 0.0
                                                                (swizzle span :w))))))
                                 (beyond
                                   (max (/ past (max span-xy (abs (- dx dz))))
                                        (/ side (max span-xy (abs (+ dx dz)))))))
                            (if (< beyond (swizzle best :y))
                                (vec2 beyond (mix (swizzle more :x)
                                                  (swizzle more :y) at-t))
                                (swizzle best :yz))))))
                 (vec4 (min rank (swizzle best :x)) deck
                       (if (< rank (swizzle best :x)) (float s) (swizzle best :w)))))
            (t
              ;; The walking bench must fade into the bank where a
              ;; carriageway takes over. Keep its competing rank in Y.
              `(vec4 (min rank (swizzle best :x))
                     (if (> is-path 0.5) (swizzle best :y)
                         (min rank (swizzle best :y)))
                     ,(if (eq mode :ribbon)
                          `(let* ((start (drive-start ,index)))
                             (only-where (> start 0.0) (swizzle best :z)
                               (let* ((p (drive-frame pa dir len2 start))
                                      (away (smoothstep 26.0 48.0 (dot p p))))
                                 (max (swizzle best :z) (- 1.0 away)))))
                          0.0)
                     (if (< rank (swizzle best :x)) (float s)
                         (swizzle best :w)))))))))

(define-shader-struct road-point
  (found :float)                   ; 1 on a road or footpath's reach, else 0;
                                   ; 0 too over a bridge, whose deck is a mesh
  (footpath :float)                ; 1 on a garden walk or a race course,
                                   ; trodden or laid out on the raw field
  (bench :float)                   ; path has a surveyed cross section
  (bench-height :float)            ; outsloped mineral surface here
  (lip :float)                     ; loose fill at the bank
  (passage :vec2)                  ; past use and present upkeep
  (print-style :float)             ; terrain::TreadPrint in the survey
  (deck :float)                    ; 1 over a bridge's span
  (tunnel :float)                  ; 1 over a rock tunnel bore
  (paved :float)                   ; 1 a paved road/highway, 0 gravel or path
  (half-width :float)              ; segment carriageway half-width, metres
  (shoulder :float)                ; segment shoulder width, metres
  (ground :vec4)                   ; terrain::BedGround of an unsealed way:
                                   ; damp, stone, care and lime,
  (cover :vec2)                    ; bedrock and trees
  (across :float)                  ; metres from the line, signed
  (along :float)                   ; metres along the road
  (end-distance :vec2)             ; station from each end of this segment
  (dir :vec2)                      ; the way along, a unit vector over xz
  (centre :float)                  ; the line's height, metres
  (slope :vec2))                   ; the tread's rise per metre over xz

;;; Eight words after the directory per segment. Length, grades, apron
;;; link or crossfall, the history of the way, and two for the ground at
;;; each end.
(define-shader-abstraction road-data (segment)
  `(+ (* (uint 2) (uint (swizzle roads :y)) (uint (swizzle roads :z)))
      (* (uint 8) (uint ,segment))))

;;; The ground under a road at SHARE of the way along SEGMENT.
(define-shader-abstraction bed-ground (index segment share)
  `(let* ((bg-at (road-data ,segment)))
     (mix (bed-word (buffer-element ,index (+ bg-at (uint 4))))
          (bed-word (buffer-element ,index (+ bg-at (uint 6)))) ,share)))

;;; The rock and the trees there.
(define-shader-abstraction bed-cover (index segment share)
  `(let* ((bc-at (road-data ,segment)))
     (swizzle (mix (bed-word (buffer-element ,index (+ bc-at (uint 5))))
                   (bed-word (buffer-element ,index (+ bc-at (uint 7)))) ,share)
              :xy)))

;;; What people lay over the planks of a bridge: sorted gravel, and
;;; no turf. Callers widen the
;;; carriageway past the parapets, where the turf would begin.
(define-shader-function deck-land ()
  (vec4 0.22 0.50 1.0 0.0))

;;; The same from a mesh, which carries the segment and the station.
(define-shader-abstraction carried-reading (reader segment along)
  `(let* ((cg-s (uint (max 0.0 (floor (+ 0.5 ,segment)))))
          (cg-ends (buffer-element road-segments (* cg-s (uint 3))))
          (cg-from (swizzle (buffer-element road-segments
                              (+ (* cg-s (uint 3)) (uint 1))) :z))
          (cg-dir (- (swizzle cg-ends :zw) (swizzle cg-ends :xy)))
          (cg-length (sqrt (max (dot cg-dir cg-dir) 1.0e-6))))
     (,reader road-index cg-s
                 (clamp (/ (- ,along cg-from) cg-length) 0.0 1.0))))

(define-shader-abstraction carried-ground (segment along)
  `(carried-reading bed-ground ,segment ,along))

(define-shader-abstraction carried-cover (segment along)
  `(carried-reading bed-cover ,segment ,along))

;;; Circuits and turning places both have continuous treads. Negative
;;; length marks the turning place for the paint pass alone.
(define-shader-abstraction road-run (index segment)
  `(let* ((encoded (buffer-element ,index (road-data ,segment))))
     (if (= encoded (uint 2147483647)) -1.0 (* 0.01 (float encoded)))))

;;; Round the normal over a few metres at a change of grade. Keep the
;;; contact plane in between and never blend past the segment midpoint.
(define-shader-abstraction lit-grade (index s have share len slope)
  `(let* ((span (min 4.0 (* 0.5 ,len)))
          (to-end (* ,len (min ,share (- 1.0 ,share))))
          (weight (- 1.0 (smoothstep 0.0 span to-end))))
     (if (and ,have (> weight 0.0))
         (let* ((ends (buffer-element ,index (+ (road-data ,s) (uint 1))))
                (end (if (< ,share 0.5) (mod ends (uint 65536))
                         (/ ends (uint 65536))))
                (joint (/ (- (float end) 32768.0) 32767.0)))
           (mix ,slope joint weight))
         ,slope)))

(define-shader-function apron-pair (word)
  (/ (- (vec2 (float (mod word (uint 65536)))
              (float (/ word (uint 65536))))
        (vec2 32768.0 32768.0))
     32767.0))

;;; Vertical offset and cross slope of the two worn lines in the lap.
;;; Match the contact patch in RoadSurface::nearest. The derivative
;;; keeps this small relief in the light between survey stations.
(define-shader-function racing-ruts (across)
  (let* ((d (- (abs across) 1.1))
         (tread (clamp (/ (abs d) 0.6) 0.0 1.0))
         (side (- (* 2.0 (step 0.0 (* across d))) 1.0)))
    (vec2 (* -0.065 (- 1.0 (smoothstep 0.0 0.6 (abs d))))
          (* 0.65 tread (- 1.0 tread) side))))

;;; The road at XZ, from the segment ROAD-NEAREST found.
(define-shader-abstraction road-point (segments index xz found)
  `(let* ((rp-period (* (swizzle size :xy)
                        (vec2 (swizzle scale :x) (swizzle scale :z))))
          (rp-p (- ,xz (* rp-period (floor (/ ,xz rp-period)))))
          (rp-have (>= (swizzle ,found :w) 0.0))
          (rp-s (uint (max (swizzle ,found :w) 0.0)))
          (rp-ends (buffer-element ,segments (* rp-s (uint 3))))
          (rp-more (buffer-element ,segments (+ (* rp-s (uint 3)) (uint 1))))
          (rp-bends (buffer-element ,segments (+ (* rp-s (uint 3)) (uint 2))))
          (rp-kind (swizzle rp-more :w))
          (rp-half (if (> (swizzle rp-bends :z) 0.0)
                       (swizzle rp-bends :z)
                       (swizzle road-shape :x)))
          (rp-shoulder (if (or (= rp-kind 2.0) (= rp-kind 6.0)
                              (> (swizzle rp-bends :w) 0.0))
                           (swizzle rp-bends :w)
                           (swizzle road-shape :y)))
          (rp-pa (vec2 (road-seam (- (swizzle rp-p :x) (swizzle rp-ends :x))
                                  (swizzle rp-period :x))
                       (road-seam (- (swizzle rp-p :y) (swizzle rp-ends :y))
                                  (swizzle rp-period :y))))
          (rp-dir (- (swizzle rp-ends :zw) (swizzle rp-ends :xy)))
          (rp-length (sqrt (max (dot rp-dir rp-dir) 1.0e-6)))
          (rp-chord (/ rp-dir rp-length))
          (rp-normal (vec2 (- 0.0 (swizzle rp-chord :y))
                           (swizzle rp-chord :x)))
          (rp-coords (road-coordinates (dot rp-pa rp-chord)
                                       (dot rp-pa rp-normal) rp-length
                                       (swizzle rp-bends :xy) rp-kind))
          (rp-share (swizzle rp-coords :x))
          (rp-across (swizzle rp-coords :y))
          (rp-k (swizzle rp-coords :z))
          (rp-unit (/ (+ rp-chord (* rp-normal rp-k))
                      (sqrt (+ 1.0 (* rp-k rp-k)))))
          (rp-grade (/ (- (swizzle rp-more :y) (swizzle rp-more :x))
                       rp-length))
          ;; Left of the way along, the side +across measures.
          (rp-left (vec2 (* -1.0 (swizzle rp-unit :y)) (swizzle rp-unit :x)))
          (rp-camber (* (swizzle road-shape :z)
                        (- 1.0 (* 2.0 (step 0.0 rp-across)))
                        (- 1.0 (step rp-half (abs rp-across)))))
          (rp-is-trail (- 1.0 (min (abs (- rp-kind 1.0)) 1.0)))
          (rp-is-tunnel (step 5.5 rp-kind))
          (rp-path rp-is-trail)
          (rp-banks (only-where (and rp-have (> rp-path 0.5)) (uint 0)
                      (buffer-element ,index (+ (road-data rp-s) (uint 2)))))
          (rp-tilts (apron-pair rp-banks))
          (rp-tilt (mix (swizzle rp-tilts :x) (swizzle rp-tilts :y) rp-share))
          (rp-record (only-where rp-have (uint 0)
                       (buffer-element ,index (+ (road-data rp-s) (uint 3)))))
          (rp-use (tread-passage rp-record))
          (rp-bench (> rp-banks (uint 0)))
          (rp-course (and rp-bench (> rp-half 2.0)))
          (rp-rut (only-where rp-course (vec2 0.0 0.0)
                    (racing-ruts rp-across)))
          (rp-centre (mix (swizzle rp-more :x) (swizzle rp-more :y) rp-share))
          (rp-is-deck (* (step 1.5 rp-kind) (- 1.0 (step 2.5 rp-kind))))
          (rp-is-paved (* (step 2.5 rp-kind) (- 1.0 (step 3.5 rp-kind))))
          (rp-raw (if (and rp-bench (not rp-course)) 0.0 rp-path)))
     (make-road-point
      :found (if rp-have (- 1.0 (max rp-is-deck rp-is-tunnel)) 0.0)
      :footpath rp-raw
      :bench (if rp-bench 1.0 0.0)
      :passage rp-use
      :print-style (tread-print rp-record)
      :lip (swizzle rp-rut :x)
      :bench-height (+ rp-centre (* rp-tilt (clamp rp-across (- 0.0 rp-half) rp-half)))
      :deck (if rp-have rp-is-deck 0.0)
      :tunnel (if rp-have rp-is-tunnel 0.0)
      :paved rp-is-paved
      :half-width rp-half
      :shoulder rp-shoulder
      :ground (only-where (and rp-have (< rp-raw 0.5) (< rp-is-paved 0.5))
                  (vec4 0.0 0.0 0.0 0.0)
                (bed-ground ,index rp-s rp-share))
      :cover (only-where (and rp-have (< rp-raw 0.5) (< rp-is-paved 0.5))
                 (vec2 0.0 0.0)
               (bed-cover ,index rp-s rp-share))
      :across rp-across
      :along (+ (swizzle rp-more :z) (* rp-share rp-length))
      :end-distance (* (vec2 rp-share (- 1.0 rp-share)) rp-length)
      :dir rp-unit
      :centre rp-centre
      :slope (+ (* rp-unit (lit-grade ,index rp-s rp-have rp-share
                                    rp-length rp-grade))
                (* rp-left
                   (if rp-bench
                       (+ rp-tilt (swizzle rp-rut :y))
                       rp-camber))))))

;;; A footpath is narrower than one terrain triangle on large maps. Two
;;; separately sloped benches may differ by metres at the boundary between
;;; them. Both ribbons must choose exactly the same height at the same XZ.
;;; A racing bend is a single bank. The distance to the ends of its
;;; neighbours is not a cross slope. Use the normal of its own curve.
(define-shader-abstraction bench-level (xz road)
  `(let* ((lap (> (road-point-half-width ,road) 2.0))
          (sum (road-search road-segments road-index ,xz
                            (and (not lap) (< (abs (road-point-across ,road))
                                             3.75)) :bench)))
     (+ (if (> (swizzle sum :y) 0.0001)
            (/ (swizzle sum :x) (swizzle sum :y))
            (road-point-bench-height ,road))
        (road-point-lip ,road))))

;;; The crowned tread's height at a road point.
(define-shader-function road-tread-height (centre across shape)
  (- centre (* (swizzle shape :z) (min (abs across) (swizzle shape :x)))))

;;; The graded shoulder is integral to the section under a wheel.
;;; Borrow stone from the outer fall and grade a second, shorter
;;; ramp against the asphalt. The exchange ratio is the ratio of
;;; their widths measured to the centres of the two cubic falls.
;;; Match paved_section in terrain/road_surface.cc.
(define-shader-function shoulder-stone (along across width)
  (let* ((knee (+ 0.05 (* 0.38 (- width 0.05))))
         (factor (/ (+ knee 0.05) (- width knee)))
         (side (if (> across 0.0) 1.0 -1.0))
         (stone (+ 0.040 (* 0.012 (sin (+ (* along 0.73) (* 2.31 side))))
                         (* 0.006 (sin (+ (* along 2.65) (* 1.07 side))))))
         (fill (min stone (/ 0.056 factor))))
    (vec3 fill (* fill factor) knee)))

;;; A point on the gravel sees a half-plane of asphalt above it.
;;; Its projected solid angle covers (1 - cos elevation) / 2 of
;;; diffuse light. Test the direct ray separately, widening the
;;; horizon by the pixel footprint. Share the broken edge and stone
;;; fill with wearing-relief, including the side of the road.
(define-shader-function lip-light (along across edge apron axis sun pixel)
  (let* ((d (- edge (wearing-edge along across)))
         (span (max d 0.0))
         (fill (shoulder-stone along across (max 0.055 apron)))
         (h (- 0.065 (swizzle fill :x)))
         (r (sqrt (+ (* span span) (* h h))))
         (sky (+ 0.5 (* 0.5 (/ span r))))
         (left (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
         (toward (* (if (> across 0.0) -1.0 1.0)
                    (dot left (swizzle sun :xz))))
         (gap (- (* span (swizzle sun :y)) (* toward h)))
         (blur (max 0.004 (* 0.75 pixel)))
         (beam (smoothstep (- 0.0 blur) blur gap))
         (weight (* (smoothstep -0.022 0.006 d)
                    (- 1.0 (smoothstep 0.07 0.18 d))
                    (- 1.0 (smoothstep 0.02 0.07 pixel)))))
    (mix (vec2 1.0 1.0) (vec2 sky beam) weight)))

;;; Return the height and the transverse derivative together, in
;;; metres and metres per metre. Both signs point out from the crown.
(define-shader-function road-fall (low high d thickness)
  (let* ((width (- high low))
         (p (clamp (/ (- d low) width) 0.0 1.0)))
    (* thickness
       (vec2 (- 1.0 (* p p (- 3.0 (* 2.0 p))))
             (/ (* -6.0 p (- 1.0 p)) width)))))

(define-shader-function paved-profile (along across half-width shoulder)
  (let* ((edge (- (abs across) half-width))
         (outer (max 0.055 shoulder)))
    (only-where (and (> edge -0.055) (< edge outer))
      (only-where (<= edge -0.055) (vec2 0.0 0.0)
        (paved-lane along across half-width))
      (let* ((profile (shoulder-stone along across outer))
             (fill (swizzle profile :x))
             (borrow (swizzle profile :y))
             (knee (swizzle profile :z)))
        (+ (road-fall 0.05 outer edge (- 0.080 borrow))
           (road-fall 0.05 knee edge (+ fill borrow))
           (road-fall -0.055 0.055 edge (- 0.065 fill)))))))

(define-shader-function paved-section (along across half-width shoulder)
  (swizzle (paved-profile along across half-width shoulder) :x))

;;; The height on top of the finish, excluding small frost defects.
(define-shader-function road-section (road shape)
  (let* ((d (road-point-across road))
         (half-width (swizzle shape :x))
         (shoulder (swizzle shape :y)))
    (+ (road-tread-height (road-point-centre road) d shape)
       (if (> (road-point-paved road) 0.5)
           (paved-section (road-point-along road) d half-width shoulder)
           (roadbed-level (road-point-along road) d half-width shoulder
                          (road-point-ground road) (road-point-cover road))))))

;;; The two slopes on each side meet with a common tangent at the
;;; crown. X is the height, Y its derivative in the same direction.
(define-shader-function apron-ramp (p span)
  (let* ((station-p (/ p (sqrt (+ (* p p) (* span span))))))
    (vec2 (* p station-p) (* station-p (- 2.0 (* station-p station-p))))))

;;; Taper the approach across the width of the deck. Both bits means
;;; the whole station is a short earthen link between two decks. The
;;; two derivatives turn the normal with the top, including at the kerb.
(define-shader-function bridge-approach (road flags raw width)
  (let* ((dir (road-point-dir road))
         (side (vec2 (- 0.0 (swizzle dir :y)) (swizzle dir :x)))
         (across (road-point-across road))
         (slope (road-point-slope road))
         (dist (road-point-end-distance road))
         (start (= flags (uint 1)))
         (span (clamp (+ (swizzle dist :x) (swizzle dist :y)) 0.01 4.0))
         (run (if (= flags (uint 3)) 0.0
                  (clamp (/ (if start (swizzle dist :x) (swizzle dist :y))
                            span) 0.0 1.0)))
         (rim (clamp (/ (- (abs across) (road-point-half-width road)
                           (road-point-shoulder road)) width) 0.0 1.0))
         (flat (- 1.0 (smoothstep 0.0 1.0 run)))
         (hold (- 1.0 (smoothstep 0.0 1.0 rim)))
         (w (* flat hold))
         (layer (if (> (road-point-paved road) 0.5) 0.145
                    (mix 0.030 0.015
                         (bed-narrow (road-point-half-width road)))))
         (rise (- (+ (road-point-centre road) layer) raw))
         (dr (* dir (/ (if start -6.0 6.0) span) run (- 1.0 run) hold))
         (ds (* side (/ (if (> across 0.0) -6.0 6.0) width)
                    rim (- 1.0 rim) flat)))
    (vec4 (* rise w)
          (+ (mix slope (* dir (dot dir slope)) w) (* rise (+ dr ds)))
          w)))

;;; The crown of a paved apron continues under both arms. The edge
;;; of its wearing course follows their smooth union. Evaluate the
;;; actual bend of the companion segment here, at the same point,
;;; even when the owner of the formation changes. The maximum fill
;;; is one quarter of SPAN. Leave some of the stone shoulder exposed.
(define-shader-abstraction paved-corner (spot arm)
  `(let* ((main-dir (road-point-dir ,arm))
          (mate (road-search road-segments road-index ,spot t :partner main-dir)))
     (only-where (>= (swizzle mate :w) 0.0) 0.0
       (let* ((other (road-point road-segments road-index ,spot mate))
              (a (- (abs (road-point-across ,arm))
                    (road-point-half-width ,arm)))
              (b (- (abs (road-point-across other))
                    (road-point-half-width other)))
              (shoulder (min (road-point-shoulder ,arm)
                             (road-point-shoulder other)))
              (span (max 0.01 (min 3.8 (* 3.6 shoulder))))
              ;; The round end of a spur reaches toward the opposite
              ;; verge. Leave that side of a T exactly as it was.
              (run (road-run road-index (swizzle mate :w)))
              (along (road-point-along other))
              (on (if (> run 0.0) (min along (- run along)) 3.0))
              (dh (abs (- (road-point-centre ,arm)
                          (road-point-centre other))))
              (turn (* (smoothstep 0.05 2.2 on)
                       (- 1.0 (smoothstep 1.6 3.2 dh))
                       (- 1.0 (smoothstep 0.87 0.98
                                (abs (dot main-dir (road-point-dir other)))))))
              (ease (max 0.0 (- 1.0 (/ (abs (- a b)) span))))
              (patch (+ (max 0.0 (- a b)) (* 0.25 span ease ease))))
         (* turn (min (* 0.96 (road-point-shoulder ,arm)) patch))))))

(define-shader-struct graded-apron
  (section :vec4)
  (flare :float)
  (polish :float))

;;; See RoadSurface::apply_apron. The same packed patch belongs to
;;; every arm at a junction, even if a different ribbon won the pixel.
;;; X adjusts height. YZ is the lit gradient. W fades the old ruts.
;;; The profile tapers over the verge and radially back to each arm.
;;; DR and DS differentiate those weights as well as the profile so
;;; the shoulder does not catch a hard line of light as it curves away.
(define-shader-abstraction road-apron (xz found road source lit)
  `(let* ((empty-apron (vec4 0.0 ,(if lit `(road-point-slope ,road)
                                         '(vec2 0.0 0.0)) 0.0))
          (across (road-point-across ,road))
          (outer-edge (+ (road-point-half-width ,road)
                          (road-point-shoulder ,road)))
          (data (only-where (and (> (road-point-found ,road) 0.5)
                                 (< (max (road-point-footpath ,road)
                                         (road-point-bench ,road)) 0.5)
                                 (< (abs across) (+ outer-edge 1.5)))
                    (uint 0)
                  (buffer-element road-index
                    (+ (road-data (max 0.0 (swizzle ,found :w)))
                       (uint 2))))))
     (counted-fold (once (if (> data (uint 0)) (uint 1) (uint 0)) unused
                       (make-graded-apron
                         :section empty-apron :flare 0.0 :polish 0.0))
       (let* ((link (logand data (uint 1073741823)))
              (flags (shift-right data (uint 30)))
              (period (* (swizzle size :xy)
                         (vec2 (swizzle scale :x) (swizzle scale :z))))
              (wrapped (- ,xz (* period (floor (/ ,xz period)))))
              (raw ,source)
              (edge (clamp (/ (- (abs across) outer-edge) 1.5) 0.0 1.0))
              (hold (- 1.0 (smoothstep 0.0 1.0 edge)))
              (ramp (only-where (> flags (uint 0)) empty-apron
                      (bridge-approach ,road flags raw (swizzle road-shape :w))))
              (count (only-where (> link (uint 0)) (uint 0)
                       (buffer-element road-index link))))
         (counted-fold (j count previous
                         (make-graded-apron
                           :section ramp :flare 0.0 :polish 0.0))
           (let* ((at (+ link (uint 1) (* (uint 5) j)))
                  (ref (buffer-element road-index at))
                  (rear (= (mod ref (uint 2)) (uint 1)))
                  (segment (* (uint 3) (/ ref (uint 2))))
                  (ends (buffer-element road-segments segment))
                  (base (if rear (swizzle ends :zw) (swizzle ends :xy)))
                  (p (vec2 (road-seam (- (swizzle wrapped :x) (swizzle base :x))
                                            (swizzle period :x))
                           (road-seam (- (swizzle wrapped :y) (swizzle base :y))
                                            (swizzle period :y))))
                  (r (sqrt (dot p p)))
                  (shape (buffer-element road-index (+ at (uint 4))))
                  (inner (/ (float (logand (shift-right shape (uint 12))
                                           (uint 1023))) 32.0))
                  (outer (/ (float (shift-right shape (uint 22))) 16.0)))
             (counted-fold (active (if (< r outer) (uint 1) (uint 0))
                                      unused previous)
               (let* ((before (graded-apron-section previous))
                      (heights (buffer-element road-segments
                                                (+ segment (uint 1))))
                      (h (if rear (swizzle heights :y) (swizzle heights :x)))
                      (axis (apron-pair (buffer-element road-index
                                                       (+ at (uint 1)))))
                      (side (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
                      (grades (apron-pair (buffer-element road-index
                                                         (+ at (uint 2)))))
                      (fan (apron-pair (buffer-element road-index
                                                       (+ at (uint 3)))))
                      (width (/ (float (logand (shift-right shape (uint 2))
                                               (uint 1023))) 64.0))
                      (kind (mod shape (uint 4)))
                      (layer (if (= kind (uint 1)) 0.145
                                 (if (= kind (uint 2)) 0.015 0.030)))
                      (station-p (dot axis p))
                      (s (dot side p))
                      (gain (if (> s 0.0) (swizzle fan :y) (swizzle fan :x)))
                      (rise (apron-ramp station-p 3.0))
                      (flare (apron-ramp (max 0.0 (- (abs s) (* 0.35 width)))
                                         width))
                      (rim (sqrt (+ (* s s) 0.0225)))
                      (across-crown (- rim 0.15))
                      (cap (- across-crown width))
                      (rounded (sqrt (+ (* cap cap) 0.04)))
                      (fall (* 0.5 (- (+ across-crown width) rounded)))
                      (crown (swizzle road-shape :z))
                      (target (- (+ h layer (* station-p (swizzle grades :x))
                                     (* (swizzle grades :y) (swizzle rise :x))
                                     (* gain (swizzle flare :x)))
                                 (* crown fall)))
                      (amount (- 1.0 (smoothstep inner outer r)))
                      (w (* amount hold))
                      (corner
                        (only-where (and (= kind (uint 1))
                                         (> (road-point-paved ,road) 0.5)
                                         (< (abs (- (abs across)
                                              (road-point-half-width ,road)))
                                            1.8)
                                         (> w 0.66))
                            0.0 (paved-corner ,xz ,road)))
                      (change (- target (+ raw (swizzle before :x))))
                      (slope
                        ,(if lit
                            `(let* ((x (+ (swizzle grades :x)
                                          (* (swizzle grades :y)
                                             (swizzle rise :y))))
                                    (z (- (* gain (swizzle flare :y)
                                             (- (* 2.0 (step 0.0 s)) 1.0))
                                          (* crown 0.5 (/ s rim)
                                             (- 1.0 (/ cap rounded)))))
                                    (fit (+ (* axis x) (* side z)))
                                    (k (clamp (/ (- r inner) (- outer inner))
                                              0.0 1.0))
                                    (dr (* p (/ (* -6.0 k (- 1.0 k) hold)
                                                (* (- outer inner)
                                                   (max r 0.01)))))
                                    (dir (road-point-dir ,road))
                                    (ds (* (vec2 (- 0.0 (swizzle dir :y))
                                                 (swizzle dir :x))
                                           -4.0 edge (- 1.0 edge) amount
                                           (- (* 2.0 (step 0.0 across)) 1.0))))
                               (+ (mix (swizzle before :yz) fit w)
                                  (* change (+ dr ds))))
                            '(vec2 0.0 0.0))))
                 (make-graded-apron
                   :section (vec4 (+ (swizzle before :x) (* change w)) slope
                                  (mix (swizzle before :w) 1.0 w))
                   :polish
                   ,(if lit
                        `(let* ((arm (normalize (if rear
                                                  (- (swizzle ends :xy) base)
                                                  (- (swizzle ends :zw) base))))
                                (sealed (= (swizzle heights :w) 3.0))
                                (work (only-where (= kind (uint 1)) 0.0
                                        (apron-polish p axis width arm sealed))))
                           (mix (graded-apron-polish previous) work w))
                        0.0)
                   :flare (max (graded-apron-flare previous)
                               (* corner (smoothstep 0.66 1.0 w))))))))))))

;;; How much of the ground's height a built road takes over: all of it to
;;; the shoulder's edge, blending back to the height field beyond.
(define-shader-function road-hold (found footpath across shape)
  (let* ((tread (+ (swizzle shape :x) (swizzle shape :y))))
    (* found (- 1.0 footpath)
       (- 1.0 (smoothstep tread (+ tread (swizzle shape :w)) (abs across))))))

;;; Unoccupied buckets and native-or-coarser draws use the field directly.
(define-shader-abstraction terrain-road-height ()
  `(let* ((road-found (road-search road-segments road-index ground-xz
                                   (< stride 1.0) :deck)))
     (if (>= (swizzle road-found :w) 0.0)
         (let* ((road (road-point road-segments road-index ground-xz road-found))
                (seg-shape (vec4 (road-point-half-width road)
                                 (road-point-shoulder road)
                                 (swizzle road-shape :z)
                                 (swizzle road-shape :w)))
                ;; Scale road batter width to at least 1.45 terrain vertex steps so
                ;; macro worlds (e.g. 80 km, 4.88 m near-field spacing) ramp smoothly
                ;; up to the road shoulder instead of forming knife-edge walls.
                (vertex-road-shape (vec4 (swizzle seg-shape :xyz)
                                         (max (* (swizzle seg-shape :w)
                                                 (mix 1.0 1.6 (road-point-bench road)))
                                              (* 1.45 stride (swizzle scale :x)))))
                (road-weight (road-hold (road-point-found road)
                                        (max 0.0 (- (road-point-footpath road)
                                                    (road-point-bench road)))
                                        (road-point-across road) vertex-road-shape))
                ;; A coarse hillside triangle can span the whole pavement.
                ;; Allow for its spacing when excavating the near roadbed.
                ;; The outer rows of the ribbon close the cut into the bank.
                (cell-metres (* stride (swizzle scale :x)))
                ;; At a road end there is no outer row across the mitre.
                ;; Ease out the extra cut over one cell. A narrower track
                ;; can then join without leaving the excavation exposed.
                (run (road-run road-index (swizzle road-found :w)))
                (along (road-point-along road))
                (to-end (min along (- run along)))
                (covered (if (> run 0.0)
                             (smoothstep 0.0 cell-metres to-end) 1.0))
                (bed-cut (* covered
                              (min 1.0 (* 0.12 cell-metres))
                              (- 1.0 (smoothstep (- (swizzle seg-shape :x) 0.3)
                                                 (+ (swizzle seg-shape :x)
                                                    (* 0.7 cell-metres))
                                                 (abs (road-point-across road))))))
                (distance-to-road (sqrt (dot from-camera from-camera)))
                (reach (swizzle roads :x))
                (near-bed (- 1.0 (smoothstep (* 0.60 reach) (* 0.86 reach)
                                             distance-to-road)))
                (road-sink (* near-bed road-weight
                              (+ bed-cut
                                 (* 0.05 (- 1.0 (smoothstep
                                     (- (swizzle seg-shape :x) 1.0)
                                     (- (swizzle seg-shape :x) 0.4)
                                     (abs (road-point-across road))))))))
                (apron (road-apron ground-xz road-found road
                                    (road-section road seg-shape) nil))
                (bed-height (mix field-height
                                 (/ (+ (swizzle (graded-apron-section apron) :x)
                                       (road-tread-height
                                         (road-point-centre road)
                                         (road-point-across road) seg-shape)
                                       (* (road-point-paved road)
                                          (paved-section (road-point-along road)
                                                         (road-point-across road)
                                                         (swizzle seg-shape :x)
                                                         (swizzle seg-shape :y))
                                          (- 1.0 near-bed))
                                       (- 0.0 road-sink))
                                    (swizzle scale :y))
                                 road-weight))
                (own-height (if (> (road-point-bench road) 0.5)
                                (mix field-height
                                     (/ (- (bench-level ground-xz road)
                                           (* near-bed bed-cut)) (swizzle scale :y))
                                     road-weight)
                                bed-height))
                ;; Refinement may raise a bank through the last planks.
                ;; Match road_vertex at the abutment. Only cut, never fill.
                (clip-deck (- 1.0 (smoothstep (* 0.72 cell-metres)
                                            cell-metres
                                            (swizzle road-found :y))))
                (under-deck (/ (- (swizzle road-found :z) 0.26)
                               (swizzle scale :y))))
           (vec2 (mix own-height (min own-height under-deck) clip-deck)
                 road-weight))
         (vec2 field-height 0.0))))

;;; Interpolate the displaced parent triangle. Snow evaluated anew at a
;;; child midpoint can differ from the straight snowy edge by 14 cm.
;;; After the first refinement no parent uses the fine atlas or road cuts.
(define-shader-abstraction parent-elevation (at)
  `(let* ((site ,at)
          (height (* (height-at heights site extent) (swizzle scale :y)))
          (rise (/ (- height (swizzle relief :x))
                   (max 1.0 (swizzle relief :y)))))
     (+ height
        (only-where (> (max rise (swizzle ambient :w)) 0.50) 0.0
          (let* ((normal (normal-at normals linear-repeat site extent))
                 (floor (sample-level ground linear-repeat
                                     (/ (+ site (vec2 0.5 0.5)) extent) 0.0))
                 (xz (+ (* site (vec2 (swizzle scale :x) (swizzle scale :z)))
                        (swizzle origin :zw))))
            (* (settled-powder (swizzle ambient :w) rise normal floor)
               (snow-remaining xz)
               (swizzle (drift-profile xz) :x)))))))

;;; A replacement floor inherits the displaced parent nodes exactly.
;;; In particular, never flatten alpine snow or existing ski tracks
;;; underneath a window of small triangles.
(define-shader-abstraction terrain-weather-height (level)
  `(let* ((rise (/ (- own-y (swizzle relief :x)) (max 1.0 (swizzle relief :y))))
          (mantle (only-where (and (< blend 1.0)
                                   (> (max rise (swizzle ambient :w)) 0.50))
                      0.0
                    (let* ((normal
                             ,(if (not (eq level :far))
                                  `(ground-normal-at heights fine-heights
                                                     normals linear-repeat
                                                     grid extent)
                                  `(normal-at normals linear-repeat
                                              grid extent)))
                           (floor (sample-level ground linear-repeat
                                    (/ (+ grid (vec2 0.5 0.5)) extent)
                                    0.0)))
                      (* (settled-powder (swizzle ambient :w) rise normal floor)
                         (swizzle (drift-profile ground-xz) :x)))))
          ;; Only a fine enough grid can carry the actual grooves. A
          ;; single sample on a metre-wide triangle otherwise drags a
          ;; whole hillside down under a boot print. The fragment solves
          ;; for relief inside the coarser triangles.
          (press (only-where (< pitch 0.26) 0.0
                   (* (powder-height ground-xz)
                      (- 1.0 (smoothstep 0.06 0.26 pitch))))))
     (+ own-y (* (+ mantle press) (- 1.0 road-weight)
                 (snow-remaining ground-xz)))))

;;; A subdivided patch replaces these triangles. Sink only the
;;; interior of the parent lattice and keep every boundary node.
;;; In the near shadow pass an unlowered sheet would fill the ruts.
(define-shader-abstraction field-clearance (xz stride pitch)
  `(only-where (and (= ,stride 0.25)
                    (> (swizzle road-batter :w) 0.0)) 0.0
     (let* ((cam (swizzle camera-position :xz))
            (k (floor (+ (/ cam ,pitch) (vec2 0.5 0.5))))
            (span (abs (- ,xz (* k ,pitch))))
            (d (max (swizzle span :x) (swizzle span :y))))
       (* 0.075 (step d (- (swizzle road-batter :w) (* 0.5 ,pitch)))))))

(define-shader-abstraction terrain-vertex-body (level)
  `(let* ((row-length (uint (swizzle placement :w)))
          (stride (swizzle placement :z))
          (origin (buffer-element chunk-origins instance-index))
          (grid (+ (swizzle origin :xy)
                   (* (vec2 (float (mod vertex-index row-length))
                            (float (/ vertex-index row-length)))
                      stride)))
          (extent (swizzle size :xy))
          (field-height ,(case level
                           (:far `(height-at heights grid extent))
                           (:near `(ground-height-between heights fine-heights
                                                         grid extent))
                           (:live `(if (< stride 1.0)
                                       (ground-height-between heights
                                                              fine-heights
                                                              grid extent)
                                       (height-at heights grid extent)))))
          ;; The parent level's lattice cell and this vertex's place in it.
          (parent (swizzle morph :z))
          (cell (* (floor (/ grid parent)) parent))
          (f (clamp (/ (- grid cell) parent) (vec2 0.0 0.0) (vec2 1.0 1.0)))
          (ground-xz (+ (* grid (vec2 (swizzle scale :x) (swizzle scale :z)))
                        (swizzle origin :zw)))
          ;; In the near field, finer than the height field's samples, the
          ;; built roads stand at their own exact heights.
          (from-camera (- ground-xz (swizzle camera-position :xz)))
          (surface ,(if (eq level :far) `(vec2 field-height 0.0)
                         `(terrain-road-height)))
          (own-height (swizzle surface :x))
          (road-weight (swizzle surface :y))
          (own-y (* own-height (swizzle scale :y)))
          (from-cam-3d (vec3 (swizzle from-camera :x)
                             (- own-y (swizzle camera-position :y))
                             (swizzle from-camera :y)))
          (morphing (* (step stride (- parent 0.001))
                       (step (swizzle morph :x) (- (swizzle morph :y) 0.001))))
          (blend (* morphing
                    (smoothstep (swizzle morph :x) (swizzle morph :y)
                                (sqrt (dot from-cam-3d from-cam-3d)))))
          (parent-y (only-where (> blend 0.0) own-y
                      (on-lattice
                        (parent-elevation cell)
                        (parent-elevation (+ cell (vec2 parent 0.0)))
                        (parent-elevation (+ cell (vec2 0.0 parent)))
                        (parent-elevation (+ cell (vec2 parent parent)))
                        f)))
          (pitch (* stride (swizzle scale :x)))
          (weathered (terrain-weather-height ,level))
          (clearance ,(if (eq level :far) '0.0
                           '(field-clearance ground-xz stride pitch)))
          (position (vec3 (swizzle ground-xz :x)
                          (- (mix weathered parent-y blend) clearance)
                          (swizzle ground-xz :y)))
          (current (* view-proj
                      (vec4 (- position (swizzle camera-position :xyz)) 1.0))))
     (set-output clip-position (clip current (swizzle temporal :zw)))
     (set-output world position)
     (set-output local-position (- position (swizzle camera-position :xyz)))
     (set-output field-uv (/ grid extent))
     (set-output here current)
     (set-output then
                 (* previous-view-proj
                    (vec4 (- position (swizzle previous-camera-position :xyz))
                          1.0)))))

(define-shader terrain-vertex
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
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (chunk-origins :storage-buffer :binding 6 :element :vec4)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (ground :texture-2d :binding 7)
                 (snow-pack :texture-2d :binding 13)
                 (linear-repeat :sampler :binding 1)))
  (terrain-vertex-body :near))

(define-shader terrain-live-vertex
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
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (chunk-origins :storage-buffer :binding 6 :element :vec4)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (ground :texture-2d :binding 7)
                 (snow-pack :texture-2d :binding 13)
                 (linear-repeat :sampler :binding 1)))
  (terrain-vertex-body :live))

(define-shader terrain-far-vertex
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
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (chunk-origins :storage-buffer :binding 6 :element :vec4)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (ground :texture-2d :binding 7)
                 (snow-pack :texture-2d :binding 13)
                 (linear-repeat :sampler :binding 1)))
  (terrain-vertex-body :far))

;;; -- the stand ------------------------------------------------------------
;;;
;;; Two rasters over the forest's period, splatted from the actual trees: the
;;; canopy's optical closure (how much sky the crowns hide, read over about
;;; ten metres) and the fallen birch leaves.  Without them the habitat's
;;; forest cover stands in for closure and nothing has fallen.

(define-shader-abstraction read-stand (closure litter sampler xz have
                                       inverse-period fallback)
  `(let* ((stand-uv (* ,xz ,inverse-period)))
     (mix (vec2 ,fallback 0.0)
          (vec2 (swizzle (sample-level ,closure ,sampler stand-uv 0.0) :x)
                (swizzle (sample-level ,litter ,sampler stand-uv 0.0) :x))
          ,have)))

;;; -- the heath --------------------------------------------------------------
;;;
;;; Where heather holds the ground, the ground and the sward's blades turn
;;; together, so both ask the same questions of the same grain: which
;;; plant holds a place, and what colour it is in autumn.

;;; Which plant holds a place, 0 to 1, from the grain at every scale.
(define-shader-function heath-plant (patch drift fleck grain)
  (+ (* 0.45 patch) (* 0.25 drift) (* 0.22 fleck) (* 0.08 grain)))

;;; Its colour, display space: sedge still green, straw, russet dwarf
;;; birch, and the wine of crowberry where it is damp.  WIDTH is half the
;;; blend between one plant and the next.
(define-shader-function heath-colour (plant moisture width)
  (let* ((damp (+ plant (* 0.20 (- moisture 0.5)))))
    (mix (mix (mix (vec3 0.41 0.42 0.23) (vec3 0.51 0.45 0.27)
                   (smoothstep (- 0.42 width) (+ 0.42 width) plant))
              (vec3 0.45 0.33 0.22)
              (smoothstep (- 0.55 width) (+ 0.55 width) plant))
         (vec3 0.36 0.26 0.23)
         (smoothstep (- 0.65 width) (+ 0.65 width) damp))))

;;; Ling, display space, at the autumn equinox: dark olive foliage going
;;; bronze, under spikes whose flowers have faded from mauve to a dusky
;;; pink, rusted, or gone over to silvery-grey bells.  BLOOM is how much of
;;; the flowering is left (low and sheltered ground flowers latest); FLECK
;;; and GRAIN break it sprig by sprig.
(define-shader-function ling-colour (bloom fleck grain)
  (let* ((foliage (mix (vec3 0.19 0.21 0.11) (vec3 0.29 0.22 0.14) grain))
         (faded (mix (vec3 0.39 0.26 0.34) (vec3 0.38 0.25 0.22)
                     (smoothstep 0.50 0.90 fleck)))
         (flowers (mix faded (vec3 0.50 0.46 0.44)
                       (* 0.7 (smoothstep 0.55 0.95
                                          (+ (- 1.0 bloom)
                                             (* 0.4 (- grain 0.5))))))))
    (mix foliage flowers (* (mix 0.30 0.60 bloom)
                            (smoothstep 0.35 0.65 grain)))))

;;; A heath is a mosaic of ages (Watt's heather cycle): a young stand, a
;;; few years since fire or grazing opened it, is low and flowers latest,
;;; still mauve at the equinox; a mature one stands in full domes; an old
;;; one has opened out, its domes hollow round a grey woody heart.  The
;;; age at XZ, 0 young to 1 old, in stands some fifteen metres across.
(define-shader-function ling-age (xz)
  (value-noise (+ (* xz 0.065) (vec2 31.7 5.3))))

;;; One field for the cushion outlines in the soil, stems and canopy.
;;; The finer octave breaks up the square shoulders of value noise.
;;; Both gradients are brought back to the same world axes.
(define-shader-function ling-profile (xz)
  (let* ((a (value-noise-gradient (* xz 1.24)))
         (u (vec2 0.8 -0.6))
         (v (vec2 0.6 0.8))
         (p (vec2 (dot xz u) (dot xz v)))
         (b (value-noise-gradient (* p 3.18)))
         (slope (+ (* u (swizzle b :y)) (* v (swizzle b :z)))))
    (vec3 (+ (* 0.82 (swizzle a :x)) (* 0.34 (swizzle b :x)) -0.08)
          (+ (* (swizzle a :yz) 1.0168) (* slope 1.0812)))))

;;; How much of a ling cushion stands at XZ, from its crown's noise
;;; NOISE (0 to 1) and the stand's AGE: domes, a gap between them, and
;;; in an old stand the crown fallen open.
(define-shader-function ling-cushion (noise age)
  (* (smoothstep 0.30 0.75 noise)
     (- 1.0 (* 0.85 (smoothstep 0.70 0.85 age)
               (smoothstep 0.80 0.93 noise)))))

;;; How much of its flowering ling still has at RISE of the land's relief:
;;; the high heath is long over, the low still has some colour; DRIFT moves
;;; it about.
(define-shader-function ling-bloom (rise drift)
  (clamp (+ (- 1.0 (smoothstep 0.45 0.90 rise)) (* 0.5 (- drift 0.5)))
         0.0 1.0))

;;; The plant at a place and the region's drift there, for a vertex that
;;; must match the ground without its finer scales: they rest at their
;;; mean.
(define-shader-abstraction read-heath (sheet sampler uv lattice)
  (flet ((grain (lattice)
           `(swizzle (read-grain ,sheet ,sampler
                                  (turn-uv heath-uv ,(first lattice)
                                            ,(second lattice))
                                   0.0)
                     :x)))
    `(let* ((span (/ (swizzle ,lattice :w) (swizzle ,lattice :x)))
            (heath-uv (* ,uv (detail-world-scale span)))
            (heath-drift ,(grain *detail-region*))
            (heath-patch ,(grain *detail-macro*)))
       (vec3 (heath-plant heath-patch heath-drift 0.5 0.5)
             heath-drift heath-patch))))

;;; Across an open ridge soil stays in long pockets between the rock
;;; ribs. Wind-scoured ground and deeper turf alternate over tens of
;;; metres. The same edge decides where grass takes root, right out to
;;; the distant sward. Whole cycles over the 5 km reference period.
(define-shader-function pavement-soil (xz moisture patch drift up)
  (let* ((course (+ (dot xz (vec2 0.025 0.0124))
                    (* 0.57 drift) (* 0.13 patch)))
         (seam (abs (- (fract course) 0.5))))
    (+ 0.595 (* 0.85 (- drift 0.5)) (* 0.62 (- patch 0.5))
       (* -0.15 (- 1.0 (smoothstep 0.81 0.975 up)))
       (* 0.42 (- moisture 0.18))
       (* 0.16 (- 0.5 (smoothstep 0.055 0.33 seam))))))

(define-shader-function pavement-sward (soil moisture)
  (let* ((depth (smoothstep 0.51 0.90 (+ soil (* 0.43 (- moisture 0.24))))))
    (mix (vec3 0.565 0.465 0.254) (vec3 0.295 0.36 0.147) depth)))

;;; Reindeer lichen holds the dry knolls. In the deepest pockets
;;; low plants break through to the light. The turf, woody roots
;;; and the ground material use this same field at their own scale.
(define-shader-function heath-hollow (pocket)
  (smoothstep 0.69 0.88 pocket))

;;; Granite holds less soil than the limestone pavement. Keep a few
;;; deep, sheltered pockets in the flats and scour the steep faces bare.
(define-shader-function exposed-granite (rock pocket up)
  (* rock (- 1.0 (* 0.92 (smoothstep 0.80 0.958 up)
                   (smoothstep 0.46 0.81 pocket)))))

;;; -- the ground's surface --------------------------------------------------
;;;
;;; What lies on the ground follows from the world's own history, and each
;;; surface keeps to a few colours broken by the detail sheet:
;;;
;;;   turf        its hue follows soil water
;;;   fell        above the heath, frost-shattered stones
;;;   forest      needle litter and moss under closed canopy
;;;   leaves      fallen under turned birch groves
;;;   field layer each plant where its share of the ground comes out of
;;;               the competition (map::analyze_vegetation): reindeer
;;;               lichen, heather and crowberry, bilberry and dwarf birch
;;;               (crimson and gold in ruska), sphagnum and its black
;;;               pools, sedge, and the alvar's pavement
;;;   soil        where erosion strips a slope
;;;   gravel      cobbles in the channels
;;;   shore       sand where the water laid fine sediment, cobbles
;;;               elsewhere, and silt on the bed out in the deep
;;;   rock        bedded, on faces too steep for soil
;;;   trail       packed dirt
;;;   snow        the first of the autumn on the highest ground
;;;
;;; The sheet's relief tilts the normal the ground is lit by, so raking
;;; light finds hummocks and stones the terrain's own samples are too
;;; coarse to hold.

(define-shader-struct ground-surface
  (albedo :vec3)                   ; display space; the caller decodes it
  (powder :vec2)                   ; snow share, windward drift slope
  (relief :float)                  ; how steep its relief is, as a slope
  (rough :float)                   ; its roughness, as a Principled BSDF's
  (substrate :float)               ; ash -1, soil 0, granite +1
  (extra-slope :vec2)              ; alvar bevels and sand ripples
  (cobble-mask :float))            ; pebble/cobble bed micro-relief mask

;;; The shore lane as metres from the waterline, negative under water.
(define-shader-function shore-metres (lane)
  (* (- (* lane 2.0) 1.0) 8.0))

;;; Shore distances are saturated at eight metres, often less than half
;;; a grid interval. Interpolating their signs puts a wet shelf at the
;;; midpoint of a narrow channel and paints the far bank black. Anchor
;;; the contact to the same water sheet and detailed bed the player sees.
;;; Estimate metres along the ground by dividing height above the sheet
;;; by the relative slope. A river can be as steep as its banks.
(define-shader-abstraction local-shore (lane grid y normal extent)
  `(let* ((approx (shore-metres ,lane))
          (gate (- 1.0 (smoothstep 5.0 8.0 approx))))
     (only-where (and (> gate 0.001) (>= (swizzle scale :w) 0.0)) ,lane
       (let* ((cell (floor ,grid))
              (f (fract ,grid))
              (x (swizzle f :x))
              (z (swizzle f :y))
              (a (swizzle (sheet-at water-levels cell ,extent) :x))
              (b (swizzle (sheet-at water-levels (+ cell (vec2 1.0 0.0)) ,extent) :x))
              (c (swizzle (sheet-at water-levels (+ cell (vec2 0.0 1.0)) ,extent) :x))
              (d (swizzle (sheet-at water-levels (+ cell (vec2 1.0 1.0)) ,extent) :x))
              (level-scale (swizzle scale :y))
              (level (* level-scale (mix (mix a b x) (mix c d x) z)))
              (sheet-slope (/ (* level-scale (vec2 (mix (- b a) (- d c) z)
                                               (mix (- c a) (- d b) x)))
                              (swizzle scale :xz)))
              (delta (+ sheet-slope (/ (swizzle ,normal :xz)
                                       (max 0.25 (swizzle ,normal :y)))))
              (distance (/ (- ,y level) (sqrt (+ 0.018 (dot delta delta)))))
              (wet (wet-cell heights water-levels ,grid ,extent))
              (metres (if wet distance (max 1.4 approx))))
         (mix ,lane (clamp (+ 0.5 (* 0.0625 metres)) 0.0 1.0) gate)))))

(define-shader-function turf-colour (lush grazed)
  (mix (mix (vec3 0.49 0.43 0.27) (vec3 0.345 0.375 0.195) lush)
       (vec3 0.47 0.44 0.26) (* 0.5 grazed)))

(define-shader-function burn-colour (patch fleck grain)
  (let* ((ash (smoothstep 0.47 0.69 (+ (* 0.56 fleck) (* 0.27 grain)
                                        (* 0.17 patch))))
         (coal (mix (vec3 0.223 0.196 0.172) (vec3 0.345 0.29 0.238) patch)))
    (mix coal (vec3 0.46 0.43 0.40) ash)))

;;; LAND is moisture, erosion, deposition, forest cover; FLOOR is the
;;; signed shore lane, snow support, trail, home base; STAND the canopy's
;;; closure and the fallen leaves; PLANTS and MORE the field layer's shares
;;; (lichen, heather, bilberry, sphagnum; dwarf birch, sedge, alvar turf)
;;; and, in MORE's last lane, the limestone; SCARS what has happened to
;;; the ground (fireweed, grazing, how recently it burnt, how far it has
;;; recovered); BEDROCK the basement scoured bare, spring fen, chalk and sand.
;;; ABOVE-SEA is in metres.
(define-shader-function ground-surface (winter world normal land floor rise
                                        above-sea stand plants more scars
                                        bedrock micro meso macro region)
  (let* ((up (swizzle normal :y))
         (moisture (swizzle land :x))
         (grain (swizzle micro :x))
         (fleck (swizzle meso :x))
         (patch (swizzle macro :x))
         (drift (swizzle region :x))
         ;; What moves a boundary: every scale at once, so an edge is
         ;; ragged from across a valley and from a step away.
         (edge (+ (* 0.45 (- patch 0.5)) (* 0.35 (- fleck 0.5))
                  (* 0.20 (- grain 0.5))))
         (mottle (* (+ 0.92 (* 0.16 fleck))
                    (mix 0.94 1.06 (smoothstep 0.28 0.72 grain))
                    (+ 0.91 (* 0.18 patch))))
         (shore (shore-metres (swizzle floor :x)))
         (sunk (smoothstep 0.0 0.5 (* -1.0 shore)))

         ;; Stones.  A bed of cobbles is every cell of the mosaic; ground
         ;; that merely has stones in it shows the palest cell in five.
         (pebble (swizzle micro :w))
         (block (swizzle meso :w))
         (pebble-tone (stone-tone pebble))
         (pebble-hue (mix (mix (vec3 0.31 0.29 0.26) (vec3 0.52 0.46 0.38)
                               (smoothstep 0.0 0.55 pebble-tone))
                          (vec3 0.66 0.61 0.52)
                          (smoothstep 0.45 1.0 pebble-tone)))
         (cobbles (mix (vec3 0.20 0.19 0.18)
                       (* pebble-hue (mix 0.90 1.08 grain))
                       (stone-face pebble)))
         (pebbled (* (stone-face pebble)
                     (smoothstep 0.74 0.80 (stone-tone pebble))))
         (pale-pebble (mix (vec3 0.47 0.46 0.45) (vec3 0.66 0.64 0.58)
                           (smoothstep 0.80 1.0 (stone-tone pebble))))
         (sprig (- 1.0 (smoothstep 0.17 0.27 grain)))
         (flagged (* (stone-face block)
                     (smoothstep 0.76 0.82 (stone-tone block))))
         (flagstone (mix (vec3 0.43 0.43 0.44) (vec3 0.58 0.56 0.52)
                         (smoothstep 0.82 1.0 (stone-tone block))))

         ;; Turf, and the field layer over it: each plant where its share of
         ;; the ground comes out of the competition, a frayed patch over
         ;; whatever lies beneath, so the heath, the bog, the alvar, and the
         ;; fjäll are only where those patches crowd together.
         (lush (clamp (+ (smoothstep 0.08 0.62 moisture)
                         (* 0.55 (- patch 0.5)) (* 0.35 (- drift 0.5)))
                      0.0 1.0))
         ;; A pasture's turf is cropped short and paler.
         (grazed (swizzle scars :y))
         (turf (turf-colour lush grazed))
         (lichen-share (swizzle plants :x))
         (heather-share (swizzle plants :y))
         (bilberry-share (swizzle plants :z))
         (sphagnum-share (swizzle plants :w))
         (dwarf-share (swizzle more :x))
         (sedge-share (swizzle more :y))
         (alvar-share (swizzle more :z))
         (rock-share (swizzle bedrock :x))
         (fen-share (swizzle bedrock :y))
         ;; Heather and crowberry: straw, russet, and the wine of crowberry
         ;; where it is damp.
         (shrub (heath-plant patch drift fleck grain))
         (heath-mix (heath-colour shrub moisture
                                  (max (+ (abs (derivative-x shrub))
                                          (abs (derivative-y shrub)))
                                       0.04)))
         ;; Where it is the heather itself that holds the heath, ling:
         ;; its cushions, as the sprigs stand in them, and in the gaps
         ;; between them crimson bilberry, cream lichen, black crowberry,
         ;; and bare peat.
         (ling-crown (only-where (> heather-share 0.19) 0.5
                       (swizzle (ling-profile (swizzle world :xz)) :x)))
         (ling-old (ling-age (swizzle world :xz)))
         (ling-young (- 1.0 (smoothstep 0.25 0.40 ling-old)))
         (ling-cover (band (ling-cushion ling-crown ling-old) 0.30))
         (ling-gap (mix (mix (mix (vec3 0.15 0.11 0.08) (vec3 0.12 0.16 0.08)
                                  (smoothstep 0.45 0.55 grain))
                             (vec3 0.44 0.14 0.10)
                             (smoothstep 0.55 0.70 fleck))
                        (vec3 0.74 0.73 0.60)
                        (smoothstep 0.90 0.96 (+ fleck (* 0.3 grain)))))
         (ling (mix ling-gap
                    (ling-colour (clamp (+ (ling-bloom rise drift)
                                           (* 0.5 ling-young))
                                        0.0 1.0)
                                 fleck grain)
                    (mix 0.55 1.0 ling-cover)))
         (heather (mix heath-mix ling
                       (* 0.85 (smoothstep 0.20 0.50 heather-share))))
         ;; Ruska: the fjäll's bilberry goes crimson and its dwarf birch
         ;; gold, the higher the sooner.
         (turned (smoothstep 0.28 0.68 (+ rise (* 0.25 (- drift 0.5)))))
         ;; Crimson comes leaf by leaf, so it is broken by the grain.
         (bilberry (mix (mix (vec3 0.32 0.37 0.18) (vec3 0.42 0.30 0.15)
                             (* 0.6 turned))
                        (mix (vec3 0.50 0.15 0.11) (vec3 0.36 0.10 0.10) grain)
                        (* turned (smoothstep 0.35 0.65 fleck)
                           (smoothstep 0.25 0.55 grain))))
         (dwarf-birch (mix (mix (vec3 0.42 0.48 0.18) (vec3 0.78 0.56 0.18)
                                turned)
                           (vec3 0.66 0.30 0.12)
                           (* turned (smoothstep 0.55 0.85 patch))))
         ;; A dry, pale mat. Separate the lit tops from their woody
         ;; bases with a narrow darker rim, worn through to humus in
         ;; the hollows. The fine grain only moves the fringe.
         (pocket (pavement-soil (swizzle world :xz) moisture patch drift up))
         (hollow (heath-hollow pocket))
         (lichen-cover (band (+ lichen-share (* 0.5 edge)) 0.30))
         (tuft (+ (* 0.64 fleck) (* 0.22 grain) (* 0.14 patch)
                  (* -0.21 hollow)))
         (tips (smoothstep 0.30 0.54 tuft))
         (rim-lichen (* (smoothstep 0.27 0.38 tuft)
                        (- 1.0 (smoothstep 0.39 0.51 tuft))))
         (under (mix (vec3 0.48 0.405 0.292) (vec3 0.40 0.43 0.24)
                     (smoothstep 0.32 0.74 (+ patch (* 0.32 (- grain 0.5))))))
         (lichen (* (mix under
                         (mix (vec3 0.60 0.63 0.47) (vec3 0.84 0.82 0.71)
                              (smoothstep 0.30 0.70 (+ tuft (* 0.12 sprig))))
                         tips)
                    (- 1.0 (* 0.12 rim-lichen))))
         (sedge (mix (vec3 0.62 0.60 0.30) (vec3 0.48 0.50 0.24) grain))
         ;; Sphagnum: hummocks, ochre and green and rust red, and black water
         ;; standing in the hollows between them.
         (hummock (+ (* 0.49 fleck) (* 0.31 grain) (* 0.20 patch)))
         (peat (mix (vec3 0.398 0.367 0.32) (vec3 0.51 0.466 0.383)
                    (smoothstep 0.20 0.68 (+ grain (* 0.20 (- patch 0.5))))))
         (sphagnum (mix (mix (vec3 0.346 0.403 0.212) (vec3 0.51 0.508 0.262)
                             (smoothstep 0.35 0.76 grain))
                        (vec3 0.50 0.405 0.245)
                        (band (+ fleck (* 0.55 (- patch 0.5))) 0.70)))
         (bog-pool (* (smoothstep 0.76 0.96 sphagnum-share)
                      (- 1.0 (smoothstep 0.18 0.27 hummock))))
         (peat-mat (band hummock 0.46))
         (peat-rim (* (- 1.0 peat-mat) (smoothstep 0.37 0.46 hummock)))
         (bog (mix (mix (* peat (- 1.0 (* 0.21 peat-rim))) sphagnum peat-mat)
                   (vec3 0.16 0.135 0.115) bog-pool))
         ;; Limestone pavement. Sets of fissures turn and break off.
         ;; Fade them when the footprint spans much of a slab. Taking
         ;; derivatives before wrapping keeps a phase seam invisible.
         (ka (+ (dot (swizzle world :xz) (vec2 0.2948 0.1662))
                (* 0.76 patch) (* 0.12 fleck)))
         (kb (+ (dot (swizzle world :xz) (vec2 -0.0848 0.2266))
                (* 0.84 drift) (* -0.49 patch) (* 0.13 fleck)))
         (ka-signed (- (fract ka) 0.5))
         (kb-signed (- (fract kb) 0.5))
         (ka-dist (abs ka-signed))
         (kb-dist (abs kb-signed))
         (ka-size (max (abs (derivative-x ka)) (abs (derivative-y ka))))
         (kb-size (max (abs (derivative-x kb)) (abs (derivative-y kb))))
         (ka-open (* (smoothstep 0.41 0.72 (+ fleck (* 0.32 (- drift 0.5))))
                     (- 1.0 (smoothstep 0.05 0.30 ka-size))))
         (kb-open (* (smoothstep 0.32 0.61 (+ patch (* 0.57 (- 0.5 fleck))))
                     (- 1.0 (smoothstep 0.05 0.30 kb-size))))
         (alvar-grike (max (* (- 1.0 (smoothstep 0.014 0.052 ka-dist)) ka-open)
                           (* (- 1.0 (smoothstep 0.012 0.044 kb-dist)) kb-open)))
         (alvar-grike-halo
           (max (* (- 1.0 (smoothstep 0.030 0.095 ka-dist)) ka-open)
                (* (- 1.0 (smoothstep 0.024 0.082 kb-dist)) kb-open)))
         (ka-bevel (* (- (* 2.0 (step 0.0 ka-signed)) 1.0)
                      (smoothstep 0.012 0.036 ka-dist)
                      (- 1.0 (smoothstep 0.036 0.080 ka-dist))
                      ka-open 0.24))
         (kb-bevel (* (- (* 2.0 (step 0.0 kb-signed)) 1.0)
                      (smoothstep 0.010 0.032 kb-dist)
                      (- 1.0 (smoothstep 0.032 0.072 kb-dist))
                      kb-open 0.22))
         (alvar-joint-raw (+ (* (vec2 0.87 0.49) ka-bevel)
                             (* (vec2 -0.35 0.94) kb-bevel)))
         (alvar-slab-base
           (* (mix (vec3 0.62 0.61 0.56) (vec3 0.76 0.74 0.68)
                   (smoothstep 0.22 0.78 (+ (* 0.55 patch) (* 0.30 drift)
                                            (* 0.15 fleck))))
              (mix 0.92 1.06 grain)))
         (alvar-lichen (mix (mix alvar-slab-base (vec3 0.72 0.72 0.67)
                                 (* 0.45 (smoothstep 0.58 0.80 fleck)))
                            (vec3 0.65 0.57 0.34)
                            (* 0.42 (smoothstep 0.82 0.94
                                                (+ (* 0.65 fleck)
                                                   (* 0.35 grain))))))
         ;; Soil gathers at the seams. The thin green rim holds water
         ;; below dry, straw-coloured cushions. Leave a few joints open
         ;; among the slabs, with a dark line at the toe of the turf.
         (alvar-bed (+ pocket (* 0.36 (- fleck 0.5)) (* 0.19 (- grain 0.5))
                       (* 0.095 alvar-grike-halo) (* -0.06 alvar-grike)))
         (alvar-turf (band alvar-bed 0.50))
         (alvar-fringe (* (smoothstep 0.34 0.48 alvar-bed)
                          (- 1.0 (smoothstep 0.48 0.59 alvar-bed))))
         (dry-sward (smoothstep 0.38 0.76
                                (+ (* 0.62 fleck) (* 0.38 grain)
                                   (* -0.24 alvar-grike-halo))))
         (alvar-turf-col (* (pavement-sward pocket moisture)
                            (mix 0.87 1.14 dry-sward)
                            (- 1.0 (* 0.18 sprig))))
         (grike-fill (mix (vec3 0.245 0.218 0.16) alvar-turf-col
                          (smoothstep 0.35 0.70 patch)))
         (pavement (mix (* alvar-lichen (- 1.0 (* 0.21 alvar-grike-halo)))
                        grike-fill (* 0.94 alvar-grike)))
         (alvar (* (mix pavement alvar-turf-col alvar-turf)
                   (- 1.0 (* 0.20 alvar-fringe))))
         ;; The spring fen: brown moss gone vivid green in the hard water,
         ;; sedge, the glossy leaves of marsh marigold, and the seep's
         ;; runnels, stained ochre where the spring's iron settles out.
         (runnel (* (smoothstep 0.45 0.75 fen-share)
                    (smoothstep 0.50 0.65 patch)
                    (- 1.0 (smoothstep 0.025 0.06
                                       (abs (- (+ fleck (* 0.5 (- patch 0.5)))
                                               0.5))))))
         (fen (mix (mix (mix (vec3 0.293 0.402 0.136) (vec3 0.436 0.511 0.177)
                             (smoothstep 0.3 0.7 grain))
                        (vec3 0.50 0.54 0.22)
                        (* 0.5 (smoothstep 0.55 0.85 patch)))
                   (mix (vec3 0.16 0.15 0.10) (vec3 0.56 0.32 0.11)
                        (smoothstep 0.55 0.85 patch))
                   (* 0.6 runnel)))
         (bog-cover (band (+ sphagnum-share (* 0.5 edge)) 0.30))
         (alvar-cover (band (+ alvar-share (* 0.5 edge)) 0.30))
         (field-cover
           (mix (mix (mix (mix (mix (mix (mix turf sedge
                                              (band (+ sedge-share
                                                       (* 0.5 edge)) 0.30))
                                         heather
                                         (band (+ heather-share (* 0.5 edge))
                                               0.30))
                                    dwarf-birch
                                    (band (+ dwarf-share (* 0.5 edge)) 0.30))
                               bilberry
                               (band (+ bilberry-share (* 0.5 edge)) 0.30))
                          lichen lichen-cover)
                     bog bog-cover)
                alvar alvar-cover))
         (fen-cover (band (+ fen-share (* 0.5 edge)) 0.26))
         (field-layer (mix field-cover fen fen-cover))
         ;; Fireweed on the ground something opened: its leaves gone
         ;; crimson for the autumn, and its seed blowing white from the
         ;; split pods.
         (fireweed (mix (mix (vec3 0.36 0.22 0.16) (vec3 0.51 0.30 0.19) grain)
                        (vec3 0.80 0.78 0.74)
                        (* 0.7 (smoothstep 0.76 0.92 fleck))))
         (opened (mix field-layer fireweed
                      (* (smoothstep 0.10 0.54 (+ (swizzle scars :x)
                                                  (* 0.30 edge)))
                         (mix 0.55 1.0 sprig))))
         (fell (clamp (+ heather-share dwarf-share) 0.0 1.0))

         ;; Higher still the plants give out on frost-shattered ground.
         (scree (mix (mix (vec3 0.45 0.42 0.37) pale-pebble pebbled)
                     flagstone flagged))
         (barren (band (+ (smoothstep 0.62 0.92 rise) (* 0.9 edge)
                          (* 0.25 (swizzle land :y)))
                       0.55))
         (upland (mix opened scree barren))

         ;; A raised mat over the ochre mineral soil. Break its edge at
         ;; the hollows in the relief, with a shadow under the lip. These
         ;; same hollows turn to paths of exposed earth in open turf.
         (mat (+ (* 0.54 fleck) (* 0.28 grain) (* 0.18 patch)
                 (* 0.15 (- moisture 0.42))))
         (lip (band mat 0.43))
         (rim (* (- 1.0 lip) (smoothstep 0.32 0.43 mat)))
         (humus (mix (vec3 0.372 0.32 0.25) (vec3 0.53 0.459 0.366)
                     (smoothstep 0.22 0.66 (+ patch (* 0.30 (- grain 0.5))))))
         (moss (mix (vec3 0.30 0.325 0.15) (vec3 0.47 0.465 0.21)
                    (smoothstep 0.37 0.77 (+ grain (* 0.36 (- fleck 0.5))))))
         (litter (mix (* humus (- 1.0 (* 0.22 rim))) moss lip))
         (litter-cover (band (+ (swizzle stand :x) (* 0.42 edge)) 0.56))
         (worn (* (- 1.0 (smoothstep 0.25 0.38 mat))
                  (- 1.0 (smoothstep 0.08 0.48
                                     (+ fell barren fen-cover alvar-cover
                                        sphagnum-share lichen-share)))))
         (forest-floor (mix (mix upland humus (* 0.82 worn))
                            litter litter-cover))
         ;; Cache the autumn wash under turned groves. Individual
         ;; leaves are drawn at the camera footprint in CLOSE-GROUND.
         (leaves-cover (band (+ (swizzle stand :y) (* 0.60 edge)) 0.24))
         (leaves (mix forest-floor
                      (mix (vec3 0.62 0.485 0.27) (vec3 0.51 0.35 0.20) grain)
                      (* 0.64 leaves-cover)))

         ;; A burn lies dark charcoal-brown for its first years, with pale
         ;; mineral ash and weathered char grain rather than pitch-black crush.
         (burn (band (+ (swizzle scars :z) (* 0.54 edge)) 0.55))
         (charred (mix leaves (burn-colour patch fleck grain) burn))
         ;; Bilberry holds the half-shade under the conifers too.
         (understory (mix charred bilberry
                      (* 0.8 (band (+ bilberry-share (* 0.5 edge)) 0.30)
                         (swizzle stand :x) (- 1.0 burn))))

         ;; Bare soil where erosion strips a slope, with the odd stone in
         ;; it; cobbles in the channels.
         (shedding (- 1.0 (smoothstep 0.80 0.92 up)))
         (dirt (mix (vec3 0.39 0.32 0.25) pale-pebble pebbled))
         (soil (mix understory dirt
                    (band (+ (* (swizzle land :y) shedding) (* 0.7 edge))
                          0.45)))
         ;; The basement scoured bare by the ice: pink-grey granite, its
         ;; grain of feldspar and quartz and mica, polished smooth and
         ;; scratched along the way the ice went, split by dark joints,
         ;; and crusted with lichen -- grey rosettes, the yellow-green of
         ;; map lichen, black rock tripe.
         (granite (mix (vec3 0.463 0.426 0.398) (vec3 0.635 0.555 0.508)
                       (smoothstep 0.20 0.80 (+ patch (* 0.22 (- drift 0.5))))))
         (crack (granite-joints (swizzle world :xz) patch drift fleck grain))
         (width (abs (swizzle crack :xy)))
         (opened-joint
           (max (* (- 1.0 (smoothstep 0.008 0.055 (swizzle width :x)))
                   (swizzle crack :z))
                (* (- 1.0 (smoothstep 0.012 0.062 (swizzle width :y)))
                   (swizzle crack :w))))
         (joint-halo
           (max (* (- 1.0 (smoothstep 0.02 0.14 (swizzle width :x)))
                   (swizzle crack :z))
                (* (- 1.0 (smoothstep 0.03 0.16 (swizzle width :y)))
                   (swizzle crack :w))))
         ;; A little soil collects in fractures. The shaded cores
         ;; stay thin while their shoulders catch the raking sun.
         (joint-moss (* joint-halo (smoothstep 0.56 0.75
                                               (+ fleck (* 0.26 grain)))))
         ;; A film of dark lichen around collecting pockets, fading
         ;; into the pale grey stone scraped clean by the ice.
         (crust (smoothstep 0.47 0.70
                   (+ pocket (* 0.25 (- fleck 0.5)) (* 0.13 (- grain 0.5)))))
         (tarnish (mix (vec3 0.374 0.353 0.263) (vec3 0.497 0.517 0.395)
                       (smoothstep 0.33 0.72 fleck)))
         (weathered (mix granite tarnish (* 0.59 crust)))
         (lip-rock (mix weathered (vec3 0.30 0.315 0.15) (* 0.45 joint-moss)))
         (jointed (mix (* lip-rock (- 1.0 (* 0.20 joint-halo)))
                       (vec3 0.21 0.195 0.15) (* 0.48 opened-joint)))
         (bare-rock (band (+ (exposed-granite rock-share pocket up) (* 0.50 edge)
                             (* -0.12 (- mat 0.50))) 0.45))
         (scoured (mix soil jointed bare-rock))
         (channel (- 1.0 (smoothstep 2.0 6.0 (abs shore))))
         (channel-cobbles (band (+ (* (swizzle land :z) channel) (* 0.7 edge))
                                0.50))
         (gravel (mix scoured cobbles channel-cobbles))

         ;; The water's edge and its bed: sand where the water laid fine
         ;; sediment and along the sea, cobbles by the streams, and silt
         ;; out in the deep.
         (level (smoothstep 0.74 0.90 up))
         (strand (max sunk
                      (* level
                         (max (- 1.0 (smoothstep 1.4 3.4
                                                 (+ shore (* 3.0 edge))))
                              (- 1.0 (smoothstep 0.9 2.4
                                                 (+ above-sea
                                                    (* 2.0 edge))))))))
         (sand (* (mix (vec3 0.74 0.67 0.50) (vec3 0.80 0.75 0.60) fleck)
                  (mix 0.84 1.0 (smoothstep 0.25 0.45 grain))))
         (sand-bed (band (+ (swizzle land :z) (* 0.5 edge)
                            (- 1.0 (smoothstep 1.0 3.0 above-sea)))
                         0.42))
         ;; Warm earthy bank loam + moss on low river margins so streams meet
         ;; living woodland banks rather than cold grey stone aprons.
         (bank-earth (mix (vec3 0.36 0.28 0.20) (vec3 0.22 0.29 0.13)
                          (smoothstep 0.38 0.72 (+ fleck (* 0.35 moisture)))))
         (bank-height (+ shore (* 0.92 edge)))
         (bank-margin (* (- 1.0 sunk)
                         (smoothstep -0.05 1.18 bank-height)
                         (- 1.0 (smoothstep 2.3 3.6 bank-height))))
         (beach (mix (mix cobbles bank-earth (* 0.78 bank-margin))
                     (mix sand pale-pebble (* 0.7 pebbled)) sand-bed))
         (bed (mix beach (vec3 0.33 0.30 0.23)
                   (smoothstep 2.0 7.0 (- (* 2.0 edge) shore))))
         (strand-band (band strand 0.5))
         (shoreline (mix gravel bed strand-band))

         ;; Rock on faces too steep for soil: fractured, weathered gneiss on
         ;; basement slopes, and warm, subtly bedded pale limestone on
         ;; escarpments.  Use wall-projected (x+z, y) fractures so steep canyon
         ;; faces stay crisp instead of stretching planar XZ detail vertically.
         (cliff (- 1.0 (smoothstep 0.60 0.80 (+ up (* 0.14 edge)))))
         (wall-uv (vec2 (* (+ (swizzle world :x) (swizzle world :z)) 0.085)
                        (* (swizzle world :y) 0.14)))
         (wall-broad (value-noise wall-uv))
         (wall-crag (value-noise (* wall-uv (vec2 3.1 2.7))))
         (wall-crack (- 1.0 (smoothstep 0.03 0.14
                                        (abs (- (value-noise
                                                  (vec2 (* (swizzle wall-uv :x) 2.2)
                                                        (* (swizzle wall-uv :y) 0.9)))
                                                0.5)))))
         (gneiss-tone (+ (* 0.45 wall-broad) (* 0.30 wall-crag)
                         (* 0.15 patch) (* 0.10 grain)))
         (foliation (sin (+ (* (swizzle world :y) 0.22)
                            (* (swizzle world :x) 0.09)
                            (* 4.0 wall-broad) (* 3.0 drift))))
         (gneiss-cliff
          (mix (* (mix (vec3 0.30 0.30 0.33) (vec3 0.51 0.49 0.45)
                       (smoothstep 0.20 0.85 gneiss-tone))
                  (+ 0.90 (* 0.09 foliation) (* 0.16 (- wall-crag 0.5))))
               (vec3 0.15 0.14 0.14)
               (max (* 0.55 opened-joint) (* 0.48 wall-crack))))
         (bed-phase (+ (* (swizzle world :y) 0.34) (* 4.5 drift)
                       (* 2.5 patch)))
         (bed-fine (+ (* (swizzle world :y) 0.95) (* 6.0 patch)
                      (* 3.5 drift)))
         (bed-tone (+ (* 0.65 (sin bed-phase)) (* 0.35 (sin bed-fine))))
         (bed-seam (- 1.0 (smoothstep 0.02 0.11
                                      (abs (- (fract (+ (* (swizzle world :y)
                                                           0.18)
                                                        (* 0.65 drift)
                                                        (* 0.30 patch)))
                                              0.5)))))
         (limestone-base
          (* (mix (vec3 0.54 0.52 0.47) (vec3 0.67 0.64 0.57)
                  (smoothstep -1.0 1.0
                              (+ (* 0.45 bed-tone) (* 0.8 (- patch 0.5))
                                 (* 0.4 (- drift 0.5)))))
             (+ 0.93 (* 0.14 (- grain 0.5)))
             (- 1.0 (* 0.14 bed-seam))))
         (limestone-cliff (mix limestone-base (vec3 0.34 0.32 0.29)
                               (* 0.45 opened-joint)))
         (cliff-rock (mix gneiss-cliff limestone-cliff (swizzle more :w)))
         ;; The climate limits where beds can crop out. Fractures and
         ;; ground relief break up the contact rather than tinting turf.
         (tongue (min (swizzle bedrock :z) (swizzle bedrock :w)))
         (chalk (* (smoothstep 0.42 0.58 (+ (- (swizzle bedrock :z) tongue)
                                              (* 0.70 edge)))
                   (- 1.0 (smoothstep 0.76 0.87 (+ up (* 0.15 edge))))))
         (white (* (vec3 0.96 0.93 0.84) (- 1.0 (* 0.14 bed-seam))
                   (- 1.0 (* 0.31 opened-joint)) (+ 0.87 (* 0.13 patch))))
         (headland (mix (mix shoreline cliff-rock cliff) white chalk))
         (desert (smoothstep 0.38 0.62 (+ (- (swizzle bedrock :w) tongue) (* 0.72 edge))))
         (dune-sand (mix (vec3 0.66 0.46 0.29) (vec3 0.91 0.77 0.55)
                         (+ (* 0.78 drift) (* 0.22 patch))))
         ;; Deflation leaves a lag of coarse stone between dune crests.
         (dune (mix dune-sand (* pale-pebble (vec3 0.78 0.69 0.59))
                    (* (smoothstep 0.49 0.72 (+ patch (* 0.27 edge)))
                       (smoothstep 0.28 0.73 fleck))))
         (red-bed (* (mix (vec3 0.48 0.32 0.23) (vec3 0.74 0.52 0.36)
                          (smoothstep -0.7 0.8 bed-tone))
                     (- 1.0 (* 0.25 bed-seam)) (- 1.0 (* 0.19 opened-joint))))
         (mesa (max cliff (* (- 1.0 (smoothstep 0.9 1.0 up))
                             (smoothstep 0.4 0.58
                              (+ rock-share (* 0.55 edge) (* -0.35 (swizzle land :z)))))))
         (rocky (mix headland (mix dune red-bed mesa) desert))

         (trail-w (band (+ (swizzle floor :z) (* 0.12 edge)) 0.87))
         (trail-earth (mix (mix (vec3 0.44 0.34 0.22) (vec3 0.35 0.26 0.17)
                                (smoothstep 0.25 0.75 fleck))
                           (* pale-pebble (vec3 1.04 0.96 0.82))
                           (* 0.45 pebbled)))
         (trodden (mix rocky trail-earth trail-w))

         ;; Snow lies where the ground is level enough to hold it, deeper
         ;; the higher it is and in wind-sheltered leeward cirques and
         ;; snow valleys; a trail is ridden through it.
         (frozen-shore (max winter (smoothstep 0.56 0.68 rise)))
         (snow-sunk (mix sunk (smoothstep 0.35 1.10 (* -1.0 shore))
                         frozen-shore))
         ;; Crowns intercept snow. Break through to last year's litter in
         ;; the low woods, leaving deeper pockets in gaps and lee hollows.
         (woods (* winter (- 1.0 (smoothstep 0.20 0.57 rise))
                   (smoothstep 0.02 0.39 (max (swizzle stand :x)
                                               (swizzle land :w)))))
         (opening (smoothstep -0.06 0.05
                    (+ edge (* 0.22 (- drift 0.5)) (* 0.08 woods)
                       (* -0.10 (swizzle land :z)))))
         ;; A stone apron, then milky ice with curved transverse seams.
         ;; The accumulation zone keeps its wind-blown snow.
         (margin (+ tongue (* 0.6 edge)))
         (outlet (* (smoothstep 0.02 0.23 tongue)
                    (smoothstep 0.04 0.27 margin)))
         (glaze (smoothstep 0.33 0.63 margin))
         (fold (+ (dot (swizzle world :xz) (vec2 0.112 0.021))
                  (* 2.4 drift) (* 0.68 patch) (* 0.16 fleck)))
         (vein (sin fold))
         (strain (smoothstep 0.25 0.69 (+ patch (* 0.9 (- 1.0 up)))))
         (split (* (- 1.0 (smoothstep 0.04 0.31 (abs vein))) strain))
         (flour (mix (vec3 0.24 0.58 0.69) (vec3 0.73 0.88 0.91)
                     (smoothstep 0.24 0.84 (+ drift (* 0.18 edge)))))
         (blue (mix flour (vec3 0.046 0.21 0.32) split))
         (rime (* (- 1.0 split) (smoothstep 0.49 0.88
                    (+ (* 0.66 patch) (* 0.34 fleck) (* 0.22 edge)
                       (* 0.32 (- up 1.0))))))
         (ice-bed (mix (* gneiss-cliff (+ 0.58 (* 0.6 block)))
                       (mix blue (vec3 0.91 0.94 0.94) rime) glaze))
         (snow (* (snow-coverage winter normal rise (swizzle floor :y)
                                 (swizzle land :z) drift edge)
                  (- 1.0 (* outlet (- 1.0 (smoothstep 880.0 1210.0 above-sea))))
                  (- 1.0 (* (smoothstep 0.0 0.55 woods) opening))
                  (- 1.0 cliff)
                  (- 1.0 snow-sunk)
                  (- 1.0 (band (swizzle floor :z) 0.80))))
         ;; Wind scours shallow flutes across the fell. Their spacing and
         ;; direction wander, so a distant snowfield doesn't read as stripes.
         (wind-snow (snow-tone world patch fleck))
         (winter-bed (mix trodden (mix (* 0.74 humus) litter 0.32)
                          (* woods (- 1.0 (max cliff trail-w burn)))))
         (snowy (mix (mix winter-bed ice-bed outlet)
                     (mix (vec3 0.90 0.95 1.0) (vec3 0.995 0.998 1.0)
                          (swizzle wind-snow :x))
                     snow))

         ;; The swash darkens whatever liquid water laps; frozen alpine tarns
         ;; meet clean dry snowbanks instead of muddy wet gravel.
         ;; A wet line at the contact, giving way quickly to rough,
         ;; matte silt. A narrow islet must not look like open water.
         (swash (* (- 1.0 (smoothstep -0.08 1.12 bank-height))
                   (max sunk (smoothstep 0.42 0.62 up))
                   (- 1.0 frozen-shore)))
         (stony (max cliff (* barren (- 1.0 snow))))
         (cobble-cover (* (max channel-cobbles (* strand-band (- 1.0 sand-bed)))
                          (- 1.0 cliff) (- 1.0 snow)))
         ;; Gentle wave-sorted sand ripples on wet beaches and shallow bars.
         (sand-ripple-w (* (max (* strand-band sand-bed) (* desert (- 1.0 mesa)))
                           (- 1.0 cliff) (- 1.0 snow)))
         (ripple-ph (+ (* 16.0 (dot (swizzle world :xz) (vec2 0.78 0.62)))
                       (* 2.5 fleck)))
         (sand-ripple-slope (* (vec2 0.78 0.62) (cos ripple-ph) 0.055
                               sand-ripple-w))
         ;; Only exposed bare limestone pavement gets karst grike bevels —
         ;; never the turf, moss, fallen birch leaves, or soil covering it.
         (alvar-exposed (* alvar-cover (- 1.0 alvar-turf) (- 1.0 fen-cover)
                           (- 1.0 barren) (- 1.0 litter-cover)
                           (- 1.0 leaves-cover) (- 1.0 bare-rock)
                           (- 1.0 strand-band) (- 1.0 cliff) (- 1.0 snow)))
         (alvar-joint-slope (* alvar-joint-raw alvar-exposed))
         ;; Only sandy shores and snow lie smooth; cobble beds stay tactile.
         (smooth (max snow sand-ripple-w))
         (cushion (* (max litter-cover
                          bog-cover)
                     (- 1.0 leaves-cover) (- 1.0 burn) (- 1.0 bare-rock)
                     (- 1.0 bog-pool)))
         (cushion-edge (* (smoothstep 0.30 0.46 hummock)
                          (- 1.0 (smoothstep 0.46 0.61 hummock))))
         (granite-rough (mix 0.62 0.91 (max joint-moss opened-joint)))
         (exposed (* (- 1.0 trail-w) (- 1.0 cliff) (- 1.0 strand-band)
                     (- 1.0 channel-cobbles) (- 1.0 snow)))
         (tuft-edge (* lichen-cover (- 1.0 litter-cover)
                       (- 1.0 alvar-cover) (- 1.0 bare-rock)
                       (- 1.0 leaves-cover) (- 1.0 burn) (- 1.0 barren)
                       (- 1.0 fen-cover) (- 1.0 bog-cover)
                       (smoothstep 0.32 0.43 tuft)
                       (- 1.0 (smoothstep 0.45 0.56 tuft))))
         (mat-slope (* (+ (* 0.06 (detail-slope meso *detail-meso*))
                          (* 0.14 (detail-slope micro *detail-micro*)))
                       exposed (max tuft-edge (* cushion-edge cushion)))))

    (make-ground-surface
     :substrate (* exposed (mix (- 0.0 burn) 1.0 bare-rock))
     :powder (vec2 snow (* snow (swizzle wind-snow :y)))
     :albedo (* (mix snowy (* snowy (vec3 0.62 0.60 0.56)) swash)
                (mix mottle 1.0 (max (* 0.65 smooth) (* 0.98 snow))))
     :relief (+ 0.15 (* 0.06 fell) (* 0.20 stony) (* 0.16 cobble-cover)
                (* -0.09 smooth) (* -0.04 alvar-exposed) (* -0.08 bog-pool)
                (* -0.11 bare-rock exposed) (* -0.06 fen-cover))
     ;; Turf, litter, and soil scatter all they do not take in; rock is
     ;; crystalline yet broken by chalky lichen; fresh snow lies powdery,
     ;; and whatever water lies on wets it smooth.
     :rough (mix (mix (mix (mix (mix (mix (mix 0.95 0.78 stony)
                                          0.84 alvar-exposed)
                                     granite-rough bare-rock)
                                0.60 snow)
                           0.39 swash)
                      0.08 bog-pool)
                 0.12 (max (* runnel fen-cover)
                           (* outlet glaze (- 1.0 snow) (- 1.0 (* 0.68 rime)))))
     :extra-slope (+ alvar-joint-slope sand-ripple-slope mat-slope
                     (* (vec2 3.7 0.69) outlet glaze (- 1.0 snow)
                        split vein (cos fold)))
     :cobble-mask (clamp (+ cobble-cover (* 0.45 barren (- 1.0 cliff)
                                            (- 1.0 snow)))
                         0.0 1.0))))

;;; How much of a pixel WIDTH metres across (half of it either side of D)
;;; a band EDGE metres either side of a line covers, D metres from it: a
;;; box filter, so a road far off narrower than a pixel still tints the
;;; pixels it crosses by the share of them it covers, and never shimmers.
(define-shader-function road-cover (d edge width)
  (clamp (/ (- (min (+ d width) edge) (max (- d width) (* -1.0 edge)))
            (* 2.0 width))
         0.0 1.0))

;;; The same, but a line that would be thinner than some two pixels is
;;; drawn that wide, fainter by the root of its true share, so that roads
;;; read from the air as maps draw them, and narrow ones still more
;;; quietly than broad ones.
(define-shader-function line-cover (d edge width)
  (let* ((drawn (max edge (* 1.5 width))))
    (* (road-cover d drawn width) (sqrt (/ edge drawn)))))

;;; Half a pixel along and across the road, in metres. Use the same
;;; filter on the terrain, the road ribbon and the bridge deck.
(define-shader-function road-pixel (dx dy)
  (* 0.47 (+ (abs dx) (abs dy))))

;;; -- asphalt ----------------------------------------------------------------
;;;
;;; Birch and aspen leaves lying on a road under trees. AT is in road
;;; metres. X-Z hold the leaves' colour in display space, W how much of
;;; the pixel they cover. Beyond the size of a leaf, use the mean.
(define-shader-function fallen-leaves (at density footprint)
  (let* ((pitch 0.105)
         (far (smoothstep 0.022 0.070 footprint))
         (mean (vec4 0.66 0.49 0.17 (* 0.30 density))))
    (counted-fold (layer (uint 2) cover (* mean (vec4 1.0 1.0 1.0 far)))
      (let* ((shift (* (float layer) 0.437))
             (site (+ (/ at pitch) (vec2 shift (* 1.7 shift))))
             (cell (floor site))
             (id (+ (cell-identity cell)
                    (uvec2 (* layer (uint 7919)) (uint 0))))
             (lies (plant-hash id (uint 3)))
             (turn (* 6.2831853 (plant-hash id (uint 4))))
             (size (+ 0.72 (* 0.50 (plant-hash id (uint 5)))))
             (centre (+ (vec2 0.5 0.5)
                        (* 0.42 (- (vec2 (plant-hash id (uint 6))
                                         (plant-hash id (uint 7)))
                                   (vec2 0.5 0.5)))))
             (p (- (- site cell) centre))
             (c (cos turn))
             (sn (sin turn))
             (q (/ (vec2 (- (* c (swizzle p :x)) (* sn (swizzle p :y)))
                         (+ (* sn (swizzle p :x)) (* c (swizzle p :y))))
                   size))
             ;; Broad at the stalk, drawn out to a point.
             (wide (* 0.175 (- 1.0 (* 1.35 (swizzle q :x)))))
             (r (sqrt (+ (* 17.0 (swizzle q :x) (swizzle q :x))
                         (/ (* (swizzle q :y) (swizzle q :y))
                            (max 0.004 (* wide wide))))))
             (soft (clamp (/ footprint 0.021) 0.06 0.8))
             (leaf (* (- 1.0 far) (step lies density)
                      (- 1.0 (smoothstep (- 1.0 soft) (+ 1.0 soft) r))))
             (rib (- 1.0 (* 0.22 (- 1.0 (smoothstep 0.0 0.030
                                          (abs (swizzle q :y)))))))
             (age (plant-hash id (uint 8)))
             (tint (mix (mix (vec3 0.86 0.68 0.18) (vec3 0.79 0.47 0.12)
                             (smoothstep 0.30 0.62 age))
                        (vec3 0.40 0.265 0.15) (smoothstep 0.66 0.90 age)))
             (kept (max (swizzle cover :w) 0.0)))
        (vec4 (mix (swizzle cover :xyz) (* tint rib) leaf)
              (+ kept (* leaf (- 1.0 kept))))))))

;;; Traffic sweeps the wheel lanes. Leaves catch in the grass between
;;; them and drift thickest against the turf at either side.
(define-shader-function leaf-drift (across half-width canopy patch swept
                                    caught)
  (let* ((side (max caught (smoothstep (- half-width 1.1) (+ half-width 0.1)
                                       (abs across)))))
    (* (smoothstep 0.10 0.55 canopy)
       (mix (+ 0.09 (* 0.62 side)) 0.035 swept)
       (mix 0.45 1.45 patch))))

;;; Use the mean stone colour in the bed at every footprint. The
;;; two grain populations in close-gravel carry the actual facets.
(define-shader-function gravel-grains (micro fleck along across is-track)
  (let* ((grain (swizzle micro :x))
         (pebble (swizzle micro :w))
         (tone (stone-tone pebble))
         (stone (mix (vec3 0.38 0.33 0.27) (vec3 0.70 0.63 0.52) tone))
         ;; Compressed fines in the wheel paths, looser pale gravel
         ;; along the edges. Offset wear slightly from the deepest rut.
         (shifted (- across (wheel-drift along)))
         (wheel (abs (- (abs shifted) (mix 1.2 0.78 is-track))))
         (line (+ wheel (* 0.34 (- fleck 0.5)) (* 0.13 (- grain 0.5))))
         (worn (- 1.0 (smoothstep 0.12 0.51 line)))
         ;; A pair of narrow ridges flanks the swept channel. Gravel
         ;; litters the ridge, fines fill the polished strip between.
         (rim (- 1.0 (smoothstep 0.035 0.18 (abs (- line 0.34)))))
         (chips (+ (mix 0.235 0.047 worn)
                   (* 0.17 rim (mix 0.3 1.5 grain))))
         (fines (* (mix (vec3 0.45 0.375 0.290) (vec3 0.61 0.535 0.425) fleck)
                   (mix 0.79 1.16 grain))))
    ;; Dust dries pale in the compressed tracks. A thin strip of
    ;; coarser grit gathers where the wheels push it aside.
    (mix (* fines (+ 1.0 (* 0.112 worn) (* -0.14 rim)
                     (* 0.24 chips (- pebble 0.48))))
         stone (* chips (stone-face pebble)))))

;;; Angular ballast, dark where it meets the cut face of the asphalt,
;;; lighter along the narrow ridge thrown up by passing wheels.
(define-shader-function ballast-color (micro fleck edge paved width)
  (let* ((grain (swizzle micro :x))
         (pebble (swizzle micro :w))
         (face (stone-face pebble))
         (chip (mix (vec3 0.36 0.32 0.27) (vec3 0.67 0.61 0.51)
                    (stone-tone pebble)))
         (fill (mix (vec3 0.42 0.355 0.28) (vec3 0.59 0.515 0.41) fleck))
         (stones (mix (* fill (mix 0.77 1.14 grain)) chip
                      (* (mix 0.12 0.31 fleck) face)))
         (lip (+ 0.04 (* 0.044 (- grain 0.5))))
         (seam (* paved (road-cover (abs (- edge lip)) 0.053 width))))
    (* stones (mix (vec3 1.0 1.0 1.0) (vec3 1.15 1.105 1.064) paved)
       (- 1.0 (* seam 0.23)))))

;;; Let turf reappear in irregular tongues between the last stones.
(define-shader-function shoulder-cover (edge shoulder grain fleck)
  (let* ((ragged (+ (* 0.86 (- fleck 0.5)) (* 0.38 (- grain 0.5)))))
    (- 1.0 (smoothstep 0.20 1.0 (+ (/ edge (max 0.01 shoulder)) ragged)))))

;;; At an open gravel end, keep the wheel lanes firm and let the turf
;;; reclaim the square corners. Both the cache and the near ribbon use
;;; the same mottling and station. Asphalt, narrow tracks and loops keep
;;; their own sections.
(define-shader-function gravel-end-cover (along across half-width run
                                          paved track grain fleck)
  (let* ((gap (min along (- run along))))
    (only-where (and (> run 0.0) (< gap 2.0) (< (+ paved track) 0.5)) 1.0
      (let* ((outside (- (abs across) (* 0.5 half-width)))
             (spread (* gap (+ 1.1 (* 0.38 gap))))
             (ragged (+ (* 0.68 (- fleck 0.5)) (* 0.34 (- grain 0.5)))))
        (- 1.0 (* (smoothstep 0.0 0.5 outside)
                  (smoothstep -0.22 0.28 (+ (- outside spread) ragged))))))))

;;; A junction also ends a run. Before letting turf through, check
;;; whether it really narrows to a track. A broad road continuing
;;; through a junction must not get a notch. Only the affected pixels
;;; at the two corners need a second query, one metre past the end.
(define-shader-abstraction gravel-meets-track (xz road run)
  `(let* ((along-m (road-point-along ,road))
          (way (road-point-dir ,road))
          (left (vec2 (- 0.0 (swizzle way :y)) (swizzle way :x)))
          (on-line (- ,xz (* left (road-point-across ,road))))
          (step-m (if (< along-m (* 0.5 ,run))
                      (- 0.0 1.0 along-m)
                      (+ 1.0 (- ,run along-m))))
          (ahead-xz (+ on-line (* way step-m)))
          (ahead (road-nearest road-segments road-index ahead-xz t))
          (next-i (uint (max 0.0 (swizzle ahead :w))))
          (next-row (buffer-element road-segments
                                    (+ (* next-i (uint 3)) (uint 1)))))
     (and (>= (swizzle ahead :w) 0.0) (= (swizzle next-row :w) 4.0))))

;;; The query gives pavement priority right out to its shoulder. At a
;;; side road this would lay a green verge across the entrance. Look
;;; just outside the shoulder for the joining lane and carry its stones
;;; back to the bitumen. Only the junction edge in the material cache
;;; needs a second query. The ribbon reads the same ground underneath.
(define-shader-abstraction junction-mouth (xz road influence earth micro fleck)
  `(let* ((d (road-point-across ,road))
          (gap (- (abs d) (road-point-half-width ,road)))
          (span (road-point-shoulder ,road)))
     (only-where (and (> ,influence 0.01)
                      (> (road-point-paved ,road) 0.5)
                      (> gap -0.15) (< gap (+ span 0.45)))
         ,earth
       (let* ((dir (road-point-dir ,road))
              (out (* (vec2 (- 0.0 (swizzle dir :y)) (swizzle dir :x))
                      (- (* 2.0 (step 0.0 d)) 1.0)))
              (probe (+ ,xz (* out (- (+ span 0.27) gap))))
              (hit (road-nearest road-segments road-index probe t))
              (branch (road-point road-segments road-index ,xz hit))
              (angle (abs (dot dir (road-point-dir branch))))
              (side (road-point-across branch))
              (half-width (road-point-half-width branch))
              (flare (* 0.72 (- 1.0 (smoothstep -0.10 (+ span 0.35) gap))))
              (margin (- (abs side) half-width flare))
              (width (+ 0.15 (road-point-shoulder branch)))
              (cover (shoulder-cover margin width (swizzle ,micro :x) ,fleck))
              (step-y (abs (- (road-point-centre branch)
                              (road-point-centre ,road))))
              (mouth (* (road-point-found branch)
                        (- 1.0 (road-point-footpath branch))
                        (- 1.0 (smoothstep 1.8 2.4 step-y))
                        (- 1.0 (smoothstep 0.963 0.995 angle))
                        (smoothstep 0.01 0.65 ,influence)
                        (- 1.0 (smoothstep span (+ span 0.45) gap))
                        cover))
              (loose (gravel-grains ,micro ,fleck
                                     (road-point-along branch) side
                                     (bed-narrow half-width)))
              (surface (mix loose (* loose (vec3 0.73 0.81 0.90))
                            (road-point-paved branch))))
         (mix ,earth surface mouth)))))

;;; A gravel forest road seen from above: two wheel tracks worn smooth,
;;; loose stone thrown up between them and along the edges, the
;;; shoulders going over to grass, and the edge a hand's breadth wide.
;;; GROUND is what lies there otherwise, in display space.
(define-shader-function road-albedo
    (ground across along half-width shoulder paved bed look work micro meso
     edge-width run pixel retained)
  (let* ((d (abs across))
         (grain (swizzle micro :x))
         (fleck (swizzle meso :x))
         (far (smoothstep 0.3 1.5 edge-width))
         (gravel
           (only-where (< paved 1.0) ground
             (roadbed-colour bed ground micro fleck far)))
         (tar (only-where (> paved 0.0) gravel
                (marked-pavement
                  (pavement-coat along across half-width look work micro meso
                                 edge-width run along pixel retained))))
         (margin (- d half-width))
         (ballast (ballast-color micro fleck margin paved edge-width))
         (lane-top (mix ballast tar (swizzle look :x)))
         (carriage (mix gravel lane-top paved))
         (cover (mix 1.0 (shoulder-cover margin shoulder grain fleck) paved))
         (verge (mix ground carriage (mix cover 1.0 far)))
         (edge (+ half-width shoulder (* 0.25 (- fleck 0.5)))))
    (mix ground verge (line-cover d edge edge-width))))

;;; The batters a road is built into the ground with (terrain/roads.hh's
;;; RoadFormation).  Past the formation, OUT metres from its edge, the
;;; ground RISE metres above the edge's height lies on the cut's slope
;;; above or the fill's below until it meets the natural ground; where
;;; it keeps to either line it is a face.  How bare each face lies, (cut,
;;; fill), 0 to 1: a cutting is bared, the turf left hanging ragged over
;;; its top; an embankment is made ground, which the sward is already
;;; taking back in patches.  The ground and the grass ask the same.
(define-shader-function earthwork-faces (xz rise out batter)
  (let* ((run (max out 0.0))
         (patch (value-noise (* xz 0.23)))
         (ragged (* 0.2 (- (value-noise (* xz 0.9)) 0.5)))
         ;; Cut batters climb from the outer edge of the 0.55 m roadside
         ;; ditch (road_formation.cc: ditch_drop + 1.5 m ditch_width), and
         ;; embankment fills begin below the 0.55 m ditch floor.
         (ditch-span (+ (/ 0.55 (max (swizzle batter :y) 0.1)) 1.5))
         (cut-run (max (- run ditch-span) 0.0))
         (cut-rise (+ rise 0.55))
         (on-cut (* (smoothstep 0.08 0.3 rise)
                    (smoothstep (+ 0.5 ragged) (+ 0.75 ragged)
                                (/ cut-rise (+ (* cut-run (swizzle batter :x))
                                               0.3)))))
         (on-fill (* (smoothstep 0.60 0.85 (* -1.0 rise))
                     (smoothstep (+ 0.5 ragged) (+ 0.75 ragged)
                                 (/ (* -1.0 rise)
                                    (+ (* run (swizzle batter :y)) 0.3))))))
    (vec2 (* on-cut (- 1.0 (* 0.35 (smoothstep 0.62 0.80 patch))))
          (* on-fill (- 1.0 (* 0.8 (smoothstep 0.36 0.64 patch)))))))

;;; The faces' ground: the subsoil a cutting bares, yellow-grey till with
;;; its stones, scored by the rain into rills down the face, and the
;;; looser, stonier made ground of an embankment.  FACES is ROAD-FACES':
;;; (cut, fill, metres along the road, metres across it).
(define-shader-function earthwork-albedo (ground faces micro meso)
  (let* ((grain (swizzle micro :x))
         (tone (swizzle meso :x))
         (pebble (swizzle micro :w))
         (stones (* (stone-face pebble)
                    (smoothstep 0.40 0.60 (stone-tone pebble))))
         (rill (smoothstep 0.55 0.85
                           (value-noise (vec2 (* (swizzle faces :z) 1.3)
                                              (* (swizzle faces :w) 0.12)))))
         (till (mix (* (mix (vec3 0.60 0.50 0.37) (vec3 0.70 0.61 0.46)
                            tone)
                       (mix 0.88 1.06 grain)
                       (- 1.0 (* 0.22 rill)))
                    (vec3 0.60 0.59 0.55) (* 0.8 stones)))
         (made (mix (* (vec3 0.50 0.42 0.32) (mix 0.88 1.06 grain))
                    (vec3 0.56 0.54 0.50) (* 0.7 stones))))
    (mix (mix ground till (swizzle faces :x)) made (swizzle faces :y))))

;;; How bare the batters leave XZ at the given ground height, along
;;; with the metres down the road and out from its centre line.
(define-shader-abstraction road-earthwork (road xz height)
  `(let* ((rf-road ,road)
          (rf-across (abs (road-point-across rf-road)))
          ;; The formation is the tread, or a lattice cell where that is
          ;; wider (road_formation.cc).
          (rf-formation (max (+ (road-point-half-width rf-road)
                                (road-point-shoulder rf-road))
                             (* 1.01 (swizzle scale :x)))))
     (vec4 (* (road-point-found rf-road)
              (- 1.0 (max (road-point-footpath rf-road)
                          (road-point-bench rf-road)))
              (smoothstep 0.0 0.85 (- rf-across rf-formation))
              (- 1.0 (smoothstep 9.0 11.5 rf-across))
              (earthwork-faces ,xz
                               (- ,height
                                  (- (road-point-centre rf-road)
                                     (* (swizzle road-shape :z)
                                        (road-point-half-width rf-road))))
                               (- rf-across rf-formation) road-batter))
           (road-point-along rf-road) rf-across)))

;;; X covers the tread and the ground under a bridge deck, where
;;; nothing grows up through the planks. Y covers the mown verge for
;;; a couple of metres past the shoulder, frayed at its outer edge.
(define-shader-function road-margins (rv-road xz)
  (let* ((rv-d (abs (road-point-across rv-road)))
          (rv-built (* (road-point-found rv-road)
                       (- 1.0 (road-point-footpath rv-road))))
          (rv-tread (+ (road-point-half-width rv-road)
                       (road-point-shoulder rv-road)))
          ;; A trodden path parts the grass and shrubs only underfoot.
          ;; It gets no mown verge. Faint ways keep a broken fringe.
          ;; A broad competition bench also clears the shoulders:
          ;; leave room for the course flags and the rider's bars.
          (rv-half (road-point-half-width rv-road))
          (rv-fray (* 0.9 (- (value-noise (* xz 0.7)) 0.5)))
          (rv-use (road-point-passage rv-road))
          (rv-inward
            (only-where (> (road-point-footpath rv-road) 0.5)
                (- rv-tread 0.05 rv-d)
              (- (* 0.95 (step 2.01 rv-half))
                 (path-margin xz (road-point-across rv-road)
                              (road-point-along rv-road) rv-half
                              rv-use))))
          ;; Nobody mows beside a walk. The wider the way, the more.
          (rv-mow-scale (* (- 1.0 (* 0.55 (bed-narrow rv-half)))
                           (- 1.0 (* 0.93 (bed-foot rv-half)))
                           (mix 0.36 1.0 (swizzle rv-use :y)))))
     (vec2 (* (max (road-point-found rv-road) (road-point-deck rv-road))
              (step 0.0 rv-inward))
           ;; The county mows beside its asphalt. On a gravel road
           ;; through the woods brush leans right in to the wheel tracks.
           (* rv-built rv-mow-scale
              (- 1.0 (smoothstep
                      (+ rv-tread (mix 0.25 1.6 (road-point-paved rv-road)))
                      (+ rv-tread (mix 1.30 3.0 (road-point-paved rv-road)))
                      (+ rv-d rv-fray)))))))

;;; Keep the short grass and every larger plant clear of the same vault.
;;; The shoulder lane carries additional headroom for the contact wire.
(define-shader-function tunnel-clearing (road height)
  (let* ((ac (abs (road-point-across road)))
         (hw (max (road-point-half-width road) 3.2))
         (u (clamp (/ ac hw) 0.0 1.0))
         (vault (+ 2.7 (* 2.7 (- 1.0 (* u u))) (road-point-shoulder road)))
         (y (road-point-centre road)))
    (and (> (road-point-tunnel road) 0.5)
         (< ac (+ hw 1.2)) (> height (- y 2.8)) (< height (+ y vault 1.4)))))

;;; A plant needs both the cut or fill below it and the mown verge.
;;; Resolve the road only once. An empty bucket has neither and need
;;; not read segment zero or evaluate its grade, batter and edge noise.
(define-shader-abstraction planting-road (xz height found)
  `(only-where (>= (swizzle ,found :w) 0.0) (vec4 0.0 0.0 0.0 0.0)
     (let* ((pr-road (road-point road-segments road-index ,xz ,found))
            (pr-in-portal (tunnel-clearing pr-road ,height))
            (pr-faces (road-earthwork pr-road ,xz ,height)))
       (if pr-in-portal
           (vec4 1.0 1.0 1.0 0.0)
           (vec4 (swizzle pr-faces :xy) (road-margins pr-road ,xz))))))

;;; Follow the same wheel line in the material cache, the near survey,
;;; and the deposits between the tread blocks. The two sides of a
;;; rally car keep their spacing, even when it slides on the bank.
(define-shader-function track-axis (along half-width)
  (let* ((drift (wheel-drift along)))
    (if (> half-width 2.01)
        (+ (* 1.15 drift) (* 0.21 (sin (* along 0.047))))
        (+ (* 0.60 drift) (* 0.045 (sin (* along 0.79)))))))

(define-shader-function wheel-line (along across half-width print-style)
  (let* ((off (- across (track-axis along half-width))))
    (if (> print-style 1.5) (- (abs off) 0.80)
        (if (> half-width 2.01) (- off 1.10) off))))

;;; A pair of 4.2 m turns tangent to the drive and the passing track.
;;; Each axle follows an inner and an outer arc 1.6 m apart. Measure
;;; the outer wheel on the opposite lock too, across the centre line.
;;; Return the spread of disturbed ground, rolling pressure and lip.
(define-shader-function drive-sweep (gate)
  (only-where (< (dot gate gate) 56.0) (vec3 0.0 0.0 0.0)
    (let* ((x (abs (swizzle gate :x)))
           (z (swizzle gate :y))
           (p (max 0.0 (- 4.2 x)))
           (q (max 0.0 (- 4.2 z)))
           (near (- (sqrt (+ (* p p) (* q q))) 4.2))
           (far (- (sqrt (+ (* (+ 4.2 x) (+ 4.2 x)) (* q q))) 4.2))
           (rut (min (abs (- (abs near) 0.80)) (abs (- far 0.80))))
           (tyre (- 1.0 (smoothstep 0.064 0.55 rut)))
           (edge (smoothstep 1.38 1.96 (abs near)))
           (wide (* (smoothstep -1.32 0.78 z)
                    (- 1.0 (smoothstep 2.85 4.92 x))
                    (- 1.0 (smoothstep 2.85 5.2 z)))))
      (vec3 (* wide (- 1.0 edge)) tyre edge))))

;;; The mixed till and loose stone occupy the same curved throat as
;;; the missing shoots. Leave the bitumen and its stone course intact.
(define-shader-function turn-in-soil (base fan road micro fleck)
  (let* ((reach (swizzle fan :x))
         (edge (- (abs (road-point-across road))
                  (road-point-half-width road))))
    (only-where (and (> reach 0.001) (> (road-point-found road) 0.5)) base
      (let* ((keep (max (bed-narrow (road-point-half-width road))
                        (road-point-footpath road)))
             (sealed (road-point-paved road))
             (stone (mix (smoothstep -1.05 0.42 edge)
                         (smoothstep 0.05 0.61 edge) sealed))
             (bare (mix stone 1.0 keep))
             (wear (swizzle fan :y))
             (grit (smoothstep 0.49 0.78 (swizzle micro :w)))
             (till (mix (vec3 0.465 0.396 0.318) (vec3 0.597 0.523 0.44) wear))
             (stones (mix till (vec3 0.60 0.553 0.49) (* grit 0.30)))
             (light (+ 1.0 (* 0.25 (- (swizzle micro :x) 0.5))
                           (* 0.22 (- fleck 0.5))))
             (spread (clamp (+ reach (* 0.61 (- fleck 0.5)
                                         reach (- 1.0 reach))) 0.0 1.0)))
        (mix base (* stones light) (* bare spread))))))

;;; Between the wheel paths of a domestic drive the sod survives.
;;; The shoots and the two wheels wander together. Return turf cover,
;;; the thickness of the root mat and its transverse grade. Close the
;;; layer with a horizontal tangent before the nearest tyre.
(define-shader-function cart-sod (on ac half print-style)
  (only-where (and (> print-style 1.5) (> half 1.38)
                   (< half 2.01) (< (abs ac) 0.72))
      (vec3 0.0 0.0 0.0)
    (let* ((off (- ac (track-axis on half)))
           ;; Where a wheel cuts across the centre it breaks the sod.
           ;; Gravel takes the gaps. A little soil builds up at each
           ;; surviving root ball. Width comes back more slowly.
           (pass (value-noise (vec2 (* 0.47 on) 7.3)))
           (clumps (value-noise (vec2 (* 2.26 on) 5.1)))
           (growth (* (smoothstep 2.45 5.85 on)
                      (smoothstep 0.21 0.67 (+ (* 0.64 pass) (* 0.46 clumps)))))
           (width (+ 0.245 (* 0.21 pass) (* 0.12 clumps)))
           (u (/ off width))
           (h (max 0.0 (- 1.0 (* u u))))
           (layer (* growth (+ 0.011 (* 0.013 clumps)))))
      (vec3 (* h h growth) (* layer h h) (* -4.0 layer (/ u width) h)))))

;;; Humus on the broken face of the sod, fines on the compressed bed,
;;; angular stones pushed out of it. Let tongues of turf enter from
;;; the same side as the roots. Keep a hard boundary up to one pixel.
(define-shader-function footpath-albedo (ground xz across along half-width
                                        print-style passage
                                        micro meso edge-width)
  (let* ((fleck (- (swizzle meso :x) 0.5))
         (grain (- (swizzle micro :x) 0.5))
         (wear (swizzle passage :x))
         (care (swizzle passage :y))
         (margin (path-margin xz across along half-width passage))
         (rag (+ (* 0.13 grain) (* 0.058 (- (swizzle micro :w) 0.48))))
         (face (+ margin rag))
         (half (min half-width 1.5))
         (rim (smoothstep (* -0.55 half) 0.02 face))
         (line (wheel-line along across half-width print-style))
         (rut (abs (+ line (* 0.13 fleck) (* 0.087 grain))))
         (press (- 1.0 (smoothstep 0.05 (min 0.84 (* 0.90 half)) rut)))
         (kept (* press (+ 0.5 (* 0.5 wear))))
         (till (mix (vec3 0.428 0.361 0.286) (vec3 0.562 0.481 0.38) kept))
         (till (if (> print-style 1.5)
                   (mix till (vec3 0.632 0.547 0.436) (* 0.59 press)) till))
         (clay (mix till (* (vec3 0.94 0.74 0.54) till)
                    (step 2.01 half-width)))
         (soil (mix clay (vec3 0.312 0.239 0.169) (* 0.64 rim)))
         (loose (max (* 0.89 rim) (* 0.60 (- 1.0 press))))
         (stone (* (smoothstep 0.51 0.77 (swizzle micro :w))
                   (+ 0.025 (* 0.24 loose))))
         (dust (* (mix soil (vec3 0.556 0.519 0.465) stone)
                  (+ 1.0 (* (mix 0.36 0.19 kept) grain) (* 0.18 fleck))))
         ;; Old marks broaden into a polished line at a distance.
         (scuff (* (line-cover rut 0.078 (max 0.026 edge-width))
                   (smoothstep 0.18 0.61 (+ wear (* 0.75 fleck)))))
         (pair (> print-style 1.5))
         (earth (* dust (- 1.0 (* (if pair 0.051 0.088) scuff))))
         ;; Grass returns along a cart track's crown and through
         ;; neglected tread. Where there is traffic it dies back.
         (strip (cart-sod along across half-width print-style))
         (crown (* 0.52 (swizzle strip :x)))
         (keep (max (* 0.30 wear) care))
         (roots (* (- 1.0 (smoothstep 0.16 0.59 keep))
                   (smoothstep 0.15 0.57 (+ (* 0.24 loose) grain fleck))
                   (- 1.0 (* 0.86 press))))
         (cover (line-cover (max 0.0 (+ half-width face)) half-width
                            (max 0.014 edge-width))))
    (mix ground earth (* cover (- 1.0 (max crown roots))))))

;;; The direction's length carries the coastal/coherence mask, not a unit
;;; vector across a headland's conflicting arrivals. This shapes materials
;;; only: the shared CPU/GPU Gerstner surface remains the physical water.
;;; One texel spans 156 m in an 80 km world. With eight fractional
;;; filter bits a breaker would step 61 cm at a time. Interpolate the
;;; arrival times in float before evaluating the wave phase. Keep the
;;; same periodic node centres for the wash on land and the wet side.
(define-shader-abstraction shore-field (xz)
  `(only-where (> (swizzle size :z) 0.0) (vec4 0.0 0.0 0.0 0.0)
     (let* ((surf-size (swizzle size :zw))
            (pitch (vec2 (swizzle scale :x) (swizzle scale :z)))
            (grid (* ,xz (/ surf-size (* (swizzle size :xy) pitch))))
            (lo (floor grid))
            (f (fract grid))
            (a (uvec2 (wrap lo surf-size)))
            (b (uvec2 (wrap (+ lo (vec2 1.0 1.0)) surf-size)))
            (ab (uvec2 (swizzle b :x) (swizzle a :y)))
            (ba (uvec2 (swizzle a :x) (swizzle b :y))))
       (mix (mix (texel-load shore-surf a) (texel-load shore-surf ab)
                 (swizzle f :x))
            (mix (texel-load shore-surf ba) (texel-load shore-surf b)
                 (swizzle f :x))
            (swizzle f :y)))))

;;; Wrap the address through the middle of its cell. An approximate
;;; reciprocal can put the last edge of a 15385-cell grid just short
;;; of one turn, changing the hash on the two sides of the seam.
(define-shader-function shoal-cell (address count)
  (- address (* count (floor (/ (+ address (vec2 0.5 0.5)) count)))))

;;; Small shoals between the travel-time samples. Close both
;;; lattices over the map, including the last pair of columns.
(define-shader-function shoal-delay (xz period step lane)
  (let* ((count (max (vec2 1.0 1.0) (floor (+ (/ period step)
                                              (vec2 0.5 0.5)))))
         (p (* xz (/ count period)))
         (f (fract p))
         (u (* f f (- (vec2 3.0 3.0) (* 2.0 f))))
         (i (shoal-cell (floor p) count))
         (j (shoal-cell (+ i (vec2 1.0 1.0)) count))
         (a (plant-hash (cell-identity i) lane))
         (b (plant-hash (cell-identity (vec2 (swizzle j :x) (swizzle i :y)))
                        lane))
         (c (plant-hash (cell-identity (vec2 (swizzle i :x) (swizzle j :y)))
                        lane))
         (d (plant-hash (cell-identity j) lane)))
    (- (mix (mix a b (swizzle u :x)) (mix c d (swizzle u :x))
            (swizzle u :y)) 0.5)))

;;; The slow part of a front should stay behind its neighbours
;;; on both sides of the waterline. The signed travel field still
;;; governs the period and direction of the incoming waves.
(define-shader-abstraction shore-time (xz coast mask)
  `(+ (swizzle ,coast :x)
      (only-where (> ,mask 0.001) 0.0
        (let* ((period (* (swizzle size :xy) (swizzle scale :xz))))
          (* (smoothstep 0.0 0.27 ,mask)
             (+ (* 1.37 (shoal-delay ,xz period 18.0 (uint 109)))
                (* 0.38 (shoal-delay ,xz period 5.2 (uint 110)))))))))

;;; Positive travel time offshore, negative on land: time + travel sends
;;; the fronts toward the shore, slowing with sqrt(g * depth). The second
;;; lane is the film left just after a crest, drying during the trough.
(define-shader-function shore-cycle (travel time)
  (let* ((phase (* 1.208305 (+ time travel))))
    (vec2 (cos phase) (smoothstep -0.65 0.35 (cos (- phase 0.65))))))

;;; -- ground material cache --------------------------------------------------
;;;
;;; Static ground and road material properties (biomes, geology, roads,
;;; earthwork, asphalt, macro normals, snow coverage, wet darkening, puddle
;;; potential, grain strength and ash/stone coverage) are baked into a
;;; four-attachment 1024x3072 atlas:
;;;
;;;   Eight 512x512 rings, four above and four below the world tile,
;;;   ordered by texel pitch in MaterialCache. Each holds 510x510 toroidal
;;;   texels plus a 1-texel wrap border on all four sides so hardware
;;;   bilinear filtering wraps cleanly with zero bleed.
;;;   The world tile: one 1024x1024 periodic tile (y 1024..2048), holding
;;;   1022x1022 texels plus a 1-texel wrap border.
;;;
;;; Both terrain and road-ribbon fragments read the same cached dry surface,
;;; add fine micro-detail slope at the live camera pixel's footprint, and then
;;; apply rain, coastal swash, vehicle snow tracks, shadows, lighting, and haze.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *ground-cache*
    '((level0 :vec4)               ; eye in tile texels, texels/m, slot
      (level1 :vec4)
      (level2 :vec4)
      (level3 :vec4)
      (level4 :vec4)
      (level5 :vec4)
      (level6 :vec4)
      (level7 :vec4))))

(define-shader-function encode-signed-byte (v)
  (/ (+ 128.0 (* 127.0 (clamp v -1.0 1.0))) 255.0))

(define-shader-function decode-signed-byte (m)
  (/ (- (* 255.0 m) 128.0) 127.0))

(define-shader-function encode-slope (s)
  (vec2 (encode-signed-byte (/ (swizzle s :x) (+ 0.25 (abs (swizzle s :x)))))
        (encode-signed-byte (/ (swizzle s :y) (+ 0.25 (abs (swizzle s :y)))))))

(define-shader-function decode-slope (m)
  (let* ((e (clamp (vec2 (decode-signed-byte (swizzle m :x))
                         (decode-signed-byte (swizzle m :y)))
                   (vec2 -0.9999 -0.9999) (vec2 0.9999 0.9999))))
    (* 0.25 (/ e (- (vec2 1.0 1.0) (abs e))))))

;;; Match MaterialCache's four rows of rings and two rows of world tile.
(define-shader-abstraction cache-atlas-size ()
  '(vec2 1024.0 3072.0))

(define-shader-function cache-world-uv (xz period)
  (let* ((ring (* (fract (/ xz period)) 1022.0)))
    (/ (+ (vec2 0.0 1024.0) ring (vec2 1.0 1.0)) (cache-atlas-size))))

(define-shader-function wet-surface-darkening (rough compaction)
  (mix (mix 0.25 0.55 (smoothstep 0.92 0.60 rough))
       0.4 (smoothstep 0.0 0.63 compaction)))

(define-shader-struct dry-ground
  (path-ground :vec3)
  (base-rough :float)
  (dry-slope :vec2)
  (powder :vec2)
  (normal :vec3)
  (compaction :float)
  (puddle-pot :float)
  (limestone :float)
  (grain-strength :float)
  (substrate :float)
  (closure :float)
  (canopy-density :float)
  (canopy-warmth :float))

;;; The four finest rings can hold the wearing course and also feed
;;; reflected light. Leave the tint of wider samples at the earthwork.
;;; The screen shader will lay down the road at the camera's resolution.
(define-shader-function defer-road-colour (texel)
  (> texel 0.35))

;;; Evaluate the complete static ground and road surface at WORLD-XZ / FIELD-UV
;;; over FOOTPRINT metres.  When SNAP-HEIGHT is true (the world-space bake
;;; pass), WORLD-Y is sampled from the height field and lifted onto crowned
;;; built roads so earthwork batters and strata match the live terrain.
(define-shader-abstraction eval-dry-ground (world-xz world-y field-uv footprint
                                            road-reach-expr snap-height)
  `(let* ((extent (swizzle size :xy))
          (road-reach ,road-reach-expr)
          (road-found (road-search road-segments road-index ,world-xz
                                   (>= road-reach 0.0) :paint))
          (road (road-point road-segments road-index ,world-xz road-found))
          (seg-shape (vec4 (road-point-half-width road)
                           (road-point-shoulder road)
                           (swizzle road-shape :z)
                           (swizzle road-shape :w)))
          (road-across (road-point-across road))
          (road-built (* (road-point-found road)
                         (- 1.0 (road-point-footpath road))))
          (apron (road-apron ,world-xz road-found road
                              (road-section road seg-shape) t))
          (junction (graded-apron-section apron))
          (top-width (+ (swizzle seg-shape :x) (graded-apron-flare apron)))
          (retained (- 1.0 (swizzle junction :w)))
          ;; Finish the asphalt before opening the field layers. Its
          ;; crack and pothole gradients need room of their own.
          (asphalt-here
            (asphalt-where (> (* (road-point-paved road) road-built) 0.0)
                           (road-point-along road) road-across
                           top-width (road-point-along road)
                           ,footprint retained))
          (paved-tread (* (road-point-paved road) road-built
                          (road-hold road-built 0.0 road-across seg-shape)))
          (look (asphalt-look asphalt-here))
          (road-tread (+ (swizzle seg-shape :x) (swizzle seg-shape :y)))
          ;; Formation clears vegetation at least 0.75 cells either
          ;; side. On coarse fields that is a corridor tens of metres
          ;; wide. It cannot describe bare soil. Use the actual roads
          ;; and paths there, keeping finer independent trail detail.
          (corridor (* (step 0.5 (swizzle roads :w))
                       (smoothstep 4.0 8.0 (swizzle scale :x))))
          (road-owns (max corridor
                       (* (road-point-found road)
                          (- 1.0 (smoothstep (+ road-tread 3.0)
                                             (+ road-tread 6.0)
                                             (abs road-across))))))
          (road-slope (swizzle junction :yz))
          (road-normal (normalize (vec3 (* -1.0 (swizzle road-slope :x)) 1.0
                                        (* -1.0 (swizzle road-slope :y)))))
          (road-flat (* road-reach
                        (road-hold road-built 0.0 road-across seg-shape)))
          (eval-y ,(if snap-height
                       `(mix ,world-y
                             (+ (swizzle junction :x)
                                (road-tread-height (road-point-centre road)
                                                   road-across seg-shape))
                             road-flat)
                       world-y))
          (eval-world (vec3 (swizzle ,world-xz :x) eval-y
                            (swizzle ,world-xz :y)))
          (field-at (+ ,field-uv (/ (vec2 0.5 0.5) extent)))
          ;; Lit and classified from the full-resolution normal, never the
          ;; lattice's, which changes with the level of detail; over a
          ;; road's tread, the road's own.
          (field-normal
            (if ,(if snap-height '(> (swizzle window :z) 0.0)
                     '(> (swizzle fine-window :w) 0.0))
                (ground-normal-at heights fine-heights normals
                                  linear-repeat (* ,field-uv extent) extent)
                (normalize
                 (unpack-normal
                  (swizzle (sample normals linear-repeat field-at) :xy)))))
          (bench (* (road-point-bench road)
                    (- 1.0 (smoothstep (swizzle seg-shape :x) road-tread
                                       (abs road-across)))))
          (normal (normalize (mix field-normal road-normal (max road-flat bench))))
          (have-fields (swizzle fields :x))
          (land (mix (vec4 0.5 0.0 0.0 0.0)
                     (sample landscape linear-repeat field-at) have-fields))
          (floor-sheet (mix (vec4 1.0 (swizzle normal :y) 0.0 0.0)
                            (sample ground linear-repeat field-at)
                            have-fields))
          (rim (local-shore (swizzle floor-sheet :x) (* ,field-uv extent)
                            eval-y field-normal extent))
          (floor-fields (vec4 rim (swizzle floor-sheet :y)
                              (* (swizzle floor-sheet :z) (- 1.0 road-owns))
                              (swizzle floor-sheet :w)))
          (plants-here (* (sample plants linear-repeat field-at) have-fields))
          (more-here (* (sample more-plants linear-repeat field-at)
                        have-fields))
          (scars-here (* (sample scars linear-repeat field-at) have-fields))
          (bedrock-here (* (sample bedrock linear-repeat field-at) have-fields))
          ;; Beside a road, its mown verge: the field layer and fireweed give
          ;; way to cropped turf.
          (mown
            (only-where (> road-built 0.0) 0.0
              (swizzle (road-margins road ,world-xz) :y)))
          (plants-here (* plants-here (- 1.0 mown)))
          (more-here (vec4 (* (swizzle more-here :xyz) (- 1.0 mown))
                           (swizzle more-here :w)))
          (scars-here (vec4 (* (swizzle scars-here :x) (- 1.0 mown))
                            (max (swizzle scars-here :y) (* 0.8 mown))
                            (swizzle scars-here :zw)))
          (above-sea (- eval-y (swizzle relief :x)))
          (rise (/ above-sea (max (swizzle relief :y) 1.0)))
          ;; The live shader packs fallen leaves into the unused
          ;; height lane so slot 2 remains the fine height atlas.
          (canopy-raw (* (sample-level closure linear-repeat
                                       (* ,world-xz (swizzle fields :zw)) 0.0)
                         (swizzle fields :y)))
          (stand ,(if snap-height
                      `(read-stand closure litter linear-repeat ,world-xz
                                   (swizzle fields :y) (swizzle fields :zw)
                                   (swizzle land :w))
                      '(mix (vec2 (swizzle land :w) 0.0)
                            (swizzle canopy-raw :xy) (swizzle fields :y))))
          (metres (* (swizzle scale :x) (swizzle extent :x)))
          (micro (read-detail detail linear-repeat ,field-uv *detail-micro*
                              metres ,footprint))
          (meso (read-detail detail linear-repeat ,field-uv *detail-meso*
                             metres ,footprint))
          (macro (read-detail detail linear-repeat ,field-uv *detail-macro*
                              metres ,footprint))
          (region (read-detail detail linear-repeat ,field-uv *detail-region*
                               metres ,footprint))
          (surface (ground-surface (swizzle ambient :w) eval-world normal
                                   land floor-fields rise
                                   above-sea stand plants-here more-here
                                   scars-here bedrock-here micro meso macro
                                   region))
          ;; An edge as sharp as a pixel's width on the ground allows.
          (road-edge (max (* 0.75 ,footprint) 0.04))
          ;; Carry the substrate through each conditional layer. The
          ;; zero-trip fold evaluates it once before the branch, even
          ;; on backends that inline a value into both arms of an if.
          (worked-ground
            (counted-fold (once (if (> road-built 0.0) (uint 1) (uint 0))
                                bed (ground-surface-albedo surface))
              (earthwork-albedo bed
                                (road-earthwork road ,world-xz eval-y)
                                micro meso)))
          (defer ,(if snap-height `(defer-road-colour ,footprint) nil))
          ;; One reading of the worn bed serves its colour, its shape and
          ;; its puddles.
          (bed-near (and (> road-built 0.0) (< (road-point-paved road) 1.0)
                         (< (abs road-across) (+ road-tread 1.0))))
          (worn (roadbed-where bed-near
                  (road-point-along road) road-across (swizzle seg-shape :x)
                  (swizzle seg-shape :y) (road-point-ground road)
                  (road-point-cover road)))
          (road-ground
            (counted-fold (once (if (and (> road-built 0.0) (not defer))
                                    (uint 1) (uint 0))
                                bank worked-ground)
              (let* ((run (road-run road-index (swizzle road-found :w)))
                     (along (road-point-along road))
                     (paved (road-point-paved road))
                     (track (bed-narrow (road-point-half-width road)))
                     (half-width (swizzle seg-shape :x))
                     (corner (gravel-end-cover
                               along road-across half-width run paved track
                               (swizzle micro :x) (swizzle meso :x)))
                     (cover (only-where (and (< corner 1.0)
                                             (< (abs road-across) road-tread))
                                1.0
                                (if (gravel-meets-track ,world-xz road run)
                                    corner 1.0)))
                     (base (junction-mouth ,world-xz road (swizzle junction :w)
                                           bank micro (swizzle meso :x)))
                     (lane (road-albedo
                             base road-across along top-width
                             (swizzle seg-shape :y) paved worn look
                             (asphalt-work asphalt-here) micro meso road-edge
                             run (vec2 road-edge road-edge) retained)))
                (mix bank lane cover))))
          (path-ground
            (counted-fold (once (if (and (not defer)
                                         (> (road-point-found road) 0.0)
                                         (> (road-point-footpath road) 0.0))
                                    (uint 1) (uint 0))
                                soil road-ground)
              (footpath-albedo soil ,world-xz road-across
                               (road-point-along road) (swizzle seg-shape :x)
                               (road-point-print-style road)
                               (road-point-passage road)
                               micro meso road-edge)))
          ;; Keep the whole soil column outside the branch. Both
          ;; close and deferred draws share that evaluation.
          (turn-in (only-where (not defer) (vec3 0.0 0.0 0.0)
                     (drive-sweep (swizzle road-found :yz))))
          (path-ground (turn-in-soil path-ground turn-in road micro
                                     (swizzle meso :x)))
          ;; Where the bed is bare rock, it is the rock around it and
          ;; keeps its lichen, cracks and grain.
          (bedded (- 1.0 (* 0.92 (roadbed-slab worn))))
          (road-flat (* road-flat bedded))
          (tread-share (road-hold road-built 0.0 road-across seg-shape))
          (powder (* (- 1.0 road-flat) (ground-surface-powder surface)))
          ;; Carry the compacted surface through the cache into live detail.
          ;; Gravel admits some loose grit, asphalt only its own aggregate.
          (walk (* (road-point-found road) (road-point-footpath road)
                   (- 1.0 (road-point-bench road))
                   (- 1.0 (smoothstep (swizzle seg-shape :x)
                                      (+ road-tread 0.13) (abs road-across)))))
          (compaction (+ (* 0.34 walk) (* 0.52 bench (- 1.0 road-built)) (* road-built
                         (- 1.0 (smoothstep (swizzle seg-shape :x)
                                            (+ (swizzle seg-shape :x)
                                               (swizzle seg-shape :y) 0.02)
                                            (abs road-across)))
                         (mix 0.63 0.98 (road-point-paved road)))))
          ;; Shallow rain & damp-earth puddles only pool where ground is truly
          ;; horizontal — water obeys gravity and never clings to sloped banks.
          (level-ground (smoothstep 0.978 0.996 (swizzle normal :y)))
          (trail-hollow (* (max (smoothstep 0.72 0.92 (swizzle floor-fields :z))
                                (* (smoothstep 0.35 0.72 (swizzle land :x))
                                   (- 1.0 (smoothstep 0.4 3.5
                                                      (shore-metres
                                                        (swizzle floor-fields
                                                                 :x))))))
                           level-ground
                           (smoothstep 0.66 0.86 (+ (* 0.65 (swizzle meso :x))
                                                    (* 0.35 (swizzle macro :x))))))
          (puddle-pot (* 0.96 level-ground
                         (max (* paved-tread (smoothstep 0.3 0.7 (swizzle look :w)))
                              (* 0.65 trail-hollow))))
          ;; Fine aggregate on the wheel paths follows the rutted road.
          (gravel-share (* tread-share (- 1.0 (road-point-paved road))))
          (bed-grade
            (only-where (> gravel-share 0.0) (vec2 0.0 0.0)
              (roadbed-grade (roadbed-height worn)
                             (road-point-along road) road-across
                             (swizzle seg-shape :x) (swizzle seg-shape :y)
                             (road-point-ground road) (road-point-cover road)
                             (* 0.5 ,footprint))))
          (rut (roadbed-rut worn))
          (sod (* gravel-share (roadbed-sod worn)))
          (compaction (* compaction (- 1.0 sod) bedded))
          (puddle-pot
            (only-where (> gravel-share 0.0) puddle-pot
              (max puddle-pot
                   (* gravel-share (smoothstep 0.985 0.997 (swizzle normal :y))
                      (roadbed-basin (road-point-along road) road-across
                                     worn)))))
          (loose-stone (* gravel-share (roadbed-loose worn) (- 1.0 sod)))
          (grain-strength (mix (* 0.55 (ground-surface-relief surface)
                                  (- 1.0 (* 0.6 road-flat)))
                               (* 0.024 (asphalt-grit asphalt-here))
                               paved-tread))
          (road-dir (road-point-dir road))
          (road-left (vec2 (* -1.0 (swizzle road-dir :y)) (swizzle road-dir :x)))
          (grade (* (- 1.0 (swizzle junction :w))
                    (swizzle (paved-profile (road-point-along road)
                               road-across (swizzle seg-shape :x)
                               (swizzle seg-shape :y)) :y)
                    (- (* 2.0 (step 0.0 road-across)) 1.0)))
          (asphalt-base-slope (+ (* (swizzle (asphalt-slope asphalt-here) :x)
                                    road-dir)
                                 (* (+ grade (swizzle (asphalt-slope
                                                       asphalt-here) :y))
                                    road-left)))
          ;; Bake 3D cobble/scree shoulder normals strictly where pebble/cobble
          ;; beds actually lie (never on solid granite, alvar, or turf).
          (cobble-w (* (max (* (ground-surface-cobble-mask surface) (- 1.0 road-flat))
                            (* 0.65 loose-stone))
                       (- 1.0 (smoothstep 0.03 0.18 ,footprint))))
          (cobble-slope
            (only-where (> cobble-w 0.01) (vec2 0.0 0.0)
              (let* ((ds (detail-world-scale metres))
                     (uv0 (* (turn-uv ,field-uv 1851.0 0.0) ds))
                     (lod (* 1.442695
                             (log (max 1.0 (/ (* ,footprint (* 1851.0 512.0) ds)
                                              metres)))))
                     (du (* 0.016 (/ (* 1851.0 ds) (max metres 1.0))))
                     (sf0 (stone-face (swizzle micro :w)))
                     (sfx (stone-face
                            (swizzle (read-grain detail linear-repeat
                                                 (+ uv0 (vec2 du 0.0)) lod)
                                     :w)))
                     (sfz (stone-face
                            (swizzle (read-grain detail linear-repeat
                                                 (+ uv0 (vec2 0.0 du)) lod)
                                     :w))))
                (* (vec2 (- sfx sf0) (- sfz sf0)) 0.68 cobble-w))))
          (meso-slope (+ (* 0.95 (detail-slope meso *detail-meso*)
                            (ground-surface-relief surface)
                            (- 1.0 (* 0.6 road-flat)))
                         (* (ground-surface-extra-slope surface)
                            (- 1.0 road-flat))
                         cobble-slope))
          (gravel-slope (+ (* (swizzle bed-grade :x) road-dir)
                           (* (swizzle bed-grade :y) road-left)))
          (dry-slope (mix (+ meso-slope
                             (* gravel-share gravel-slope
                                (- 1.0 (swizzle junction :w))))
                          asphalt-base-slope paved-tread))
          (buff (* (graded-apron-polish apron) (swizzle look :x)
                   (+ 0.48 (* 0.69 (swizzle micro :x)))))
          ;; The floor of a wet rut is pressed smooth and shines.
          (road-rough (mix (mix 0.94
                                (- 0.78 (* 0.34 (smoothstep 0.35 0.90
                                                  (roadbed-damp worn))))
                                rut)
                           (- (asphalt-rough asphalt-here) (* 0.17 buff))
                           (road-point-paved road)))
          (base-rough (mix (mix (ground-surface-rough surface) 0.79
                                (* bench bedded))
                           road-rough (* tread-share bedded))))
     (make-dry-ground
      :path-ground path-ground
      :base-rough base-rough
      :dry-slope dry-slope
      :powder powder
      :normal normal
      :compaction compaction
      :puddle-pot puddle-pot
      :limestone (* (swizzle more-here :w)
                    (- 1.0 (smoothstep 0.83 0.94 (swizzle normal :y))))
      :grain-strength grain-strength
      :substrate (* (ground-surface-substrate surface) (- 1.0 road-flat))
      :closure (swizzle stand :x)
      :canopy-density (swizzle canopy-raw :z)
      :canopy-warmth (swizzle canopy-raw :w))))

;;; -- live 3D triplanar cliff rock & close-up micro-relief ------------------

(define-shader-struct rock-detail
  (dn :vec3)                       ; 3D world-space outward normal tilt
  (tone :float)                    ; mineral / strata brightness, 0..1
  (ao :float)                      ; couloir / overhang / fracture AO, 0..1
  (ledge :float))                  ; upward shelf & gully snow-catch, 0..1

;;; Smooth C-infinity ridged noise (1 - sqrt((2n - 1)^2 + eps)) and its exact
;;; analytic gradient from a VALUE-NOISE-GRADIENT triple (n, dn/du, dn/dv).
(define-shader-function smooth-ridge (g)
  (let* ((d (- (* 2.0 (swizzle g :x)) 1.0))
         (r (sqrt (+ (* d d) 0.035)))
         (k (/ (* -2.0 d) r)))
    (vec3 (- 1.0 r) (* k (swizzle g :y)) (* k (swizzle g :z)))))

;;; Evaluate five footprint-filtered geological rock octaves on one vertical
;;; wall plane (U horizontal metres, Y elevation metres): massif buttress
;;; spurs and glacial couloirs (~115 m, readable from 2..8 km), alpine crags
;;; (~40 m), folded stratified rock ledges (~10x4.5 m), blocky vertical
;;; cleavage joints (~2.5 m), and close crystalline facets (~0.45 m).
;;; Returns (dh/du, dh/dy, mineral tone, crevice AO).
(define-shader-function wall-rock-plane (u y footprint)
  (let* ((fm (- 1.0 (smoothstep 48.0 175.0 footprint)))
         (gm (value-noise-gradient (vec2 (* u 0.0085) (* y 0.017))))
         (rm (smooth-ridge gm))
         (f0 (- 1.0 (smoothstep 22.0 78.0 footprint)))
         (g0 (value-noise-gradient
               (vec2 (+ (* u 0.025) (* 0.55 (swizzle gm :x)))
                     (+ (* y 0.040) 4.1))))
         (r0 (smooth-ridge g0))
         (y-bed (+ y (* u 0.11)
                   (* 15.0 (- (swizzle gm :x) 0.5))
                   (* 8.5 (- (swizzle g0 :x) 0.5))))
         (f1 (- 1.0 (smoothstep 4.0 22.0 footprint)))
         (g1 (only-where (> f1 0.01) (vec3 0.5 0.0 0.0)
               (value-noise-gradient (vec2 (* u 0.095) (* y-bed 0.20)))))
         (r1 (smooth-ridge g1))
         (bed-ph (+ (* y-bed 0.36) (* 3.8 (swizzle g1 :x))))
         (bed-sin (sin bed-ph))
         (bed-cos (cos bed-ph))
         (dbed-dph (+ bed-cos (* 0.55 (cos (* 2.0 bed-ph)))))
         (f2 (- 1.0 (smoothstep 0.55 3.4 footprint)))
         (g2 (only-where (> f2 0.01) (vec3 0.5 0.0 0.0)
               (value-noise-gradient
                 (vec2 (+ (* u 0.38) (* 0.70 (swizzle g1 :x)))
                       (+ (* y-bed 0.56) 11.3)))))
         (r2 (smooth-ridge g2))
         (f3 (- 1.0 (smoothstep 0.08 0.55 footprint)))
         (g3 (only-where (> f3 0.01) (vec3 0.5 0.0 0.0)
               (value-noise-gradient (vec2 (* u 2.1) (* y-bed 2.6)))))
         (r3 (smooth-ridge g3))
         (dh-u (+ (* (swizzle rm :y) 0.38 fm)
                  (* (swizzle r0 :y) 0.42 f0)
                  (* (swizzle r1 :y) 0.32 f1)
                  (* dbed-dph (+ 0.02 (* (swizzle g1 :y) 0.06)) f1)
                  (* (swizzle r2 :y) 0.30 f2)
                  (* (swizzle r3 :y) 0.22 f3)))
         (dh-y (+ (* (swizzle rm :z) 0.34 fm)
                  (* (swizzle r0 :z) 0.44 f0)
                  (* (swizzle r1 :z) 0.36 f1)
                  (* dbed-dph 0.14 f1)
                  (* (swizzle r2 :z) 0.26 f2)
                  (* (swizzle r3 :z) 0.22 f3)))
         (tone (clamp (+ 0.50
                         (* 0.28 (- (swizzle gm :x) 0.5) fm)
                         (* 0.28 (- (swizzle g0 :x) 0.5) f0)
                         (* 0.26 (- (swizzle g1 :x) 0.5) f1)
                         (* 0.11 bed-sin f1)
                         (* 0.16 (- (swizzle g2 :x) 0.5) f2)
                         (* 0.14 (- (swizzle g3 :x) 0.5) f3))
                      0.0 1.0))
         (cleftm (mix 1.0 (smoothstep 0.04 0.58 (swizzle rm :x)) fm))
         (cleft0 (mix 1.0 (smoothstep 0.05 0.55 (swizzle r0 :x)) f0))
         (cleft1 (mix 1.0 (smoothstep 0.05 0.48 (swizzle r1 :x)) f1))
         (cleft2 (mix 1.0 (smoothstep 0.04 0.38 (swizzle r2 :x)) f2))
         (under (mix 1.0 (- 1.0 (* 0.30 (smoothstep 0.1 1.1 dbed-dph))) f1))
         (ao (clamp (* (mix 0.56 1.0 cleftm)
                       (mix 0.54 1.0 cleft0)
                       (mix 0.64 1.0 cleft1)
                       (mix 0.56 1.0 cleft2)
                       under)
                    0.28 1.0)))
    (vec4 dh-u dh-y tone ao)))

;;; True two-plane vertical triplanar rock detail (X-facing and Z-facing wall
;;; planes) producing an exact world-space outward normal delta, mineral tone,
;;; crevice AO, and shelf snow-catch mask with zero planar XZ stretching.
(define-shader-function triplanar-rock-detail (world normal footprint)
  (let* ((nx (swizzle normal :x))
         (nz (swizzle normal :z))
         (wx (* nx nx))
         (wz (* nz nz))
         (wsum (max (+ wx wz) 0.0001))
         (bx (/ wx wsum))
         (bz (/ wz wsum))
         (px (only-where (> bx 0.02) (vec4 0.0 0.0 0.5 1.0)
               (wall-rock-plane (swizzle world :z) (swizzle world :y)
                                footprint)))
         (pz (only-where (> bz 0.02) (vec4 0.0 0.0 0.5 1.0)
               (wall-rock-plane (+ (swizzle world :x) 17.3)
                                (+ (swizzle world :y) 3.7) footprint)))
         (dn (vec3 (* -1.0 bz (swizzle pz :x))
                   (* -1.0 (+ (* bx (swizzle px :y)) (* bz (swizzle pz :y))))
                   (* -1.0 bx (swizzle px :x))))
         (tone (+ (* bx (swizzle px :z)) (* bz (swizzle pz :z))))
         (ao (+ (* bx (swizzle px :w)) (* bz (swizzle pz :w))))
         (ledge (clamp (+ (* 0.56 (smoothstep -0.14 0.44 (swizzle dn :y)))
                          (* 0.44 (smoothstep 0.84 0.40 ao)))
                       0.0 1.0)))
    (make-rock-detail :dn dn :tone tone :ao ao :ledge ledge)))

;;; Shelves trap the powder that the adjacent buttresses shed.
;;; At normal.y >= 0.95 the slope term is zero at every altitude.
(define-shader-function ledge-snow (snow-raw rise-here normal rock-hit)
  (only-where (< (swizzle normal :y) 0.95) snow-raw
    (let* ((climate (smoothstep 0.65 0.80 rise-here))
           (zone (* (max (smoothstep 0.02 0.15 snow-raw) climate)
                    (smoothstep 0.95 0.72 (swizzle normal :y))))
           (shift (* (- (rock-detail-ledge rock-hit) 0.48) 0.82 zone))
           (cover (smoothstep 0.36 0.64 (+ snow-raw shift))))
      (mix snow-raw cover zone))))

;;; The cliff starts at normal.y = 0.80 and the loss of vegetation
;;; at 0.68. On gentler slopes only a change in snow cover can affect
;;; the surface colour. Use the same rule on both terrain rings.
(define-shader-function ledge-albedo
    (raw-albedo normal rock-hit snow-raw snow-share snow-added)
  (only-where (or (< (swizzle normal :y) 0.80) (/= snow-share snow-raw))
      raw-albedo
    (let* ((cliff-pure (smoothstep 0.68 0.44 (swizzle normal :y)))
           (green-excess (smoothstep 0.02 0.14
                                     (- (swizzle raw-albedo :y)
                                        (* (swizzle raw-albedo :x) 1.06))))
           (luma-raw (+ (* 0.30 (swizzle raw-albedo :x))
                        (* 0.59 (swizzle raw-albedo :y))
                        (* 0.11 (swizzle raw-albedo :z))))
           (clean-albedo (mix raw-albedo
                              (* (vec3 0.92 0.91 0.94)
                                 (clamp (* luma-raw 0.88) 0.24 0.54))
                              (* cliff-pure green-excess)))
           ;; Pure 3D triplanar rock colour anchored to the wall's local
           ;; geological brightness/warmth so limestone stays warm cream and
           ;; basement walls stay cool Nordic granite-gneiss without XZ streaks.
           (warmth-raw (clamp (* (- (swizzle clean-albedo :x)
                                    (swizzle clean-albedo :z)) 3.0)
                              0.0 1.0))
           (luma-band (clamp (/ luma-raw 0.42) 0.72 1.48))
           (tri-rock-hue (mix (mix (vec3 0.26 0.27 0.30) (vec3 0.52 0.50 0.47)
                                   (rock-detail-tone rock-hit))
                              (mix (vec3 0.44 0.41 0.36) (vec3 0.64 0.60 0.53)
                                   (rock-detail-tone rock-hit))
                              (* 0.75 warmth-raw)))
           (tri-rock-srgb (* tri-rock-hue (mix 0.82 1.10 (- luma-band 0.40))))
           (steep-replace (* (smoothstep 0.80 0.48 (swizzle normal :y))
                             (- 1.0 (* 0.85 snow-raw)) 0.98))
           (rock-clean (mix clean-albedo tri-rock-srgb steep-replace))
           ;; Blend ledge-caught alpine snow cleanly over bare cliff rock.
           (snow-tint (mix (vec3 0.89 0.94 1.0) (vec3 0.995 0.998 1.0)
                           (clamp (+ 0.48 (* 0.38
                                             (- (rock-detail-ledge rock-hit)
                                                0.5)))
                                  0.0 1.0)))
           (snow-stripped (max (- snow-raw snow-share) 0.0)))
      (mix (mix rock-clean tri-rock-srgb
                (clamp (* snow-stripped 1.7) 0.0 1.0))
           snow-tint
           (clamp (* snow-added 1.7) 0.0 1.0)))))

;;; Subtle crystalline quartz/mica sparkle on sunlit bare rock up close.
(define-shader-function rock-glint (xz footprint normal sun to-eye direct
                                    overcast)
  (let* ((spark (* direct (- 1.0 overcast)
                   (smoothstep 0.05 0.35 (dot normal sun)))))
    (only-where (and (> spark 0.02) (< footprint 0.055)) 0.0
      (let* ((halfway (normalize (+ sun to-eye))))
        (* spark 0.18
           (crystal-glint (* xz 34.0) (* footprint 34.0) normal halfway))))))

;;; A metalled road uses the same stones as the adjacent track.
;;; Rolling and sorting the gravel leaves fewer high points. Chips
;;; sit in the fines between both channels and collect on the apron.
(define-shader-abstraction close-gravel (base phase foot patch worn)
  `(let* ((scale-lod (* 1.442695 (log (max 0.25 (* 516.0 ,foot)))))
          (lod (max 0.0 scale-lod))
          (span (ground-print-offset ,patch))
          (bed-lod (deposit-level ,patch))
          (chips (grit-at ,phase (max 0.0 bed-lod) span))
          (fines (sand-at ,phase (+ bed-lod 2.0) span))
          (lifted (swizzle chips :z))
          (dust (swizzle fines :w))
          (tone (swizzle chips :w))
          (loose (roadbed-grit ,worn))
          (cover (smoothstep 0.012 0.062
                             (- (swizzle ,base :y) (* 0.9 (swizzle ,base :x)))))
          (bare (* loose (- 1.0 (* 0.9 cover))))
          (fresh (* bare (smoothstep 0.0004 0.0039 lifted)))
          (sunlight (grit-sun ,phase lod sun normal (vec2 0.0 0.0) bare lifted))
          (ao (clamp (+ 0.97 (* bare (+ (* 71.0 lifted) (* 0.36 tone))))
                     0.29 1.0))
          (light (clamp (+ 1.015 (* bare (+ (* 1.08 tone) (* 45.0 lifted)))
                              (* 0.94 dust) (* 212.0 (swizzle fines :z)))
                        0.34 2.04))
          ;; Dust keeps a chip near the colour of its bed.
          (mixing (mix ,base (fracture-tint tone ,base)
                       (* fresh (if (> (swizzle paving :w) 0.0) 1.0 0.62))))
          (slope (+ (* bare (swizzle chips :xy))
                    (* 0.86 (- 1.0 (* 0.7 fresh)) (swizzle fines :xy)))))
     (make-ground-finish
       :tint (* mixing light)
       :slope slope :sunlight sunlight
       :rough-change (* -0.14 fresh)
       :occlusion ao)))

;;; A bridge has no ground tile of its own. Evaluate the road material in
;;; ribbon coordinates instead of borrowing the riverbed's colour and slope.
(define-shader-abstraction ribbon-base (ground footprint micro metres tar px)
  `(let* ((face (cross3 (derivative-x local-position) (derivative-y local-position))))
     (counted-fold (once (if (> lift 0.5) (uint 1) (uint 0)) unused ,ground)
       (let* ((along (swizzle paving :x))
              (side (swizzle paving :y))
              (half-width (swizzle paving :z))
              (paved (step 0.0 (swizzle paving :w)))
              (width (+ half-width (* 2.0 (- 1.0 paved))))
              (planked (roadbed-where (< paved 0.5) along side width
                         (swizzle run-info :z) (deck-land) (vec2 0.0 0.0)))
              (meso (read-detail detail linear-repeat field-uv *detail-meso*
                                 ,metres ,footprint))
              (look (asphalt-look ,tar))
              (edge (max (swizzle ,px :y) 0.04))
              (base (ballast-color ,micro (swizzle meso :x) (- (abs side) half-width)
                                   paved edge))
              (lane (road-albedo base side along width
                                 (swizzle run-info :z)
                                 paved planked look (asphalt-work ,tar)
                                 ,micro meso edge (swizzle run-info :x) ,px
                                 1.0)))
         (make-dry-ground
           :path-ground lane :base-rough (mix 0.94 (asphalt-rough ,tar) paved)
           :dry-slope (vec2 0.0 0.0) :powder (vec2 0.0 0.0)
           :normal (normalize (if (< (swizzle face :y) 0.0) (* -1.0 face) face))
           :compaction (mix 0.63 0.98 paved)
           :limestone 0.0
           :puddle-pot (* 0.96 paved (smoothstep 0.3 0.7 (swizzle look :w)))
           :grain-strength (* 0.024 (asphalt-grit ,tar) paved)
           :substrate 0.0 :closure 0.0 :canopy-density 0.0 :canopy-warmth 0.0)))))

;;; Both terrain rings and the road use the same sky, horizon and
;;; neighbouring surfaces. Read them at lighting time, after the material
;;; is complete. Keeping them live through the rock, snow and aggregate
;;; calculations spills registers on Metal.
(define-shader-struct ground-lighting
  (sky :vec4)
  (sun :float)
  (opposite :float)
  (warmth :float)
  (bounce :vec3))

;;; The bent sky direction points out of the shade. Look back 20 m for
;;; the forest wall and 160 m for the colour of the opposite slope.
;;; Only the cached paths have the horizon maps and the global tile.
(define-shader-abstraction read-ground-lighting (xz sun period)
  `(let* ((uv (* ,xz (swizzle world-gi :xy)))
          (sky (read-sky-gi sky-gi linear-repeat uv))
          (bent (* (vec2 (decode-signed-byte (swizzle sky :x))
                         (decode-signed-byte (swizzle sky :y)))
                   (swizzle world-gi :z))))
     ,(if period
          `(let* ((ha (sample-level horizon-a linear-repeat uv 0.0))
                  (hb (sample-level horizon-b linear-repeat uv 0.0))
                  (lit (horizon-sun-visibility ha hb ,sun
                                                (swizzle world-gi :z) 0.0))
                  (opp (horizon-at ha hb (* -1.0 ,sun)))
                  (wall-uv (cache-world-uv (- ,xz (* bent 20.0)) ,period))
                  (opp-uv (cache-world-uv (- ,xz (* bent 160.0)) ,period))
                  (wall (sample-level cache-grain linear-clamp wall-uv 0.0))
                  (slope (sample-level cache-albedo linear-clamp opp-uv 0.0)))
             (make-ground-lighting
              :sky sky :sun lit :opposite opp :warmth (swizzle wall :w)
              :bounce (srgb (max (swizzle slope :xyz) (vec3 0.0 0.0 0.0)))))
          `(let* ((wall-uv (- uv (* bent 20.0 (swizzle world-gi :xy))))
                  (wall (sample-level closure linear-repeat wall-uv 0.0)))
             (make-ground-lighting
              :sky sky :sun 1.0 :opposite 0.0 :warmth (swizzle wall :w)
              :bounce (default-bounce-albedo world relief))))))

(define-shader-function ground-beam (beam axis n view wet finish)
  (let* ((diffuse (swizzle finish :xyz))
         (rough (swizzle finish :w))
         (pendant (< (swizzle axis :w) -1.5))
         (base (* diffuse (beam-fill beam axis n view (if pendant 0.0 wet))))
         (to-light (* -1.0 (swizzle beam :xyz)))
         (nl (max 0.0 (dot n to-light)))
         (power (swizzle beam :w)))
    ;; A pendant reflected in a wet seam retains its own colour. Use
    ;; the same lobe as sunlight with a finite bulb instead of a point.
    (only-where (and pendant (> power 0.0) (> nl 0.0)) base
      (let* ((nv (max 0.001 (dot n view)))
             (h (+ view to-light))
             (mid (/ h (sqrt (max (dot h h) 0.000001))))
             (nh (clamp (dot n mid) 0.0 1.0))
             (vh (clamp (dot view mid) 0.0 1.0))
             (r (max 0.215 rough))
             (a2 (* r r r r))
             (f (mix (mix 0.04 0.021 wet) 1.0 (expt (- 1.0 vh) 5.0)))
             (glint (* f power nl 3.14159265 (ggx nh a2) (smith nl nv a2))))
        (+ base (vec3 glint glint glint))))))

;;; A garden walk and the leisure circuit are worn into existing soil.
;;; They have no raised mesh. The cache's compaction tells us where an
;;; exact near reading can recover the line between its samples.
(define-shader-struct tread-frame
  (location :vec4)                ; station, side, half-width, short phase
  (history :vec4)                 ; direction, past use, upkeep
  (code :float)                    ; signed path-tag of the way
  (support :float))                ; agreement of a crossing with the field

(define-shader-abstraction worn-way (position possible)
  `(let* ((away (make-tread-frame :location (vec4 0.0 0.0 0.0 0.0)
                                   :history (vec4 1.0 0.0 0.0 0.0)
                                   :code 0.0 :support 1.0))
          (found (road-search road-segments road-index ,position ,possible
                              :paint)))
     (counted-fold (once (if (>= (swizzle found :w) 0.0) (uint 1) (uint 0))
                         unused away)
       (let* ((r (road-point road-segments road-index ,position found))
              (on (road-point-along r))
              ;; Beyond a free end the transverse distance is radial.
              ;; Dirt spreads here, but wheels never turn on the spot.
              (run (road-run road-index (swizzle found :w)))
              (end (if (> run 0.0) (min on (- run on)) 1.0))
              (past (road-point-passage r))
              (use (* (swizzle past :x) (smoothstep 0.01 0.64 end))))
         (make-tread-frame
           :location (vec4 on (road-point-across r)
                           (if (and (> (road-point-footpath r) 0.5)
                                    (< (road-point-bench r) 0.5))
                               (road-point-half-width r) 0.0)
                           (* 9.0 (fract (/ on 9.0))))
           :history (vec4 (road-point-dir r) use (swizzle past :y))
           :support 1.0
           :code (path-tag (road-point-print-style r)))))))

;;; A survey triangle can span the last station or two directions
;;; of a fork. A shortened interpolated tangent gives the latter
;;; away. Let the cached surface carry the foot of those triangles.
(define-shader-function field-agreement (measure history)
  (let* ((d (swizzle history :xy)))
    (* (smoothstep 0.78 0.99 (swizzle measure :x))
       (smoothstep 0.65 0.96 (dot d d)))))

;;; The diagonal runs from top-right to bottom-left, as in the
;;; triangle strip of the ribbon. Interpolate from just three corners.
(define-shader-abstraction tile-value (first second third weights channel)
  `(let* ((p (buffer-element nodes (+ ,first (uint ,channel))))
          (q (buffer-element nodes (+ ,second (uint ,channel))))
          (s (buffer-element nodes (+ ,third (uint ,channel)))))
     (+ (* p (swizzle ,weights :x))
        (* q (swizzle ,weights :y))
        (* s (swizzle ,weights :z)))))

(define-shader-function tile-weights (u v)
  (if (> (+ u v) 1.0)
      (vec3 (- (+ u v) 1.0) (- 1.0 v) (- 1.0 u))
      (vec3 (- 1.0 u v) u v)))

;;; A private drive often crosses the graded skirt of a road. Keep
;;; the road's elevation, yet read the tread that actually runs over
;;; it. The field survey uses the parent's diagonal on both sides.
;;; Sample its exact triangle here too. This avoids another search of
;;; road buckets and keeps marks continuous across the grade break.
(define-shader-abstraction carried-tread (relative paving run way possible)
  `(let* ((lane ,paving)
          (code (swizzle ,run :w))
          (apron (swizzle ,run :z))
          (half (swizzle lane :z))
          (edge (- (abs (swizzle lane :y)) half))
          (old (make-tread-frame
                 :location (vec4 (swizzle lane :xy)
                                 (if (< code 0.0) half 0.0)
                                 (swizzle ,run :y))
                 :history ,way :code code
                 :support (if (< apron 0.0)
                              (field-agreement ,run ,way) 1.0)))
          (area (representation tread-window))
          (pitch (swizzle area :z))
          (cells (floor (+ 0.5 (* 2.0 pitch (swizzle road-batter :w)))))
          (p (* (- (swizzle ,relative :xz) (swizzle area :xy)) pitch))
          (hi (max (swizzle p :x) (swizzle p :y)))
          (lo (min (swizzle p :x) (swizzle p :y)))
          (crossing (and (> cells 0.0) ,possible
                         (>= code 0.0) (> apron 0.0)
                         (> edge (* 0.70 apron)) (>= lo 0.0) (< hi cells))))
     (counted-fold (once (if crossing (uint 1) (uint 0)) unused old)
       (let* ((u (fract (swizzle p :x)))
              (v (fract (swizzle p :y)))
              (tail (> (+ u v) 1.0))
              (span (+ (uint cells) (uint 1)))
              (a (+ (uint (swizzle area :w)) (uint (swizzle p :x))
                    (* span (uint (swizzle p :y)))))
              (b (+ a (uint 1)))
              (c (+ a span))
              (d (+ c (uint 1)))
              (first (* (uint 4) (if tail d a)))
              (second (* (uint 4) b))
              (third (* (uint 4) c))
              (weights (tile-weights u v))
              (where (tile-value first second third weights 1))
              (sample (tile-value first second third weights 2))
              (history (tile-value first second third weights 3))
              (fade (smoothstep 0.0 0.50
                      (/ (min lo (- cells hi)) (max pitch 0.01))))
              (agree (* fade (field-agreement sample history)
                        (smoothstep (* 0.75 apron) (+ apron 0.27) edge))))
         (make-tread-frame
           :location (vec4 (swizzle where :xyz) (swizzle sample :y))
           :history history :code (swizzle sample :w) :support agree)))))

;;; A drop disturbs a few centimetres of standing water. Each
;;; packet expires before reaching the edge of its cell. Two sizes
;;; of cell, with fresh positions each time, scatter the impacts.
;;; The grid lives in grain-phase's 8 m window and wraps with it.
(define-shader-function pool-ring (uv clock cells pace)
  (let* ((site (* (fract (* uv 0.125)) cells))
         (at (floor site))
         (step (+ (* clock pace) (hash12 at)))
         (key (+ at (* (floor step) (vec2 83.0 113.0))))
         (x (hash12 key))
         (z (hash12 (+ key (vec2 71.0 13.0))))
         (delta (- (fract site) (vec2 0.5 0.5)
                   (* 0.44 (- (vec2 x z) (vec2 0.5 0.5)))))
         (radius (sqrt (max 0.000001 (dot delta delta))))
         (age (fract step))
         (gap (- radius (* 0.29 age)))
         (window (* (smoothstep 0.0 0.075 age)
                    (- 1.0 (smoothstep 0.11 0.94 age))
                    (- 1.0 (smoothstep 0.0 0.086 (abs gap)))
                    (- 1.0 (smoothstep 0.215 0.279 radius)))))
    (* (/ delta radius) window (cos (* gap 93.0)))))

(define-shader-function pool-storm (phase clock foot)
  (+ (* 0.104 (resolved 50.0 foot) (pool-ring phase clock 32.0 2.67))
     (* 0.084 (resolved 75.0 foot)
        (pool-ring (+ phase (vec2 0.073 0.89)) clock 49.0 3.47))))

;;; Apply live fine grain, 3D triplanar rock strata, close organic grit relief,
;;; weather wetness, coastal swash, vehicle snow tracks, sun shadows, PBR
;;; lighting, and atmospheric haze to a DRY-GROUND surface.
(define-shader-abstraction shade-ground-dynamic (dry footprint ribbon-p
                                                 period missing)
  `(let* ((extent (swizzle size :xy))
          (eye (swizzle camera-position :xyz))
          (distance (sqrt (dot (- world eye) (- world eye))))
          (xz (swizzle world :xz))
          (above-sea (- (swizzle world :y) (swizzle relief :x)))
          (rise-here (/ above-sea (max (swizzle relief :y) 1.0)))
          (field-at (+ field-uv (/ (vec2 0.5 0.5) extent)))
          (metres (* (swizzle scale :x) (swizzle extent :x)))
          (rd-scale (detail-world-scale metres))
          (patch (project-ground (swizzle across :xz) (swizzle along :xz)))
          (tiles-per-m (/ (* 1851.0 rd-scale) (max metres 1.0)))
          ;; Carry only the phase of the eye into the fragment. Adding
          ;; a 3 mm offset to a 30,000-tile UV can lose a whole texel.
          (period-m (/ metres rd-scale))
          (key (- (swizzle eye :xz)
                  (* period-m (floor (/ (swizzle eye :xz) period-m)))))
          (micro-uv (+ (* (swizzle local-position :xz) tiles-per-m)
                       (fract (* key tiles-per-m))))
          (micro-lod (* 1.442695 (log (max 1.0
                        (* (ground-print-width patch) 512.0 tiles-per-m)))))
          (micro (grain-mean
                   (sample-bed micro-uv (vec2 0.0 0.0) micro-lod
                               (* tiles-per-m (ground-print-offset patch)))
                   micro-lod))
          ;; A bridge deck and its live paint use the same asphalt.
          ;; Compute it once for pixels covered by either.
          ,@(when ribbon-p
               `((road-on (swizzle paving :x))
                 (road-side (swizzle paving :y))
                 (road-half (swizzle paving :z))
                 (stripe (vec2 (swizzle run-info :y) road-side))
                 (pixel (road-pixel (derivative-x stripe)
                                    (derivative-y stripe)))
                 (reach (- 1.0 (smoothstep (* 0.58 (swizzle roads :x))
                                          (* 0.91 (swizzle roads :x))
                                          distance)))
                 (edge (- (abs road-side) road-half))
                 ;; An ungraded patch carries a signed trail frame but
                 ;; inherits the field's cover, lighting and camber.
                 (field (< (swizzle run-info :z) 0.0))
                 (apron (max 0.01 (swizzle run-info :z)))
                 (track (bed-narrow road-half))
                 (soil (only-where (and (< (swizzle paving :w) 0.0)
                                        (not field)
                                        (>= (swizzle run-info :w) 0.0))
                           (vec4 0.0 0.0 0.0 0.0)
                         (carried-ground (swizzle run-info :w) road-on)))
                 (built (* reach (abs (swizzle paving :w))))
                 (tread (- 1.0 (smoothstep -0.10 -0.02 edge)))
                 (sealed ,(if (eq ribbon-p :loose) 0.0
                              '(* reach (max 0.0 (swizzle paving :w)))))
                 (retained (if (> lift 0.5) 1.0 (swizzle way :w)))
                 (tar (asphalt-where (or (> lift 0.5)
                                         (and (> sealed 0.01) (< edge 0.10)))
                                     road-on road-side road-half
                                     (swizzle run-info :y) ,footprint
                                     retained))
                 (share (* sealed (swizzle (asphalt-look tar) :x)))
                 (,dry (ribbon-base ,dry ,footprint micro metres tar pixel))))
          ;; Carry the surveyed grade, bank and ruts right across the
          ;; tread. Only the cut and fill need the actual face normal
          ;; where the ribbon runs out into the coarser hillside.
          (normal ,(if ribbon-p
                       `(let* ((face (cross3 (derivative-x local-position)
                                             (derivative-y local-position))))
                          (if (and (not field) (< (swizzle run-info :w) 0.0))
                              (normalize
                                (mix (dry-ground-normal ,dry)
                                     (normalize (if (< (swizzle face :y) 0.0)
                                                    (* -1.0 face) face))
                                     (* 0.62 (smoothstep -0.08 0.52 edge))))
                              (dry-ground-normal ,dry)))
                       `(dry-ground-normal ,dry)))
          (field-albedo (max (dry-ground-path-ground ,dry) (vec3 0.0 0.0 0.0)))
          (phase (grain-phase local-position eye))
          ,@(when ribbon-p
               `((course (read-pavement field-albedo phase ,footprint patch))))
          ;; Resolve bitumen and painted lines in metres at the camera pixel.
          ;; Fade into the terrain before the near geometry runs out.
          (raw-albedo
            ,(if ribbon-p
                 `(let* ((paved ,(if (eq ribbon-p :loose) 0.0
                                      '(step 0.0 (swizzle paving :w))))
                         ;; The cache resolves a loose bed by itself.
                         (edge-w (* built paved
                                    (smoothstep -0.10 -0.047 edge)
                                    (- 1.0 (smoothstep (* apron 0.75)
                                                       apron edge))
                                    (- 1.0 (smoothstep 0.095 0.22
                                                       ,footprint))))
                         (granules
                           (only-where (and (>= (swizzle run-info :w) 0.0)
                                            (> edge-w 0.01))
                                     field-albedo
                             (let* ((fleck (swizzle
                                             (read-detail detail linear-repeat
                                               field-uv *detail-meso* metres
                                               ,footprint) :x))
                                    (grit (ballast-color micro fleck
                                            edge paved
                                            (max 0.01 (swizzle pixel :y))))
                                    ;; At a possible transition fall back to
                                    ;; the cache, which checked the far side.
                                    (corner (gravel-end-cover
                                              road-on road-side road-half
                                              (swizzle run-info :x) paved track
                                              (swizzle micro :x) fleck))
                                    (cover (shoulder-cover edge apron
                                                            (swizzle micro :x)
                                                            fleck)))
                               (mix field-albedo grit
                                    (* edge-w cover corner)))))
                         (precise (ground-finish-tint course)))
                    (only-where (and (not field) (< (swizzle run-info :w) 0.0))
                        (mix granules precise share)
                      (let* ((meso (read-detail detail linear-repeat field-uv
                                                *detail-meso* metres ,footprint))
                             (code (swizzle run-info :w))
                             (soil (footpath-albedo field-albedo xz road-side
                                     road-on road-half (path-print code)
                                     (swizzle way :zw)
                                     micro meso (swizzle pixel :y))))
                        (mix field-albedo soil reach))))
                 'field-albedo))
          (sun (swizzle sun-direction :xyz))
          (lip ,(if ribbon-p
                    `(only-where (and (> sealed 0.01) (< lift 0.5)
                                      (> edge -0.056) (< edge 0.214)
                                      (< ,footprint 0.07))
                       (vec2 1.0 1.0)
                       (lip-light road-on road-side edge apron
                                  (swizzle way :xy) sun ,footprint))
                    '(vec2 1.0 1.0)))
          ;; A broader, ragged fringe on the wet ground beneath the
          ;; same sharp eave that stops the drops. Pool a narrow runnel
          ;; just outside the lip. Fade both within the roof survey.
          (storm (representation (swizzle rain :x)))
          (eave (only-where (and (< distance 22.0)
                                  (> (representation (swizzle span-a :x)) 0.0))
                    1.0
                  (+ (roof-distance local-position)
                     (* 0.086 (- (swizzle micro :x) 0.5)))))
          (shelter (- 1.0 (smoothstep 16.0 22.0 distance)))
          (uncovered (mix 1.0 (smoothstep -0.14 0.11 eave) shelter))
          (rainfall (* storm uncovered))
          ;; The ground stays wet long after the rain.
          (damp (max rainfall (* (representation (swizzle rain :z))
                                 uncovered)))
          (runoff (* storm shelter (smoothstep -0.06 0.05 eave)
                     (- 1.0 (smoothstep 0.05 0.33 eave))
                     (smoothstep 0.935 0.989 (swizzle normal :y))))
          ;; A basin fills from its deepest place outwards. In a mire
          ;; the deepest ruts stand full between the showers too.
          (brim (- 0.965 (* 0.465 damp)))
          (rain-pool (max (* 0.14 (dry-ground-puddle-pot ,dry))
                          (smoothstep brim (+ brim 0.055)
                                      (dry-ground-puddle-pot ,dry))
                          (* runoff (+ 0.52 (* 0.36 (swizzle micro :x))))))
          ,@(when ribbon-p
               `((rain-pool
                   (only-where (and (> damp 0.01) (> share 0.01)
                                    (< lift 0.5)
                                    (< (abs (swizzle (asphalt-work tar) :z))
                                       0.138))
                       rain-pool
                     (let* ((grade (dot (swizzle way :xy) (swizzle normal :xz)))
                            (texels (max 1.0 (* 1032.0 ,footprint)))
                            (lod (* 1.442695 (log texels)))
                            (stone (rolled-at (turn-uv phase 1.75 1.0) lod))
                            (grain (+ (swizzle stone :z)
                                      (* 0.0021 (- (swizzle micro :x) 0.5))))
                            (basin (paved-basin road-on road-side road-half
                                     (asphalt-work tar) (swizzle road-shape :z)
                                     grade grain)))
                       (max rain-pool
                            (* damp share basin (swizzle way :w)
                               (resolved 4.0 ,footprint))))))))
          ;; The sea leaves a dark film on its low shore. Its footprint is
          ;; coarse, so actual elevation confines it to the last half metre
          ;; above water, and the original sheet excludes nearby freshwater.
          ;; This is not flooding: neither the bed nor the water is moved.
          ;; Outside its maximum reach the wetting is exactly zero. Do not
          ;; make all the inland ground pay for the coastal texture queries.
          (swash
            (only-where (and (> above-sea -0.12) (< above-sea 0.62)) 0.0
              (let* ((coast (shore-field xz))
                     (coast-mask (sqrt (dot (swizzle coast :zw)
                                            (swizzle coast :zw))))
                     (arrival (shore-time xz coast coast-mask))
                     (wash (swizzle (shore-cycle arrival
                                      (swizzle camera-position :w)) :y))
                     (water-here (swizzle (sample-level water-levels
                                                         linear-repeat
                                                         field-at 0.0) :xy))
                     (freshwater
                       (and (> (* (swizzle water-here :x) (swizzle scale :y))
                               (+ (swizzle world :y) 0.005))
                            (< (swizzle water-here :y) 0.9)))
                     (wash-height (+ 0.12 (* 0.42 wash))))
                (* coast-mask
                   (if freshwater 0.0 1.0)
                   (- 1.0 (smoothstep 4.0 10.0 (- 0.0 (swizzle coast :y))))
                   (- 1.0 (smoothstep (- wash-height 0.12)
                                      (+ wash-height 0.08) above-sea))
                   (smoothstep -0.12 0.0 above-sea)))))
          ;; A retreating sheet briefly polishes the sand. The
          ;; dark wet band is wider and dries more slowly than this
          ;; thin sky reflection right at the foot of the beach.
          (polish (* 0.80 swash
                     (- 1.0 (smoothstep 0.01 0.22 above-sea))
                     (smoothstep 0.94 0.997 (swizzle normal :y))
                     (smoothstep 0.32 0.94 swash)))
          (puddle (max (* rain-pool
                          ;; Up a rise, level water shows only its rim.
                          (smoothstep 0.002 0.011
                                      (/ (- (swizzle eye :y) (swizzle world :y))
                                         (max distance 0.0001))))
                       polish))
          ;; The cache keeps undisturbed snow. Expose damp soil in the
          ;; live pass so a changing fire never invalidates a ground tile.
          (cached-powder (dry-ground-powder ,dry))
          (thaw (only-where (> (swizzle cached-powder :x) 0.0) 0.0
                  (- 1.0 (snow-remaining xz micro))))
          ;; Wind blows a dusting beneath cover, deeper along the lip.
          ;; Only a hearth adds meltwater.
          (drift-in (* shelter (- 1.0 (smoothstep -0.55 0.06 eave))
                       (- 0.96 (* 0.09 (swizzle micro :x)))))
          (clear (max thaw drift-in))
          (melt (* clear (swizzle cached-powder :x)))
          (powder (* cached-powder (- 1.0 clear)))
          (snow-raw (swizzle powder :x))
          (wet (max rainfall (* 0.85 damp) (* 0.9 swash)
                    (* thaw (swizzle cached-powder :x) (- 1.0 (* 0.55 thaw)))))
          (earth (only-where (> melt 0.0) raw-albedo
                   (thawed-soil xz micro)))
          (raw-albedo (mix raw-albedo earth melt))
          ;; Live 3D triplanar cliff strata, vertical fractures, alpine crags,
          ;; and ledge-caught snow on steep slopes and high mountain flanks.
          ;; Flat lowlands and roads (normal.y > 0.92) skip this completely.
          (steep (smoothstep 0.90 0.54 (swizzle normal :y)))
          (alpine-rock (* (smoothstep 0.30 0.62 rise-here)
                          (smoothstep 0.93 0.68 (swizzle normal :y))))
          (rock-env (max steep (* 0.90 alpine-rock)))
          (rock-hit
            (counted-fold (once (if (> rock-env 0.01) (uint 1) (uint 0)) unused
              (make-rock-detail :dn (vec3 0.0 0.0 0.0) :tone 0.5
                                :ao 1.0 :ledge 0.5))
              (triplanar-rock-detail world normal ,footprint)))
          (snow-share (ledge-snow snow-raw rise-here normal rock-hit))
          (to-eye (/ (- eye world) (max distance 0.0001)))
          (cut-hit (only-where (> snow-share 0.01) (vec3 xz 0.0)
                     (powder-contact xz normal to-eye ,footprint)))
          (press (swizzle cut-hit :z))
          (packed (* snow-share (smoothstep 0.0 0.105 (- 0.0 press))))
          ;; Finish the snow while its contact point and powder are live.
          (snow-data (snow-relief xz phase ,footprint snow-share powder packed
                                  cut-hit sun normal))
          (snow-added (max (- snow-share snow-raw) 0.0))
          (albedo-ledge (ledge-albedo raw-albedo normal rock-hit
                                      snow-raw snow-share snow-added))
          (albedo-base (* (srgb albedo-ledge)
                          (mix (vec3 1.0 1.0 1.0) (vec3 0.63 0.79 0.91) packed)
                          (- 1.0 (* wet (wet-surface-darkening (dry-ground-base-rough ,dry)
                                                      (dry-ground-compaction ,dry))))
                          (- 1.0 (* 0.45 puddle))))
          ;; Modulate exposed steep/alpine rock with crisp 3D strata contrast,
          ;; subtle warm iron-ochre / cool slate shifts, and deep couloir AO.
          (rock-expose (* rock-env (- 1.0 (* 0.92 snow-share))))
          (rock-ao (mix 1.0 (rock-detail-ao rock-hit) rock-expose))
          (rock-band (mix (vec3 0.78 0.82 0.88) (vec3 1.24 1.18 1.08)
                          (rock-detail-tone rock-hit)))
          (albedo-rock (* albedo-base
                          (mix (vec3 1.0 1.0 1.0)
                               (* rock-band (mix 0.46 1.08
                                                 (rock-detail-ao rock-hit)))
                               (* rock-expose 0.92))))
          ;; Close-up live PBR micro-albedo, soil/needle/pebble relief, crevice
          ;; AO, and crisp near-field moss/fallen-leaf scatter (replacing blurry
          ;; low-res world-cache texels right at the viewer's feet).
          (substrate (dry-ground-substrate ,dry))
          (slab (max 0.0 substrate))
          (ash (max 0.0 (- 0.0 substrate)))
          (grain-s (dry-ground-grain-strength ,dry))
          (compaction (dry-ground-compaction ,dry))
          (natural-ground (- 1.0 compaction))
          ;; Granite joints are only centimetres across. Keep the
          ;; analytic joint and its bevel once the cached line loses
          ;; definition, until even a filtered seam is subpixel.
          (recover (* slab ,missing))
          (close-fade (smoothstep (+ 0.036 (* 0.045 recover))
                                  (+ 0.125 (* 0.044 recover)) ,footprint))
          ;; The cache records a smooth finish on the wet bank. Its
          ;; relief still distinguishes shingle from sand and mud.
          (close-w (* natural-ground (- 1.0 snow-share)
                      (- 1.0 (smoothstep 0.62 0.94 compaction))
                      (- 1.0 (* 0.92 puddle)) (- 1.0 steep)
                      (- 1.0 close-fade)))
          (soil-w (smoothstep 0.33 0.61 (dry-ground-base-rough ,dry)))
          (gravel-w
            ,(if ribbon-p
                 `(* (max (* (max 0.0 (- 0.0 (swizzle paving :w)))
                             (- 1.0 (smoothstep (* 0.73 apron)
                                                (+ apron 0.11) edge)))
                          (* sealed (- 1.0 (swizzle (asphalt-look tar) :x))
                             (- 1.0 (smoothstep (* 0.67 apron) apron edge))))
                     (- 1.0 (smoothstep 0.015 0.054 ,footprint))
                     (- 1.0 snow-share) (- 1.0 puddle)
                     (smoothstep 0.29 0.61 compaction))
                 0.0))
          (tread-reading
            ,(if ribbon-p
                 `(carried-tread local-position paving run-info way
                    (and (< lift 0.5) (> compaction 0.001)
                         (< ,footprint 0.068) (< distance 20.0)))
                 `(worn-way xz (and (> compaction 0.001)
                                    (< ,footprint 0.068) (< distance 32.0)))))
          (tread-at (tread-frame-location tread-reading))
          (history (tread-frame-history tread-reading))
          (rim (- (abs (swizzle tread-at :y)) (swizzle tread-at :z)))
          (trail-w (* (step 0.01 (swizzle tread-at :z))
                      (tread-frame-support tread-reading)
                      (- 1.0 (smoothstep 0.024 0.068 ,footprint))
                      (- 1.0 (smoothstep 0.33 0.88 rim))
                      (- 1.0 snow-share) (- 1.0 puddle)))
          ,@(when ribbon-p
               `((tar-w (* share (- 1.0 snow-share) (- 1.0 puddle)
                           (- 1.0 (smoothstep 0.009 0.037 ,footprint))))
                 (tar-w (if (> tar-w gravel-w) tar-w 0.0))
                 (gravel-w (max gravel-w tar-w))))
          (gravel-w (max gravel-w trail-w))
          (dry-detail-w (* close-w soil-w (- 1.0 gravel-w)))
          (wash-w (* close-w (- 1.0 soil-w)
                     (smoothstep 0.04 0.113 grain-s)
                     (smoothstep 0.32 1.72 above-sea)
                     (- 1.0 (smoothstep 0.015 0.059 ,footprint))))
          (dir (normalize (* -1.0 local-position)))
          (rock-mode (swizzle sky-pole :w))
          (bed
            (counted-fold (once (if (and (> (swizzle (representation rain) :y)
                                              0.5)
                                         (< distance 22.0))
                                    (uint 1) (uint 0)) unused
              (make-flag-bed :margin -1.0 :bond (vec4 0.0 0.0 0.0 0.0)))
              (flag-street local-position)))
          (flag-w (* shelter (- 1.0 snow-share)
                     ;; Continue down the risers of a benched trail.
                     (smoothstep 0.19 0.49 (swizzle normal :y))
                     (smoothstep -0.07 0.10
                       (+ (flag-bed-margin bed)
                          (* 0.19 (- (swizzle micro :w) 0.5))))))
          ;; The mouths and the outer course take wind-blown rain.
          (splash (- 1.0 (smoothstep 0.0 1.62 (- 0.0 eave))))
          (wet (max wet (* flag-w storm
                           (+ 0.09 (* 0.50 splash)
                              (* 0.39 (smoothstep 0.34 0.75
                                       (swizzle micro :w)))))))
          (puddle (* puddle (- 1.0 (* 0.84 flag-w))))
          (dry-detail-w (* dry-detail-w (- 1.0 flag-w)))
          (wash-w (* wash-w (- 1.0 flag-w)))
          (gravel-w (* gravel-w (- 1.0 flag-w)))
          (shoal-w (if (> rock-mode 1.5)
                       (* wash-w (smoothstep 0.025 0.18 (dot normal dir))
                          (- 1.0 (smoothstep 0.006 0.023 ,footprint)))
                       0.0))
          (wash-w (* wash-w (- 1.0 shoal-w)))
          (finish
            (counted-fold (once (if (> dry-detail-w 0.002) (uint 1) (uint 0))
                                unused
              (make-ground-finish :tint albedo-rock :slope (vec2 0.0 0.0)
                                  :rough-change 0.0 :sunlight 1.0
                                  :occlusion 1.0))
              (close-ground albedo-rock phase ,footprint dir micro slab ash
                            (dry-ground-canopy-density ,dry) patch)))
          (grit
            (counted-fold (once (if (and (> gravel-w 0.002) (> trail-w 0.0))
                                    (uint 1) (uint 0))
                                unused
              (make-ground-finish :tint albedo-rock :slope (vec2 0.0 0.0)
                                  :rough-change 0.0 :sunlight 1.0
                                  :occlusion 1.0))
              (close-trail albedo-rock phase ,footprint micro
                           (swizzle tread-at :xy) (swizzle history :xy)
                           (vec3 (swizzle tread-at :w)
                                 ,(if ribbon-p 'pixel
                                      `(vec2 ,footprint ,footprint)))
                           xz (swizzle tread-at :z)
                           (tread-frame-code tread-reading)
                           (swizzle history :zw) patch)))
          ,@(when ribbon-p
               `((planked (> lift 0.5))
                 (worn
                   (roadbed-where (or planked (< (swizzle paving :w) 0.0))
                     (swizzle paving :x) (swizzle paving :y)
                     (+ (swizzle paving :z) (if planked 2.0 0.0))
                     (max 0.01 (swizzle run-info :z))
                     (if planked
                         (deck-land)
                         (carried-ground (swizzle run-info :w)
                                         (swizzle paving :x)))
                     (if planked
                         (vec2 0.0 0.0)
                         (carried-cover (swizzle run-info :w)
                                        (swizzle paving :x)))))
                 (grit
                   (counted-fold (once (if (and (> gravel-w 0.002)
                                                (<= trail-w 0.0)
                                                (<= tar-w 0.0))
                                           (uint 1) (uint 0)) unused grit)
                     (close-gravel albedo-rock phase ,footprint patch worn)))
                 (grit
                   (counted-fold (once (if (> tar-w 0.0) (uint 1) (uint 0))
                                       unused grit)
                     (make-ground-finish
                       :tint albedo-rock
                       :slope (ground-finish-slope course)
                       :rough-change (ground-finish-rough-change course)
                       :sunlight (ground-finish-sunlight course)
                       :occlusion (ground-finish-occlusion course))))))
          (wash
            (counted-fold (once (if (> wash-w 0.002) (uint 1) (uint 0))
                                unused
              (make-ground-finish :tint albedo-rock :slope (vec2 0.0 0.0)
                                  :rough-change 0.0 :sunlight 1.0
                                  :occlusion 1.0))
              (close-shingle albedo-rock phase ,footprint dir micro)))
          (trace (tyre-contact local-position ,footprint
                               (- (swizzle micro :x) 0.5)
                               (* (- 1.0 snow-share) (- 1.0 flag-w)
                                  (- 1.0 puddle)
                                  ,(if ribbon-p
                                       '(if (or (> lift 0.5)
                                                (> (swizzle paving :w) 0.0))
                                            0.0 1.0)
                                       1.0))))
          (micro-ao (mix (mix 1.0 (ground-finish-occlusion finish) dry-detail-w)
                         (ground-finish-occlusion wash) wash-w))
          (micro-ao (mix micro-ao (ground-finish-occlusion grit) gravel-w))
          (micro-ao (* micro-ao (clamp (+ 1.0 (* 28.0 (swizzle trace :w)))
                                       0.5 1.0)))
          (aggregate (+ 1.0 (* compaction 0.13
                               (- (stone-tone (swizzle micro :w)) 0.5)
                               (- 1.0 (smoothstep 0.12 0.65 ,footprint)))))
          (albedo-peb (* (mix (mix albedo-rock (ground-finish-tint finish)
                                   dry-detail-w)
                              (ground-finish-tint wash) wash-w)
                         aggregate))
          (albedo-peb (mix albedo-peb (ground-finish-tint grit) gravel-w))
          (albedo-peb
            (only-where (> (abs (swizzle trace :w)) 0.00012) albedo-peb
              (broken-turf albedo-peb trace micro)))
          ,@(when ribbon-p
               `((leaf-share
                   (* (- 1.0 snow-share) (- 1.0 puddle) (- 1.0 flag-w)
                      (leaf-drift road-side road-half
                                  (dry-ground-canopy-density ,dry)
                                  (value-noise (* stripe 0.9))
                                  (- 1.0 (smoothstep 0.10 0.40
                                           (wheel-offset road-on road-side
                                                         road-half)))
                                  (only-where (and (< lift 0.5)
                                                   (< (swizzle paving :w) 0.0))
                                      0.0
                                    (* 0.85 (max (roadbed-sod worn)
                                                 (roadbed-face worn)))))))
                 (albedo-peb
                   (only-where (> leaf-share 0.004) albedo-peb
                     (let* ((leaves (fallen-leaves stripe leaf-share
                                                   ,footprint)))
                       (mix albedo-peb
                            (* (srgb (swizzle leaves :xyz))
                               (- 1.0 (* 0.30 wet)))
                            (swizzle leaves :w)))))))
          (albedo (* albedo-peb (- 1.0 (swizzle trace :z))
                     (ground-colour-variation metres ,footprint
                         (dry-ground-base-rough ,dry) compaction
                         (dry-ground-canopy-density ,dry))))
          (flags
            (counted-fold (once (if (> flag-w 0.002) (uint 1) (uint 0)) unused
             (make-stone-hit :tilt (vec3 0.0 0.0 0.0)
                             :shift (vec3 0.0 0.0 0.0)
                             :mineral (vec3 0.0 0.0 0.0)
                             :recess 0.0 :polish 0.0 :light 1.0 :weight 0.0))
              (lay-flags bed normal dir sun ,footprint micro wet flag-w
                         rock-mode)))
          (albedo (mix albedo (stone-hit-mineral flags) flag-w))
          (solid (contact-at local-position))
          (foot (stool-contact local-position eye solid))
          (gap (swizzle foot :x))
          (gap-x (derivative-x gap))
          (gap-y (derivative-y gap))
          (edge (contact-edge foot across along gap-x gap-y ,footprint))
          (bank (snow-bank xz (swizzle edge :xy) gap 0.0
                           (* (swizzle edge :z) snow-share (- 1.0 packed)
                              (smoothstep 0.57 0.84 (swizzle normal :y)))
                           normal dir ,footprint))
          (collar (contact-soil albedo foot xz micro ,footprint snow-share))
          (collar-w (swizzle collar :w))
          (access (contact-light (vec4 (bank-hit-gap bank) (swizzle foot :yzw))
                                 edge sun))
          (albedo (* (swizzle collar :xyz)
                     (mix (vec3 1.0 1.0 1.0) (bank-tint (bank-hit-gap bank))
                          (* (swizzle edge :z) snow-share))))
          (bare (* (max rock-env slab) natural-ground (- 1.0 flag-w)
                   (- 1.0 collar-w)
                   (- 1.0 snow-share) (- 1.0 puddle)))
          (skin
            (counted-fold (once (if (> shoal-w 0.002) (uint 1) (uint 0))
                                slab-hit
              (read-stone (stone-phase local-position eye) normal dir
                          sun ,footprint distance
                          (* bare (- 1.0 shoal-w)) rock-mode
                          (dry-ground-limestone ,dry)))
              (join-stone slab-hit
                (washed-stones phase normal dir sun ,footprint micro
                               shoal-w rock-mode albedo-rock wet))))
          (albedo (* albedo (stone-hit-mineral skin)))
          (skin (join-stone skin flags))
          (fissure (stone-hit-recess skin))
          (skin-w (stone-hit-weight skin))
          (albedo (* albedo (- 1.0 (* 0.53 fissure))))
          (rock-ao (* rock-ao (- 1.0 (* 0.51 fissure))))
          ;; Still water lies flat; fine micro grain and close organic grit
          ;; evaluate at the camera pixel's true footprint, fading planar XZ
          ;; bump out on near-vertical cliffs where 3D triplanar rock owns
          ;; the surface so steep canyon walls never show vertical streaks.
          (planar-w (- 1.0 (* 0.88 (smoothstep 0.76 0.46 (swizzle normal :y)))))
          (grit-slope (+ (swizzle trace :xy)
                         (* (ground-finish-slope finish) dry-detail-w)
                         (* (ground-finish-slope wash) wash-w)
                         (* (ground-finish-slope grit) gravel-w)))
          (slope (* (+ (* (dry-ground-dry-slope ,dry)
                          (- 1.0 (* 0.88 shoal-w)))
                       (* (+ grain-s (* 0.024 dry-detail-w))
                          (mix 1.04 1.35 compaction)
                          (detail-slope micro *detail-micro*))
                       grit-slope)
                    planar-w (- 1.0 flag-w)
                    (- 1.0 puddle)))
          (film (* puddle rainfall (- 1.0 snow-share)))
          (standing (* puddle (- 1.0 snow-share)
                       (max damp (smoothstep 0.965 0.985
                                   (dry-ground-puddle-pot ,dry)))))
          (rings (only-where (and (> film 0.015) (< ,footprint 0.012))
                     (vec2 0.0 0.0)
                   (* film (pool-storm phase (swizzle camera-position :w)
                                      ,footprint))))
          ;; A shallow lip of trapped litter banks against the solid.
          ;; Its gradient points towards the foot, the normal away.
          (duff (* -0.15 (swizzle edge :xy) (swizzle edge :z) collar-w
                   (smoothstep -0.01 0.05 gap) (- 1.0 puddle)))
          (near-slope (+ (swizzle snow-data :xy) (bank-hit-slope bank)
                         duff rings))
          (rock-dn (* (rock-detail-dn rock-hit)
                      (* rock-env (- 1.0 (* 0.70 snow-share)))
                      (- 1.0 puddle)))
          (tilt (+ (* -1.0 (stone-hit-tilt skin))
                   (vec3 (+ (swizzle slope :x) (swizzle near-slope :x)) 0.0
                         (+ (swizzle slope :y) (swizzle near-slope :y)))
                   (* -1.0 rock-dn)))
          ;; Standing water reflects from a level surface. Retain the
          ;; bed normal in the thin film between individual stones.
          (level (mix normal (vec3 0.0 1.0 0.0) (* standing standing)))
          (shaded (normalize (- level (- tilt (* level (dot tilt level))))))
          ;; The relief brightens and dims the sun the ground itself
          ;; catches, more where that is little, and never puts it out:
          ;; one tilted normal stands for a pixel's worth of facets.
          (facing (clamp (/ (+ (dot normal sun) 0.08) 1.08) 0.0 1.0))
          (lambert-base (* facing
                           (+ 1.0 (clamp (/ (- (dot shaded sun)
                                               (dot normal sun))
                                            (+ facing 0.35))
                                         -0.75 0.90))))
          (lambert-base (mix lambert-base (max 0.0 (dot shaded sun))
                             (max skin-w gravel-w)))
          (sastrugi-lit (swizzle snow-data :z))
          ;; 1-tap directional micro-self-shadowing across continuous ground
          ;; grain under raking sunlight up close.
          (ground-micro-lit
            (only-where (and (< ,footprint 0.22) (< snow-share 0.85)
                             (> (swizzle sun :y) 0.05) (> grain-s 0.04))
              1.0
              (let* ((sxz (swizzle sun :xz))
                     (slen (max (sqrt (dot sxz sxz)) 0.001))
                     (sdir (/ sxz slen))
                     (stan (/ (swizzle sun :y) slen))
                     (off (* sdir 0.11 tiles-per-m))
                     (msun (read-grain detail linear-repeat (+ micro-uv off)
                                       micro-lod))
                     (h0 (swizzle micro :x))
                     (h1 (swizzle msun :x))
                     (occ (clamp (* (- (- h1 h0) (* 0.06 stan)) 2.8) 0.0 1.0))
                     (fade (- 1.0 (smoothstep 0.05 0.22 ,footprint))))
                (- 1.0 (* 0.34 occ fade (clamp (* grain-s 5.5) 0.0 1.0)
                          (- 1.0 snow-share) (- 1.0 puddle))))))
          ;; The sun's shadow: normal-offset + slope-scaled bias against acne
          ;; on raking slopes and steep snow bowls, combined with long-range
          ;; mountain horizons and distant canopy closure where cascades end.
          (ndotl-sun (max (dot normal sun) 0.0))
          (shadow-rel (+ local-position
                           (* normal (ground-shadow-bias distance
                                      (+ 0.12 (* 0.45 (- 1.0 ndotl-sun)))))))
          (shadow-sample (sun-lit-with-trust
                           shadow-map shadow-compare shadow-rel world
                           (ground-shadow-bias distance (+ 0.75 (* 3.1 (- 1.0 ndotl-sun))))
                           1.0 (swizzle raster :xy)))
          (taps (swizzle shadow-sample :x))
          (shadow-trust (swizzle shadow-sample :y))
          (closure-here (dry-ground-closure ,dry))
          (canopy-far (mix 1.0 (- 1.0 (* 0.62 closure-here))
                           (* (- 1.0 shadow-trust) (swizzle world-gi :w))))
          (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                            (swizzle world :y) (swizzle relief :x)
                            (swizzle relief :y)))
          (lighting (read-ground-lighting xz sun ,period))
          (gi-sample (ground-lighting-sky lighting))
          (horizon-lit (ground-lighting-sun lighting))
          (opp-horizon (ground-lighting-opposite lighting))
          (wall-warmth (ground-lighting-warmth lighting))
          (bounce-albedo (ground-lighting-bounce lighting))
          (chips (scree-occlusion (+ local-position (stone-hit-shift skin))
                                  nil))
          (scree (swizzle chips :x))
          (direct (* (swizzle lip :y) (swizzle access :y)
                     (- 1.0 (* 0.86 (swizzle chips :y)))
                     (mix 1.0 (expt taps 1.3)
                          (clamp (* 2.5 (- 1.0 fog)) 0.0 1.0))
                     horizon-lit canopy-far sastrugi-lit
                     (mix ground-micro-lit (ground-finish-sunlight grit)
                          gravel-w)
                     (stone-hit-light skin)
                     (mix 0.64 1.0 rock-ao)))
          (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
          ;; The crystals lie on the crust. Mirror from its broad shape,
          ;; since each already has a tilt of its own.
          (flash (snow-flash phase ,footprint (swizzle across :xz)
                             (swizzle along :xz) snow-share packed direct
                             overcast normal sun to-eye))
          (rock-spark (* (rock-glint xz ,footprint shaded sun to-eye direct
                                     overcast)
                         (- 1.0 snow-share)
                         (smoothstep 0.84 0.56 (dry-ground-base-rough ,dry))))
          ;; The top course owns the polish wherever the ribbon owns
          ;; the colour. Otherwise wheel wear changes abruptly where
          ;; a bridge trades its live material for the approach cache.
          (finish-rough ,(if ribbon-p
                             `(mix (dry-ground-base-rough ,dry)
                                   (asphalt-rough tar) share)
                             `(dry-ground-base-rough ,dry)))
          (dry-rough-base (mix finish-rough 0.60
                               (clamp (* snow-added 1.6) 0.0 1.0)))
          (dry-rough-cliff (mix dry-rough-base
                                (mix 0.93 0.68
                                     (* (rock-detail-ao rock-hit)
                                        (mix 0.85 1.15
                                             (rock-detail-tone rock-hit))))
                                (* rock-expose 0.65)))
          (shear (smoothstep 0.04 0.34 (dot (stone-hit-tilt skin)
                                               (stone-hit-tilt skin))))
          (polish (max shear (stone-hit-polish skin)))
          (stone-rough (mix (mix 0.74 0.42 polish) 0.95 fissure))
          (dry-rough-cliff (mix dry-rough-cliff
                                (mix stone-rough 0.24 (* wet fissure))
                                skin-w))
          (dry-rough-grit
            (clamp (+ (mix dry-rough-cliff
                           (mix 0.61 0.32 wet)
                           (* shoal-w (- 1.0 fissure)))
                      (* 8.0 (swizzle trace :w))
                      (* dry-detail-w (ground-finish-rough-change finish))
                      (* wash-w (ground-finish-rough-change wash))
                      (* gravel-w (ground-finish-rough-change grit)))
                   0.18 0.98))
          ;; Powder scatters what it does not mirror from a crystal.
          (dry-rough (mix (mix (mix dry-rough-grit 0.91 collar-w)
                               0.94 snow-share)
                          0.36 packed))
          ;; A film over packed grit shines towards a low sun.
          (rough (mix (mix (* dry-rough
                              (- 1.0 (* 0.38 wet
                                        (smoothstep 0.95 0.62 dry-rough))))
                           0.50
                           (* 0.85 wet (smoothstep 0.36 0.60 compaction)
                              (- 1.0 snow-share)))
                      (+ 0.03 (* 0.156 film)) puddle))
          (bend (+ (dot (derivative-x shaded) (derivative-x shaded))
                   (dot (derivative-y shaded) (derivative-y shaded))))
          (alpha (* rough rough))
          (rough-seen (sqrt (sqrt (+ (* alpha alpha) (min (* 0.5 bend) 0.18)))))
          ;; How far above the horizon the mirror direction rises.
          (mirror-rise (- (* 2.0 (max (dot shaded to-eye) 0.0)
                             (swizzle shaded :y))
                          (swizzle to-eye :y)))
          (response (ground-snow-light snow-share packed press shaded sun
                                       to-eye lambert-base direct overcast
                                       (swizzle snow-data :w)))
          (albedo (* albedo (- 1.0 (* 0.21 scree))))
          (surface-ao (* rock-ao micro-ao (swizzle lip :x)
                         (swizzle snow-data :w)
                         (- 1.0 (* 0.79 scree))))
          (indirect (* (world-sky-indirect (swizzle ambient :xyz)
                                           (swizzle sun-diffuse :xyz) sun
                                           (swizzle sky-sun :xyz) overcast shaded
                                           gi-sample
                                           (dry-ground-canopy-density ,dry)
                                           (max (dry-ground-canopy-warmth ,dry)
                                                wall-warmth)
                                           (swizzle world-gi :z)
                                           (swizzle world-gi :w)
                                           horizon-lit opp-horizon
                                           bounce-albedo direct 0.0)
                       (mix 0.42 1.0 surface-ao) (swizzle access :x)))
          (sky-open (* (world-sky-open gi-sample
                                       (dry-ground-canopy-density ,dry)
                                       (swizzle world-gi :z)
                                       (swizzle world-gi :w) overcast 0.0)
                       (mix 0.45 1.0 surface-ao) (swizzle access :x)))
          (fill (ground-fill indirect (swizzle sun-diffuse :xyz)
                             (swizzle sky-sun :y) direct horizon-lit
                             (dry-ground-base-rough ,dry) (swizzle normal :y)
                             snow-share (* surface-ao (swizzle access :x))
                             compaction))
          (diffuse-light (+ (* (snow-skylight fill snow-share)
                               (snow-response-sky response))
                            (* (swizzle sun-diffuse :xyz)
                               (snow-response-sun response))
                            (fire-light lamp lamp-color world shaded)))
          (blown (only-where (> snow-share 0.0) 0.0
                   (* snow-share
                      (spindrift xz ,footprint (swizzle camera-position :w)
                                 (smoothstep 0.50 0.70 rise-here) to-eye))))
          (toward-sun (max 0.0 (* -1.0 (dot to-eye sun))))
          (view-angle (clamp (dot shaded to-eye) 0.0 1.0))
          (body (mix 0.96 (min 0.96 rough-seen)
                     (expt (- 1.0 view-angle) 5.0)))
          (finish (vec4 (* albedo body) (mix rough rough-seen 0.59)))
          (lamps (lamp-grid (* -1.0 local-position) shaded wet finish))
          (soffit (reflect-soffit local-position shaded dir
                                  rough-seen shelter))
          (wood (* (- 1.0 body) (swizzle soffit :xyz)))
          (mirrored (* (representation (swizzle rain :w))
                       (mirror-share rough-seen (swizzle shaded :y)
                                     distance)))
          (lit (swizzle (material-light albedo (vec4 0.0 rough-seen 0.0 0.0)
                                        shaded to-eye sun diffuse-light
                                        (* (swizzle sun-specular :xyz) direct)
                                        (swizzle ambient :xyz)
                                        (swizzle sky-sun :xyz)
                                        (swizzle fog-color :xyz)
                                        (swizzle sun-direction :w)
                                        (swizzle relief :w)
                                        (* (- 1.0 (swizzle soffit :w))
                                           ;; The mirror pass owns all of the pool,
                                           ;; to the last wet inch of its bank.
                                           (- 1.0 (max mirrored
                                                       (* (representation (swizzle rain :w))
                                                          (smoothstep 0.0 0.3 puddle))))
                                           (mix 0.4 1.0 direct)
                                           (mix 0.30 1.0 sky-open)
                                           (- 1.0 (* 0.75 (smoothstep
                                                           0.35 0.9 rough)))
                                           (mix 1.0 (smoothstep 0.0 0.3
                                                                mirror-rise)
                                                (smoothstep 0.15 0.5
                                                            rough))) 1.0 0.0)
                        :xyz)))
     (set-output color
       (vec4 (scree-view
              (contact-view foot
              (stone-view
               (hazed (+ (only-where (> blown 0.0) lit
                           ;; Airborne grains pass the light onward.
                           (mix lit
                                (+ (* 0.95 (snow-skylight fill 1.0))
                                   (* (swizzle sun-diffuse :xyz) direct
                                      (+ 0.30 (* 1.1 (expt toward-sun 5.0)))))
                                blown))
                         lamps wood (* (swizzle sun-specular :xyz)
                                (+ (* flash 3.2 (- 1.0 blown))
                                   (* rock-spark (vec3 0.92 0.97 1.06)))))
                      world eye fog-color (swizzle sky-sun :xyz) relief)
               skin rock-mode) ,footprint)
              (swizzle foot :z) scree)
             (+ 1.0 mirrored)))
     (surface-motion
       (stone-motion here
         (+ then (* previous-view-proj
                    (vec4 (* dir (bank-hit-travel bank)) 0.0)))
         skin previous-view-proj)
       albedo shaded rough-seen)))

;;; MaterialCache snaps its resident window in eight-texel steps.
;;; A level has 255 texels either side of its centre. At radius 244
;;; the filter has three spare texels even just before a scroll.
;;; Choose by distance to the actual camera, independently of mesh LOD.
(define-shader-abstraction cache-tier (radius coarse)
  (let ((global '(vec4 0.0 0.0 0.0 4.0)))
    (labels ((pick (levels)
               (if levels
                   `(if (< (* ,radius (swizzle ,(car levels) :z)) 244.0)
                        ,(if coarse (or (second levels) global) (car levels))
                        ,(pick (cdr levels)))
                   global)))
      (pick '(level0 level1 level2 level3 level4 level5 level6 level7)))))

;;; One bilinear tap of a tile at T, in its texels unwrapped (texel centres
;;; at half-integers), wrapped onto the tile before atlas addressing.
(define-shader-abstraction cache-tap (atlas tap slot side)
  `(sample-level ,atlas linear-clamp
                 (/ (+ ,slot (* (fract (/ ,tap ,side)) ,side) (vec2 1.0 1.0))
                    (cache-atlas-size))
                 0.0))

;;; A tile read through a cubic B-spline, from four bilinear taps.  The
;;; cache bakes its materials' edges sharp, so where one of its texels
;;; spans several pixels a bilinear read draws those edges as staircases;
;;; the spline rounds them into the curves they were.
(define-shader-abstraction sample-cache-bspline (atlas coord slot side)
  `(let* ((scb-t (- ,coord (vec2 0.5 0.5)))
          (scb-i (floor scb-t))
          (scb-f (- scb-t scb-i))
          (scb-e (- (vec2 1.0 1.0) scb-f))
          (scb-w0 (/ (* scb-e scb-e scb-e) 6.0))
          (scb-w3 (/ (* scb-f scb-f scb-f) 6.0))
          (scb-w1 (- (vec2 0.6666667 0.6666667)
                     (* 0.5 (* scb-f scb-f (- (vec2 2.0 2.0) scb-f)))))
          (scb-w2 (- (vec2 1.0 1.0) (+ scb-w0 scb-w1 scb-w3)))
          (scb-g0 (+ scb-w0 scb-w1))
          (scb-g1 (+ scb-w2 scb-w3))
          (scb-p0 (+ scb-i (vec2 -0.5 -0.5) (/ scb-w1 scb-g0)))
          (scb-p1 (+ scb-i (vec2 1.5 1.5) (/ scb-w3 scb-g1))))
     (+ (* (* (swizzle scb-g0 :x) (swizzle scb-g0 :y))
           (cache-tap ,atlas scb-p0 ,slot ,side))
        (* (* (swizzle scb-g1 :x) (swizzle scb-g0 :y))
           (cache-tap ,atlas (vec2 (swizzle scb-p1 :x) (swizzle scb-p0 :y))
                      ,slot ,side))
        (* (* (swizzle scb-g0 :x) (swizzle scb-g1 :y))
           (cache-tap ,atlas (vec2 (swizzle scb-p0 :x) (swizzle scb-p1 :y))
                      ,slot ,side))
        (* (* (swizzle scb-g1 :x) (swizzle scb-g1 :y))
           (cache-tap ,atlas scb-p1 ,slot ,side)))))

(define-shader-struct cached-ground
  (albedo :vec4)
  (slope :vec4)
  (normal :vec4)
  (grain :vec4)
  (missing :float)
  (texel :float)
  (unpainted :vec4))              ; RGB times deferred share, share in A

;;; The CPU keeps the camera phase in texels, wrapping in double
;;; precision. The interpolated local position preserves subpixel
;;; motion even when the absolute world is tens of kilometres away.
(define-shader-abstraction read-cache-tile (level local xz period footprint)
  `(let* ((density (swizzle ,level :z))
          (global (< density 0.000001))
          (number (swizzle ,level :w))
          (row (floor (* number 0.5)))
          (slot (* (vec2 (- number (* 2.0 row)) row) 512.0))
          (side (if global 1022.0 510.0))
          (coord (if global (* (/ ,xz ,period) side)
                     (+ (swizzle ,level :xy) (* ,local density))))
          (uv (/ (+ slot (* (fract (/ coord side)) side) (vec2 1.0 1.0))
                 (cache-atlas-size)))
          (texel (if global
                     (/ (max (swizzle ,period :x) (swizzle ,period :y)) side)
                     (/ 1.0 (max density 0.000001))))
          (mag (* ,footprint
                  (if global (/ side (min (swizzle ,period :x)
                                          (swizzle ,period :y))) density)))
          ;; Reserve the spline for the coarse rings, where a texel
          ;; can span several pixels. Keep the finer levels crisp.
          (smooth (if (> density 5.0) 0.0
                      (- 1.0 (smoothstep 0.50 1.0 mag))))
          (flat (sample-level cache-albedo linear-clamp uv 0.0))
          (tint (if (> smooth 0.0)
                    (mix flat (sample-cache-bspline cache-albedo coord slot
                                                    side) smooth)
                    flat)))
     (make-cached-ground
       :albedo tint
       :texel texel
       :unpainted (if (defer-road-colour texel) (vec4 (swizzle tint :xyz) 1.0)
                       (vec4 0.0 0.0 0.0 0.0))
       :slope (sample-level cache-slope linear-clamp uv 0.0)
       :normal (sample-level cache-normal linear-clamp uv 0.0)
       :grain (sample-level cache-grain linear-clamp uv 0.0)
       ;; In this band individual features fit the camera's pixel
       ;; footprint but no longer fit a material texel.
       :missing (* (- 1.0 (smoothstep 10.0 22.0 density))
                   (- 1.0 (smoothstep 0.55 1.36 mag))))))

;;; Terrain, road ribbons and distant ground share one selection and
;;; interpolation. Sample the neighbouring ring only in the overlap.
(define-shader-abstraction read-ground-cache (xz period footprint)
  `(let* ((local (swizzle local-position :xz))
          (radius (sqrt (dot local local)))
          (level (cache-tier radius nil))
          (fine (read-cache-tile level local ,xz ,period ,footprint))
          (blend (smoothstep 167.0 244.0 (* radius (swizzle level :z)))))
     (counted-fold (once (if (> blend 0.0) (uint 1) (uint 0)) unused fine)
       (let* ((next (cache-tier radius t))
              (coarse (read-cache-tile next local ,xz ,period ,footprint)))
         (make-cached-ground
           :albedo (mix (cached-ground-albedo fine)
                        (cached-ground-albedo coarse) blend)
           :slope (mix (cached-ground-slope fine)
                       (cached-ground-slope coarse) blend)
           :normal (mix (cached-ground-normal fine)
                        (cached-ground-normal coarse) blend)
           :grain (mix (cached-ground-grain fine)
                       (cached-ground-grain coarse) blend)
           :unpainted (mix (cached-ground-unpainted fine)
                           (cached-ground-unpainted coarse) blend)
           :texel (mix (cached-ground-texel fine)
                       (cached-ground-texel coarse) blend)
           :missing (mix (cached-ground-missing fine)
                         (cached-ground-missing coarse) blend))))))

;;; Lay narrow surfaces over the cached earthwork using the same survey
;;; as the wheels. In the overlap only replace the unpainted fraction:
;;; adding w * (lane - soil) to the blended colour leaves every fine
;;; sample alone. One query suffices even where two coarse rings overlap.
;;; Take the derivatives outside the divergent segment lookup.
(define-shader-abstraction resolve-road (ground bare dx dy xz span foot)
  `(let* ((live (swizzle ,bare :w))
          (want (and (> live 0.0) (< ,foot 10.0)))
          (found (road-search road-segments road-index ,xz want :paint)))
     (only-where (>= (swizzle found :w) 0.0) ,ground
       (let* ((road (road-point road-segments road-index ,xz found))
              (axis (road-point-dir road))
              (left (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
              ;; Project the pixel along and across the road separately.
              ;; A long stride down the lane need not blur both edges.
              (px (swizzle ,dx :xz))
              (py (swizzle ,dy :xz))
              (pixel (road-pixel (vec2 (dot px axis) (dot px left))
                                 (vec2 (dot py axis) (dot py left))))
              (side (road-point-across road))
              (station (road-point-along road))
              (half (road-point-half-width road))
              (shoulder (road-point-shoulder road))
              (edge (max 0.04 (swizzle pixel :y)))
              ;; LINE-COVER can reach 2.5 half-pixels. Fade it out
              ;; before the 11.5 m limit of the road buckets.
              (weight (* live (road-point-found road)
                         (- 1.0 (smoothstep 2.5 4.5 edge))
                         (- 1.0 (smoothstep 5.0 10.0 ,foot)))))
         (only-where (and (> weight 0.0)
                          (< (abs side) (+ half shoulder 0.5 (* 2.5 edge))))
             ,ground
           (let* ((soil (/ (swizzle ,bare :xyz) live))
                  (micro (read-detail detail linear-repeat field-uv
                                      *detail-micro* ,span ,foot))
                  (meso (read-detail detail linear-repeat field-uv
                                     *detail-meso* ,span ,foot))
                  (lane
                    (if (> (road-point-footpath road) 0.5)
                        (footpath-albedo soil ,xz side station half
                                         (road-point-print-style road)
                                         (road-point-passage road)
                                         micro meso edge)
                        (let* ((run (road-run road-index (swizzle found :w)))
                               (look (vec4 (road-cover (abs side) half edge)
                                           0.0 0.0 0.0)))
                          (road-albedo soil side station half shoulder
                                       (road-point-paved road)
                                       (roadbed-where
                                         (< (road-point-paved road) 1.0)
                                         station side half shoulder
                                         (road-point-ground road)
                                         (road-point-cover road))
                                       look
                                       (vec4 0.25 0.0 1.0 0.0) micro meso
                                       edge run pixel 1.0))))
                  (lane (turn-in-soil lane (drive-sweep (swizzle found :yz))
                                      road micro (swizzle meso :x))))
             (+ ,ground (* weight (- lane soil)))))))))

;;; Discard terrain fragments that cross the arched aperture of a rock tunnel
;;; portal while leaving higher mountain overburden completely intact.
;;; TunnelSurface draws to at least the bore length plus 1600 m from
;;; its anchor. A fragment can sit 11.5 m past either end. Keep the
;;; aperture inside that guarantee on both grids and the live path.
(define-shader-abstraction tunnel-portal-cut (xz y)
  `(when (< (dot local-position local-position) (* 1580.0 1580.0))
     (let* ((tp-found (road-nearest road-segments road-index ,xz t)))
       (when (>= (swizzle tp-found :w) 0.0)
         (let* ((tp-road (road-point road-segments road-index ,xz tp-found)))
           (when (> (road-point-tunnel tp-road) 0.5)
             (let* ((tp-half (max (road-point-half-width tp-road) 3.2))
                    (tp-ac (abs (road-point-across tp-road)))
                    (tp-u (clamp (/ tp-ac tp-half) 0.0 1.0))
                    (tp-vault (+ 2.7 (* 2.7 (- 1.0 (* tp-u tp-u)))
                                 (road-point-shoulder tp-road)))
                    (tp-floor (road-point-centre tp-road)))
               (when (and (< tp-ac (+ tp-half 0.18))
                          (> ,y (- tp-floor 2.6))
                          (< ,y (+ tp-floor tp-vault 0.12)))
                 (discard)))))))))

;;; Shade ground or road ribbon from the four-attachment 1024x3072 world-space
;;; material cache.
(define-shader-abstraction shade-ground-cached
    (ribbon-p portal-p &optional painted)
  `(let* ((across (derivative-x local-position))
          (along (derivative-y local-position))
          (footprint (ground-width across along))
          (xz (swizzle world :xz))
          (period (* (swizzle size :xy)
                     (vec2 (swizzle scale :x) (swizzle scale :z))))
          (cached (read-ground-cache xz period footprint))
          (m0 (cached-ground-albedo cached))
          (m1 (cached-ground-slope cached))
          (m2 (cached-ground-normal cached))
          (pool (decode-signed-byte (swizzle m2 :w)))
          (m3 (cached-ground-grain cached))
          (nxz (vec2 (decode-signed-byte (swizzle m2 :x))
                     (decode-signed-byte (swizzle m2 :y))))
          ;; Keep asphalt aggregate at the live footprint. Free the
          ;; fourth slope lane for substrate by evaluating the wind
          ;; flutes only under visible snow, where they are resolved.
          (snow (swizzle m1 :z))
          (flutes
            (only-where (and (> snow 0.0) (< footprint 1.0)) 0.0
              (let* ((span (swizzle period :x))
                     (patch (read-detail detail linear-repeat field-uv
                                         *detail-macro* span footprint))
                     (fleck (read-detail detail linear-repeat field-uv
                                         *detail-meso* span footprint)))
                (swizzle (snow-tone world (swizzle patch :x)
                                    (swizzle fleck :x)) :y))))
          ;; Restore only the part of the 17 m tile that fits in a
          ;; screen pixel but disappeared in the material bake. Using
          ;; the same lattice at both footprints keeps it fixed to the
          ;; ground as the cache scrolls or changes scale.
          (band-w (* (cached-ground-missing cached)
                     (- 1.0 (smoothstep 0.21 0.65 footprint))
                     (- 1.0 (smoothstep 0.15 0.85 snow))
                     (- 1.0 (smoothstep 0.67 0.97 (swizzle m2 :z)))))
          (band-delta
            (only-where (> band-w 0.01) (vec4 0.0 0.0 0.0 0.0)
              (let* ((span (swizzle period :x))
                     (res (max footprint (cached-ground-texel cached)))
                     (here (read-detail detail linear-repeat field-uv
                                        *detail-meso* span footprint))
                     (baked (read-detail detail linear-repeat field-uv
                                         *detail-meso* span res)))
                (* band-w (- here baked)))))
          (substrate (decode-signed-byte (swizzle m1 :w)))
          ;; Blacken only the ground known to be burnt. Filtering the
          ;; flecks before thresholding can erase the ash altogether.
          (burn-w (* band-w (max 0.0 (- 0.0 substrate))
                     (- 1.0 (smoothstep 0.0 0.5 (swizzle m2 :z)))))
          ;; Every tile near enough to use the field program has
          ;; received the full road finish during its material bake.
          (road-colour ,(if painted '(swizzle m0 :xyz)
                           '(resolve-road (swizzle m0 :xyz)
                                          (cached-ground-unpainted cached)
                                          across along xz (swizzle period :x)
                                          footprint)))
          (tint (* road-colour (+ 1.0 (* 0.58 (swizzle band-delta :x)))))
          (restored
            (only-where (> burn-w 0.01) tint
              (let* ((span (swizzle period :x))
                     (grain (read-detail detail linear-repeat field-uv
                                         *detail-micro* span footprint))
                     (patch (read-detail detail linear-repeat field-uv
                                         *detail-macro* span footprint))
                     (fleck (read-detail detail linear-repeat field-uv
                                         *detail-meso* span footprint)))
                (mix tint (burn-colour (swizzle patch :x) (swizzle fleck :x)
                                       (swizzle grain :x)) burn-w))))
          (bank-slope (detail-slope (+ band-delta (vec4 0.5 0.5 0.5 0.5))
                                    *detail-meso*))
          (dry (make-dry-ground
                :path-ground restored
                :base-rough (swizzle m0 :w)
                :dry-slope (+ (decode-slope (swizzle m1 :xy))
                              (* 0.69 (swizzle m3 :x) bank-slope))
                :powder (vec2 snow (* snow flutes))
                :normal (normalize
                         (vec3 (swizzle nxz :x)
                               (sqrt (max 0.0 (- 1.0 (dot nxz nxz))))
                               (swizzle nxz :y)))
                :compaction (swizzle m2 :z)
                :puddle-pot (max 0.0 pool)
                :limestone (max 0.0 (- 0.0 pool))
                :substrate substrate
                :grain-strength (* 0.40 (swizzle m3 :x))
                :closure (swizzle m3 :y)
                :canopy-density (swizzle m3 :z)
                :canopy-warmth (swizzle m3 :w))))
     ,@(when portal-p
         '((tunnel-portal-cut xz (swizzle world :y))))
     (shade-ground-dynamic dry footprint ,ribbon-p period
                           (cached-ground-missing cached))))

;;; Live evaluation of the full ground and road material (for MOPPE_TERRAIN_CACHE=0).
(define-shader-abstraction shade-ground-live (ribbon-p)
  `(let* ((eye (swizzle camera-position :xyz))
          (distance (sqrt (dot (- world eye) (- world eye))))
          (across (derivative-x local-position))
          (along (derivative-y local-position))
          (footprint (ground-width across along))
          (dry (eval-dry-ground (swizzle world :xz) (swizzle world :y) field-uv
                                footprint
                                (- 1.0 (smoothstep 450.0 650.0 distance))
                                nil)))
     ,@(unless ribbon-p
         '((tunnel-portal-cut (swizzle world :xz) (swizzle world :y))))
     (shade-ground-dynamic dry footprint ,ribbon-p nil 0.0)))

;;; Instanced strip quads into the 1024x3072 ground material cache atlas.
;;; Each strip is three vec4s: rect (x0, y0, x1, y1 in atlas pixels), slot
;;; (slot-x, slot-y, active-side, footprint), and window (first texel x, z,
;;; span or 0 for global, road-reach).
(define-shader terrain-bake-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (slot :vec4 :location 0 :interpolation :flat)
               (window :vec4 :location 1 :interpolation :flat))
     :resources ((strips :storage-buffer :binding 5 :element :vec4)))
  (let* ((base (* instance-index (uint 3)))
         (rect (buffer-element strips base))
         (s (buffer-element strips (+ base (uint 1))))
         (w (buffer-element strips (+ base (uint 2))))
         (right (or (= vertex-index (uint 1)) (= vertex-index (uint 3))
                    (= vertex-index (uint 4))))
         (bottom (or (= vertex-index (uint 2)) (= vertex-index (uint 4))
                     (= vertex-index (uint 5))))
         (px (if right (swizzle rect :z) (swizzle rect :x)))
         (py (if bottom (swizzle rect :w) (swizzle rect :y)))
         ;; Luv's clip space is y-down, with (-1,-1) at the top left.
         (ndc (- (* (/ (vec2 px py) (cache-atlas-size)) 2.0) (vec2 1.0 1.0))))
    (set-output clip-position (vec4 ndc 0.0 1.0))
    (set-output slot s)
    (set-output window w)))

(define-shader terrain-bake-fragment
    (:stage :fragment
     :inputs ((slot :vec4 :location 0 :interpolation :flat)
              (window :vec4 :location 1 :interpolation :flat)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((albedo-rough :vec4 :location 0)
               (slope-powder :vec4 :location 1)
               (normal-wet :vec4 :location 2)
               (grain-strength :vec4 :location 3))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (detail :texture-2d :binding 3)
                 (more-plants :texture-2d :binding 4)
                 (plants :texture-2d :binding 5)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (closure :texture-2d :binding 9)
                 (litter :texture-2d :binding 10)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
                 (water-levels :texture-2d :binding 14)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (linear-repeat :sampler :binding 1)))
  (let* ((extent (swizzle size :xy))
         (period (* extent (vec2 (swizzle scale :x) (swizzle scale :z))))
         ;; Resolve the physical slot to an integer world texel before
         ;; scaling to metres. Repainting an old strip reproduces exactly
         ;; the same addresses, including both mirror borders.
         (side (swizzle slot :z))
         (at (- (swizzle pixel :xy) (swizzle slot :xy) (vec2 1.0 1.0)))
         (origin (swizzle window :xy))
         (wrapped (- at (* (floor (/ (- at origin) side)) side)))
         (span (swizzle window :z))
         (baked-xz (if (> span 0.0)
                       (* wrapped (swizzle slot :w))
                       (* (/ wrapped side) period)))
         (baked-uv (/ baked-xz period))
         (baked-y (* (if (> span 0.0)
                         (ground-height-between heights fine-heights
                                                (* baked-uv extent) extent)
                         (height-between heights (* baked-uv extent) extent))
                     (swizzle scale :y)))
         (dry (eval-dry-ground baked-xz baked-y baked-uv (swizzle slot :w)
                               (swizzle window :w) t))
         (n (dry-ground-normal dry))
         (p (dry-ground-powder dry)))
    (set-output albedo-rough (vec4 (dry-ground-path-ground dry)
                                   (dry-ground-base-rough dry)))
    (set-output slope-powder (vec4 (encode-slope (dry-ground-dry-slope dry))
                                   (swizzle p :x)
                                   (encode-signed-byte
                                    (dry-ground-substrate dry))))
    ;; Rain only pools above normal.y = 0.978. The limestone beds
    ;; have faded at 0.94. Opposite signs of the same filtered lane
    ;; carry them, leaving room for the original four attachments.
    (set-output normal-wet (vec4 (encode-signed-byte (swizzle n :x))
                                 (encode-signed-byte (swizzle n :z))
                                 (dry-ground-compaction dry)
                                 (encode-signed-byte
                                   (- (dry-ground-puddle-pot dry)
                                      (dry-ground-limestone dry)))))
    (set-output grain-strength (vec4 (clamp (* (dry-ground-grain-strength dry)
                                               2.5)
                                            0.0 1.0)
                                     (dry-ground-closure dry)
                                     (dry-ground-canopy-density dry)
                                     (dry-ground-canopy-warmth dry)))))

(define-shader-program terrain-bake
  :vertex terrain-bake-vertex
  :fragment terrain-bake-fragment)

(defmacro define-terrain-fragment (name portal-p)
  `(define-surface-fragment ,name
    (:stage :fragment
     :inputs ((raster :vec4 :built-in :frag-coord)
              (world :vec3 :location 0)
              (local-position :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (scree-counts :storage-buffer :binding 13 :element :uint)
                 (scree-shapes :storage-buffer :binding 14 :element :vec4)
                 (weather :uniform-block :binding 7 :members #.*rain*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (cache :uniform-block :binding 5 :members #.*ground-cache*)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (detail :texture-2d :binding 3)
                 (cache-albedo :texture-2d :binding 4)
                 (cache-slope :texture-2d :binding 5)
                 (cache-normal :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (cache-grain :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (snow-pack :texture-2d :binding 13)
                 (water-levels :texture-2d :binding 14)
                 (shore-surf :texture-2d :binding 15)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
    (shade-ground-cached nil ,portal-p)))

;;; Keep ordinary hills opaque. Even a conditional discard costs the
;;; hidden-surface pass on tile renderers, including behind a whole ridge.
(define-terrain-fragment terrain-fragment nil)
(define-terrain-fragment terrain-portal-fragment t)

(define-shader-program terrain
  :vertex terrain-vertex
  :fragment terrain-fragment)
(define-shader-program terrain-guided
  :vertex terrain-vertex
  :fragment terrain-fragment-guided)

;;; Coarser geometry saves the fine atlas and road queries. The material
;;; still belongs to the ground. A distant grid can fill a long lens, and
;;; even a small change of roughness lights up a whole rectangular patch.
(define-shader-program terrain-far
  :vertex terrain-far-vertex
  :fragment terrain-fragment)
(define-shader-program terrain-far-guided
  :vertex terrain-far-vertex
  :fragment terrain-fragment-guided)

(define-shader-program terrain-portal
  :vertex terrain-vertex
  :fragment terrain-portal-fragment)
(define-shader-program terrain-portal-guided
  :vertex terrain-vertex
  :fragment terrain-portal-fragment-guided)
(define-shader-program terrain-far-portal
  :vertex terrain-far-vertex
  :fragment terrain-portal-fragment)
(define-shader-program terrain-far-portal-guided
  :vertex terrain-far-vertex
  :fragment terrain-portal-fragment-guided)

(define-surface-fragment terrain-live-fragment
    (:stage :fragment
     :inputs ((raster :vec4 :built-in :frag-coord)
              (world :vec3 :location 0)
              (local-position :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (scree-counts :storage-buffer :binding 13 :element :uint)
                 (scree-shapes :storage-buffer :binding 14 :element :vec4)
                 (weather :uniform-block :binding 7 :members #.*rain*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (sky-gi :texture-2d :binding 10)
                 (detail :texture-2d :binding 3)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (plants :texture-2d :binding 5)
                 (more-plants :texture-2d :binding 4)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
                 (snow-pack :texture-2d :binding 13)
                 (water-levels :texture-2d :binding 14)
                 (shore-surf :texture-2d :binding 15)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (shade-ground-live nil))

(define-shader-program terrain-live
  :vertex terrain-live-vertex
  :fragment terrain-live-fragment)
(define-shader-program terrain-live-guided
  :vertex terrain-live-vertex
  :fragment terrain-live-fragment-guided)

;;; -- the road ribbon --------------------------------------------------------
;;;
;;; Near the camera each built road has a mitred strip. Paved strips have
;;; columns on both sides of their bevel so the bitumen, stone shoulder and
;;; toe have a silhouette even at grazing angles. Gravel uses the grid for
;;; its crown and wheel ruts. The terrain carries the tread farther away.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *ribbon*
    '((grid :vec4))))              ; rows, columns, unused, unused

;;; X stands above the formation. Y records how much of that height
;;; came from the wheels, so the small triangles underfoot can replace
;;; exactly that part of their parent's plane. A tyre hollow is a bit
;;; narrower than one column of the survey.
(define-shader-function road-relief
    (along across half-width shoulder paved soil cover)
  (if (> paved 0.0)
      (let* ((on (vec2 along across))
             (level (paved-section along across half-width shoulder))
             (look (asphalt-look
                     (asphalt along across half-width along 0.06 1.0)))
             (heave (* 0.006 (- (value-noise (* on (vec2 0.21 0.5))) 0.5)))
             (bump (* (swizzle look :x) (+ heave (* -0.034 (swizzle look :w)))))
             (rut (if (<= (abs across) (- half-width 0.055))
                      (- level 0.145) 0.0)))
        (vec2 (+ level bump) rut))
      ;; The survey's rows are too far apart to carry a root.
      (let* ((bed (roadbed-at along across half-width shoulder soil cover)))
        (vec2 (- (roadbed-height bed) (roadbed-knot bed)) 0.0))))

;;; The shared parent of a road bank, a pasture window, individual
;;; blades and the middle-distance meadow. Grid coordinates are in
;;; terrain texels, including the quarter steps. A distant patch can
;;; lose the road query as its parent becomes the uncut height field.
(define-shader-abstraction survey-height (point surface &optional grading)
  `(let* ((g ,point)
          (spacing (vec2 (swizzle scale :x) (swizzle scale :z)))
          (stride 0.25)
          (extent (swizzle size :xy))
          (field-height (ground-height-between heights fine-heights g extent))
          (ground-xz (* g spacing))
          (from-camera (- ground-xz (swizzle camera-position :xz)))
          (formed ,(if grading
                       `(let* ((d (sqrt (dot from-camera from-camera)))
                               (raw (vec2 field-height 0.0))
                               (reach ,grading))
                          (only-where (< d (swizzle reach :y)) raw
                            (mix (terrain-road-height) raw
                                 (smoothstep (swizzle reach :x)
                                             (swizzle reach :y) d))))
                       '(terrain-road-height)))
          (own-y (* (swizzle formed :x) (swizzle scale :y)))
          (top ,(if (eq surface :floor)
                    '(let* ((blend 0.0)
                            (grid g)
                            (road-weight (swizzle formed :y))
                            (pitch (* stride (swizzle scale :x))))
                       (terrain-weather-height :near))
                    'own-y)))
     top))

;;; Height of the triangle the near terrain actually draws at the batter.
;;; A road cutting can be metres below the unformed field on a coarse map.
(define-shader-abstraction ribbon-bank-height (xz)
  `(let* ((spacing (vec2 (swizzle scale :x) (swizzle scale :z)))
          (stride 0.25)
          (local (/ ,xz (* stride spacing)))
          (cell (floor local))
          (f (fract local))
          (upper (> (+ (swizzle f :x) (swizzle f :y)) 1.0))
          (wx (if upper (- 1.0 (swizzle f :y)) (swizzle f :x)))
          (wz (if upper (- 1.0 (swizzle f :x)) (swizzle f :y))))
     (counted-fold (k (uint 3) y 0.0)
       (let* ((corner (if (= k (uint 0)) (vec2 1.0 0.0)
                          (if (= k (uint 1)) (vec2 0.0 1.0)
                              (if upper (vec2 1.0 1.0) (vec2 0.0 0.0)))))
              (weight (if (= k (uint 0)) wx
                          (if (= k (uint 1)) wz (- 1.0 wx wz))))
              (node (* (+ cell corner) stride))
              (top (survey-height node :bank)))
         (+ y (* weight top))))))

;;; One control vertex. The ordinary ribbon and the local subdivision
;;; pass both start with this survey, including ties at a junction.
(define-shader-struct ribbon-node
  (location :vec4)
  (lane :vec4)
  ;; W records a path tag, the segment on gravel, or the share
  ;; carrying the neighbouring paint on a paved crossing.
  (measure :vec4)
  (history :vec4))

(define-shader-abstraction ribbon-control ()
  `(let* ((columns (uint (swizzle grid :y)))
         (row (float (/ vertex-index columns)))
         (column (float (mod vertex-index columns)))
         (along-t (/ row (- (swizzle grid :x) 1.0)))
         (inst (buffer-element ribbon-instances instance-index))
         (seg (swizzle inst :x))
         (base (* (uint seg) (uint 3)))
         (ends (buffer-element road-segments base))
         (bends (buffer-element road-segments (+ base (uint 2))))
         (inst-half (if (> (swizzle bends :z) 0.0)
                        (swizzle bends :z)
                        (swizzle road-shape :x)))
         (inst-shoulder (if (> (swizzle bends :w) 0.0)
                            (swizzle bends :w)
                            (swizzle road-shape :y)))
         (inst-span (+ inst-half inst-shoulder))
         ;; Columns run from left to right, as the terrain's run along x.
         (side (- 1.0 (* 2.0 (/ column (- (swizzle grid :y) 1.0)))))
         (half-columns (* 0.5 (- (swizzle grid :y) 1.0)))
         (station (* (abs side) half-columns))
         (top-end (- half-columns 8.0))
         (segment-info (buffer-element road-segments (+ base (uint 1))))
         (on-deck (= (swizzle segment-info :w) 2.0))
         (road-kind (swizzle inst :w))
         (path (= road-kind 1.0))
         ;; Reserve one interval for the asphalt face, four for the
         ;; shoulder, and three to seat the batter through the field mesh.
         (bevel (clamp (- station top-end) 0.0 1.0))
         (shoulder-t (clamp (/ (- station top-end 1.0) 4.0) 0.0 1.0))
         ;; A benched trail has no kerb. Give the bank six columns and
         ;; spread its toe over 2.4 m, enough for a coarse hillside.
         (steps (if path 6.0 3.0))
         (tread-end (- half-columns steps))
         (batter-t (if on-deck 0.0 (clamp (/ (- station tread-end) steps) 0.0 1.0)))
         (blend (swizzle road-shape :w))
         (batter-out (* blend (if path 1.6 1.0) batter-t))
         (paved-across (+ (* (min (/ station top-end) 1.0) (- inst-half 0.055))
                          (* bevel 0.11) (* shoulder-t (- inst-shoulder 0.055))
                          batter-out))
         ;; A narrow track needs the same closure into the hillside as
         ;; an asphalt lane. A bridge alone ends square at its parapet.
         (gravel-across (+ (* inst-span
                              (min 1.0 (/ station tread-end)))
                           batter-out))
         (across (* (- (* 2.0 (step 0.0 side)) 1.0)
                    (if (= road-kind 3.0) paved-across
                        (if on-deck (* (abs side) inst-span) gravel-across))))
         (start (swizzle ends :xy))
         (finish (swizzle ends :zw))
         (dir (- finish start))
         (unit (/ dir (sqrt (max (dot dir dir) 1.0e-12))))
         (left (vec2 (* -1.0 (swizzle unit :y)) (swizzle unit :x)))
         ;; Sweep each section normal to the arc. On an exceptional
         ;; tight pad or straight deck keep the square mitre footprint.
         (len (sqrt (max (dot dir dir) 1.0e-12)))
         (curved (road-can-bow len (swizzle bends :xy) road-kind))
         (arc (if curved (road-arc len (swizzle bends :xy) along-t)
                         (vec2 0.0 0.0)))
         ;; Both ends use the full mitre even where just one of
         ;; two neighbouring sections can bow. Interpolate back to
         ;; a unit normal in the middle of the arc.
         (normal (if curved
                     (let* ((axis (- left (* unit (swizzle arc :y))))
                            (d (min along-t (- 1.0 along-t))))
                       (mix axis (normalize axis) (smoothstep 0.0 0.36 d)))
                     (let* ((a (normalize (+ left (* unit (swizzle bends :x)))))
                            (b (normalize (- left (* unit (swizzle bends :y)))))
                            (mitre (normalize (mix a b along-t))))
                       (/ mitre (max (dot mitre left) 0.5)))))
         (local (+ (* dir along-t) (* left (swizzle arc :x))
                   (* normal across)))
         (xz (+ start local (swizzle inst :yz)))
         (found (road-search road-segments road-index xz (not on-deck)
                             :ribbon))
         (road (road-point road-segments road-index xz found))
         (seg-shape (vec4 (road-point-half-width road)
                          (road-point-shoulder road)
                          (swizzle road-shape :z)
                          (swizzle road-shape :w)))
         (road-across (road-point-across road))
         (built (* (road-point-found road) (- 1.0 (road-point-footpath road))))
         (surface (road-relief (road-point-along road) road-across
                               (swizzle seg-shape :x) (swizzle seg-shape :y)
                               (road-point-paved road) (road-point-ground road)
                               (road-point-cover road)))
         (relief (swizzle surface :x))
         (tread-edge (+ (swizzle seg-shape :x) (swizzle seg-shape :y)))
         (section (+ (road-tread-height (road-point-centre road)
                                        road-across seg-shape) relief))
         (apron (road-apron xz found road section nil))
         (junction (graded-apron-section apron))
         (bench (road-point-bench road))
         ;; A race course has no ground survey, only its own two lines.
         (course (* bench (road-point-footpath road)))
         (tread (if (> bench 0.5)
                    (+ (bench-level xz road) (* relief (- 1.0 course)))
                    (+ section (swizzle junction :x))))
         ;; Use the winning section even where a path crosses a track.
         ;; Beyond the winning shoulder, blend into its actual triangle
         ;; instead of carrying the track's height across the whole path.
         ;; Match RoadSurface::section at a free end and at the instant
         ;; the trail wins the road search on leaving a carriageway.
         (out (- (abs road-across) tread-edge))
         (support
           (if (> bench 0.5)
               (let* ((run (road-run road-index (swizzle found :w)))
                      (along (road-point-along road))
                      (to-end (if (> run 0.0) (min along (- run along)) 1.0e6))
                      (gap (- (swizzle found :y) (swizzle found :x))))
                 (smoothstep 0.0 blend (min gap to-end)))
               1.0))
         (toe (* blend (mix 1.0 1.6 bench)))
         ;; A road has a sloping verge but a deck ends square. Bring
         ;; the fill back to the width of the abutment over the last
         ;; two metres. The shoulder itself stays at its surveyed grade.
         ;; Use the approach's flags, even where the deck wins the tie.
         (return-edge
           (only-where (and (not path) (not on-deck) (> batter-t 0.0))
               1.0
             (let* ((data (buffer-element road-index
                                          (+ (road-data seg) (uint 2))))
                    (join (shift-right data (uint 30)))
                    (start (if (= (logand join (uint 1)) (uint 1))
                               along-t 1.0))
                    (end (if (>= join (uint 2)) (- 1.0 along-t) 1.0))
                    (span (max 0.001 (min len 2.0)))
                    (away (smoothstep 0.0 span (* len (min start end)))))
               (mix (- 1.0 (smoothstep 0.0 0.5 batter-out)) 1.0 away))))
         (hold (* return-edge support (- 1.0 (smoothstep 0.0 toe out))))
         ;; A benched trail may end midway through the paving. Set
         ;; its last few centimetres into the same terrain triangles
         ;; as the flags on the other side. Leave deep cuts alone.
         (joint
           (only-where (and path (> (swizzle (representation rain) :y) 0.5))
             0.0
             (let* ((p (- (vec3 (swizzle xz :x) tread (swizzle xz :y))
                          (swizzle camera-position :xyz)))
                    (margin (flag-bed-margin (flag-street p))))
               (* (smoothstep -0.78 -0.01 margin)
                  (- 1.0 (smoothstep 16.0 22.0 (sqrt (dot p p))))))))
         (seated
           (if (and (not on-deck) (or (< hold 0.9999) (> joint 0.0)))
               (let* ((bank (ribbon-bank-height xz))
                      (path-y (mix (- bank 0.06) tread hold))
                      (delta (- path-y bank)))
                 (- path-y (* joint (- 1.0 (smoothstep 0.12 0.22 delta))
                              (clamp (+ delta 0.007) 0.0 0.091))))
               tread))
         ;; Exactly on the shared mitre, the deck wins the road query.
         ;; Its zero 'built' would otherwise discard almost the entire
         ;; last row of the approach. Keep that row, level with the deck.
         ;; A separate road passing under the span must still disappear.
         (abutting (and (or (> (road-point-deck road) 0.5)
                            (> (road-point-tunnel road) 0.5))
                        (or (= along-t 0.0) (= along-t 1.0))
                        (<= (abs across) inst-span)
                        (< (abs (- (road-point-centre road)
                                   (mix (swizzle segment-info :x)
                                        (swizzle segment-info :y) along-t)))
                           0.20)))
         (height (if on-deck (mix (swizzle segment-info :x)
                                  (swizzle segment-info :y) along-t)
                     (if abutting (road-point-centre road) seated)))
         (position (vec3 (swizzle xz :x) height (swizzle xz :y)))
         (passage (only-where (> course 0.5) (uint 0)
                    (buffer-element road-index (+ (road-data seg) (uint 3)))))
         ;; Deck and unbuilt portions clip out just as on the coarse
         ;; grid. Keep the deck flag available to the material.
         (lift (if on-deck 1.0
                   (if abutting 0.01
                       (mix -1.0 (max relief 0.01) (max built bench)))))
         ;; Positive for bitumen, negative for loose aggregate.
         (layer
           (if (or on-deck abutting) (if (= road-kind 3.0) 1.0 -1.0)
               (if (> (dot unit (road-point-dir road)) 0.85)
                   (if (= road-kind 3.0)
                       (* built (road-point-paved road))
                       (* -1.0 built (- 1.0 (road-point-paved road))))
                   0.0)))
         ;; At the overlap two meshes can alternate on the same grade.
         ;; Give both the distance to the winning edge. A crossing
         ;; carries the shared markings below, plus its own close stone.
         (crossing (if (and (= road-kind 3.0) (= layer 0.0)
                            (> built 0.5) (> (road-point-paved road) 0.5))
                       (smoothstep 0.45 0.95 (swizzle junction :w)) 0.0))
         (seal (- (abs road-across) (road-point-half-width road)))
         (wider (max 0.0 (- (abs across) inst-half seal)))
         (width (+ inst-half (graded-apron-flare apron)
                   (* crossing wider)))
         (kept (if (or abutting on-deck (<= layer 0.0)) 0.0
                   (- 1.0 (swizzle junction :w))))
         (station-m (swizzle segment-info :z)))
    (make-ribbon-node
      :location (vec4 (- position (swizzle camera-position :xyz)) lift)
      ;; Keep a segment's coordinates continuous through a closing
      ;; mitre. At crossings the shared ground takes over the overlap.
      :lane (vec4 (if (= (swizzle found :w) seg)
                      (road-point-along road)
                      (+ station-m (* along-t len)))
                  across width (+ layer crossing))
      ;; A 300 km odometer cannot measure a stripe's pixel footprint.
      ;; Unwrap its phase along just this one survey chord.
      :measure (vec4 (road-run road-index seg)
                     (+ (* 9.0 (fract (/ station-m 9.0))) (* along-t len))
                     inst-shoulder (if (> course 0.5)
                                       (path-tag (tread-print passage))
                                       (if (= road-kind 3.0) crossing seg)))
      ;; Store the paved displacement in units of 8 mm. Interpolating
      ;; through a path end then mixes bounded quantities in both uses.
      :history (vec4 (road-point-dir road)
                     (if (> course 0.5)
                         (tread-passage passage)
                         (vec2 (if (< layer 0.0)
                                   ;; A joined mouth, a deck or another
                                   ;; road's station has no finer shape.
                                   (pack-bed-relief relief
                                     (if (or on-deck abutting
                                             (not (= (swizzle found :w) seg)))
                                         0.0
                                         (* hold (- 1.0 (swizzle junction :w)))))
                                   (* 125.0 kept (swizzle surface :y)))
                               ;; On loose roads defer to the mixed
                               ;; soils of the turn, on tar preserve
                               ;; the joint pavement at crossings.
                               (if (and (< layer 0.0) (not on-deck))
                                   (swizzle found :z) kept)))))))

(define-shader-abstraction project-ribbon (node)
  `(let* ((site ,node)
          (relative (swizzle (ribbon-node-location site) :xyz))
          (eye (swizzle camera-position :xyz))
          (previous (swizzle previous-camera-position :xyz))
          (position (+ relative eye))
          (current (* view-proj (vec4 relative 1.0)))
          (period (* (swizzle size :xy) (swizzle scale :xz))))
     (set-output clip-position (clip current (swizzle temporal :zw)))
     (set-output world position)
     (set-output local-position relative)
     (set-output field-uv (/ (swizzle position :xz) period))
     (set-output here current)
     (set-output then (* previous-view-proj
                         (vec4 (+ relative (- eye previous)) 1.0)))
     (set-output lift (swizzle (ribbon-node-location site) :w))
     (set-output paving (ribbon-node-lane site))
     (set-output run-info (ribbon-node-measure site))
     (set-output way (ribbon-node-history site))))

(define-shader road-ribbon-vertex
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
                 (weather :uniform-block :binding 7 :members #.*rain*)
                 (ribbon :uniform-block :binding 2 :members #.*ribbon*)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (ribbon-instances :storage-buffer :binding 6 :element :vec4)))
  (project-ribbon (ribbon-control)))

(defmacro define-ribbon-fragment (name &body body)
  `(define-surface-fragment ,name
    (:stage :fragment
     :inputs ((raster :vec4 :built-in :frag-coord)
              (world :vec3 :location 0)
              (local-position :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4)
              (lift :float :location 5 :clip-min 0.004)
              (paving :vec4 :location 6)
              (run-info :vec4 :location 7)
              (way :vec4 :location 8))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (nodes :storage-buffer :binding 8 :element :vec4)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (scree-counts :storage-buffer :binding 13 :element :uint)
                 (scree-shapes :storage-buffer :binding 14 :element :vec4)
                 (weather :uniform-block :binding 7 :members #.*rain*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (cache :uniform-block :binding 5 :members #.*ground-cache*)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (detail :texture-2d :binding 3)
                 (cache-albedo :texture-2d :binding 4)
                 (cache-slope :texture-2d :binding 5)
                 (cache-normal :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (cache-grain :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (snow-pack :texture-2d :binding 13)
                 (water-levels :texture-2d :binding 14)
                 (shore-surf :texture-2d :binding 15)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
     ,@body))

(define-ribbon-fragment road-ribbon-fragment
  (shade-ground-cached t nil))

;;; RIBBON-CONTROL only emits a positive layer on a paved ribbon.
;;; Unsealed ribbons have no bridge flag, even at an abutment. Keep
;;; the real clip distance and the full signed lane for the gravel.
(define-ribbon-fragment loose-fragment
  (let* ((lift 0.01))
    (shade-ground-cached :loose nil t)))

;;; The camera's field survey only carries an ungraded footpath.
;;; Make FLOOR-CONTROL's constant lanes visible to the compiler so it
;;; can drop asphalt, bridge decks and the graded road cross-section.
(define-ribbon-fragment field-fragment
  (let* ((lift 0.01)
         (paving (vec4 (swizzle paving :xyz) 0.0))
         (run-info (vec4 (swizzle run-info :xy) -1.0 (swizzle run-info :w))))
    (shade-ground-cached t nil t)))

(define-shader-program road-ribbon
  :vertex road-ribbon-vertex
  :fragment road-ribbon-fragment)
(define-shader-program road-ribbon-guided
  :vertex road-ribbon-vertex
  :fragment road-ribbon-fragment-guided)

(define-surface-fragment road-ribbon-live-fragment
    (:stage :fragment
     :inputs ((raster :vec4 :built-in :frag-coord)
              (world :vec3 :location 0)
              (local-position :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4)
              (lift :float :location 5 :clip-min 0.004)
              (paving :vec4 :location 6)
              (run-info :vec4 :location 7)
              (way :vec4 :location 8))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (nodes :storage-buffer :binding 8 :element :vec4)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (scree-counts :storage-buffer :binding 13 :element :uint)
                 (scree-shapes :storage-buffer :binding 14 :element :vec4)
                 (weather :uniform-block :binding 7 :members #.*rain*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (sky-gi :texture-2d :binding 10)
                 (detail :texture-2d :binding 3)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (plants :texture-2d :binding 5)
                 (more-plants :texture-2d :binding 4)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
                 (snow-pack :texture-2d :binding 13)
                 (water-levels :texture-2d :binding 14)
                 (shore-surf :texture-2d :binding 15)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (shade-ground-live t))

(define-shader-program road-ribbon-live
  :vertex road-ribbon-vertex
  :fragment road-ribbon-live-fragment)
(define-shader-program road-ribbon-live-guided
  :vertex road-ribbon-vertex
  :fragment road-ribbon-live-fragment-guided)

(define-shader terrain-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((caster :uniform-block :binding 0 :members #.*caster*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (chunk-origins :storage-buffer :binding 6 :element :vec4)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (frame :uniform-block :binding 5 :members #.*frame*)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)))
  (let* ((row-length (uint (swizzle placement :w)))
         (stride (swizzle placement :z))
         (origin (buffer-element chunk-origins instance-index))
         (grid (+ (swizzle origin :xy)
                  (* (vec2 (float (mod vertex-index row-length))
                           (float (/ vertex-index row-length)))
                     stride)))
         (ground-xz (+ (* grid (vec2 (swizzle scale :x) (swizzle scale :z)))
                       (swizzle origin :zw)))
         (extent (swizzle size :xy))
         (field-height (if (<= stride 1.0)
                           (ground-height-between heights fine-heights grid extent)
                           (height-at heights grid extent)))
         ;; Cast from the same cut as the visible ground. The uncut field
         ;; can stand above the rider and shade an open road. The roadbed
         ;; fade follows the eye even when the light's focus leads it.
         (from-camera (- ground-xz (swizzle camera-position :xz)))
         (height (if (< stride 1.0)
                     (swizzle (terrain-road-height) :x)
                     field-height))
         (clearance (field-clearance ground-xz stride
                                     (* stride (swizzle scale :x))))
         (point (vec3 (swizzle ground-xz :x)
                      (- (* height (swizzle scale :y)) clearance)
                      (swizzle ground-xz :y))))
    (set-output clip-position
                (clip (* light-view
                         (vec4 (- point (swizzle focus :xyz)) 1.0))
                      (vec2 0.0 0.0)))))

(define-shader-program terrain-shadow
  :vertex terrain-shadow-vertex)

;;; Blit one 256x256 refined fine height tile into its toroidal slot inside the
;;; 2048x2048 R32F fine-heights atlas (zero CPU/GPU shared-texture hazard).
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *fine-blit*
    '((rect :vec4)))) ; slot_px_x, slot_px_y, tile_side, atlas_side

(define-shader fine-tile-blit-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((blit :uniform-block :binding 0 :members #.*fine-blit*)))
  (let* ((right (or (= vertex-index (uint 1)) (= vertex-index (uint 3))
                    (= vertex-index (uint 4))))
         (bottom (or (= vertex-index (uint 2)) (= vertex-index (uint 4))
                     (= vertex-index (uint 5))))
         (px (+ (swizzle rect :x) (if right (swizzle rect :z) 0.0)))
         (py (+ (swizzle rect :y) (if bottom (swizzle rect :z) 0.0)))
         (inv (/ 2.0 (swizzle rect :w)))
         (nx (- (* px inv) 1.0))
         (ny (- (* py inv) 1.0)))
    (set-output clip-position (vec4 nx ny 0.0 1.0))))

(define-shader fine-tile-blit-fragment
    (:stage :fragment
     :inputs ((pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((blit :uniform-block :binding 0 :members #.*fine-blit*)
                 (samples :storage-buffer :binding 1 :element :float)))
  (let* ((lx (- (uint (floor (swizzle pixel :x))) (uint (swizzle rect :x))))
         (lz (- (uint (floor (swizzle pixel :y))) (uint (swizzle rect :y))))
         (side (uint (swizzle rect :z)))
         (h (buffer-element samples (+ (* lz side) lx))))
    (set-output color (vec4 h 0.0 0.0 1.0))))

(define-shader-program fine-tile-blit
  :vertex fine-tile-blit-vertex
  :fragment fine-tile-blit-fragment)
