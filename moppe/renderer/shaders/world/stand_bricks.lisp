;;; -- terrain-sheared 4x4x4 SGGX stand HLOD voxel bricks -------------------
;;;
;;; Real-population far-field forest across 660 m .. 12 km using three nested
;;; world-snapped toroidal octaves of terrain-sheared 4x4x4 SGGX voxel bricks:
;;;   L1 (ring 0): 16 m footprint ->  4 m horizontal voxels (0.6 .. 2.4 km)
;;;   L2 (ring 1): 32 m footprint ->  8 m horizontal voxels (2.2 .. 5.2 km)
;;;   L3 (ring 2): 64 m footprint -> 16 m horizontal voxels (4.8 .. 12 km)
;;;
;;; Each brick's vertical coordinate is terrain-relative height h = y - g(x,z)
;;; over the brick's exact least-squares local terrain plane g(u,v) = g0 + gx*u
;;; + gz*v.  Because subtracting a linear plane keeps every view ray strictly
;;; affine, standard 12-step Amanatides-Woo 3D DDA works natively inside the
;;; terrain-conforming sheared prism, with intra-brick 3D sun self-shadowing
;;; directly from the 64-bit uvec2 occupancy mask and per-column mixed-species
;;; (spruce / pine / autumn ruska birch) fidelity.  See docs/foliage-voxel-lod.md.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *stand-cull*
    '((view :mat4)                 ; world-relative view-proj for frustum cull
      (eye :vec4)                  ; camera xyz, w: focal_scale
      (cull :vec4)                 ; |row x|, |row y|, max_bricks, have_stand
      (origins :vec4)              ; L1 origin_x, origin_z, L2 origin_x, origin_z
      (origins-hi :vec4)))         ; L3 origin_x, origin_z, world_period_x, period_z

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

