;;; The woody understorey. Keep a single 65 cm planting lattice with
;;; the meadow flowers, but let a crown last as long as a crown. Neither
;;; proximity to the camera nor screen resolution enters the seed pass.
;;;
;;; The CPU visits only the strips entering ShrubWindow. Store one float
;;; per cell, including empty sites. A wrapped cell never outlives its
;;; world identity. Only the static habitat goes here: use the same parent
;;; height throughout, independent of fine terrain residency. Test actual
;;; water, buildings, fire rings and road cuts when drawing a living site.

(define-shader shrub-seed-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (sites :storage-buffer :binding 2 :element :float
                        :access :read-write)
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
  (let* ((index (swizzle invocation :x))
         (width (uint (swizzle window :z))))
    (when (< index (* width (uint (swizzle window :w))))
      (let* ((cell (window-cell window index))
             (cid (cell-identity cell))
             (fid (first-shoot cid))
             (centre (* (+ cell (vec2 0.5 0.5)) (swizzle habitat :z)))
             (h (sample-ground heights centre lattice))
             (uv (+ (field-uv centre lattice)
                    (/ (vec2 0.5 0.5) (swizzle lattice :w))))
             (land (sample-level landscape linear-repeat uv 0.0))
             (flr (sample-level ground linear-repeat uv 0.0))
             (above (- h (swizzle relief :x)))
             (rise (/ above (max (swizzle relief :y) 1.0)))
             (snow (snow-reach rise (swizzle flr :y) 0.0
                               (swizzle land :z) 0.0))
             (shore (shore-metres (swizzle flr :x)))
             (margin (* (- 1.0 snow)
                        (step 0.001 (swizzle habitat :y))
                        (- 1.0 (smoothstep 0.41 0.94 (swizzle flr :z)))
                        (- 1.0 (smoothstep 0.16 0.58 (swizzle flr :w)))))
             (g (normalize
                 (unpack-normal
                  (swizzle (sample-level normals linear-repeat uv 0.0) :xy))))
             (stand (read-stand closure litter linear-repeat centre
                                (swizzle stand-field :x)
                                (swizzle stand-field :yz)
                                (swizzle land :w)))
             (medium (plant-medium centre land flr g rise stand uv))
             (wet (grass-medium-moisture medium))
             (canopy (grass-medium-forest-cover medium))
             (soil (grass-medium-soil medium))
             (osier (grass-medium-osier medium))
             (stool (and (> osier 0.085)
                         (< (plant-hash fid (uint 12))
                            (min 0.97 (* osier 1.82)))))
             (strand (* margin (sea-buckthorn-bed centre above shore g wet
                                                  canopy soil (swizzle land :z))))
             (thorn (< (plant-hash fid (uint 13)) (* 0.52 strand)))
             ;; One draw per cell. Leave more space around a hazel stool.
             (scrub (* (shrub-beds centre g wet canopy
                                   (grass-medium-heather medium) rise soil)
                       (vec3 0.13 0.065 0.095) margin
                       (smoothstep 0.40 1.20 shore)))
             (pick (plant-hash cid (uint 47)))
             (thicket (< pick (dot scrub (vec3 1.0 1.0 1.0))))
             (inland (if (< pick (swizzle scrub :x)) 20.0
                         (if (< pick (+ (swizzle scrub :x)
                                        (swizzle scrub :y))) 21.0 22.0)))
             (kind (if thorn 19.0 (if thicket inland 18.0)))
             (vigor (plant-hash fid (uint 4)))
             (growth (if thorn (+ 0.66 (* 0.73 vigor))
                         (if thicket (+ 0.62 (* 0.66 vigor))
                             (+ 0.56 (* 0.72 osier) (* 0.26 wet)
                                (* 0.51 vigor))))))
        ;; Integral species and a scale in [0,4). Keep the exact same
        ;; root, dimensions and random lanes through all three meshes.
        (set-buffer-element sites (shrub-address cid)
          (if (or thorn thicket stool) (+ kind (* growth 0.25)) 0.0))))))

(define-shader-program shrub-seed
  :compute shrub-seed-compute)

