;;; -- distant forest stands ------------------------------------------------
;;;
;;; Three camera-centred grids of 16, 32 and 64 m stands. Each samples
;;; ecology, height and species from the world's stand raster. The
;;; grid partitions the work. Overlapping crowns can grow beyond it.
;;;
;;; Store a local terrain plane and a 4x4x4 occupancy mask for light.
;;; Each column carries a species and two more bits of height. That
;;; places its crown within 1/16 of the stand's vertical range without
;;; increasing the 64-byte record.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *stand-cull*
    '((view :mat4)                 ; world-relative view-proj for frustum cull
      (eye :vec4)                  ; camera xyz, w: focal_scale
      (cull :vec4)                 ; side plane lengths xy, max_bricks, have_stand
      (origins :vec4)              ; L1 origin_x, origin_z, L2 origin_x, origin_z
      (origins-hi :vec4)))         ; L3 origin xy, tiles per metre zw

  (defparameter *stand-draw*
    '((ring-info :vec4))))         ; x: ring brick base, y: ring capacity

;;; Deterministic integer-cell hash in [0, 1) anchored to world cell coords.
(define-shader-function stand-cell-hash (cx cz salt)
  (let* ((ux (bit-cast :uint cx))
         (uz (bit-cast :uint cz))
         (h (tree-mix (logxor (* ux (uint #x9e3779b9))
                              (logxor (* uz (uint #x85ebca6b))
                                      (* salt (uint #xc2b2ae35)))))))
    (/ (+ (float (logand h (uint #x00ffffff))) 0.5) 16777216.0)))

;;; Nested stratified samples. Every 16 m square chooses a path down
;;; to one of its sixteen 4 m cells. An 8 m quadrant uses the same
;;; low bit on each axis, so four child crowns share one exact centre,
;;; species draw and seed with their parent. Jitter inside the finest
;;; cell only. The builder and the draw call this with the same corner.
(define-shader-function stand-anchor (corner size-m)
  (let* ((block (floor (* corner 0.0625)))
         (bx (bit-cast :uint (int (swizzle block :x))))
         (bz (bit-cast :uint (int (swizzle block :y))))
         (key (tree-mix (logxor (* bx (uint #x9e3779b9))
                                (* bz (uint #x85ebca6b)))))
         (path (vec2 (float (logand key (uint 3)))
                     (float (logand (shift-right key (uint 2)) (uint 3)))))
         (offset (* (fract (/ (* path 4.0) size-m)) size-m))
         (origin (+ corner offset))
         (cx (bit-cast :uint (int (swizzle origin :x))))
         (cz (bit-cast :uint (int (swizzle origin :y))))
         (seed (tree-mix (logxor (* cx (uint #x7feb352d))
                                 (* cz (uint #x846ca68b)))))
         (jit (vec2 (byte-of seed (uint 0)) (byte-of seed (uint 8))))
         (centre (+ origin (+ (vec2 0.1 0.1) (* jit 3.8)))))
    (vec4 centre (byte-of seed (uint 16)) (byte-of seed (uint 24)))))

;;; Adjacent octaves evaluate this on the very same parent. The width
;;; fits inside the 256x256 rings even at the maximum focal distance.
(define-shader-function stand-transition (dist radius cx cz)
  (let* ((stagger (+ 0.95 (* 0.10 (stand-cell-hash cx cz (uint 17)))))
         (at (* radius stagger)))
    (smoothstep (* 0.94 at) (* 1.06 at) dist)))

;;;   b0: (x0, z0, span_m, peak_h_m)
;;;   b1: (g0, gx, gz, handoff_mode)   ; L1 availability, -1=mid, -2=outer
;;;   b2: (bits(occ_lo), bits(occ_hi), bits(species), bits(height))
;;;   b3: (birch_share, autumn_val, moisture, signed_octave_threshold)
(define-shader stand-brick-cull-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (stand :uniform-block :binding 2 :members #.*stand-cull*)
                 (hzb-info :uniform-block :binding 3 :members #.*hzb-cull*)
                 (bricks :storage-buffer :binding 4 :element :vec4
                         :access :read-write)
                 (arguments :storage-buffer :binding 5 :element :uint
                            :access :read-write)
                 (hzb :storage-buffer :binding 6 :element :float)
                 (loaded :storage-buffer :binding 7 :element :float)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (ground :texture-2d :binding 2)
                 (landscape :texture-2d :binding 3)
                 (canopy-species :texture-2d :binding 7)
                 (closure :texture-2d :binding 9)
                 (water-levels :texture-2d :binding 14)
                 (linear-repeat :sampler :binding 1)))
  (let* ((gx (swizzle invocation :x))
         (gz (swizzle invocation :y))
         (ring (swizzle invocation :z)))
    (when (and (< gx (uint 256)) (< gz (uint 256)) (< ring (uint 3))
               (> (swizzle cull :w) 0.5))
      (let* ((is-l1 (= ring (uint 0)))
             (is-l2 (= ring (uint 1)))
             (span (if is-l1 16.0 (if is-l2 32.0 64.0)))
             (org-x (if is-l1 (swizzle origins :x)
                        (if is-l2 (swizzle origins :z)
                            (swizzle origins-hi :x))))
             (org-z (if is-l1 (swizzle origins :y)
                        (if is-l2 (swizzle origins :w)
                            (swizzle origins-hi :y))))
             ;; Integer world cell index (snapped to world grid, never drifts).
             (cx (+ (int org-x) (int gx)))
             (cz (+ (int org-z) (int gz)))
             ;; Parent integer cell index (2x2 child block shares one parent).
             (px-i (int (floor (* (float cx) 0.5))))
             (pz-i (int (floor (* (float cz) 0.5))))
             (grid-x (* (float cx) span))
             (grid-z (* (float cz) span))
             (ctr-x (+ grid-x (* 0.5 span)))
             (ctr-z (+ grid-z (* 0.5 span)))
             (par-span (* span 2.0))
             (par-x (+ (* (float px-i) par-span) (* 0.5 par-span)))
             (par-z (+ (* (float pz-i) par-span) (* 0.5 par-span)))
             (cam (swizzle eye :xyz))
             (focal (max (swizzle eye :w) 1.0))
             (extent (swizzle size :xy))
             (inv-scale (vec2 (/ 1.0 (swizzle scale :x))
                              (/ 1.0 (swizzle scale :z))))
             (h-scale (swizzle scale :y))
             (inv-period (swizzle fields :zw))
             ;; Conservative horizontal outer-reach reject before texture reads.
             ;; (Never reject on horizontal min-r so looking straight down from
             ;; high altitude keeps L2/L3 bricks directly beneath the aircraft.)
             (r12 (clamp (* 1.30 focal) 694.0 1780.0))
             (r23 (clamp (* 2.60 focal) 1240.0 3580.0))
             (r3m (stand-l3-outer-radius focal))
             (dx-s (- ctr-x (swizzle cam :x)))
             (dz-s (- ctr-z (swizzle cam :z)))
             (hdist2 (+ (* dx-s dx-s) (* dz-s dz-s)))
             (max-r (if is-l1
                        (+ (* r12 1.15) (* span 2.0))
                        (if is-l2
                            (+ (* r23 1.15) (* span 2.0))
                            (+ r3m (* span 2.0))))))
        (when (<= hdist2 (* max-r max-r))
          ;; Quick coarse canopy presence check before height/frustum work.
          (let* ((ctr-xz (vec2 ctr-x ctr-z))
                 (mip-c (if is-l1 1.0 (if is-l2 2.0 3.0)))
                 (sp-c (sample-level canopy-species linear-repeat
                                     (* ctr-xz inv-period) mip-c))
                 (peak-c (* (swizzle sp-c :w) 48.0 (swizzle fields :y))))
            (when (> peak-c 0.8)
              (let* ((g-ctr (* (height-between heights (* ctr-xz inv-scale)
                                               extent)
                               h-scale))
                     (par-xz (vec2 par-x par-z))
                     (g-par (* (height-between heights (* par-xz inv-scale)
                                               extent)
                               h-scale))
                     ;; Use ground-anchor distance so L1's d-par and L2's d-self
                     ;; (and L2's d-par and L3's d-self) are bit-identical!
                     (self-g (vec3 ctr-x g-ctr ctr-z))
                     (par-g (vec3 par-x g-par par-z))
                     (self-p (vec3 ctr-x (+ g-ctr (* 0.5 peak-c)) ctr-z))
                     (d-self (max (sqrt (dot (- self-g cam) (- self-g cam)))
                                  1.0))
                     (d-par (max (sqrt (dot (- par-g cam) (- par-g cam))) 1.0))
                     (enter (if is-l1 1.0
                                (stand-transition d-self (if is-l2 r12 r23)
                                                  cx cz)))
                     (leave (if (or is-l1 is-l2)
                                (stand-transition d-par (if is-l1 r12 r23)
                                                  px-i pz-i)
                                0.0))
                     (phase (if (< enter 0.996) (- enter 1.0)
                                (if (> leave 0.004) (- 1.0 leave) 0.0)))
                     ;; Where streamed trees are still arriving, keep
                     ;; the stand as their complementary fallback.
                     (slot (forest-tile-slot ctr-xz (swizzle origins-hi :zw)))
                     (ready (buffer-element loaded slot))
                     (in-octave
                       (and (> enter 0.004) (< leave 0.996)
                            (or (< ready 0.996)
                                (> (+ d-self (* 1.1 span) peak-c)
                                   (stand-start focal)))
                            (< d-self (+ r3m 64.0)))))
                (when in-octave
                  ;; Frustum & HZB occlusion test on conservative brick sphere.
                  ;; stand.view is world-space (scene_view_proj), matching
                  ;; forest_cull's frustum test.
                  (let* ((rad (+ (* 0.90 span) (* 0.65 peak-c) 6.0))
                         (clip-p (* view (vec4 self-p 1.0)))
                         (cw (swizzle clip-p :w))
                         (in-frust
                           (and (> cw (* -1.0 rad))
                                (< (abs (swizzle clip-p :x))
                                   (+ cw (* rad (swizzle cull :x))))
                                (< (abs (swizzle clip-p :y))
                                   (+ cw (* rad (swizzle cull :y)))))))
                    (when (and in-frust
                               (not (hzb-occluded self-p rad hzb-view hzb-eye
                                                  hzb-cull hzb)))
                      ;; Fit a plane for the roots. Keep each sample's
                      ;; local departure from it in the crown top.
                      (let* ((x0 grid-x)
                             (z0 grid-z)
                             (h00 (* (height-between heights
                                                     (* (vec2 x0 z0) inv-scale)
                                                     extent)
                                     h-scale))
                             (h10 (* (height-between heights
                                                     (* (vec2 (+ x0 span) z0)
                                                        inv-scale)
                                                     extent)
                                     h-scale))
                             (h01 (* (height-between heights
                                                     (* (vec2 x0 (+ z0 span))
                                                        inv-scale)
                                                     extent)
                                     h-scale))
                             (h11 (* (height-between heights
                                                     (* (vec2 (+ x0 span)
                                                              (+ z0 span))
                                                        inv-scale)
                                                     extent)
                                     h-scale))
                             (g-avg (* 0.25 (+ h00 (+ h10 (+ h01 h11)))))
                             (gx-p (* 0.5 (+ (- h10 h00) (- h11 h01))))
                             (gz-p (* 0.5 (+ (- h01 h00) (- h11 h10))))
                             (g0-raw (- g-avg (* 0.5 (+ gx-p gz-p))))
                             ;; Conservative floor margin for curved ridge crests;
                             ;; allow low 2.8 m bricks for stunted subalpine fell
                             ;; birches hugging the treeline.
                             (g-sag (max 0.0 (- g-avg g-ctr)))
                             (g0 (- g0-raw (* 0.55 g-sag)))
                             (brick-h (clamp (+ (min (* peak-c 0.90) 24.0)
                                                (* 0.55 g-sag) 0.8)
                                             2.8 28.0))
                             (cell-m (* span 0.25))
                             (sub-mip (if is-l1 0.0 (if is-l2 1.0 2.0))))
                        ;; Populate 4x4x4 occupancy mask + 16-column species &
                        ;; optical density directly from the world's real fields.
                        (let-vars ((occ-lo (uint 0))
                                   (occ-hi (uint 0))
                                   (col-sp (uint 0))
                                   (col-height (uint 0))
                                   (sum-dens 0.0)
                                   (sum-birch 0.0)
                                   (sum-aut 0.0)
                                   (sum-moist 0.0)
                                   (col-i (uint 0)))
                          (while (< col-i (uint 16))
                            (let* ((lx (mod col-i (uint 4)))
                                   (lz (/ col-i (uint 4)))
                                   (cell (vec2 (float lx) (float lz)))
                                   (origin (+ (vec2 x0 z0) (* cell cell-m)))
                                   (anchor (stand-anchor origin cell-m))
                                   (wxz (swizzle anchor :xy))
                                   (w-grid (* wxz inv-scale))
                                   (w-fuv (/ (+ w-grid (vec2 0.5 0.5)) extent))
                                   (w-suv (* wxz inv-period))
                                   (ct (sample-level closure linear-repeat
                                                     w-suv sub-mip))
                                   (st (sample-level canopy-species linear-repeat
                                                     w-suv sub-mip))
                                   (gt (sample-level ground linear-repeat
                                                     w-fuv 0.0))
                                   (gn (normal-at normals linear-repeat
                                                  w-grid extent))
                                   (shore-ok (smoothstep 0.35 2.4
                                                         (shore-metres
                                                          (swizzle gt :x))))
                                   ;; Water and ground coincide on dry
                                   ;; land. Compare at the same sample.
                                   ;; The fitted plane misses ridge tops.
                                   (g-col (* (height-between heights w-grid
                                                             extent)
                                             h-scale))
                                   (w-col (* (swizzle (sample-level water-levels
                                                                    linear-repeat
                                                                    w-fuv 0.0)
                                                      :x)
                                             h-scale))
                                   (dry-ok (< (- w-col g-col) 0.20))
                                   (road-ok (* (- 1.0 (smoothstep 0.30 0.64
                                                                  (swizzle gt :z)))
                                               (- 1.0 (smoothstep 0.24 0.56
                                                                  (swizzle gt :w)))))
                                   (slope-ok (smoothstep 0.72 0.82
                                                         (swizzle gn :y)))
                                   (dens (* (swizzle ct :z)
                                            shore-ok road-ok slope-ok))
                                   (mean-h (* (swizzle ct :y) 48.0
                                              (swizzle fields :y)))
                                   (fine (floor (* wxz 0.25)))
                                   (scx (int (swizzle fine :x)))
                                   (scz (int (swizzle fine :y)))
                                   (h-exist (stand-cell-hash scx scz (uint 31)))
                                   (h-top (stand-cell-hash scx scz (uint 53)))
                                   (h-sp (stand-cell-hash scx scz (uint 71)))
                                   ;; Preserve sparse ecotones & clearings while
                                   ;; keeping closed stands dense and continuous.
                                   (fill-prob (* dens (if is-l1 0.70
                                                         (if is-l2 0.93
                                                             1.18))))
                                   (alive (and dry-ok
                                               (> dens 0.035)
                                               (> mean-h 1.2)
                                               (< h-exist fill-prob))))
                              (when alive
                                (let* ((b-sh (swizzle st :x))
                                       (p-sh (swizzle st :y))
                                       (aut (swizzle st :z))
                                       (moist (swizzle (sample-level landscape
                                                                     linear-repeat
                                                                     w-fuv 0.0)
                                                       :x))
                                       ;; 2-bit species: 0=spruce, 1=birch,
                                       ;; 2=pine, 3=bright golden birch.
                                       (is-b (< h-sp b-sh))
                                       (is-p (and (not is-b)
                                                  (< h-sp (+ b-sh p-sh))))
                                       (sp-code
                                         (if is-b
                                             (if (> (stand-cell-hash scx scz
                                                                     (uint 97))
                                                    0.5)
                                                 (uint 3) (uint 1))
                                             (if is-p (uint 2) (uint 0))))
                                       (local (/ (- wxz (vec2 x0 z0)) span))
                                       (slope (vec2 gx-p gz-p))
                                       (plane (+ g0 (dot slope local)))
                                       (tall (+ 0.67 (* 0.59 h-top)))
                                       (col-h (+ (* mean-h tall)
                                                 (- g-col plane)))
                                       (q (* 16.0 (/ col-h brick-h)))
                                       (code (uint (clamp q 1.0 15.0)))
                                       (top-y (/ code (uint 4)))
                                       ;; Spruce fills from skirt (y=0) up;
                                       ;; birch/pine lift crowns over understory
                                       ;; while still anchoring in dense stands.
                                       (bot-y (if (and (not is-b) (not is-p))
                                                  (uint 0)
                                                  (if (or (> dens 0.55)
                                                          (= top-y (uint 0)))
                                                      (uint 0) (uint 1))))
                                       (detail (mod code (uint 4)))
                                       (shift2 (* col-i (uint 2))))
                                  (set-var col-sp
                                           (logior col-sp
                                                   (shift-left sp-code shift2)))
                                  (set-var col-height
                                           (logior col-height
                                                   (shift-left detail shift2)))
                                  (set-var sum-dens (+ sum-dens dens))
                                  (set-var sum-birch (+ sum-birch (* b-sh dens)))
                                  (set-var sum-aut (+ sum-aut (* aut dens)))
                                  (set-var sum-moist (+ sum-moist (* moist dens)))
                                  (let-vars ((ly bot-y))
                                    (while (<= ly top-y)
                                      (let* ((bit (+ col-i (* (uint 16) ly))))
                                        (if (< bit (uint 32))
                                            (set-var occ-lo
                                                     (logior occ-lo
                                                             (shift-left (uint 1)
                                                                         bit)))
                                            (set-var occ-hi
                                                     (logior occ-hi
                                                             (shift-left
                                                              (uint 1)
                                                              (- bit (uint 32)))))))
                                      (set-var ly (+ ly (uint 1))))))))
                            (set-var col-i (+ col-i (uint 1))))
                          (when (or (/= occ-lo (uint 0)) (/= occ-hi (uint 0)))
                            ;; Emit each ring into its own slice so L1 -> L2 -> L3
                            ;; draw strictly front-to-back for hardware early-Z.
                            (let* ((ring-base (if is-l1 (uint 0)
                                                  (if is-l2 (uint 24576)
                                                      (uint 49152))))
                                   (ring-cap (if is-l1 (uint 24576)
                                                 (if is-l2 (uint 24576)
                                                     (uint 16384))))
                                   (arg-slot (+ (* ring (uint 5)) (uint 1)))
                                   ;; Only successful reservations contribute
                                   ;; to the actual instance count.
                                   (counter (+ (uint 15) ring))
                                   (slot (atomic-add arguments counter
                                                     (uint 1))))
                              (when (< slot ring-cap)
                                (let* ((draw (atomic-add arguments arg-slot
                                                         (uint 1)))
                                       (base (* (+ ring-base draw) (uint 4)))
                                       (inv-d (/ 1.0 (max sum-dens 0.0001)))
                                       (h-mode (if is-l1 ready
                                                   (if is-l2 -1.0 -2.0))))
                                  (set-buffer-element bricks base
                                    (vec4 x0 z0 span brick-h))
                                  (set-buffer-element bricks (+ base (uint 1))
                                    (vec4 g0 gx-p gz-p h-mode))
                                  (set-buffer-element bricks (+ base (uint 2))
                                    (vec4 (bit-cast :float occ-lo)
                                          (bit-cast :float occ-hi)
                                          (bit-cast :float col-sp)
                                          (bit-cast :float col-height)))
                                  (set-buffer-element bricks (+ base (uint 3))
                                    (vec4 (* sum-birch inv-d)
                                          (* sum-aut inv-d)
                                          (* sum-moist inv-d)
                                          phase)))))))))))))))))))

(define-shader-program stand-brick-cull
  :compute stand-brick-cull-compute)

;;; Two triangles per occupied column carry the side and overhead
;;; profiles of real boughs. Orient the plane towards the eye in the
;;; scaled crown frame. Its front hemisphere supplies the normals for
;;; lighting and the neighbouring columns still shade one another.
(define-shader stand-brick-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (local-pos :vec3 :location 0)
               (local-eye :vec3 :location 1 :interpolation :flat)
               (world-pos :vec3 :location 2)
               (brick-id :vec4 :location 3 :interpolation :flat)
               (radii :vec4 :location 4 :interpolation :flat)
               (profile :vec2 :location 5))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (draw :uniform-block :binding 2 :members #.*stand-draw*)
                 (bricks :storage-buffer :binding 4 :element :vec4)))
  (let* ((idx (+ (uint (swizzle ring-info :x)) instance-index))
         (base (* idx (uint 4)))
         (b0 (buffer-element bricks base))
         (b1 (buffer-element bricks (+ base (uint 1))))
         (b2 (buffer-element bricks (+ base (uint 2))))
         (occ-lo (bit-cast :uint (swizzle b2 :x)))
         (occ-hi (bit-cast :uint (swizzle b2 :y)))
         (col-sp (bit-cast :uint (swizzle b2 :z)))
         (col-i (/ vertex-index (uint 4)))
         (lo (shift-right occ-lo col-i))
         (hi (shift-right occ-hi col-i))
         (top (if (/= (logand hi (uint 65536)) (uint 0)) 3.0
                  (if (/= (logand hi (uint 1)) (uint 0)) 2.0
                      (if (/= (logand lo (uint 65536)) (uint 0)) 1.0
                          (if (/= (logand lo (uint 1)) (uint 0)) 0.0 -1.0)))))
         (sp (logand (shift-right col-sp (* col-i (uint 2))) (uint 3)))
         (spruce (= sp (uint 0)))
         (pine (= sp (uint 2)))
         (span (swizzle b0 :z))
         (lx (mod col-i (uint 4)))
         (lz (/ col-i (uint 4)))
         (cell-m (* span 0.25))
         (corner (+ (swizzle b0 :xy) (* (vec2 (float lx) (float lz)) cell-m)))
         (anchor (stand-anchor corner cell-m))
         (xz (swizzle anchor :xy))
         (local (/ (- xz (swizzle b0 :xy)) span))
         (ground-y (+ (swizzle b1 :x) (dot (swizzle b1 :yz) local)))
         (heights (bit-cast :uint (swizzle b2 :w)))
         (low (logand (shift-right heights (* col-i (uint 2))) (uint 3)))
         (rise (+ (* top 4.0) (float low) 0.5))
         (h (max 1.2 (* (swizzle b0 :w) 0.0625 rise)))
         (rx (* cell-m (+ 0.39 (* 0.34 (swizzle anchor :z)))
                (if spruce 1.05 (if pine 1.28 1.16))))
         (ry (max (* h (if spruce 0.46 (if pine 0.23 0.30))) (* rx 0.62)))
         (axis (vec3 rx ry rx))
         (centre (vec3 (swizzle xz :x) (+ ground-y (- h ry))
                       (swizzle xz :y)))
         (eye (swizzle camera-position :xyz))
         (look (normalize (/ (- eye centre) axis)))
         (tangent (cross3 (vec3 0.0 1.0 0.0) look))
         (right (if (> (dot tangent tangent) 0.000001)
                    (normalize tangent) (vec3 1.0 0.0 0.0)))
         (up (cross3 look right))
         (x (if (= (mod vertex-index (uint 2)) (uint 0)) -1.0 1.0))
         ;; Even a slender tree stands out against open water. Take
         ;; the card down to the bank when there is no adjacent crown
         ;; on either axis. Keep the dense outer rings tightly cropped.
         (stack (logior occ-lo occ-hi))
         (columns (logior stack (shift-right stack (uint 16))))
         (nearby (logand columns (shift-right columns (uint 1))))
         (across (logand columns (shift-right columns (uint 4))))
         ;; A 4x4 footprint. Ignore the last column for the horizontal
         ;; test (0x7777), the last row for the vertical one (0x0fff).
         (alone (= (logior (logand nearby (uint 30583))
                           (logand across (uint 4095))) (uint 0)))
         (tag (+ top (if alone 0.5 0.0)))
         (foot (if (or (>= (swizzle b1 :w) 0.0) alone)
                   (max 1.0 (* (swizzle up :y) (/ (- h ry) ry))) 1.0))
         (y (if (< (mod vertex-index (uint 4)) (uint 2)) (- 0.0 foot) 1.0))
         (p (+ (* x right) (* y up)))
         (world (+ centre (* axis p)))
         (here-clip (* view-proj (vec4 (- world eye) 1.0))))
    (set-output clip-position (if (< top -0.5)
                                  (vec4 0.0 0.0 2.0 1.0)
                                  (clip here-clip (swizzle temporal :zw))))
    (set-output profile (vec2 x y))
    (set-output local-pos p)
    (set-output local-eye look)
    (set-output world-pos world)
    ;; The integer part is the top occupied layer, the fraction
    ;; distinguishes sparse stands without another varying.
    (set-output brick-id (vec4 (float idx) (swizzle b1 :w) (float col-i) tag))
    (set-output radii (vec4 rx ry (swizzle anchor :zw)))))

(define-surface-fragment stand-brick-fragment
    (:stage :fragment
     :inputs ((local-pos :vec3 :location 0)
              (local-eye :vec3 :location 1 :interpolation :flat)
              (world-pos :vec3 :location 2)
              (brick-id :vec4 :location 3 :interpolation :flat)
              (radii :vec4 :location 4 :interpolation :flat)
              (profile :vec2 :location 5)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (bricks :storage-buffer :binding 4 :element :vec4)
                 (profiles :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (entry-rel (- world-pos eye))
         (entry-dist (max (sqrt (dot entry-rel entry-rel)) 1.0))
         (px (floor (swizzle fragment :xy)))
         (idx (uint (+ (swizzle brick-id :x) 0.5)))
         (base (* idx (uint 4)))
         (b3 (buffer-element bricks (+ base (uint 3))))
         (fade (swizzle b3 :w))
         (h-mode (swizzle brick-id :y))
         (focal-scale (frame-focal-scale view-right))
         (dither (temporal-ign px temporal)))
    ;; L1 uses the complement of both the individual tree distance
    ;; fade and the staggered arrival of streamed tiles. L3 uses the
    ;; complement of the outer canopy.
    (when (>= h-mode 0.0)
      (let* ((w-far (far-forest-handoff entry-dist focal-scale)))
        (when (< dither (min h-mode (- 1.0 w-far)))
          (discard))))
    (when (< h-mode -1.5)
      (let* ((r-out (stand-l3-outer-radius focal-scale))
             (w-out (smoothstep (* 0.84 r-out) r-out entry-dist)))
        (when (>= dither (- 1.0 w-out))
          (discard))))
    ;; Reject gaps and dissolving columns before sampling the profile.
    (when (or (and (< (swizzle profile :y) -1.0)
                   (> (abs (swizzle profile :x)) 0.138))
              (and (> fade 0.001) (>= dither fade))
              (and (< fade -0.001) (< dither (* -1.0 fade))))
      (discard))
    (let* ((b2 (buffer-element bricks (+ base (uint 2))))
           (occ-lo (bit-cast :uint (swizzle b2 :x)))
           (occ-hi (bit-cast :uint (swizzle b2 :y)))
           (col-sp (bit-cast :uint (swizzle b2 :z)))
           (col-i (uint (swizzle brick-id :z)))
           (hit-ix (mod col-i (uint 4)))
           (hit-iz (/ col-i (uint 4)))
           (hit-iy (uint (swizzle brick-id :w)))
           (sp-code (logand (shift-right col-sp (* col-i (uint 2)))
                            (uint 3)))
           (spruce (= sp-code (uint 0)))
           (is-pine (= sp-code (uint 2)))
           (is-birch (or (= sp-code (uint 1)) (= sp-code (uint 3))))
           (is-gold (= sp-code (uint 3)))
           (diameter (/ (* focal-scale (swizzle radii :x)) entry-dist))
           (detail (smoothstep 1.8 6.8 diameter))
           (h0 (swizzle radii :z))
           (h1 (swizzle radii :w))
           (h2 (fract (* (+ h1 (* 0.31 h0)) 13.713)))
           ;; Side and overhead are projections of the same branches.
           ;; Finish the turn to world xz before the side is edge-on.
           (tile (vec2 (floor (* 4.0 h2)) (float sp-code)))
           (turn (smoothstep 0.23 0.88 (abs (swizzle local-eye :y))))
           ;; Limit the footprint to this tile even on the coarsest
           ;; mip (eight texels per tile), including above the poles.
           (lod (clamp (* 1.442695 (log (/ 19.0 (max diameter 1.0))))
                       0.0 3.0))
           (margin (- 0.49 (* 0.018 lod)))
           (border (vec2 margin margin))
           (uv (+ tile (vec2 0.5 0.5)))
           (side (* 0.25 (+ uv (clamp (* profile 0.47)
                                      (* -1.0 border) border))))
           (upright (swizzle (sample-level profiles linear-repeat side lod)
                             :xy))
           (overhead
             (only-where (> turn 0.0) upright
               (let* ((xz (* (swizzle local-pos :xz) 0.47))
                      (top (* 0.25 (+ uv (clamp xz (* -1.0 border) border)))))
                 (swizzle (sample-level profiles linear-repeat top lod) :zw))))
           (mask (mix upright overhead turn))
           (coverage (swizzle mask :x))
           (cut (if spruce 0.36 (if is-pine 0.27 0.24)))
           (wood (or (< coverage cut) (< (swizzle profile :y) -1.0)))
           ;; Retain a fraction of a pixel beneath a readable crown.
           (alone (> (fract (swizzle brick-id :w)) 0.25))
           (stem (if alone (mix 0.138 0.073 detail)
                     (if (>= h-mode 0.0) (* 0.073 detail) 0.0)))
           (bole (and (< (swizzle profile :y) 0.16)
                      (< (abs (swizzle profile :x)) stem))))
      (when (and wood (not bole))
        (discard))
      (let* ((axis (swizzle radii :xyx))
             (r2 (dot local-pos local-pos))
             (front (* local-eye (sqrt (max (- 1.0 r2) 0.0))))
             (shell (+ local-pos front))
             (p-hit (if wood world-pos (+ world-pos (* front axis))))
             (crown-frac (clamp (+ 0.54 (* 0.42 (swizzle shell :y)))
                                0.1 0.98))
             (exposure (/ (swizzle mask :y) (max coverage 0.01)))
             (lobe (* (- (if spruce 0.44 0.55) exposure)
                      (+ 0.40 (* 0.60 detail))))
             (lobe-n (normalize (/ shell axis)))
             (n (normalize (+ lobe-n (vec3 0.0 0.59 0.0))))
             ;; Smooth 2-tap intra-brick 3D sun self-shadowing directly from
             ;; the 64-bit uvec2 occupancy mask (zero texture fetches).
             (light (swizzle sun-direction :xyz))
             (sun-dx (if (> (swizzle light :x) 0.22) (int 1)
                         (if (< (swizzle light :x) -0.22) (int -1) (int 0))))
             (sun-dz (if (> (swizzle light :z) 0.22) (int 1)
                         (if (< (swizzle light :z) -0.22) (int -1) (int 0))))
             (nx1 (+ (int hit-ix) sun-dx))
             (ny1 (+ (int hit-iy) (int 1)))
             (nz1 (+ (int hit-iz) sun-dz))
             (in-n1 (and (>= nx1 (int 0)) (< nx1 (int 4))
                         (>= ny1 (int 0)) (< ny1 (int 4))
                         (>= nz1 (int 0)) (< nz1 (int 4))))
             (b1-occ
               (if in-n1
                   (let* ((nb (+ (uint nx1)
                                 (+ (* (uint 4) (uint nz1))
                                    (* (uint 16) (uint ny1)))))
                          (nw (if (< nb (uint 32)) occ-lo occ-hi))
                          (ns (if (< nb (uint 32)) nb (- nb (uint 32)))))
                     (if (> (logand (shift-right nw ns) (uint 1)) (uint 0))
                         0.38 0.0))
                   0.0))
             (nx2 (+ (int hit-ix) (* (int 2) sun-dx)))
             (ny2 (+ (int hit-iy) (int 2)))
             (nz2 (+ (int hit-iz) (* (int 2) sun-dz)))
             (in-n2 (and (>= nx2 (int 0)) (< nx2 (int 4))
                         (>= ny2 (int 0)) (< ny2 (int 4))
                         (>= nz2 (int 0)) (< nz2 (int 4))))
             (b2-occ
               (if in-n2
                   (let* ((nb (+ (uint nx2)
                                 (+ (* (uint 4) (uint nz2))
                                    (* (uint 16) (uint ny2)))))
                          (nw (if (< nb (uint 32)) occ-lo occ-hi))
                          (ns (if (< nb (uint 32)) nb (- nb (uint 32)))))
                     (if (> (logand (shift-right nw ns) (uint 1)) (uint 0))
                         0.28 0.0))
                   0.0))
             (self-lit (clamp (- 1.0 (+ b1-occ b2-occ)) 0.34 1.0))
             ;; World-anchored per-column ruska & moisture variation.
             (autumn-val (swizzle b3 :y))
             (moisture (swizzle b3 :z))
             (ruska (foliage-ruska-shift p-hit relief))
             (hue (- h0 0.5))
             (shade-base (- 0.92 (* 0.06 h1)))
             (reach (+ 0.62 (* 0.60 (expt h2 1.7)) (if is-gold 0.035 -0.045)))
             (turn-base (+ (* 1.15 autumn-val) ruska
                           (* 0.45 (- h1 0.5))
                           (if is-gold -0.09 -0.18)))
             (turning (clamp (+ turn-base (* 0.32 (- crown-frac 0.42))
                                (* -0.38 lobe))
                             0.0 1.0))
             (ripe (* turning reach))
             (green (vec3 (+ 0.40 (* 0.08 hue))
                          (+ 0.58 (* 0.05 moisture))
                          0.21))
             (leaf (mix green (autumn-leaf ripe)
                        (clamp (/ ripe 0.25) 0.0 1.0)))
             (needle (spruce-needles hue moisture))
             (pine-needle (pine-needles hue moisture))
             (base-col (if is-birch leaf (if is-pine pine-needle needle)))
             (shade (clamp (+ shade-base (* 0.11 crown-frac)
                              (* -0.68 lobe) (* 0.12 (- coverage 0.72)))
                           0.58 1.18))
             (tip (* (if is-birch 0.0 1.0)
                     (smoothstep 0.55 0.95 crown-frac) 0.16))
             (surface-col
               (* (srgb (* base-col shade))
                  (+ (vec3 1.0 1.0 1.0) (* (vec3 0.15 0.34 0.03) tip))))
             ;; Approach the macro colour by projected size, independent
             ;; of which overlapping grid owns the crown.
             (px-m (/ (* 2.0 entry-dist) (max focal-scale 1.0)))
             (coarse-w (* (smoothstep 2.3 9.5 px-m) 0.84))
             (b-mean (swizzle b3 :x))
             (p-mean (* (max (- 1.0 b-mean) 0.0) 0.26))
             (surface-macro
               (only-where (> coarse-w 0.01) surface-col
                 (canopy-macro-albedo (swizzle p-hit :xz) moisture autumn-val
                                      b-mean p-mean
                                      (mix 0.44 0.96 (expt crown-frac 0.65))
                                      ruska px-m)))
             (bark (if is-birch (vec3 0.17 0.16 0.14)
                       (vec3 0.072 0.049 0.032)))
             (surface (if wood bark (mix surface-col surface-macro coarse-w)))
             (view-w (/ (* -1.0 entry-rel) entry-dist))
             ;; Velvet opposition effect (hotspot) + height-stratified AO.
             (cos-phase (dot view-w light))
             (hotspot (mix 0.66 0.96 (smoothstep -0.35 0.90 cos-phase)))
             (ao (clamp (mix 0.30 1.0 (expt crown-frac 0.72)) 0.28 1.0))
             (gi-uv (* (swizzle p-hit :xz) (swizzle world-gi :xy)))
             (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
             (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
             (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
             (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                            0.045))
             (opp-h (horizon-at ha hb (* -1.0 light)))
             (canopy-info (read-canopy-wall closure linear-repeat gi-uv
                                            gi-sample world-gi))
             (cascade-lit (if (< entry-dist 2400.0)
                              (sun-lit-once shadow-map shadow-compare
                                            p-hit 2.0)
                              1.0))
             (lit (* cascade-lit h-lit self-lit hotspot))
             (visibility (mix 0.05 1.0 lit))
             ;; SGGX microflake wrap: conifers softer than broadleafs.
             (sggx-wrap (if is-birch 0.34 0.46))
             (sun (* (clamp (/ (+ (dot n light) sggx-wrap)
                               (+ 1.0 sggx-wrap))
                            0.0 1.0)
                     (mix 0.50 1.0 ao)))
             (occlusion (crown-shade 0.34 ao near-canopy))
             (crown-lift (* ao 0.85))
             (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
             (indirect (world-sky-indirect (swizzle ambient :xyz)
                                           (swizzle sun-diffuse :xyz) light
                                           (swizzle sky-sun :xyz) overcast n
                                           gi-sample (swizzle canopy-info :y)
                                           (swizzle canopy-info :z)
                                           (swizzle world-gi :z)
                                           (swizzle world-gi :w) h-lit opp-h
                                           (default-bounce-albedo p-hit relief)
                                           lit crown-lift))
             (sun-light (swizzle sun-diffuse :xyz))
             (frost (crown-frost (swizzle ambient :w) (swizzle sun-diffuse :w)
                                 p-hit n ao relief
                                 (swizzle n :y)))
             (surface-lit (winter-crown surface frost))
             (shaded (* surface-lit (+ (* sun-light (* sun visibility
                                                       (+ 0.98 (* 0.32 frost))))
                                       (* occlusion
                                          (snow-skylight indirect frost)))))
             (accent (foliage-accent surface-lit sun-light
                                     (swizzle ambient :xyz) light view-w n
                                     visibility ao (if wood 0.0 1.0) frost 0.0))
             (here-clip (* view-proj (vec4 (- p-hit eye) 1.0)))
             (then-clip (* previous-view-proj
                           (vec4 (- p-hit
                                    (swizzle previous-camera-position :xyz))
                                 1.0))))
        (set-output color (vec4 (hazed (+ shaded accent) p-hit eye
                                       fog-color (swizzle sky-sun :xyz) relief)
                                1.0))
        (surface-motion (- (clip-uv then-clip) (clip-uv here-clip))
                        surface-lit n 0.8)))))

(define-shader-program stand-bricks
  :vertex stand-brick-vertex
  :fragment stand-brick-fragment)
(define-shader-program stand-bricks-guided
  :vertex stand-brick-vertex
  :fragment stand-brick-fragment-guided)