;;; Single-dispatch 3-ring compute culler & terrain-sheared 4x4x4 brick builder.
;;; Each surviving brick packs 4 vec4s (64 bytes):
;;;   b0: (x0, z0, span_m, peak_h_m)
;;;   b1: (g0, gx, gz, handoff_mode)   ; mode: 1=L1 inner, 0=mid, 2=L3 outer
;;;   b2: (bits(occ_lo), bits(occ_hi), bits(col_species_2b), bits(col_dens_2b))
;;;   b3: (birch_share, autumn_val, moisture, mean_dens)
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
             (x0 (* (float cx) span))
             (z0 (* (float cz) span))
             (ctr-x (+ x0 (* 0.5 span)))
             (ctr-z (+ z0 (* 0.5 span)))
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
             (r12 (min (* 1.30 focal) 1850.0))
             (r23 (min (* 2.60 focal) 3750.0))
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
                     ;; Exact bit-identical parent-keyed octave partition so
                     ;; L1 <-> L2 <-> L3 have zero gaps and zero double bricks.
                     (st-self (+ 0.88 (* 0.24 (stand-cell-hash cx cz (uint 17)))))
                     (st-par (+ 0.88
                                (* 0.24 (stand-cell-hash px-i pz-i (uint 17)))))
                     (t12-par (* r12 st-par))
                     (t12-self (* r12 st-self))
                     (t23-par (* r23 st-par))
                     (t23-self (* r23 st-self))
                     (w-far-far (far-forest-handoff (+ d-self (* 0.72 span))
                                                    focal))
                     (in-octave
                       (if is-l1
                           (and (> w-far-far 0.004) (< d-par t12-par))
                           (if is-l2
                               (and (>= d-self t12-self)
                                    (< d-par t23-par))
                               (and (>= d-self t23-self)
                                    (< d-self (+ r3m 64.0)))))))
                (when in-octave
                  ;; Frustum & HZB occlusion test on conservative brick sphere.
                  ;; stand.view is world-space (scene_view_proj), matching
                  ;; forest_cull's frustum test.
                  (let* ((rad (+ (* 0.75 span) (* 0.65 peak-c) 6.0))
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
                      ;; Fit exact least-squares local terrain plane from 4 corners.
                      (let* ((h00 (* (height-between heights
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
                             (sub-mip (if is-l1 0.0 (if is-l2 1.0 2.0)))
                             (sub-cx0 (* cx (int 4)))
                             (sub-cz0 (* cz (int 4))))
                        ;; Populate 4x4x4 occupancy mask + 16-column species &
                        ;; optical density directly from the world's real fields.
                        (let-vars ((occ-lo (uint 0))
                                   (occ-hi (uint 0))
                                   (col-sp (uint 0))
                                   (col-dn (uint 0))
                                   (sum-dens 0.0)
                                   (sum-birch 0.0)
                                   (sum-aut 0.0)
                                   (sum-moist 0.0)
                                   (sum-w 0.0)
                                   (col-i (uint 0)))
                          (while (< col-i (uint 16))
                            (let* ((lx (mod col-i (uint 4)))
                                   (lz (/ col-i (uint 4)))
                                   (wx (+ x0 (* (+ (float lx) 0.5) cell-m)))
                                   (wz (+ z0 (* (+ (float lz) 0.5) cell-m)))
                                   (wxz (vec2 wx wz))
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
                                   (g-col (+ g0
                                             (* gx-p (* (+ (float lx) 0.5) 0.25))
                                             (* gz-p (* (+ (float lz) 0.5) 0.25))))
                                   (w-col (* (swizzle (sample-level water-levels
                                                                    linear-repeat
                                                                    w-fuv 0.0)
                                                      :x)
                                             h-scale))
                                   ;; On dry land water_levels equals ground; only
                                   ;; wet lakes/ocean rise strictly above ground.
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
                                   (scx (+ sub-cx0 (int lx)))
                                   (scz (+ sub-cz0 (int lz)))
                                   (h-exist (stand-cell-hash scx scz (uint 31)))
                                   (h-top (stand-cell-hash scx scz (uint 53)))
                                   (h-sp (stand-cell-hash scx scz (uint 71)))
                                   ;; Preserve sparse ecotones & clearings while
                                   ;; keeping closed stands dense and continuous.
                                   (fill-prob (clamp (* dens 1.85) 0.0 1.05))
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
                                       ;; Natural height variation matching hero
                                       ;; trees without inflating top voxel slabs.
                                       (col-h (* mean-h (+ 0.58 (* 0.44 h-top))))
                                       (h-norm (clamp (/ col-h brick-h)
                                                      0.12 0.999))
                                       (top-y (min (uint 3)
                                                   (uint (floor
                                                          (clamp (- (* h-norm 4.0) 0.35)
                                                                 0.0 3.99)))))
                                       ;; Spruce fills from skirt (y=0) up;
                                       ;; birch/pine lift crowns over understory
                                       ;; while still anchoring in dense stands.
                                       (bot-y (if (and (not is-b) (not is-p))
                                                  (uint 0)
                                                  (if (or (> dens 0.55)
                                                          (= top-y (uint 0)))
                                                      (uint 0) (uint 1))))
                                       (dn-q (min (uint 3)
                                                  (uint (floor (* (clamp dens
                                                                         0.0 0.99)
                                                                  4.0)))))
                                       (shift2 (* col-i (uint 2))))
                                  (set-var col-sp
                                           (logior col-sp
                                                   (shift-left sp-code shift2)))
                                  (set-var col-dn
                                           (logior col-dn
                                                   (shift-left dn-q shift2)))
                                  (set-var sum-dens (+ sum-dens dens))
                                  (set-var sum-birch (+ sum-birch (* b-sh dens)))
                                  (set-var sum-aut (+ sum-aut (* aut dens)))
                                  (set-var sum-moist (+ sum-moist (* moist dens)))
                                  (set-var sum-w (+ sum-w 1.0))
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
                                   (slot (atomic-add arguments arg-slot
                                                     (uint 1))))
                              (when (< slot ring-cap)
                                (let* ((base (* (+ ring-base slot) (uint 4)))
                                       (inv-d (/ 1.0 (max sum-dens 0.0001)))
                                       (inv-w (/ 1.0 (max sum-w 1.0)))
                                       (h-mode (if is-l1 1.0
                                                   (if is-l2 0.0 2.0))))
                                  (set-buffer-element bricks base
                                    (vec4 x0 z0 span brick-h))
                                  (set-buffer-element bricks (+ base (uint 1))
                                    (vec4 g0 gx-p gz-p h-mode))
                                  (set-buffer-element bricks (+ base (uint 2))
                                    (vec4 (bit-cast :float occ-lo)
                                          (bit-cast :float occ-hi)
                                          (bit-cast :float col-sp)
                                          (bit-cast :float col-dn)))
                                  (set-buffer-element bricks (+ base (uint 3))
                                    (vec4 (* sum-birch inv-d)
                                          (* sum-aut inv-d)
                                          (* sum-moist inv-d)
                                          (* sum-dens inv-w))))))))))))))))))))