;;; A crossover emits two copies of one plant with complementary masks.
;;; Outside it, just one. The distance at which a spray loses definition
;;; varies slightly by plant, never by frame. Separate the two intervals
;;; even under a very long lens or an unusually small scene.
(define-shader-function shrub-transition (distance focal growth lod span pixels lens)
  (let* ((size (* growth (+ 0.89 (* 0.22 lod))))
         ;; Finish folding before either terminal fade can begin, even
         ;; on a tiny viewport, so a plant never needs three meshes.
         (edge (max (/ distance (* 0.69 span)) (/ 2.30 (max 0.01 pixels))))
         (relative (/ distance size))
         (metres (max (/ relative lens) (* 57.0 edge)))
         (px (/ focal (max 0.5 relative)))
         (fine (* (smoothstep 6.2 9.4 metres)
                  (max (- 1.0 (smoothstep 48.0 71.0 px))
                       (smoothstep 11.0 17.0 metres))))
         (fold (* (smoothstep 19.0 30.0 metres)
                  (max (- 1.0 (smoothstep 13.0 22.0 px))
                       (smoothstep 36.0 57.0 metres)))))
    (vec2 fine fold)))

;;; Publish only after all masks and the solid contact test. The mesh
;;; handoff can emit two crowns, but there is only one root. Hazel has
;;; an 83 mm ring of poles, juniper spreads low, rose has a narrow neck.
(define-shader-abstraction publish-stool ()
  `(let* ((width (buffer-element scatter (uint 5)))
          (d (- root eye)))
     (when (and (> width (uint 0)) (< (dot d d) 625.0))
       ;; Decode the pitch exactly as the reader does. Even a one-ulp
       ;; difference can put a distant eye in the adjacent cell.
       (let* ((pitch (* 0.001 (float (buffer-element scatter (uint 7)))))
              (origin (stool-origin (swizzle eye :xz) pitch (float width)))
              (i (stool-index (- cell origin) width
                              (buffer-element scatter (uint 6))))
              (spread (if (= kind (uint 21)) 0.116
                          (if (= kind (uint 20)) (mix 0.165 0.085 hue)
                              (if (= kind (uint 22)) 0.052 0.081))))
              (r (clamp (* spread growth) 0.035 0.17)))
         (set-buffer-element scatter i
                             (stool-pack (swizzle d :x) (swizzle d :z)))
         (set-buffer-element scatter (+ i (uint 1))
                             (stool-pack (swizzle d :y) r))))))

(define-shader shrub-cull-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (contacts :storage-buffer :binding 12 :element :vec4)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (instances :storage-buffer :binding 2 :element :vec4
                            :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (sites :storage-buffer :binding 7 :element :float)
                 (scatter :storage-buffer :binding 8 :element :uint
                          :access :read-write)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (fine-heights :texture-2d :binding 2)
                 (water-levels :texture-2d :binding 14)
                 (linear-repeat :sampler :binding 1)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z)))
         (cell (window-cell window index))
         (cid (cell-identity cell))
         (site (buffer-element sites (shrub-address cid))))
    (when (and (< index (* side side)) (> site 0.0))
      (let* ((tile (swizzle window :w))
             (centre (* (+ cell (vec2 0.5 0.5)) tile))
             (eye (swizzle camera-position :xyz))
             (h (sample-ground-fine heights fine-heights centre lattice))
             (offset (- (vec3 (swizzle centre :x) (+ h 0.8)
                              (swizzle centre :y)) eye))
             (dist (sqrt (dot offset offset)))
             (reach (swizzle habitat :x))
             (clip (* view-proj (vec4 offset 1.0)))
             (draw (plant-in-view clip 4.2 (swizzle interaction :xy)))
             ;; Include a strip of offscreen casters at the edge. The
             ;; local shadow map reaches 160 m plus its 48 m lead.
             (cast (and (> (swizzle interaction :z) 0.0)
                        (< dist 212.0)
                        (plant-in-view clip 12.0 (swizzle interaction :xy)))))
        (when (and (< dist reach) (or draw cast))
          (let* ((fid (first-shoot cid))
                 (kind (uint (floor site)))
                 (growth (* 4.0 (fract site)))
                 (hue (plant-hash fid (uint 6)))
                 (lod (plant-hash fid (uint 8)))
                 (height (if (= kind (uint 21)) 2.19
                             (if (= kind (uint 20)) (+ 0.59 (* 1.22 hue))
                                 (if (= kind (uint 22)) 1.37 1.15))))
                 ;; Retire projected coverage, never the plant's scale.
                 (px (feature-pixels (* growth height) (swizzle habitat :z)
                                     dist))
                 (span (* reach (+ 0.87 (* 0.13 lod))))
                 (visible (* (smoothstep 0.68 2.30 px)
                             (- 1.0 (smoothstep (* span 0.69) span dist))))
                 (found (road-search road-segments road-index centre t :paint))
                 (road (planting-road centre h found))
                 (faces (swizzle road :xy))
                 (verge (swizzle road :zw))
                 (open (* (yard-cover centre floor-a size-a floor-b size-b
                                      floor-c size-c hearth)
                          (- 1.0 (max (swizzle faces :x) (swizzle faces :y)))
                          (- 1.0 (swizzle verge :x)) (dry-shoots centre h))))
            (when (and (> visible 0.0) (woody-root open verge fid))
              (let* ((pxz (shoot-root cell tile fid))
                     (py (swizzle (sward-plane pxz) :x))
                     (root (vec3 (swizzle pxz :x) py (swizzle pxz :y)))
                     (uv (+ (field-uv centre lattice)
                            (/ (vec2 0.5 0.5) (swizzle lattice :w))))
                     (g (normalize
                         (unpack-normal
                          (swizzle (sample-level normals linear-repeat uv 0.0)
                                   :xy))))
                     (wind (shoot-bend pxz g))
                     (yaw (* 6.2831853 (plant-hash fid (uint 5))))
                     (weights (shrub-transition dist (swizzle habitat :w)
                                                growth lod span px
                                                (swizzle interaction :w)))
                     (mid (+ kind (shrub-count)))
                     (far (crown-slice kind))
                     (fine (swizzle weights :x))
                     (fold (swizzle weights :y)))
                (when (> (contact-cover (contact-at (- root eye))) 0.5)
                  (publish-stool)
                  (when cast
                    (write-shoot (+ far (tall-count)) 1.0))
                  (when draw
                    (when (< fine 1.0)
                      (write-shoot kind (- 1.0 fine)))
                    (when (and (> fine 0.0) (< fold 1.0))
                      (write-shoot mid (if (< fine 1.0) (- fine 1.0)
                                           (- 1.0 fold))))
                    (when (> fold 0.0)
                      (write-shoot far (if (< fold 1.0) (- fold 1.0)
                                           visible)))))))))))))

(define-shader-program shrub-cull
  :compute shrub-cull-compute)

;;; Cast the folded crown at all ranges. Its triangles already use
;;; the plant's own tips and wind weights. One depth-only draw per
;;; species in the local map, without a second trip through the habitat.
(define-shader shrub-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((caster :uniform-block :binding 0 :members #.*caster*)
                 (instances :storage-buffer :binding 2 :element :vec4)
                 (draw :uniform-block :binding 3 :members #.*grass-class*)
                 (meshes :storage-buffer :binding 5 :element :vec4)))
  (let* ((sp (uint (+ (swizzle class :x) 0.5)))
         (inst (* (+ (botanical-base sp) instance-index) (uint 2)))
         (i0 (buffer-element instances inst))
         (i1 (buffer-element instances (+ inst (uint 1))))
         (root (swizzle i0 :xyz))
         (yaw (swizzle i1 :x))
         (hue (swizzle i1 :w))
         (vbase (* vertex-index (uint 3)))
         (v0 (buffer-element meshes vbase))
         (lane (swizzle (buffer-element meshes (+ vbase (uint 2))) :w))
         (flex (if (= (swizzle v0 :w) 7.0)
                   (/ (floor (/ lane 16384.0)) 1023.0) lane))
         (form (shrub-form sp))
         (stretch (shrub-stretch (= form (uint 20)) (= form (uint 19)) hue))
         (p (* (swizzle v0 :xyz) (swizzle i0 :w) stretch))
         (cy (cos yaw))
         (sy (sin yaw))
         (offset (vec3 (- (* (swizzle p :x) cy) (* (swizzle p :z) sy))
                       (swizzle p :y)
                       (+ (* (swizzle p :x) sy) (* (swizzle p :z) cy))))
         (lean (botanical-lean (shoot-tilt (swizzle i1 :y))
                               (shoot-tilt (swizzle i1 :z)) hue (swizzle p :y)))
         (wind (shoot-sway root flex (swizzle i1 :y)))
         (rel (+ (- root (swizzle focus :xyz)) offset lean wind)))
    (set-output clip-position
                (clip (* light-view (vec4 rel 1.0)) (vec2 0.0 0.0)))))

(define-shader-program shrub-shadow
  :vertex shrub-shadow-vertex)