(define-shader-program stand-brick-cull
  :compute stand-brick-cull-compute)

;;; Emits the 7 vertices (6 triangles, outward CCW) of the 3 camera-facing
;;; faces of one terrain-sheared Stand HLOD brick prism.
(define-shader stand-brick-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (local-pos :vec3 :location 0)
               (local-eye :vec3 :location 1 :interpolation :flat)
               (world-pos :vec3 :location 2)
               (brick-id :vec4 :location 3 :interpolation :flat))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (draw :uniform-block :binding 2 :members #.*stand-draw*)
                 (bricks :storage-buffer :binding 4 :element :vec4)))
  (let* ((ring-base (uint (+ (swizzle ring-info :x) 0.5)))
         (ring-cap (uint (+ (swizzle ring-info :y) 0.5)))
         (oob (>= instance-index ring-cap))
         (brick-idx (+ ring-base (if oob (uint 0) instance-index)))
         (base (* brick-idx (uint 4)))
         (b0 (buffer-element bricks base))
         (b1 (buffer-element bricks (+ base (uint 1))))
         (x0 (swizzle b0 :x))
         (z0 (swizzle b0 :y))
         (span (max (swizzle b0 :z) 1.0))
         (brick-h (max (swizzle b0 :w) 1.0))
         (g0 (swizzle b1 :x))
         (gx (swizzle b1 :y))
         (gz (swizzle b1 :z))
         (h-mode (swizzle b1 :w))
         (eye (swizzle camera-position :xyz))
         ;; Affine terrain-sheared eye coordinates (eu, ev, ew) in [0, 1]^3.
         (eu (/ (- (swizzle eye :x) x0) span))
         (ew (/ (- (swizzle eye :z) z0) span))
         (g-at-eye (+ g0 (* gx eu) (* gz ew)))
         (ev (/ (- (swizzle eye :y) g-at-eye) brick-h))
         (inside (and (> eu 0.0) (< eu 1.0)
                      (> ev 0.0) (< ev 1.0)
                      (> ew 0.0) (< ew 1.0)))
         (sx (if (>= eu 0.5) 1.0 0.0))
         (sy (if (>= ev 0.5) 1.0 0.0))
         (sz (if (>= ew 0.5) 1.0 0.0))
         (os (- 1.0 sx))
         (oy (- 1.0 sy))
         (oz (- 1.0 sz))
         (parity-sum (+ sx sy sz))
         (odd-flips (or (< parity-sum 0.5)
                        (and (> parity-sum 1.5) (< parity-sum 2.5))))
         (corner-id (mod vertex-index (uint 7)))
         (cid (if (and odd-flips (> corner-id (uint 0)))
                  (- (uint 7) corner-id)
                  corner-id))
         (u-corner
           (if (= cid (uint 0)) (vec3 sx sy sz)
               (if (= cid (uint 1)) (vec3 os sy sz)
                   (if (= cid (uint 2)) (vec3 os oy sz)
                       (if (= cid (uint 3)) (vec3 sx oy sz)
                           (if (= cid (uint 4)) (vec3 sx oy oz)
                               (if (= cid (uint 5)) (vec3 sx sy oz)
                                   (vec3 os sy oz))))))))
         (cu (swizzle u-corner :x))
         (cv (swizzle u-corner :y))
         (cw (swizzle u-corner :z))
         (wx (+ x0 (* span cu)))
         (wz (+ z0 (* span cw)))
         (wy (+ g0 (* gx cu) (* gz cw) (* brick-h cv)))
         (world (vec3 wx wy wz))
         (here-clip (* view-proj (vec4 (- world eye) 1.0))))
    (set-output clip-position (if (or inside oob)
                                  (vec4 0.0 0.0 2.0 1.0)
                                  (clip here-clip (swizzle temporal :zw))))
    (set-output local-pos (* u-corner 4.0))
    (set-output local-eye (* (vec3 eu ev ew) 4.0))
    (set-output world-pos world)
    (set-output brick-id (vec4 (float brick-idx) h-mode span
                               (stand-cell-hash (int (floor (/ x0 span)))
                                                (int (floor (/ z0 span)))
                                                (uint 19))))))

;;; 12-step affine terrain-sheared DDA through 4x4x4 Stand HLOD voxel bricks
;;; with intra-brick 3D bitmask sun self-shadowing, per-column species ruska,
;;; SGGX microflake roughness & velvet opposition hotspot.
(define-shader stand-brick-fragment
    (:stage :fragment
     :inputs ((local-pos :vec3 :location 0)
              (local-eye :vec3 :location 1 :interpolation :flat)
              (world-pos :vec3 :location 2)
              (brick-id :vec4 :location 3 :interpolation :flat)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (bricks :storage-buffer :binding 4 :element :vec4)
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
         (h-mode (swizzle brick-id :y))
         (focal-scale (frame-focal-scale view-up temporal))
         (dither (temporal-ign px temporal)))
    ;; L1 inner edge: exact complement of tier 0 tree bricks' retire dissolve.
    (when (> h-mode 0.5)
      (when (< h-mode 1.5)
        (let* ((w-far (far-forest-handoff entry-dist focal-scale)))
          (when (or (< w-far 0.004)
                    (and (< w-far 0.996) (< dither (- 1.0 w-far))))
            (discard))))
      ;; L3 outer edge: exact stochastic complement of far_canopy_macro fade-in.
      (when (> h-mode 1.5)
        (let* ((r-out (stand-l3-outer-radius focal-scale))
               (w-out (smoothstep (* 0.84 r-out) r-out entry-dist)))
          (when (and (> w-out 0.004) (>= dither (- 1.0 w-out)))
            (discard)))))
    (let* ((idx (uint (+ (swizzle brick-id :x) 0.5)))
           (base (* idx (uint 4)))
           (b2 (buffer-element bricks (+ base (uint 2))))
           (occ-lo (bit-cast :uint (swizzle b2 :x)))
           (occ-hi (bit-cast :uint (swizzle b2 :y)))
           (col-sp (bit-cast :uint (swizzle b2 :z)))
           (col-dn (bit-cast :uint (swizzle b2 :w)))
           ;; Ray in terrain-sheared [0, 4]^3 space.
           (raw-d (- local-pos local-eye))
           (raw-len (max (sqrt (dot raw-d raw-d)) 0.0001))
           (rd0 (/ raw-d raw-len))
           (rx0 (swizzle rd0 :x))
           (ry0 (swizzle rd0 :y))
           (rz0 (swizzle rd0 :z))
           (rx (if (> (abs rx0) 0.000001) rx0 (if (>= rx0 0.0) 0.000001 -0.000001)))
           (ry (if (> (abs ry0) 0.000001) ry0 (if (>= ry0 0.0) 0.000001 -0.000001)))
           (rz (if (> (abs rz0) 0.000001) rz0 (if (>= rz0 0.0) 0.000001 -0.000001)))
           (inv-x (/ 1.0 rx))
           (inv-y (/ 1.0 ry))
           (inv-z (/ 1.0 rz))
           (p0 (clamp (+ local-pos (* (vec3 rx ry rz) 0.0005))
                      (vec3 0.0001 0.0001 0.0001)
                      (vec3 3.9999 3.9999 3.9999)))
           (sx (if (>= rx 0.0) 1.0 -1.0))
           (sy (if (>= ry 0.0) 1.0 -1.0))
           (sz (if (>= rz 0.0) 1.0 -1.0))
           (tdx (abs inv-x))
           (tdy (abs inv-y))
           (tdz (abs inv-z))
           (ix0 (floor (swizzle p0 :x)))
           (iy0 (floor (swizzle p0 :y)))
           (iz0 (floor (swizzle p0 :z)))
           (tmx0 (* (- (if (>= rx 0.0) (+ ix0 1.0) ix0) (swizzle p0 :x)) inv-x))
           (tmy0 (* (- (if (>= ry 0.0) (+ iy0 1.0) iy0) (swizzle p0 :y)) inv-y))
           (tmz0 (* (- (if (>= rz 0.0) (+ iz0 1.0) iz0) (swizzle p0 :z)) inv-z))
           (vox-u (temporal-ign (+ px (vec2 53.0 19.0)) temporal))
           (thresh (clamp (- 1.0 vox-u) 0.001 0.999)))
      (let-vars ((ix ix0)
                 (iy iy0)
                 (iz iz0)
                 (tmx tmx0)
                 (tmy tmy0)
                 (tmz tmz0)
                 (t-cur 0.0)
                 (trans 1.0)
                 (hit-flag 0.0)
                 (hit-t 0.0)
                 (hit-ix (uint 0))
                 (hit-iy (uint 0))
                 (hit-iz (uint 0))
                 (dda-iter (uint 0)))
        (while (and (< dda-iter (uint 12))
                    (< hit-flag 0.5)
                    (>= ix 0.0) (< ix 4.0)
                    (>= iy 0.0) (< iy 4.0)
                    (>= iz 0.0) (< iz 4.0))
          (let* ((t-next (min tmx (min tmy tmz)))
                 (dt (max (- t-next t-cur) 0.0))
                 (uix (uint ix))
                 (uiy (uint iy))
                 (uiz (uint iz))
                 (col-i (+ uix (* (uint 4) uiz)))
                 (bit (+ col-i (* (uint 16) uiy)))
                 (occ-word (if (< bit (uint 32)) occ-lo occ-hi))
                 (occ-shift (if (< bit (uint 32)) bit (- bit (uint 32))))
                 (occupied (> (logand (shift-right occ-word occ-shift) (uint 1))
                              (uint 0))))
            (when occupied
              (let* ((dn-q (logand (shift-right col-dn (* col-i (uint 2)))
                                   (uint 3)))
                     (dens (+ 0.42 (* (float dn-q) 0.24)))
                     ;; Check whether the voxel directly above is empty so crown
                     ;; tops taper into organic rounded domes instead of flat
                     ;; rectangular slabs.
                     (above-occ
                       (if (< uiy (uint 3))
                           (let* ((abit (+ col-i (* (uint 16) (+ uiy (uint 1)))))
                                  (aw (if (< abit (uint 32)) occ-lo occ-hi))
                                  (as (if (< abit (uint 32)) abit (- abit (uint 32)))))
                             (> (logand (shift-right aw as) (uint 1)) (uint 0)))
                           (< 1.0 0.0)))
                     (is-top (not above-occ))
                     ;; World-locked per-column sub-cell center jitter breaks up
                     ;; grid alignment with zero camera-motion swimming.
                     (b-seed (uint (* (swizzle brick-id :w) 65535.0)))
                     (h-col (tree-mix (+ (* b-seed (uint 29))
                                         (* col-i (uint 131)))))
                     (jx (* (- (/ (float (logand h-col (uint 255))) 255.0) 0.5)
                            0.28))
                     (jz (* (- (/ (float (logand (shift-right h-col (uint 8))
                                                 (uint 255)))
                                  255.0)
                               0.5)
                            0.28))
                     (t-mid (+ t-cur (* 0.5 dt)))
                     (px-c (- (+ (swizzle p0 :x) (* rx t-mid)) (+ ix 0.5 jx)))
                     (py-c (clamp (- (+ (swizzle p0 :y) (* ry t-mid)) iy)
                                  0.0 1.0))
                     (pz-c (- (+ (swizzle p0 :z) (* rz t-mid)) (+ iz 0.5 jz)))
                     (r2 (+ (* px-c px-c) (* pz-c pz-c)))
                     ;; Branchless species-true 3D crown shaping inside DDA:
                     ;; pointed Norway spruce spires vs lush domed birches/pines.
                     (is-spruce-f (if (= (logand (shift-right col-sp
                                                              (* col-i (uint 2)))
                                                 (uint 3))
                                         (uint 0))
                                      1.0 0.0))
                     (taper (max (- 1.0 (* py-c (mix 0.74 0.94 is-spruce-f)))
                                 0.05))
                     (top-r2 (* (mix 0.42 (* 0.34 taper) is-spruce-f) taper))
                     (side-r2 (mix 0.41
                                   (* 0.36 (max (- 1.0 (* (float uiy) 0.12)) 0.48))
                                   is-spruce-f))
                     (r-cap2 (if is-top top-r2 side-r2))
                     (lobe-w (smoothstep (* r-cap2 1.25) (* r-cap2 0.22) r2))
                     (top-w (if is-top (smoothstep 0.98 0.14 py-c) 1.0))
                     (tau (* dens lobe-w top-w 5.4 dt))
                     (trans-next (* trans (exp (* -1.0 tau)))))
                (if (<= trans-next thresh)
                    (progn
                      (set-var hit-flag 1.0)
                      (set-var hit-t t-mid)
                      (set-var hit-ix uix)
                      (set-var hit-iy uiy)
                      (set-var hit-iz uiz))
                    (set-var trans trans-next))))
            (when (< hit-flag 0.5)
              (if (and (<= tmx tmy) (<= tmx tmz))
                  (progn
                    (set-var ix (+ ix sx))
                    (set-var tmx (+ tmx tdx)))
                  (if (<= tmy tmz)
                      (progn
                        (set-var iy (+ iy sy))
                        (set-var tmy (+ tmy tdy)))
                      (progn
                        (set-var iz (+ iz sz))
                        (set-var tmz (+ tmz tdz)))))
              (set-var t-cur t-next)))
          (set-var dda-iter (+ dda-iter (uint 1))))
        (when (< hit-flag 0.5)
          (discard))
        ;; Shade hit voxel with per-column species, intra-brick 3D bitmask
        ;; sun self-shadowing, SGGX canopy roughness, and unified forest light.
        (let* ((s-hit (+ 1.0 (/ hit-t raw-len)))
               (p-hit (+ eye (* entry-rel s-hit)))
               (b0 (buffer-element bricks base))
               (b1 (buffer-element bricks (+ base (uint 1))))
               (b3 (buffer-element bricks (+ base (uint 3))))
               (col-i (+ hit-ix (* (uint 4) hit-iz)))
               (sp-code (logand (shift-right col-sp (* col-i (uint 2)))
                                (uint 3)))
               (is-birch (or (= sp-code (uint 1)) (= sp-code (uint 3))))
               (is-gold (= sp-code (uint 3)))
               (is-pine (= sp-code (uint 2)))
               (crown-frac (/ (+ (float hit-iy) 0.5) 4.0))
               (span (swizzle b0 :z))
               (gx-slope (/ (swizzle b1 :y) (max span 1.0)))
               (gz-slope (/ (swizzle b1 :z) (max span 1.0)))
               (g-norm (normalize (vec3 (* -1.0 gx-slope) 1.0
                                        (* -1.0 gz-slope))))
               ;; Outward canopy-lobe SGGX normal from voxel position inside
               ;; its crown column + terrain slope (never blocky cube normals).
               (p-loc (+ local-pos (* (vec3 rx ry rz) hit-t)))
               (fx (- (fract (swizzle p-loc :x)) 0.5))
               (fz (- (fract (swizzle p-loc :z)) 0.5))
               (lobe-n (normalize (vec3 (* fx 1.45)
                                        (+ 0.55 (* 0.55 crown-frac))
                                        (* fz 1.45))))
               (n (normalize (mix g-norm lobe-n 0.72)))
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
               (cell-w (floor (/ (swizzle p-hit :xz) (max (* span 0.25) 1.0))))
               (h0 (stand-cell-hash (int (swizzle cell-w :x))
                                    (int (swizzle cell-w :y)) (uint 11)))
               (h1 (stand-cell-hash (int (swizzle cell-w :x))
                                    (int (swizzle cell-w :y)) (uint 23)))
               (h2 (stand-cell-hash (int (swizzle cell-w :x))
                                    (int (swizzle cell-w :y)) (uint 41)))
               (hue (- h0 0.5))
               (shade-base (- 0.92 (* 0.06 h1)))
               (reach (+ 0.62 (* 0.60 (expt h2 1.7)) (if is-gold 0.16 0.0)))
               (turn-base (+ (* 1.15 autumn-val) ruska
                             (* 0.36 (- h1 0.5))
                             (if is-gold 0.14 -0.06)))
               (turning (clamp (+ turn-base (* 0.28 (- crown-frac 0.42)))
                               0.0 1.0))
               (ripe (* turning reach))
               (green (vec3 (+ 0.40 (* 0.08 hue))
                            (+ 0.58 (* 0.05 moisture))
                            0.21))
               (leaf (mix green (autumn-leaf ripe)
                          (clamp (/ ripe 0.25) 0.0 1.0)))
               (needle (vec3 (+ 0.17 (* 0.05 hue))
                             (+ 0.34 (* 0.06 moisture))
                             (+ 0.19 (* 0.02 hue))))
               (pine-needle (vec3 (+ 0.22 (* 0.04 hue))
                                  (+ 0.35 (* 0.04 hue))
                                  0.26))
               (base-col (if is-birch leaf (if is-pine pine-needle needle)))
               (shade (+ shade-base (* 0.14 crown-frac)))
               (tip (* (if is-birch 0.0 1.0)
                       (smoothstep 0.55 0.95 crown-frac) 0.16))
               (surface-col (mix (srgb (* base-col shade))
                                 (* (srgb (* base-col (+ shade 0.08)))
                                    (vec3 0.96 1.12 0.86))
                                 tip))
               ;; Smoothly relax per-column stochastic colours into the exact
               ;; ecological ensemble mean across L2 (32 m) and L3 (64 m) so
               ;; distant hills blend invisibly into FAR-CANOPY-MACRO.
               (coarse-w (* (smoothstep 16.0 64.0 span) 0.74))
               (px-m (/ (* 2.0 entry-dist) (max focal-scale 1.0)))
               (b-mean (swizzle b3 :x))
               (p-mean (* (max (- 1.0 b-mean) 0.0) 0.26))
               (surface-macro
                 (only-where (> coarse-w 0.01) surface-col
                   (canopy-macro-albedo (swizzle p-hit :xz) moisture autumn-val
                                        b-mean p-mean
                                        (mix 0.44 0.96 (expt crown-frac 0.65))
                                        ruska px-m)))
               (surface (mix surface-col surface-macro coarse-w))
               (view-w (/ (* -1.0 entry-rel) entry-dist))
               ;; Velvet opposition effect (hotspot) + height-stratified AO.
               (cos-phase (dot view-w light))
               (hotspot (mix 0.85 1.13 (smoothstep -0.35 0.90 cos-phase)))
               (ao (clamp (mix 0.30 1.0 (expt crown-frac 0.72)) 0.28 1.0))
               (gi-uv (* (swizzle p-hit :xz) (swizzle world-gi :xy)))
               (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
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
               (occlusion (mix 0.34 1.0 ao))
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
               (frost (crown-frost p-hit n ao relief))
               (surface-lit (mix surface (srgb (vec3 0.93 0.96 0.99)) frost))
               (shaded (* surface-lit (+ (* sun-light (* sun visibility
                                                         (+ 0.98 (* 0.32 frost))))
                                         (* indirect occlusion
                                            (mix (vec3 1.0 1.0 1.0)
                                                 (vec3 0.88 0.96 1.12) frost)))))
               (accent (foliage-accent surface-lit sun-light
                                       (swizzle ambient :xyz) light view-w n
                                       visibility ao 1.0 frost 0.0))
               (here-clip (* view-proj (vec4 (- p-hit eye) 1.0)))
               (then-clip (* previous-view-proj
                             (vec4 (- p-hit
                                      (swizzle previous-camera-position :xyz))
                                   1.0))))
          (set-output color (vec4 (hazed (+ shaded accent) p-hit eye
                                         fog-color (swizzle sky-sun :xyz) relief)
                                  1.0))
          (set-output motion (- (clip-uv then-clip) (clip-uv here-clip))))))))

(define-shader-program stand-bricks
  :vertex stand-brick-vertex
  :fragment stand-brick-fragment)
