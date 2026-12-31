;;; -- streamed forest ------------------------------------------------------
;;;
;;; Classify visible trees by species, variant and projected size. At
;;; most two neighbouring representations share a tree using the same
;;; temporal threshold. A near sun cascade draws the branch silhouettes,
;;; the outer one much cheaper cones. The camera, both shadow views and
;;; root contact shading all pull from the same authoritative tree records.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *forest*
    '((view :mat4)                 ; world to the culling view's clip
      (eye :vec4                   ; the view's centre, toward which trees wrap
       :components ((:xyz :quantity :world-position :unit :metre)))
      (world :vec4                 ; period xy, tiles per metre zw
       :components ((:xy :quantity :plan-extent :unit :metre)))
      (cull :vec4)                 ; side plane lengths xy, |row y|, scene height
      (edge-a :vec4)               ; receiver planes in focus space
      (edge-b :vec4)
      (face-a :vec4)               ; sun-facing camera planes
      (face-b :vec4)
      (face-c :vec4)
      (face-d :vec4)
      (tree-window :vec4)          ; near UV centre and inset zoom
      (wind-eye :vec4              ; actual eye, even when culling for the sun
       :components ((:xyz :quantity :world-position :unit :metre)))
      (mode :vec4)))               ; x: 1 for the sun's near cascade, 2
                                   ; for its far one, y: pass, z: pixel
                                   ; slope, w: extra instance budget
  (defparameter *forest-class*
    '((class :vec4))))             ; first candidate, folded sprays, 0, 0

;;; The tree classes' shape, shared between world.lisp and C++ via luv-shaderc's
;;; generated tree_steps.hh: each species has multiple botanical archetype
;;; variants across coverage-conserving LOD tiers.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *tree-steps*
    '((:tree-species 7)
      (:tree-variants 3)
      (:tree-tiers 3)))

  (defun tree-step (row)
    (rest (assoc row *tree-steps*))))

(define-shader-abstraction tree-species ()
  `(uint ,(first (tree-step :tree-species))))

(define-shader-abstraction tree-variants ()
  `(uint ,(first (tree-step :tree-variants))))

(define-shader-abstraction tree-tiers ()
  `(uint ,(first (tree-step :tree-tiers))))

;;; Camera tiers, fine to coarse: 4 spruces near enough to show their
;;; twigs, 3 wood + botanical cards, 2 folded boughs, 1 reduced branch
;;; fans, 0 the same fans dissolving into the distant stand.
(define-shader-abstraction forest-draw-tiers ()
  `(uint ,(+ (first (tree-step :tree-tiers)) 2)))

;;; The world is periodic: each individual wraps toward the view.
(define-shader-function tree-root (root period eye)
  (let* ((eps-x (quantity 0.001 :quantity :extent-x :unit :metre))
         (eps-z (quantity 0.001 :quantity :extent-z :unit :metre))
         (half (quantity 0.5 :unit :one))
         (px (swizzle period :x))
         (pz (swizzle period :y))
         (root-p (assume-quantity root :quantity :world-position :unit :metre))
         (dx (- (swizzle eye :x) (swizzle root-p :x)))
         (dz (- (swizzle eye :z) (swizzle root-p :z)))
         (shift-x (* px (floor (+ (/ dx (max px eps-x)) half))))
         (shift-z (* pz (floor (+ (/ dz (max pz eps-z)) half)))))
    (+ root (vec3 (representation shift-x) 0.0 (representation shift-z)))))

;;; Twice the focal length in detail pixels. The cull, individual trees,
;;; stand bricks and the far canopy all use the same filtered resolution.
(define-shader-function frame-focal-scale (view-right)
  (swizzle view-right :w))

;;; Decode packed closure-lift and complementary LOD cross-fade code from i3.w:
;;;   |i3.w| = code + closure_lift, where closure_lift in [0, 0.14] and
;;;   code = 0 (opaque) or 1..250 (threshold t = (code - 0.5) / 250).
;;;   Sign >= 0 => retiring (+t, discard when dither >= t);
;;;   Sign <  0 => entering (-t, discard when dither <  t).
(define-shader-function unpack-closure-lift (packed)
  (fract (abs packed)))

(define-shader-function unpack-lod-fade (packed)
  (let* ((a (abs packed))
         (code (floor a)))
    (if (< code 0.5)
        0.0
        (let* ((thr (/ (- code 0.5) 250.0)))
          (if (< packed 0.0) (* -1.0 thr) thr)))))

(define-shader-function pack-lod-fade (closure-lift w entering)
  (let* ((thr (clamp (- 1.0 w) 0.002 0.998))
         (code (clamp (+ (floor (* thr 250.0)) 1.0) 1.0 250.0))
         (v (+ code (clamp closure-lift 0.0 0.45))))
    (if entering (* -1.0 v) v)))

;;; A 4.2 m crown normally transfers to the stand between 10.2 and
;;; 6.15 scene pixels across. Keep the end inside the streamed tiles
;;; at high resolutions and keep a useful individual band on small
;;; displays. The stand uses exactly these distances too.
(define-shader-function stand-start (focal-scale)
  (clamp (* (/ 4.2 10.2) focal-scale) 338.0 660.0))

(define-shader-function far-forest-handoff (dist focal-scale)
  (let* ((start (stand-start focal-scale))
         (end (clamp (* (/ 4.2 6.15) focal-scale) 550.0 1020.0)))
    (smoothstep start end dist)))

;;; Subalpine autumn treeline (Lapland ruska): high mountain birches below
;;; the snowline ripen deeper into warm copper-amber and russet.
(define-shader-function foliage-ruska-shift (world relief)
  (let* ((rise (/ (- (swizzle world :y) (swizzle relief :x))
                  (max (swizzle relief :y) 1.0))))
    (* 0.18 (smoothstep 0.44 0.68 rise))))

;;; How far the bough under this pixel lies open to the sky, from 1 when
;;; seen from above to -1 when seen from below. Crown normals bulge like a
;;; ball and cannot tell. Slopes come from the clip position, which stays
;;; exact far out on the map. DX and DY are its derivatives.
(define-shader-function bough-face (dx dy right up forward to-eye)
  (let* ((face (cross3 (+ (* right (swizzle dx :x)) (* up (swizzle dx :y))
                          (* forward (swizzle dx :w)))
                       (+ (* right (swizzle dy :x)) (* up (swizzle dy :y))
                          (* forward (swizzle dy :w)))))
         (tilt (/ (swizzle face :y) (max 1.0e-12 (sqrt (dot face face))))))
    (if (< (dot face to-eye) 0.0) (- 0.0 tilt) tilt)))

;;; Lowland boughs shed their load between snowfalls. Higher up the snow
;;; stays, heaped on the sky-facing side of each spray. Move the threshold
;;; through the clumps rather than washing every needle the same grey.
(define-shader-function crown-frost (winter fresh world normal ao relief face)
  (let* ((rise (/ (- (swizzle world :y) (swizzle relief :x))
                  (max (swizzle relief :y) 1.0)))
         (rime (* 0.45 (smoothstep 0.68 0.86 rise)
                  (smoothstep 0.34 0.82 (swizzle normal :y))
                  (smoothstep 0.55 0.92 ao)))
         (held (max fresh (smoothstep 0.20 0.57 rise)))
         (load
           (only-where (> (* winter held) 0.0) 0.0
             (let* ((at (+ (swizzle world :xz)
                           (* (swizzle world :y) (vec2 0.61 0.83))))
                    ;; Leaves hide how regular these waves are.
                    (heap (* (sin (* 4.1 (swizzle at :x)))
                             (sin (* 3.7 (swizzle at :y)))))
                    (twig (sin (dot at (vec2 13.7 17.9)))))
               (* 0.95 held
                  (smoothstep -0.04 0.30
                    (+ (mix -0.84 0.12 held) (mix (swizzle normal :y) face 0.44)
                       (* 0.20 heap)
                       (* 0.09 twig) (* 0.30 (- ao 0.6)))))))))
    (mix rime load winter)))

;;; Keep the same subdued olive under the snow at every canopy tier.
(define-shader-abstraction winter-crown (surface frost)
  `(mix (* ,surface (mix (vec3 1.0 1.0 1.0) (vec3 0.84 0.65 0.89)
                         (swizzle ambient :w)))
        (srgb (vec3 0.93 0.96 0.99)) ,frost))

;;; Shared foliage optical finish across 3D trees and far canopy: waxy cuticle
;;; sheen, warm backlit leaf transmission (amplified at golden hour), grazing
;;; low-sun amber crown rim, and cool sky silhouette rim for dusk separation.
(define-shader-function foliage-accent (surface sun-light ambient light to-eye
                                        n visibility ao foliage frost
                                        near-fade)
  (let* ((half-v (normalize (+ light to-eye)))
         (daylight (smoothstep -0.04 0.16 (swizzle light :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.12 0.48
                                                (swizzle light :y)))))
         (grazing (expt (clamp (- 1.0 (abs (dot n to-eye))) 0.0 1.0) 2.6))
         (up-face (smoothstep -0.10 0.65 (swizzle n :y)))
         (sheen (* sun-light
                   (* foliage visibility ao (- 1.0 (* 0.5 frost))
                      (+ 0.04 (* 0.05 near-fade))
                      (expt (clamp (dot n half-v) 0.0 1.0) 18.0))))
         (back-dot (clamp (dot (* -1.0 to-eye) light) 0.0 1.0))
         (wrap-back (clamp (/ (+ (dot (* -1.0 n) light) 0.35) 1.35) 0.0 1.0))
         ;; A leaf turned flat to the sun passes far more light than one
         ;; seen edge-on to it, so neighbours in a crown differ. What
         ;; comes through has crossed the pigment twice.
         (facing (mix 1.0 (+ 0.16 (* 1.62 (abs (dot n light)))) near-fade))
         (deep (mix (vec3 1.0 1.0 1.0)
                    (+ (vec3 0.30 0.30 0.30)
                       (* 1.25 (/ surface
                                  (max 0.02 (max (swizzle surface :x)
                                                 (swizzle surface :y))))))
                    (* 0.62 near-fade)))
         (glow-tint (mix (vec3 1.18 1.08 0.68) (vec3 1.42 0.90 0.42) golden))
         (glow (* surface glow-tint deep sun-light
                  (* facing foliage visibility ao (- 1.0 (* 0.65 frost))
                     (+ (* (+ 0.58 (* 0.44 golden)) (expt back-dot 2.8))
                        (* (+ 0.14 (* 0.18 golden)) wrap-back)))))
         (sun-rim (* surface (vec3 1.28 0.88 0.44) sun-light
                     (* foliage visibility ao (+ 0.22 (* 0.38 golden)) grazing
                        (smoothstep 0.02 0.65 (swizzle n :y)))))
         ;; Diffuse transmission through the outer shoots. Keep the
         ;; shaded underside cool and the sun-facing tips warmer.
         ;; A thin outer shoot can be in shadow on the eye side but
         ;; glow at the tip. Use the same light as the sun shafts.
         ;; The atlas thins needles at the tip and keeps the midrib
         ;; and the wood dark. Suppress this lobe under frost.
         (tips (* near-fade (smoothstep 0.69 1.0 back-dot)
                  (smoothstep 0.30 0.87 foliage) (- 1.0 frost)))
         (warmed (mix surface (* (sqrt surface) (vec3 1.0 0.67 0.33))
                      (* 0.69 tips)))
         (scatter (* warmed sun-light (vec3 1.14 0.96 0.69)
                     (* (+ 0.081 (* near-fade 0.12) (* 0.77 tips))
                        foliage daylight (- 1.0 visibility) ao
                        (+ 0.52 (* up-face 0.48)))))
         (sky-rim (* surface ambient (vec3 0.75 0.92 1.22)
                     (* foliage ao
                        (+ (* grazing 0.26 up-face)
                           (* near-fade (- 1.0 visibility) 0.88))))))
    (+ sheen glow sun-rim scatter sky-rim)))

;;; One individual's local frame and proportions, transforming a pre-generated
;;; botanical archetype (tree_archetypes.cc) into the world with its own yaw,
;;; lean, height, crown width, trunk girth, and ecological state.
(define-shader-struct tree-frame
  (root :vec3) (up :vec3) (right :vec3) (shear :vec3)
  (height :float) (crown-radius :float) (trunk-radius :float)
  (closure :float) (seed :uint) (kind :uint))

(define-shader-function stem-lean (packed)
  (let* ((word (bit-cast :uint packed))
         (x (float (mod (/ word (uint 256)) (uint 2048))))
         (z (float (mod (/ word (uint 524288)) (uint 2048)))))
    (* (- (vec2 x z) (vec2 1024.0 1024.0)) 0.00039101)))

(define-shader-function make-tree-instance (root-height up-radius ecology
                                            identity root crown-scale)
  (let* ((seed (bit-cast :uint (swizzle identity :x)))
         (kind (bit-cast :uint (swizzle identity :y)))
         (conifer (= kind (uint 1)))
         (pine (= kind (uint 2)))
         (fell (= kind (uint 3)))
         (snag (= kind (uint 4)))
         ;; Dead wood is given its own axis, longer than any normal by
         ;; one and its girth: a log lies along the ground, and the stump
         ;; it broke from stands beside it.
         (given (swizzle up-radius :xyz))
         (span (sqrt (dot given given)))
         (felled (> span 1.5))
         (lean (stem-lean (swizzle identity :z)))
         (up (normalize (+ (vec3 0.0 1.0 0.0)
                           (* 0.08 (vec3 (swizzle up-radius :x) 0.0
                                         (swizzle up-radius :z)))
                           (vec3 (swizzle lean :x) 0.0 (swizzle lean :y)))))
         (up (if felled (/ given span) up))
         (right0 (normalize (cross3 up (if (> (abs (swizzle up :z)) 0.8)
                                           (vec3 0.0 1.0 0.0)
                                           (vec3 0.0 0.0 1.0)))))
         (fwd0 (cross3 right0 up))
         (yaw (* 6.2831853 (tree-hash seed (uint 7))))
         (cy (cos yaw))
         (sy (sin yaw))
         (right (+ (* right0 cy) (* fwd0 sy)))
         ;; The slope of the soil relative to the tree's leaning frame.
         ;; Encode this in place of the redundant forward vector, so both
         ;; shadow and colour follow the bank without a texture fetch.
         (tilt (- (/ (swizzle up :xz) (swizzle up :y))
                  (/ (swizzle up-radius :xz)
                     (max 0.6 (swizzle up-radius :y)))))
         (shear (if felled (vec3 0.0 0.0 0.0)
                    (vec3 (swizzle tilt :x) 0.0 (swizzle tilt :y))))
         (height (swizzle root-height :w))
         (closure (smoothstep 0.12 0.42 (swizzle ecology :z))))
    (make-tree-frame
     :root root :up up :right right :shear shear
     :height height
     :crown-radius (* (swizzle up-radius :w) crown-scale
                      (if pine 1.22 (if snag 0.78 1.0)))
     :trunk-radius (if felled (- span 2.0)
                       (* height (if (or conifer snag) 0.0078
                                     (if (= kind (uint 5)) 0.026
                                         (if (= kind (uint 6)) 0.038
                                             (if fell 0.014 0.0085))))
                          (+ 0.85 (* 0.30 (tree-hash seed (uint 6))))))
     :closure closure
     :seed seed :kind kind)))

;;; Each class owns one contiguous slice of the compacted visible-tree buffer.
;;; Pass 0 culls and records each survivor's rank within its class; pass 1
;;; prefixes class slot offsets into CANDIDATES; pass 2 evaluates each
;;; surviving tree's frame, distant trunk pixel-floor, and species palette
;;; ONCE per visible tree into VISIBLE (6 vec4s per instance) so vertex
;;; shaders read a tiny sequential L1-hot record instead of repeating hashes,
;;; trig, and scattered reads from the full forest table on every vertex.
(define-shader-abstraction forest-class-count ()
  `(uint ,(* (first (tree-step :tree-species))
             (first (tree-step :tree-variants))
             (+ (first (tree-step :tree-tiers)) 2))))

;;; One spare command follows the mesh, root and hero card draws.
(define-shader-abstraction forest-partners ()
  `(* (uint 5) (+ (* (uint 2) (forest-class-count))
                  (* (uint 2) (tree-species) (tree-variants)))))

(define-shader-abstraction forest-class-start (class)
  (loop with count = (* (first (tree-step :tree-species))
                        (first (tree-step :tree-variants))
                        (+ (first (tree-step :tree-tiers)) 2))
        with start = '(uint 0)
        for i below (1- count)
        do (setf start `(+ ,start
                           (if (> ,class (uint ,i))
                               (buffer-element arguments (uint ,(+ 1 (* 5 i))))
                               (uint 0))))
        finally (return start)))

;;; Keep needle colour on the warm side of deep green in both the
;;; individual tree and the mixed stand. Hue varies by crown.
(define-shader-function spruce-needles (hue moisture)
  (vec3 (+ 0.282 (* 0.104 hue))
        (+ 0.359 (* 0.046 moisture) (* 0.072 hue))
        (+ 0.212 (* 0.032 hue))))

(define-shader-function pine-needles (hue moisture)
  (vec3 (+ 0.262 (* 0.105 hue))
        (+ 0.347 (* 0.042 moisture) (* 0.070 hue))
        (+ 0.186 (* 0.032 hue))))

;;; Give saplings a height floor and stagger neighbours by stable ID.
;;; Both the classifier and the scatter pass must agree. Reserve space
;;; for each transition even with a very low or high focal scale. An
;;; unfinished pair at the next boundary would turn into a hard cut.
(define-shader-function tree-transitions (distance focal height id)
  (let* ((stagger (+ 0.88 (* 0.24 (tree-hash id (uint 63)))))
         (adjust (clamp (/ 22.5 (max height 1.0)) 1.0 3.5))
         (px (* 0.5 height (/ focal distance) stagger adjust))
         (band (/ distance (stand-start focal)))
         ;; A fixed 82 m minimum forces whole trees through the most
         ;; detailed path even on a small scene. Scale the minimum too.
         ;; Keep the first exchange beyond the close spruce handoff.
         (span (clamp (/ focal 1750.0) 0.26 1.0))
         (w32 (* (smoothstep 82.0 104.0 (/ distance span))
                 (max (- 1.0 (smoothstep 108.0 135.0 px))
                      (smoothstep 0.48 0.65 band))))
         (w21 (* (smoothstep 104.0 148.0 (/ distance span))
                 (max (- 1.0 (smoothstep 39.0 56.0 px))
                      (smoothstep 0.72 1.0 band)))))
    (vec2 w32 w21)))

;;; Swap a spruce's whole-bough cards for separate twigs once a texel of
;;; the bough would cover more than a pixel. Always done before the
;;; first of TREE-TRANSITIONS begins.
(define-shader-function close-transition (distance offset focal id)
  (let* ((stagger (+ 0.90 (* 0.20 (tree-hash id (uint 64)))))
         ;; At low resolution retain individual shoots under the tree.
         ;; A tall spruce's centre may be twelve metres overhead while
         ;; its lowest branch brushes the lens. With a 13 m floor this
         ;; exchange ends before 19 m, the next starts beyond 21 m.
         (across (swizzle offset :xz))
         (span (mix 13.0 8.0 (smoothstep 4.5 9.0 (sqrt (dot across across)))))
         (start (* stagger (clamp (* 0.0125 focal) span 30.0))))
    (smoothstep start (* 1.32 start) distance)))

;;; Match ForestGrid::update_coverage. Mask the unwrapped tile coordinates
;;; so cells on opposite sides of the world seam address their own
;;; entries even when the map size is not a power of two.
(define-shader-function forest-tile-slot (xz tile-scale)
  (let* ((tile (floor (* xz tile-scale)))
         (x (logand (bit-cast :uint (int (swizzle tile :x))) (uint 31)))
         (z (logand (bit-cast :uint (int (swizzle tile :y))) (uint 31))))
    (+ x (* z (uint 32)))))

(define-shader-function reaches-shadow-inset (clip radius cull window)
  (let* ((centre (* (- (swizzle window :xy) (vec2 0.5 0.5)) (vec2 2.0 -2.0)))
         (margin (* radius (swizzle cull :xy)))
         (gap (- (abs (- (swizzle clip :xy) centre)) margin))
         (edge (* gap (swizzle window :zw))))
    (< (max (swizzle edge :x) (swizzle edge :y)) 1.0)))

;;; Within each species/variant put the trees that reach the fine map
;;; first. The regular near map draws both contiguous runs. Light-space
;;; overlap keeps off-screen trees casting across the camera. Include
;;; two metres of sway and leave the far cascade alone.
(define-shader-function shadow-tree-slot (slot mode clip radius cull window)
  (let* ((inside (reaches-shadow-inset clip (+ radius 2.0) cull window)))
    (if (< (swizzle mode :x) 1.5)
        (+ (* (uint 2) slot) (if inside (uint 0) (uint 1)))
        slot)))

;;; Settle before the folded boughs take over. The visible tree and its
;;; shadow share the same distance. The light's focus leads the camera by
;;; 48 m and would make shadows sway as the camera turned in place.
(define-shader-function wind-weight (root at)
  (let* ((d (- root at)))
    (- 1.0 (smoothstep 60.0 82.0 (sqrt (dot d d))))))

(define-shader forest-cull-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((forest :uniform-block :binding 1 :members #.*forest*)
                 (trees :storage-buffer :binding 2 :element :vec4)
                 (candidates :storage-buffer :binding 3 :element :uint
                             :access :read-write)
                 (arguments :storage-buffer :binding 4 :element :uint
                            :access :read-write)
                 (blocks :storage-buffer :binding 5 :element :uint)
                 (classified :storage-buffer :binding 6 :element :uint
                             :access :read-write)
                 (visible :storage-buffer :binding 7 :element :vec4
                          :access :read-write)
                 (hzb-info :uniform-block :binding 8 :members #.*hzb-cull*)
                 (hzb :storage-buffer :binding 9 :element :float)
                 (loaded :storage-buffer :binding 10 :element :float)))
  (let* ((lane (swizzle invocation :x))
         (block (* (/ lane (uint 64)) (uint 2)))
         (item (mod lane (uint 64))))
    (when (< (swizzle mode :y) 0.5)
      (set-buffer-element classified (* lane (uint 2)) (uint 0))
      (set-buffer-element classified (+ (* lane (uint 2)) (uint 1)) (uint 0))
      (when (< item (buffer-element blocks (+ block (uint 1))))
        (let* ((index (+ (buffer-element blocks block) item))
               (row (* index (uint 4)))
               (root-height (buffer-element trees row))
               (crown (swizzle (buffer-element trees (+ row (uint 1))) :w))
               (id-row (buffer-element trees (+ row (uint 3))))
               (seed (bit-cast :uint (swizzle id-row :x)))
               (kind (bit-cast :uint (swizzle id-row :y)))
               (shadow (> (swizzle mode :x) 0.5))
               (height (swizzle root-height :w))
               (centre-of-p (swizzle eye :xyz))
               (centre-of (representation centre-of-p))
               (root (tree-root (swizzle root-height :xyz) (swizzle world :xy)
                                centre-of-p))
               ;; A log lies to any side of its root.
               (snag (= kind (uint 4)))
               (centre (+ root (vec3 0.0 (if snag 0.0 (* 0.52 height)) 0.0)))
               (radius (+ (* (if snag 1.05 0.55) height) (* 1.4 crown)))
               (clip (* view (vec4 centre 1.0)))
               (w (swizzle clip :w))
               (inside (and (> w (* -1.0 radius))
                            (< (abs (swizzle clip :x))
                               (+ w (* radius (swizzle cull :x))))
                            (< (abs (swizzle clip :y))
                               (+ w (* radius (swizzle cull :y))))))
               (offset (- centre centre-of))
               (distance (max (sqrt (dot offset offset)) 0.6))
               (focal-scale (* (swizzle cull :z) (swizzle cull :w)))
               (scale (/ focal-scale distance))
               (crown-pixels (* crown scale))
               (w-far (far-forest-handoff distance focal-scale)))
          ;; The far cascade's texels are a metre and a half: a sapling's
          ;; crown is under one and casts nothing there.  Camera trees stay
          ;; full-size until FAR-FOREST-HANDOFF completes their stochastic
          ;; transfer to the distant stand.
          (when (and inside
                     (or (and shadow
                              (if (< (swizzle mode :x) 1.5)
                                  ;; Allow for wind, jitter and filter taps.
                                  (let* ((p (vec4 offset 1.0))
                                         (side (min (dot edge-a p)
                                                    (dot edge-b p)))
                                         (across (min (dot face-a p)
                                                      (dot face-b p)))
                                         (along (min (dot face-c p)
                                                     (dot face-d p))))
                                    (> (+ (min side (min across along))
                                          radius 3.0) 0.0))
                                  (> crown 1.2)))
                         (and (not shadow) (< w-far 0.996)
                              (> crown-pixels 1.35)
                              (not (hzb-occluded centre
                                                 (max (* (if snag 1.05 0.58)
                                                         height)
                                                      (* 1.35 crown))
                                                 hzb-view hzb-eye
                                                 hzb-cull hzb)))))
            (let* ((identity (bit-cast :uint (swizzle id-row :w)))
                   (weights (tree-transitions distance focal-scale height
                                              identity))
                   (species (min kind (- (tree-species) (uint 1))))
                   (variant (mod seed (tree-variants)))
                   (w32 (swizzle weights :x))
                   (w21 (swizzle weights :y))
                   (is-far (> w-far 0.004))
                   (w43 (if (= species (uint 1))
                            (close-transition distance offset focal-scale
                                              identity)
                            1.0))
                   (xfade-43 (and (not shadow) (> w43 0.004) (< w43 0.996)))
                   (xfade-32 (and (not shadow) (not is-far)
                                  (> w32 0.004) (< w32 0.996)))
                   (xfade-21 (and (not shadow) (not is-far)
                                  (>= w32 0.996) (> w21 0.004) (< w21 0.996)))
                   ;; Reserve only the second instance of a pair.
                   ;; If the spare pool fills, keep the closer match
                   ;; without punching a hole in the forest.
                   (tile-scale (swizzle (representation world) :zw))
                   (tile (forest-tile-slot (swizzle root :xz) tile-scale))
                   (pair (and (or xfade-43 xfade-32 xfade-21)
                              (> (buffer-element loaded tile) 0.996))))
              (let-vars ((accepted (uint 0)))
                (when pair
                  (let* ((ticket (atomic-add arguments (forest-partners)
                                             (uint 1))))
                    (when (< ticket (uint (swizzle mode :w)))
                      (set-var accepted (uint 1)))))
                (let* ((paired (> accepted (uint 0)))
                       (tier1 (if is-far (uint 0)
                                  (if (or (< w43 0.5) (and xfade-43 paired))
                                      (uint 4)
                                  (if (or (< w32 0.5) (and xfade-32 paired))
                                      (uint 3)
                                      (if (or (< w21 0.5) (and xfade-21 paired)
                                              xfade-32)
                                          (uint 2)
                                          (uint 1))))))
                       (slot-base (+ (* species (tree-variants)) variant))
                       (class1 (if shadow
                                   (shadow-tree-slot slot-base mode clip radius
                                                     cull tree-window)
                                   (+ (* slot-base (forest-draw-tiers)) tier1)))
                       (arg1 (+ (* class1 (uint 5)) (uint 1)))
                       (slot1 (atomic-add arguments arg1 (uint 1)))
                       (n (forest-class-count))
                       (rank1 (+ (uint 1) (+ class1 (* slot1 n)))))
                  (set-buffer-element classified (* lane (uint 2)) rank1)
                  (when paired
                    (let* ((tier2 (if xfade-43 (uint 3)
                                      (if xfade-32 (uint 2) (uint 1))))
                           (class2 (+ (* slot-base (forest-draw-tiers)) tier2))
                           (arg2 (+ (* class2 (uint 5)) (uint 1)))
                           (slot2 (atomic-add arguments arg2 (uint 1)))
                           (rank2 (+ (uint 1) (+ class2 (* slot2 n))))
                           (next (+ (* lane (uint 2)) (uint 1))))
                      (set-buffer-element classified next rank2))))))))))
    (when (and (> (swizzle mode :y) 0.5) (< (swizzle mode :y) 1.5)
               (< lane (forest-class-count)))
      (set-buffer-element candidates lane (forest-class-start lane))
      (when (< (swizzle mode :x) 0.5)
        (let* ((count (buffer-element arguments (+ (* lane (uint 5)) (uint 1))))
               (ao-slot (+ (forest-class-count) lane)))
          (set-buffer-element arguments (+ (* ao-slot (uint 5)) (uint 1))
                              count)
          (when (>= (mod lane (forest-draw-tiers)) (uint 3))
            (let* ((close (- (mod lane (forest-draw-tiers)) (uint 3)))
                   (card-slot (+ (* (uint 2) (forest-class-count))
                                 (* close (tree-species) (tree-variants))
                                 (/ lane (forest-draw-tiers)))))
              (set-buffer-element arguments (+ (* card-slot (uint 5)) (uint 1))
                                  count))))))
    (when (> (swizzle mode :y) 1.5)
      ;; The prefix scan has finished. Its spare indirect slots can
      ;; now hold the count for the whole near map, without changing
      ;; the base or the count of the inset's first run.
      (when (and (> (swizzle mode :x) 0.5) (< (swizzle mode :x) 1.5)
                 (< lane (* (tree-species) (tree-variants))))
        (let* ((first (+ (* lane (uint 10)) (uint 1)))
               (full (+ lane (* (uint 2) (tree-species) (tree-variants))))
               (count (+ (buffer-element arguments first)
                         (buffer-element arguments (+ first (uint 5))))))
          (set-buffer-element arguments (+ (* full (uint 5)) (uint 1))
                              count)))
      (let* ((mark1 (buffer-element classified (* lane (uint 2))))
             (mark2 (buffer-element classified (+ (* lane (uint 2)) (uint 1)))))
        (when (> mark1 (uint 0))
          (let* ((rank1 (- mark1 (uint 1)))
                 (class1 (mod rank1 (forest-class-count)))
                 (slot1 (+ (buffer-element candidates class1)
                           (/ rank1 (forest-class-count))))
                 (out1 (* slot1 (uint 6)))
                 (index (+ (buffer-element blocks block) item))
                 (row (* index (uint 4)))
                 (root-height (buffer-element trees row))
                 (up-radius (buffer-element trees (+ row (uint 1))))
                 (ecology (buffer-element trees (+ row (uint 2))))
                 (id-row (buffer-element trees (+ row (uint 3))))
                 (shadow (> (swizzle mode :x) 0.5))
                 (near-shadow (and shadow (< (swizzle mode :x) 1.5)))
                 (centre-of-p (swizzle eye :xyz))
                 (centre-of (representation centre-of-p))
                 (root (tree-root (swizzle root-height :xyz) (swizzle world :xy)
                                  centre-of-p))
                 (tf (make-tree-instance root-height up-radius ecology id-row
                                         root (if near-shadow 0.80 1.0)))
                 (kind (tree-frame-kind tf))
                 (seed (tree-frame-seed tf))
                 (height (tree-frame-height tf))
                 (fell (= kind (uint 3)))
                 (tr (tree-frame-trunk-radius tf))
                 (to-eye (- root centre-of))
                 (dist (max (sqrt (dot to-eye to-eye)) 0.6))
                 (pixel (swizzle mode :z))
                 ;; Keep 3D trees at true full height and crown radius right
                 ;; through the stochastic handoff to the distant stand
                 ;; (never shrinking crowns into miniature spikes).
                 ;; A thin stem can disappear against the sky even while
                 ;; its crown still covers many pixels. Keep isolated trees
                 ;; connected. Thin out subpixel stems only in dense stands.
                 (wide-r (max tr (* 0.36 dist pixel)))
                 (stand (smoothstep 0.085 0.33 (swizzle ecology :z)))
                 (trunk-kept (or (< dist 280.0)
                                 (< (tree-hash seed (uint 330))
                                    (mix 1.0 (/ tr (max wide-r 0.0001))
                                         stand))))
                 (r-trunk (if shadow tr (if trunk-kept wide-r 0.0)))
                 ;; Oak and apple fork from the bole. Lifting the arms alone
                 ;; would detach the highest fork from its collar.
                 (closure-lift
                   (if (or fell (= kind (uint 5)) (= kind (uint 6)))
                       0.0 (* 0.14 (tree-frame-closure tf))))
                 ;; Fade small crowns out over pixels as they become
                 ;; unresolved. Reuse the positive (retiring) code
                 ;; outside the dual-emission bands.
                 (centre (+ root (vec3 0.0 (* 0.52 height) 0.0)))
                 (c-off (- centre centre-of))
                 (c-dist (max (sqrt (dot c-off c-off)) 0.6))
                 (focal-scale (* (swizzle cull :z) (swizzle cull :w)))
                 (px (* (swizzle up-radius :w) (/ focal-scale c-dist)))
                 (has-xfade (> mark2 (uint 0)))
                 (tile-scale (swizzle (representation world) :zw))
                 (tile (forest-tile-slot (swizzle root :xz) tile-scale))
                 (ready (buffer-element loaded tile))
                 (w-xfade
                   (if has-xfade
                       (let* ((identity (bit-cast :uint (swizzle id-row :w)))
                              (weights (tree-transitions c-dist focal-scale
                                                         height identity))
                              (tier1 (mod class1 (forest-draw-tiers))))
                         (if (= tier1 (uint 4))
                             (close-transition c-dist c-off focal-scale
                                               identity)
                             (if (= tier1 (uint 3))
                                 (swizzle weights :x)
                                 (swizzle weights :y))))
                       (if shadow 0.0
                           (- 1.0 (min ready (smoothstep 1.35 2.67 px))))))
                 (cl1 (if (> w-xfade 0.004)
                          (pack-lod-fade closure-lift w-xfade (< 1.0 0.0))
                          closure-lift))
                 (cl2 (if has-xfade
                          (pack-lod-fade closure-lift w-xfade (> 1.0 0.0))
                          closure-lift))
                 (v0 (vec4 root height))
                 (v1 (vec4 (tree-frame-right tf) (tree-frame-crown-radius tf)))
                 (v2 (vec4 (tree-frame-up tf) r-trunk))
                 (v3-1 (vec4 (tree-frame-shear tf) cl1))
                 (v3-2 (vec4 (tree-frame-shear tf) cl2))
                 (conifer (= kind (uint 1)))
                 (pine (= kind (uint 2)))
                 (moisture (swizzle ecology :y))
                 (autumn (swizzle ecology :w))
                 (hue (- (tree-hash seed (uint 50)) 0.5))
                 (shade-base (- 0.92 (* 0.06 (tree-hash seed (uint 51)))))
                 (reach-base (+ 0.58 (* 0.62 (expt (tree-hash seed (uint 52))
                                                   1.8))))
                 (turn-base (+ (* 1.15 autumn)
                               (* 0.45 (- (tree-hash seed (uint 53)) 0.5))
                               -0.08))
                 (needle (spruce-needles hue moisture))
                 (pine-needle (pine-needles hue moisture))
                 (green (vec3 (+ 0.40 (* 0.08 hue))
                              (+ 0.58 (* 0.05 moisture))
                              0.21))
                 (oak-green (vec3 (+ 0.385 (* 0.11 hue))
                                  (+ 0.455 (* 0.05 moisture)) 0.155))
                 (foliage-base (if conifer needle
                                   (if pine pine-needle
                                       (if (= kind (uint 5)) oak-green green))))
                 ;; Both near projections reuse this one weight per tree.
                 (sway (if (and near-shadow
                                (> (swizzle (tree-frame-up tf) :y) 0.6))
                           (wind-weight root (representation
                                               (swizzle wind-eye :xyz)))
                           0.0))
                 (v4 (if shadow
                         (vec4 sway 0.0 0.0 (float kind))
                         (vec4 turn-base reach-base shade-base (float kind))))
                 (v5 (vec4 foliage-base hue)))
            (set-buffer-element visible out1 v0)
            (set-buffer-element visible (+ out1 (uint 1)) v1)
            (set-buffer-element visible (+ out1 (uint 2)) v2)
            (set-buffer-element visible (+ out1 (uint 3)) v3-1)
            (set-buffer-element visible (+ out1 (uint 4)) v4)
            (when (not shadow)
              (set-buffer-element visible (+ out1 (uint 5)) v5))
            (when has-xfade
              (let* ((rank2 (- mark2 (uint 1)))
                     (class2 (mod rank2 (forest-class-count)))
                     (slot2 (+ (buffer-element candidates class2)
                               (/ rank2 (forest-class-count))))
                     (out2 (* slot2 (uint 6))))
                (set-buffer-element visible out2 v0)
                (set-buffer-element visible (+ out2 (uint 1)) v1)
                (set-buffer-element visible (+ out2 (uint 2)) v2)
                (set-buffer-element visible (+ out2 (uint 3)) v3-2)
                (set-buffer-element visible (+ out2 (uint 4)) v4)
                (set-buffer-element visible (+ out2 (uint 5)) v5)))))))))

(define-shader-program forest-cull
  :compute forest-cull-compute)

;;; One group per old pool block. Copy raw bits, including packed tree IDs.
(define-shader forest-copy-compute
    (:stage :compute
     :workgroup-size (256 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((old-trees :storage-buffer :binding 0 :element :uvec4)
                 (new-trees :storage-buffer :binding 1 :element :uvec4
                            :access :read-write)))
  (let* ((row (swizzle invocation :x)))
    (set-buffer-element new-trees row (buffer-element old-trees row))))

(define-shader-program forest-copy
  :compute forest-copy-compute)

;;; A birch leaf's colour as it ripens, in display space: summer green,
;;; tired olive, lime, lemon, gold, amber, and at the last russet.
(define-shader-function autumn-leaf (ripe)
  (let* ((olive (mix (vec3 0.42 0.60 0.22) (vec3 0.53 0.60 0.20)
                     (clamp (/ ripe 0.22) 0.0 1.0)))
         (lime (mix olive (vec3 0.72 0.73 0.22)
                    (clamp (/ (- ripe 0.22) 0.20) 0.0 1.0)))
         (lemon (mix lime (vec3 0.96 0.84 0.27)
                     (clamp (/ (- ripe 0.42) 0.20) 0.0 1.0)))
         (gold (mix lemon (vec3 0.96 0.67 0.16)
                    (clamp (/ (- ripe 0.62) 0.20) 0.0 1.0)))
         (amber (mix gold (vec3 0.89 0.45 0.12)
                     (clamp (/ (- ripe 0.82) 0.20) 0.0 1.0))))
    (mix amber (vec3 0.64 0.30 0.13) (clamp (/ (- ripe 1.02) 0.22) 0.0 1.0))))

;;; Species bark, branch, needle, and clump-by-clump autumn leaf palette,
;;; driven by per-tree bases precomputed in FOREST-CULL-COMPUTE plus the
;;; archetype's baked clump seed and crown height.
(define-shader-function tree-archetype-albedo (kind clump-seed crown-h y-frac
                                               foliage branch i4 i5)
  (let* ((conifer (= kind (uint 1)))
         (pine (= kind (uint 2)))
         (fell (= kind (uint 3)))
         (snag (= kind (uint 4)))
         (turn-base (swizzle i4 :x))
         (reach-base (swizzle i4 :y))
         (shade-base (swizzle i4 :z))
         (foliage-base (swizzle i5 :xyz))
         (hue (swizzle i5 :w))
         (clump-var (- clump-seed 0.5))
         (shade (+ shade-base (* 0.145 crown-h)
                   (* (if conifer 0.39 0.255) clump-var)))
         (pine-bark (mix (vec3 0.38 0.32 0.26) (vec3 0.63 0.43 0.29)
                         (smoothstep 0.25 0.55 y-frac)))
         (fell-bark (vec3 (+ 0.80 (* 0.04 hue)) (+ 0.77 (* 0.03 hue)) 0.71))
         (snag-wood (mix (vec3 0.14 0.13 0.12)
                         (vec3 (+ 0.44 (* 0.04 hue)) (+ 0.42 (* 0.03 hue))
                               (+ 0.39 (* 0.02 hue)))
                         (smoothstep 0.04 0.30 (+ y-frac (* 0.06 clump-var)))))
         (reach (+ reach-base (* 0.24 clump-var)))
         (turning (clamp (+ turn-base (* 0.34 clump-var)
                            (* 0.30 (- crown-h 0.45)))
                         0.0 1.0))
         (ripe (* turning reach))
         ;; Oak holds its green after the birches turn, then bronzes.
         (oak (= kind (uint 5)))
         (bronze (mix (vec3 0.71 0.53 0.16) (vec3 0.55 0.23 0.09)
                      (smoothstep 0.52 1.03 ripe)))
         (leaf (if oak (mix foliage-base bronze (smoothstep 0.21 0.63 ripe))
                   (mix foliage-base (autumn-leaf ripe)
                        (clamp (/ ripe 0.25) 0.0 1.0)))))
    (if (= kind (uint 6))
        (if foliage
            (* shade (if (< turn-base -0.6) (vec3 0.66 0.71 0.47)
                         (mix (vec3 0.28 0.49 0.17) (vec3 0.91 0.69 0.17)
                              (smoothstep 0.24 0.89 ripe))))
            (mix (vec3 0.29 0.24 0.20) (vec3 0.46 0.37 0.28)
                 (+ 0.34 (* 0.47 y-frac) (* 0.26 hue))))
      (if foliage
        (* (if (or conifer pine) foliage-base leaf) shade)
        (if oak (mix (vec3 0.28 0.24 0.18) (vec3 0.43 0.39 0.32)
                     (smoothstep 0.02 0.48 y-frac))
          (if snag snag-wood
            (if branch
                (if pine (vec3 0.62 0.38 0.24)
                    (if fell fell-bark (if conifer (vec3 0.39 0.30 0.22)
                                 (vec3 0.34 0.31 0.29))))
                (if conifer (vec3 0.38 0.30 0.24)
                    (if pine pine-bark
                        (if fell fell-bark (vec3 0.80 0.78 0.72)))))))))))

;;; Fade the correction out before the boughs, keeping the tree's own
;;; lean above the buttress. Its inverse transpose fixes the bark normals.
(define-shader-function root-shear (i3 trunk height)
  (* (swizzle i3 :xyz)
     (if trunk (- 1.0 (smoothstep 0.18 1.45 height)) 0.0)))

(define-shader forest-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (surface-normal :vec3 :location 1)
               (albedo :vec3 :location 2)
               (bark :vec2 :location 3)
               (crown-height :float :location 4)
               (kind :vec3 :location 5 :interpolation :flat)
               (here :vec4 :location 6)
               (then :vec4 :location 7)
               (local-pos :vec3 :location 8))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (visible :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (archetypes :storage-buffer :binding 5 :element :vec4)))
  (let* ((slot (+ (buffer-element candidates (uint (swizzle class :x)))
                  instance-index))
         (inst (* slot (uint 6)))
         (i0 (buffer-element visible inst))
         (i1 (buffer-element visible (+ inst (uint 1))))
         (i2 (buffer-element visible (+ inst (uint 2))))
         (i3 (buffer-element visible (+ inst (uint 3))))
         (i4 (buffer-element visible (+ inst (uint 4))))
         (i5 (buffer-element visible (+ inst (uint 5))))
         (root (swizzle i0 :xyz))
         (height (swizzle i0 :w))
         (right (swizzle i1 :xyz))
         (crown-radius (swizzle i1 :w))
         (up (swizzle i2 :xyz))
         (r-trunk (swizzle i2 :w))
         (forward (cross3 right up))
         (closure-lift (unpack-closure-lift (swizzle i3 :w)))
         (lod-fade (unpack-lod-fade (swizzle i3 :w)))
         (tree-kind (uint (+ (swizzle i4 :w) 0.5)))
         (base (* vertex-index (uint 3)))
         (v0 (buffer-element archetypes base))
         (v1 (buffer-element archetypes (+ base (uint 1))))
         (v2 (buffer-element archetypes (+ base (uint 2))))
         (part (swizzle v2 :w))
         (fruit (= part 4.0))
         (is-card (= part 3.0))
         (foliage (> part 1.5))
         (branch (and (> part 0.5) (not foliage)))
         (is-trunk (< (swizzle v0 :w) 0.5))
         (py (swizzle v0 :y))
         (y-pos (max py 0.0))
         ;; Closed stands gently lift crowns while keeping roots anchored.
         (y-frac (+ py (if (> part 0.5)
                           (* (- 1.0 y-pos) y-pos closure-lift)
                           0.0)))
         (r-scale (if is-trunk r-trunk crown-radius))
         (offset (+ (* right (* (swizzle v0 :x) r-scale))
                    (* up (* y-frac height))
                    (* forward (* (swizzle v0 :z) r-scale))))
         (shear (root-shear i3 is-trunk (* y-frac height)))
         (local (+ offset (vec3 0.0 (dot offset shear) 0.0)))
         (point (+ root local))
         (n-local (+ (* right (swizzle v1 :x))
                     (* up (swizzle v1 :y))
                     (* forward (swizzle v1 :z))))
         (n-world (normalize (- n-local (* shear (swizzle n-local :y)))))
         (rise (clamp y-frac 0.0 1.0))
         (clump-seed (if is-card
                         (clamp (- (swizzle v0 :w) 1.0) 0.0 1.0)
                         (swizzle v2 :x)))
         (crown-h (if is-card (smoothstep 0.25 0.96 rise) (swizzle v2 :y)))
         (bend (* 0.28 (* rise rise)))
         (flutter (* (swizzle v2 :z) 0.28))
         ;; Motion includes the camera crossing the settling band.
         (lying (< (swizzle up :y) 0.6))
         (wind-fade (if lying 0.0
                        (wind-weight root (swizzle camera-position :xyz))))
         (prev-fade (if lying 0.0
                        (wind-weight root
                                     (swizzle previous-camera-position :xyz))))
         (sway-now (if (> wind-fade 0.001)
                       (* (wind-offset root point bend flutter
                                       (swizzle camera-position :w))
                          wind-fade)
                       (vec3 0.0 0.0 0.0)))
         (sway-prev (if (> prev-fade 0.001)
                        (* (wind-offset root point bend flutter
                                        (swizzle relief :z))
                           prev-fade)
                        (vec3 0.0 0.0 0.0)))
         (current (+ point sway-now))
         (current-rel (+ (- root (swizzle camera-position :xyz))
                         local sway-now))
         (prev-rel (+ (- root (swizzle previous-camera-position :xyz))
                      local sway-prev))
         (here-clip (* view-proj (vec4 current-rel 1.0)))
         (ruska (foliage-ruska-shift point relief))
         (i4-alt (vec4 (+ (swizzle i4 :x) ruska) (swizzle i4 :y)
                       (swizzle i4 :z) (swizzle i4 :w))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position current)
    (set-output surface-normal n-world)
    (set-output albedo
      (srgb (if fruit
                (mix (vec3 0.71 0.79 0.23) (vec3 0.97 0.10 0.055)
                     (smoothstep 0.0 0.39 clump-seed))
                ;; A birch's limbs leave the stem as white as it is and
                ;; darken to violet-brown twigs over a metre or so.
                (let* ((wood (tree-archetype-albedo tree-kind clump-seed
                                                    crown-h rise foliage
                                                    branch i4-alt i5)))
                  (if (and branch (= tree-kind (uint 0)))
                      (mix (vec3 0.78 0.75 0.69) (vec3 0.38 0.31 0.28)
                           (smoothstep 0.22 1.5
                             (* crown-radius
                                (sqrt (+ (* (swizzle v0 :x) (swizzle v0 :x))
                                         (* (swizzle v0 :z)
                                            (swizzle v0 :z)))))))
                      wood)))))
    (set-output bark (if is-card
                         (swizzle v2 :xy)
                         (vec2 (swizzle i5 :w) (* y-frac height))))
    (set-output crown-height (swizzle v1 :w))
    (set-output kind (vec3 (if is-card (if (= tree-kind (uint 6)) 4.0 2.0)
                               (if fruit 3.0 (if foliage 1.0 0.0)))
                           (if (and (not foliage)
                                    (or (= tree-kind (uint 5))
                                        (= tree-kind (uint 6)))) 3.0
                               (if (or (= tree-kind (uint 1))
                                       (= tree-kind (uint 4)))
                                   (if lying 1.25 1.0)
                                   (if (= tree-kind (uint 2)) 2.0 0.0)))
                           lod-fade))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 prev-rel 1.0)))
    (set-output local-pos local)))

;;; Weathering across the root collar in metres from the trunk. Blend
;;; slices of grain up the stem, including the vertical derivative. A
;;; continuous volume lets the pattern cross forks without stretching
;;; along the projection axis or swimming on the far side of the world.
(define-shader-function grain-slice (xz y)
  (let* ((gap (vec2 43.0 73.0))
         (q (+ xz (* gap (floor y))))
         (f (fract y))
         (a (value-noise-gradient q))
         (b (value-noise-gradient (+ q gap)))
         (sample (mix a b (smoothstep 0.0 1.0 f)))
         (dy (* (- (swizzle b :x) (swizzle a :x)) 6.0 f (- 1.0 f))))
    (vec4 (swizzle sample :y) dy (swizzle sample :z) (swizzle sample :x))))

;;; Across the grain and up the tree need different frequencies. A
;;; birch peels in thin sheets punctured by short horizontal slits.
;;; Spruce is ridged from the ground up. Split that bark into smaller
;;; scales high on a pine. Return a local slope and a lighting factor.
(define-shader-function bark-relief (p furrowed pine foot young)
  (let* ((xz (swizzle p :xz))
         (y (swizzle p :y))
         (curl (grain-slice (* xz 9.0) (* y 2.8)))
         (grain (- (swizzle curl :w) 0.5))
         (rough (max furrowed (smoothstep 0.08 0.74 (+ young (* 0.60 grain)))))
         (peeled (- 1.0 rough))
         (fine (- 1.0 (smoothstep 0.004 0.026 foot)))
         (near (- 1.0 (smoothstep 0.002 0.011 foot)))
         ;; Break the streaks where a plate turns or a strip has torn.
         (warp (+ xz (* (vec2 0.025 0.016) grain)))
         (height (+ y (* 0.029 grain)))
         (knots (grain-slice (* warp 13.0) (* height 7.6)))
         (split (only-where (> rough 0.001) (vec4 0.0 0.0 0.0 0.5)
                  (grain-slice (* warp 38.0) (* height (+ 3.2 (* 7.6 pine))))))
         (fissure (- 1.0 (smoothstep 0.17 0.36
                              (+ (swizzle split :w) (* 0.23 grain)))))
         (paper (only-where (> peeled 0.001) (vec4 0.0 0.0 0.0 0.5)
                  (grain-slice (* warp 10.2) (* height 42.0))))
         (fleck (only-where (> fine 0.001) (vec4 0.0 0.0 0.0 0.5)
                  (grain-slice (* xz 58.0) (* y 54.0))))
         (speck (* (- (swizzle fleck :w) 0.5) fine))
         (line (only-where (> near 0.001) (vec4 0.0 0.0 0.0 0.5)
                 (grain-slice (* xz (mix 21.0 106.0 rough))
                              (* height (mix 123.0 24.0 rough)))))
         (torn (* near (smoothstep 0.68 0.83 (+ (swizzle line :w)
                                                (* 0.28 speck)))))
         (nick (smoothstep 0.676 0.816 (+ (swizzle paper :w) (* 0.18 speck))))
         (spot (smoothstep 0.761 0.884 (+ (swizzle knots :w) (* 0.43 speck))))
         (scar (max (max nick spot) (* 0.92 torn)))
         (white (* (- 1.0 (* 0.806 scar)) (+ 0.97 (* 0.23 grain))))
         (dark (* (+ 0.94 (* 0.64 grain)) (- 1.0 (* 0.62 fissure))
                  (+ 0.78 (* 0.41 (swizzle knots :w)))))
         (shade (* (mix white dark rough)
                   (clamp (+ 1.0 (* 0.85 speck)
                             (* near 0.50 (- (swizzle line :w) 0.5)))
                          0.46 1.53)))
         (slope (+ (* (swizzle curl :xyz) (vec3 0.24 0.060 0.24))
                   (* (swizzle knots :xyz) (vec3 0.12 0.08 0.12))
                   (* (swizzle split :xyz) (vec3 0.57 0.09 0.57) rough)
                   (* (swizzle paper :xyz) (vec3 0.08 0.29 0.08) peeled)
                   (* (swizzle fleck :xyz) (* 0.16 fine))
                   (* (swizzle line :xyz) (* 0.18 near)))))
    (vec4 slope shade)))

;;; An old birch splits from the ground up. The white sheet breaks into
;;; corky plates with black clefts between, higher on some trees than on
;;; others. Above that it peels: strips curl off and show fresh, warm
;;; bark, with a thin shadow under each lifted edge.
(define-shader-struct birch-skin
  (slope :vec3) (shade :float) (cleft :float) (plate :float) (fresh :float))

(define-shader-function birch-skin-at (p up hue foot)
  (let* ((xz (swizzle p :xz))
         (y (swizzle p :y))
         (broad (grain-slice (* xz 4.1) (* y 1.15)))
         (age (+ 0.62 (* 2.7 hue hue)))
         (old (- 1.0 (smoothstep (* 0.35 age) (* 1.25 age)
                                 (+ up (* 1.7 (- (swizzle broad :w) 0.5))))))
         (near (- 1.0 (smoothstep 0.004 0.017 foot)))
         ;; The clefts run along the zero of a stretched noise, so they
         ;; join and part around long plates.
         (net (only-where (> old 0.004) (vec4 0.0 0.0 0.0 0.5)
                (grain-slice (+ (* xz 12.5) (* 0.8 (swizzle broad :xz)))
                             (* y 3.1))))
         (small (only-where (> (* old near) 0.004) (vec4 0.0 0.0 0.0 0.5)
                  (grain-slice (* xz 33.0) (* y 11.0))))
         (offset (+ (- (swizzle net :w) 0.5)
                    (* 0.30 (- (swizzle small :w) 0.5))))
         (ridge (abs offset))
         ;; A cleft narrows, stops and starts again, or the plates
         ;; would close into rings.
         (width (* 0.17 old
                   (smoothstep 0.30 0.62
                     (+ (* 0.72 (swizzle broad :w))
                        (* 0.42 (swizzle small :w))
                        (* 0.55 (abs (swizzle net :y))) -0.04))))
         (cleft (* (smoothstep 0.02 0.30 old)
                   (- 1.0 (smoothstep (* 0.35 width) (+ 0.03 width) ridge))))
         (wall (* cleft (- 1.0 cleft) 4.0 (if (< offset 0.0) -1.0 1.0)))
         (sheet (only-where (< old 0.98) (vec4 0.0 0.0 0.0 0.5)
                  (grain-slice (+ (* xz 5.3) (vec2 9.0 3.0)
                                  (* 0.5 (swizzle broad :xz)))
                               (+ (* y 19.0)
                                  (* 1.6 (swizzle broad :w))))))
         ;; Thin, ragged strips, torn round the stem.
         (rag (only-where (< old 0.98) 0.5
                (swizzle (grain-slice (* xz 27.0) (* y 61.0)) :w)))
         (torn (+ (swizzle sheet :w) (* 0.22 (- (swizzle broad :w) 0.5))
                  (* 0.13 (- rag 0.5))))
         (fresh (* (- 1.0 old) (smoothstep 0.690 0.735 torn)))
         (lip (* (- 1.0 old) near
                 (smoothstep 0.655 0.690 torn)
                 (- 1.0 (smoothstep 0.690 0.722 torn))))
         (under (if (< (swizzle sheet :y) 0.0) 1.0 0.35)))
    (make-birch-skin
     :slope (+ (* (swizzle net :xyz) (vec3 1.5 0.5 1.5) wall)
               (* (swizzle small :xyz) (vec3 0.30 0.16 0.30) old near)
               (* (swizzle sheet :xyz) (vec3 0.35 1.1 0.35) lip))
     :shade (* (- 1.0 (* 0.72 lip under))
               (+ 1.0 (* 0.42 old near (- (swizzle small :w) 0.5))))
     :cleft cleft
     :plate (* old (- 1.0 cleft))
     :fresh fresh)))

;;; Clear a sightline to the rider. Measure both axes in half-heights:
;;; a full-width ellipse dissolved roadside trees at the edge of a wide
;;; screen into conspicuous stipple as they swept past. Keep the clear
;;; centre and ease in over more depth as the camera pulls back.
(define-shader-function branch-cutaway (here depth temporal room)
  (only-where (< (swizzle here :w) depth) 0.0
    (let* ((z (swizzle here :w))
           (aspect (/ (swizzle temporal :x) (max 1.0 (swizzle temporal :y))))
           (xy (* (swizzle here :xy) (vec2 aspect 1.0)))
           (ramp (clamp (* 0.12 depth) 0.65 1.65))
           (r2 (/ (dot xy xy) (max (* z z) 0.0001))))
      (* (smoothstep 0.0 ramp (- depth z))
         (- 1.0 (* (- 1.0 room) (smoothstep 0.23 0.52 r2)))))))

;;; Wood only. It follows the same fade as the cards attached to it.
(define-surface-fragment forest-wood-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (bark :vec2 :location 3)
              (crown-height :float :location 4)
              (kind :vec3 :location 5 :interpolation :flat)
              (here :vec4 :location 6)
              (then :vec4 :location 7)
              (local-pos :vec3 :location 8)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((lod-fade (swizzle kind :z))
         ;; Take derivatives before discarding either LOD partner.
         (dx (derivative-x local-pos))
         (dy (derivative-y local-pos))
         (foot (sqrt (max (dot dx dx) (dot dy dy)))))
    (when (or (> lod-fade 0.001) (< (swizzle here :w) (swizzle view-forward :w)))
      (let* ((px (floor (swizzle fragment :xy)))
             (dither (temporal-ign px temporal)))
        (when (or (and (> lod-fade 0.001) (>= dither lod-fade))
                  (< dither
                     (branch-cutaway here (swizzle view-forward :w)
                                     temporal (swizzle view-up :w))))
          (discard))))
    (let* ((species-id (swizzle kind :y))
         (furrowed (min species-id 1.0))
         (is-pine (if (and (> species-id 1.5) (< species-id 2.5)) 1.0 0.0))
         (oak (> species-id 2.5))
         (eye (swizzle camera-position :xyz))
         (to-eye (- eye world-position))
         (dist (max (sqrt (dot to-eye to-eye)) 0.001))
         (n-macro (normalize surface-normal))
         (light (swizzle sun-direction :xyz))
         (ao crown-height)
         (base (- 1.0 (smoothstep -0.1 1.75 (swizzle bark :y))))
         (bark-fade (* (if (> (swizzle kind :x) 2.5) 0.0 1.0)
                       (- 1.0 (smoothstep 0.019 0.085 foot))
                       (- 1.0 (smoothstep 9.0 45.0 dist))))
         (relief-grain
           (only-where (> bark-fade 0.001) (vec4 0.0 0.0 0.0 1.0)
             (let* ((offset (* (vec3 6.4 3.8 8.6) (swizzle bark :x)))
                    ;; Broad, long fissures on the old oak bole.
                    (grain-pos (if oak (* local-pos (vec3 0.61 0.48 0.61))
                                   local-pos))
                    (scales (* is-pine (smoothstep 2.8 7.0 (swizzle bark :y)))))
               (bark-relief (+ grain-pos offset) furrowed scales foot base))))
         (white-bark (* (- 1.0 furrowed) (step (swizzle kind :x) 0.5)))
         (skin (counted-fold (once (if (> (* white-bark bark-fade) 0.001)
                                       (uint 1) (uint 0)) unused
                 (make-birch-skin :slope (vec3 0.0 0.0 0.0) :shade 1.0
                                  :cleft 0.0 :plate 0.0 :fresh 0.0))
                 (birch-skin-at (+ local-pos
                                   (* (vec3 6.4 3.8 8.6) (swizzle bark :x)))
                                (swizzle bark :y) (swizzle bark :x) foot)))
         (relief-grain
           (vec4 (+ (* (swizzle relief-grain :xyz)
                       (- 1.0 (* 0.6 (birch-skin-plate skin))))
                    (birch-skin-slope skin))
                 (* (mix (swizzle relief-grain :w) 0.92
                         (* 0.7 (max (birch-skin-plate skin)
                                     (birch-skin-cleft skin))))
                    (birch-skin-shade skin))))
         (plates (* (- (swizzle relief-grain :w) 0.84) bark-fade))
         (roughness (swizzle relief-grain :xyz))
         (bump (- roughness (* n-macro (dot roughness n-macro))))
         (n (normalize (- n-macro (* bump bark-fade))))
         ;; Moss grows on the sheltered side. A turn of the sun
         ;; changes its illumination without moving the colony.
         (moss-side (clamp (+ 0.55 (* -0.45 (dot n-macro
                                                   (vec3 0.27 0.31 0.91))))
                           0.0 1.0))
         (root-zone (- 1.0 (smoothstep -0.05 0.90 (swizzle bark :y))))
         (root-top (smoothstep 0.05 0.62 (swizzle n-macro :y)))
         ;; A log lies long enough for moss to run its whole back.
         (log-moss (* (step 1.1 species-id) (step species-id 1.5)
                      (smoothstep -0.15 0.75 (swizzle n-macro :y))))
         (need-moss (and (> bark-fade 0.01) (or (> root-zone 0.01)
                                                (> log-moss 0.01)
                                                (> (* furrowed base) 0.01))))
         (pillow (only-where need-moss (vec4 0.0 0.0 0.0 0.5)
                   (grain-slice (+ (* (swizzle local-pos :xz) 7.7)
                                   (* (vec2 14.0 8.0) (swizzle bark :x)))
                                (* (swizzle local-pos :y) 9.1))))
         ;; An entire cushion winds around the collar. Sample this
         ;; volume in tree-local metres to retain the grain at 80 km.
         (moss-patch (only-where need-moss 0.5
                       (swizzle (grain-slice
                                  (+ (* (swizzle local-pos :xz) 3.8)
                                     (* (vec2 1.0 11.0) (swizzle bark :x)))
                                  (* (swizzle local-pos :y) 4.7)) :w)))
         (pore (only-where (and (> bark-fade 0.001) (< foot 0.024))
                 (vec4 0.0 0.0 0.0 0.5)
                 (grain-slice (* (swizzle local-pos :xz) 72.0)
                              (* (swizzle local-pos :y) 62.0))))
         (freckle (swizzle pore :w))
         (fine (- 1.0 (smoothstep 0.004 0.024 foot)))
         (tuft (swizzle pillow :w))
         (moss-grain (clamp (+ 0.90 (* 1.2 fine (- freckle 0.50))
                                 (* 0.89 (- tuft 0.5))) 0.28 1.52))
         (trunk-moss (* furrowed base (+ 0.45 (* 0.55 moss-side))))
         (root-moss (* root-zone
                       (max (* root-top 0.96) (* 0.48 moss-side))))
         (supply (max log-moss (max (* 0.74 trunk-moss) (* 0.95 root-moss))))
         (gap (+ (* 0.53 supply) (* 0.61 moss-patch) (* 0.46 tuft)
                 (* 0.19 plates) (* 0.27 fine (- freckle 0.5))))
         (aa (+ 0.057 (* 0.21 (smoothstep 0.006 0.056 foot))))
         (moss-amt (* (smoothstep 0.05 0.49 supply) bark-fade
                      (smoothstep (- 0.914 aa) (+ 0.914 aa) gap)))
         (moss-dn (+ (* 0.34 (swizzle pillow :xyz))
                     (* 0.26 fine (swizzle pore :xyz))))
         (soft-n (normalize (- n-macro
                               (- moss-dn (* n-macro (dot n-macro moss-dn))))))
         (n (normalize (mix n soft-n moss-amt)))
         (birch-base (* (- 1.0 furrowed)
                        (smoothstep 0.16 0.93
                          (- (max base root-zone)
                             (* 0.56 plates (smoothstep 0.0 0.43 base))
                             (* 0.34 (- freckle 0.5))))))
         (soil-contact (- 1.0 (smoothstep -0.05 0.22 (swizzle bark :y))))
         (root-skirt (- 1.0 (smoothstep -0.04 0.72 (swizzle bark :y))))
         (moss-col (* (mix (srgb (vec3 0.229 0.264 0.146))
                           (srgb (vec3 0.46 0.505 0.291))
                           (smoothstep 0.28 1.04
                             (+ (* 0.58 moss-patch) (* 0.31 root-top)
                                (* 0.49 (- tuft 0.5)))))
                      moss-grain))
         ;; Small patches of pale grey-green lichen break up the
         ;; weather side of rough plates, well above the root moss.
         (crust (only-where (and (> bark-fade 0.001) (< foot 0.024))
                  0.5
                  (swizzle (grain-slice
                             (+ (* (swizzle local-pos :xz) 23.0)
                                (* 0.75 (swizzle pore :xz)))
                             (+ (* (swizzle local-pos :y) 21.0)
                                (* 0.5 (swizzle pore :x)))) :w)))
         (lichen (* (max birch-base furrowed) bark-fade
                    (- 1.0 (smoothstep 0.009 0.024 foot))
                    (smoothstep 0.60 0.84
                      (+ (* 0.62 crust) (* 0.26 freckle)
                         (* 0.24 (- moss-patch 0.5)) (* 0.31 plates)
                         0.03))))
         (peeled (mix albedo (srgb (vec3 0.318 0.277 0.236))
                      (* 0.89 birch-base)))
         ;; Cork is greyer and duller than the paper. A cleft is black.
         (peeled (mix peeled (* albedo (vec3 0.60 0.56 0.51))
                      (* 0.80 bark-fade (birch-skin-plate skin))))
         (peeled (mix peeled (* albedo (vec3 1.02 0.82 0.64))
                      (* 0.62 bark-fade (birch-skin-fresh skin))))
         (peeled (mix peeled (srgb (vec3 0.115 0.10 0.09))
                      (* 0.95 bark-fade (birch-skin-cleft skin))))
         (weathered (mix peeled (srgb (vec3 0.61 0.62 0.47)) (* 0.42 lichen)))
         (rooted (mix weathered moss-col moss-amt))
         (earth (mix rooted (srgb (vec3 0.12 0.10 0.07)) (* 0.42 soil-contact)))
         ;; Past the reach of its bark detail a birch was one flat cream
         ;; post. Keep the mean of the dark bands and scars, in patches
         ;; big enough to see from there, and different on every stem.
         (stain (value-noise (vec2 (+ (* 31.0 (swizzle bark :x))
                                      (* 1.3 (swizzle n-macro :x)))
                                   (* 1.55 (swizzle bark :y)))))
         (scars (value-noise (vec2 (+ (* 53.0 (swizzle bark :x))
                                      (* 1.9 (swizzle n-macro :z)))
                                   (* 6.3 (swizzle bark :y)))))
         (weather (* (- 1.0 furrowed) (- 1.0 bark-fade)
                     (step (swizzle kind :x) 2.5)))
         (aged (* earth
                  (mix (vec3 1.0 1.0 1.0)
                       (* (mix (vec3 0.44 0.42 0.40) (vec3 0.93 0.91 0.88)
                               (smoothstep 0.16 0.60 stain))
                          (mix 0.58 1.0 (smoothstep 0.20 0.44 scars)))
                       weather)))
         (aged (mix aged (srgb (vec3 0.35 0.39 0.21))
                    (* 0.72 log-moss (- 1.0 bark-fade))))
         (surface (* aged
                     (mix 1.0 (swizzle relief-grain :w)
                          (* bark-fade (- 1.0 (* 0.67 moss-amt))))
                     (mix 1.0 0.67 (max (* base base 0.75)
                                        (max (* soil-contact 0.92)
                                             (* root-skirt (- 1.0 root-top)
                                                0.65))))))
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                        0.015))
         (opp-h (horizon-at ha hb (* -1.0 light)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         (cascade-lit (if (< dist 65.0)
                          (sun-lit shadow-map shadow-compare world-position
                                   0.35 0.5)
                          (sun-lit-once shadow-map shadow-compare
                                        world-position 0.35)))
         (lit (* cascade-lit h-lit))
         (visibility (mix 0.05 1.0 lit))
         ;; Exposed ridges see more sky than a hollow between roots.
         (radial (swizzle local-pos :xz))
         (outward (/ (dot radial (swizzle n-macro :xz))
                     (sqrt (max 0.0001 (dot radial radial)))))
         (crease (- 1.0 (smoothstep 0.1 0.83 outward)))
         (root-crevice (* root-skirt
                          (+ 0.16 (* 0.69 crease) (* 0.15 soil-contact))
                          (- 1.0 (* 0.72 root-top))))
         (sun (* (clamp (dot n light) 0.0 1.0) (- 1.0 (* 0.46 root-crevice))))
         (occlusion (* (mix 0.66 0.96 ao) (- 1.0 (* 0.62 root-crevice))))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (indirect (world-sky-indirect (swizzle ambient :xyz)
                                       (swizzle sun-diffuse :xyz) light
                                       (swizzle sky-sun :xyz) overcast n
                                       gi-sample (swizzle canopy-info :y)
                                       (swizzle canopy-info :z)
                                       (swizzle world-gi :z)
                                       (swizzle world-gi :w) h-lit opp-h
                                       (default-bounce-albedo world-position
                                                              relief)
                                       lit 0.0))
         (sun-light (swizzle sun-diffuse :xyz))
         ;; White silver-birch trunks tucked under autumn crowns catch warm
         ;; golden-amber indirect bounce light from the leaves overhead.
         (birch-warmth (* (- 1.0 furrowed) (swizzle canopy-info :y)
                          (smoothstep 0.04 0.35 (swizzle light :y))))
         (trunk-indirect (* indirect
                            (mix (vec3 1.08 1.04 1.0)
                                 (vec3 1.28 1.13 0.91)
                                 (* birch-warmth 0.55))))
         (shaded (* surface (+ (* sun-light (* sun visibility 0.98))
                               (* trunk-indirect occlusion)
                               (lamp-light lamp lamp-color world-position n)))))
    (set-output color (vec4 (hazed shaded world-position eye
                                   fog-color (swizzle sky-sun :xyz) relief)
                            1.0))
    (surface-motion (- (clip-uv then) (clip-uv here))
                    surface n 0.85))))

(define-shader-program forest-wood
  :vertex forest-vertex
  :fragment forest-wood-fragment)
(define-shader-program forest-wood-guided
  :vertex forest-vertex
  :fragment forest-wood-fragment-guided)

;;; Use the RMS texture footprint. Rotating a grazing spray in the image
;;; must not change its mip or make the cutout gain and lose needles.
;;; A tile spans 256 texels at the base level and eight at level 5.
;;; One row per living species, each tile 256 texels square.
(define-shader-abstraction spray-grid ()
  `(float (uint ,(1- (first (tree-step :tree-species))))))

(define-shader-function spray-mip (dx dy)
  (let* ((area (* 0.5 (+ (dot dx dx) (dot dy dy))))
         (side (* (spray-grid) 256.0))
         (texels2 (max 1.0 (* area side side))))
    (clamp (- (* 0.7213475 (log texels2)) 0.30) 0.0 5.0)))

;;; Hero botanical foliage spray cards: alpha-tested immediately from the
;;; albedo atlas before sampling the normal map, with zero bark/moss/3D-noise
;;; register pressure.
(define-surface-fragment forest-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (bark :vec2 :location 3)
              (crown-height :float :location 4)
              (kind :vec3 :location 5 :interpolation :flat)
              (here :vec4 :location 6)
              (then :vec4 :location 7)
              (local-pos :vec3 :location 8)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (foliage-atlas :texture-2d :binding 6)
                 (foliage-normal :texture-2d :binding 7)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((species-id (swizzle kind :y))
         (furrowed (min species-id 1.0))
         (is-pine (if (> species-id 1.5) 1.0 0.0))
         (is-spruce (if (and (> species-id 0.5) (< species-id 1.5)) 1.0 0.0))
         ;; Compute explicit atlas mip level before discard so quad derivatives
         ;; stay uniform across all backends, and defer the normal-map fetch
         ;; until after alpha cutout rejects empty card pixels.
         (duv-dx (derivative-x bark))
         (duv-dy (derivative-y bark))
         (here-dx (derivative-x here))
         (here-dy (derivative-y here))
         (eye (swizzle camera-position :xyz))
         (to-eye (- eye world-position))
         (dist (max (sqrt (dot to-eye to-eye)) 0.001))
         ;; Needles by the road are worth a finer mip than the footprint
         ;; asks for. The temporal resolve settles what that leaves.
         (card-lod (max 0.0 (- (spray-mip duv-dx duv-dy)
                               (* 0.55 is-spruce
                                  (- 1.0 (smoothstep 9.0 26.0 dist))))))
         (lod-fade (swizzle kind :z))
         (lens-keep (smoothstep 0.55 2.1 dist))
         (lens-px (floor (swizzle fragment :xy)))
         (lens-dither (temporal-ign lens-px temporal))
         (card-alb (sample-level foliage-atlas linear-clamp bark card-lod)))
    (when (or (< lens-keep lens-dither)
              (< lens-dither
                 (branch-cutaway here (swizzle view-forward :w)
                                 temporal (swizzle view-up :w)))
              (and (> lod-fade 0.001) (>= lens-dither lod-fade))
              (< (swizzle card-alb :w) 0.42))
      (discard))
    (let* ((card-nrm (sample-level foliage-normal linear-clamp bark card-lod))
           (view (/ to-eye dist))
           (n-macro (normalize surface-normal))
           (near-fade (- 1.0 (smoothstep 32.0 145.0 dist)))
           (light (swizzle sun-direction :xyz))
           ;; Opaque twig cores and the softer needle fringe share
           ;; the same geometric occlusion. Light also reaches the
           ;; needles through gaps on the opposite face of a spray.
           (ao (* crown-height
                  (mix 1.0 (swizzle card-nrm :z)
                       (* (- 0.72 (* is-spruce 0.20)) near-fade))))
           (card-bump
             (only-where (> near-fade 0.01) (vec3 0.0 0.0 0.0)
               (let* ((c-axis (if (< (abs (swizzle n-macro :y)) 0.94)
                                  (vec3 0.0 1.0 0.0)
                                  (vec3 1.0 0.0 0.0)))
                      (c-t (normalize (cross3 c-axis n-macro)))
                      (c-b (cross3 n-macro c-t))
                      (cnx (* (- (swizzle card-nrm :x) 0.5) 2.0))
                      (cny (* (- (swizzle card-nrm :y) 0.5) 2.0)))
                 (* (+ (* c-t cnx) (* c-b cny)) (* 0.92 near-fade)))))
           (n (normalize (+ n-macro card-bump)))
           (twig-mask (* (swizzle card-alb :z)
                         (- 1.0 (smoothstep 14.0 88.0 dist))))
           (hue-t (swizzle card-alb :y))
           (leaf-tint
             (if (> furrowed 0.5)
                 (if (> is-spruce 0.5)
                     (mix (vec3 1.10 0.88 1.02) (vec3 1.98 1.42 0.84) hue-t)
                     (mix (vec3 0.66 0.76 1.05) (vec3 1.76 1.37 0.73) hue-t))
                 (mix (vec3 0.79 1.18 0.86) (vec3 1.30 0.71 0.44) hue-t)))
           (blade-shade (mix 1.0 (+ 0.15 (* 0.13 is-spruce)
                                  (* 1.14 (swizzle card-alb :x)))
                             near-fade))
           (twig-col
             (srgb (if (> is-pine 0.5) (vec3 0.46 0.28 0.17)
                       (if (> is-spruce 0.5) (vec3 0.21 0.19 0.14)
                           (vec3 0.22 0.19 0.16)))))
           (petal (if (> (swizzle kind :x) 3.5)
                      (smoothstep 0.53 0.74 hue-t) 0.0))
           (blossom (mix (vec3 1.0 0.54 0.64) (vec3 1.0 0.97 0.90)
                         (smoothstep 0.74 0.88 hue-t)))
           (blade (mix (* albedo leaf-tint blade-shade)
                       (mix blossom (vec3 0.96 0.57 0.09)
                            (smoothstep 0.91 0.99 hue-t)) petal))
           (surface (mix blade
                         (* twig-col (+ 0.62 (* 0.48 (swizzle card-alb :x))))
                         twig-mask))
           (leaf-trans (* (swizzle card-nrm :w) (- 1.0 twig-mask)))
           (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
           (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
           (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
           (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
           (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                          0.045))
           (opp-h (horizon-at ha hb (* -1.0 light)))
           (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                          world-gi))
           (crown-lift (* ao 0.85))
           (cascade-lit (if (< dist 65.0)
                            (sun-lit shadow-map shadow-compare world-position
                                     1.5 0.5)
                            (sun-lit-once shadow-map shadow-compare
                                          world-position 1.5)))
           (lit (* cascade-lit h-lit))
           (visibility (mix 0.05 1.0 lit))
           (sun (* (clamp (/ (+ (dot n light) 0.32) 1.32) 0.0 1.0)
                   (mix 0.56 1.0 ao)))
           (occlusion (crown-shade 0.38 ao near-canopy))
           (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
           (indirect (world-sky-indirect (swizzle ambient :xyz)
                                         (swizzle sun-diffuse :xyz) light
                                         (swizzle sky-sun :xyz) overcast n
                                         gi-sample (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         (default-bounce-albedo world-position
                                                                relief)
                                         lit crown-lift))
           (sun-light (swizzle sun-diffuse :xyz))
           (frost (crown-frost (swizzle ambient :w) (swizzle sun-diffuse :w)
                               world-position n ao relief
                               (bough-face here-dx here-dy
                                           (swizzle view-right :xyz)
                                           (swizzle view-up :xyz)
                                           (swizzle view-forward :xyz)
                                           to-eye)))
           (surface-lit (winter-crown surface frost))
           (shaded (* surface-lit (+ (* sun-light (* sun visibility
                                                     (+ 0.98 (* 0.32 frost))))
                                     (* occlusion
                                        (snow-skylight indirect frost))
                                     (lamp-light lamp lamp-color
                                                 world-position n))))
           (accent (foliage-accent surface-lit sun-light
                                   (swizzle ambient :xyz) light view n
                                   visibility ao leaf-trans frost near-fade)))
      (set-output color (vec4 (hazed (+ shaded accent) world-position eye
                                     fog-color (swizzle sky-sun :xyz) relief)
                              1.0))
      (surface-motion (- (clip-uv then) (clip-uv here))
                      surface-lit n 0.79))))

(define-shader-program forest
  :vertex forest-vertex
  :fragment forest-fragment)
(define-shader-program forest-guided
  :vertex forest-vertex
  :fragment forest-fragment-guided)

;;; -- tree-base ground contact ambient occlusion ----------------------------
;;;
;;; A 5x5 terrain-conforming grounding skirt beneath every visible hero and
;;; mid-range tree: samples the exact fine/coarse terrain elevation so it hugs
;;; sloped ground seamlessly and pools rich organic root-collar contact AO and
;;; damp mossy-humus shade around and between each tree's spreading roots.

(define-shader forest-root-ao-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (local-uv :vec2 :location 1)
               (tree-meta :vec3 :location 2 :interpolation :flat)
               (here :vec4 :location 3)
               (then :vec4 :location 4))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (visible :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)))
  (let* ((slot (+ (buffer-element candidates (uint (swizzle class :x)))
                  instance-index))
         (inst (* slot (uint 6)))
         (i0 (buffer-element visible inst))
         (i1 (buffer-element visible (+ inst (uint 1))))
         (i2 (buffer-element visible (+ inst (uint 2))))
         (i3 (buffer-element visible (+ inst (uint 3))))
         (i4 (buffer-element visible (+ inst (uint 4))))
         (i5 (buffer-element visible (+ inst (uint 5))))
         (root (swizzle i0 :xyz))
         (crown-r (swizzle i1 :w))
         (trunk-r (swizzle i2 :w))
         (kind (swizzle i4 :w))
         (hue-seed (swizzle i5 :w))
         (ix (float (mod vertex-index (uint 5))))
         (iz (float (/ vertex-index (uint 5))))
         (u (- (* ix 0.5) 1.0))
         (v (- (* iz 0.5) 1.0))
         ;; Footprint spans the root plate plus a soft mossy canopy-base halo.
         (snag-scale (if (= kind 4.0) 0.58 1.0))
         (radius (* (clamp (max (* trunk-r 6.4) (* crown-r 0.64)) 1.35 3.80)
                    snag-scale))
         ;; Anchor the dark centre to the same triangle as the buttress.
         ;; Let the broad outer skirt drape over the neighbouring cells.
         (offset (* (vec2 u v) radius))
         (xz (+ (swizzle root :xz) offset))
         (slope (- (swizzle i3 :xz)
                   (/ (swizzle i2 :xz) (max 0.6 (swizzle i2 :y)))))
         (plane (+ (swizzle root :y) (dot slope offset)))
         (edge (smoothstep 0.18 1.4 (+ (* u u) (* v v))))
         (extent (swizzle size :xy))
         (grid (/ xz (vec2 (swizzle scale :x) (swizzle scale :z))))
         (eye (swizzle camera-position :xyz))
         ;; A 3 -> 2 crossfade draws the same tree twice. Only its primary
         ;; instance owns the contact skirt. Stacking two alpha blends
         ;; darkens the ground abruptly at either end of the fade.
         ;; Skip terrain reads beyond the 128 m fade plus the skirt.
         (to-root (- (swizzle eye :xz) (swizzle root :xz)))
         (draw-root (and (>= (swizzle i3 :w) 0.0)
                         (> (swizzle i2 :y) 0.6)
                         (< (dot to-root to-root) (* 134.0 134.0))))
         (ground-y (only-where draw-root plane
                     (mix plane
                          (* (ground-height-between heights fine-heights
                                                    grid extent)
                             (swizzle scale :y))
                          edge)))
         (to-eye (- eye (vec3 (swizzle xz :x) ground-y (swizzle xz :y))))
         (dist (sqrt (dot to-eye to-eye)))
         ;; Tiny slope/distance-safe lift above terrain so it sits cleanly over
         ;; the ground while staying behind tree roots, trunks, and boulders.
         (lift (+ 0.014 (* 0.0007 dist)))
         (world (vec3 (swizzle xz :x) (+ ground-y lift) (swizzle xz :y)))
         (here-clip (* view-proj (vec4 (- world eye) 1.0)))
         (then-clip (* previous-view-proj
                       (vec4 (- world (swizzle previous-camera-position :xyz))
                             1.0))))
    (set-output clip-position (if draw-root
                                  (clip here-clip (swizzle temporal :zw))
                                  (vec4 0.0 0.0 2.0 1.0)))
    (set-output world-position world)
    (set-output local-uv (vec2 u v))
    (set-output tree-meta (vec3 (/ (max trunk-r 0.08) (max radius 0.5))
                                hue-seed kind))
    (set-output here here-clip)
    (set-output then then-clip)))

(define-overlay-fragment forest-root-ao-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (local-uv :vec2 :location 1)
              (tree-meta :vec3 :location 2 :interpolation :flat)
              (here :vec4 :location 3)
              (then :vec4 :location 4))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)))
  (let* ((r (sqrt (dot local-uv local-uv)))
         (eye (swizzle camera-position :xyz))
         (to-eye (- eye world-position))
         (dist (sqrt (dot to-eye to-eye)))
         (fade (- 1.0 (smoothstep 74.0 128.0 dist))))
    (when (or (>= r 0.995) (< fade 0.005))
      (discard))
    (let* ((xz (swizzle world-position :xz))
           (trunk-frac (clamp (swizzle tree-meta :x) 0.04 0.35))
           (seed-phase (* (swizzle tree-meta :y) 19.3))
           (is-snag (if (< (abs (- (swizzle tree-meta :z) 4.0)) 0.5) 1.0 0.0))
           ;; Organic 5-to-6-lobe star modulation aligning contact AO pockets
           ;; with the spreading root buttresses and mottled forest humus,
           ;; evaluated with Chebyshev harmonics on rotated unit direction.
           (dir (/ local-uv (max r 0.0001)))
           (cs (cos seed-phase))
           (sn (sin seed-phase))
           (ux (- (* cs (swizzle dir :x)) (* sn (swizzle dir :y))))
           (uy (+ (* sn (swizzle dir :x)) (* cs (swizzle dir :y))))
           (ux2 (* ux ux))
           (uy2 (* uy uy))
           (cos3 (* ux (- (* 4.0 ux2) 3.0)))
           (cos5 (* ux (+ (* 16.0 ux2 ux2) (* -20.0 ux2) 5.0)))
           (sin3 (* uy (- 3.0 (* 4.0 uy2))))
           (lobes (+ (* 0.56 cos5) (* 0.30 cos3) (* 0.14 sin3)))
           (n-mid (value-noise (* xz 2.1)))
           (n-fine (value-noise (* xz 7.8)))
           (organic (+ 0.78 (* 0.24 lobes) (* 0.22 (- n-mid 0.5))
                       (* 0.12 (- n-fine 0.5))))
           ;; Tight dark root-collar crevice contact AO right around the trunk
           ;; and tucked between spreading roots.
           (collar-r (/ (max (- r (* trunk-frac 0.30)) 0.0)
                        (max (* 0.49 organic) 0.18)))
           (collar-ao (* (exp (* -1.35 collar-r collar-r))
                         (- 1.0 (smoothstep 0.56 0.96 r))))
           ;; Broader damp mossy-humus & crown-base shadow grounding pool.
           (canopy-ao (* (- 1.0 (smoothstep 0.10 0.98 r))
                         (+ 0.72 (* 0.28 n-mid))
                         (- 1.0 (* 0.45 is-snag))))
           ;; Soft atmospheric clear attenuation using the engine's fog curve
           ;; so distant AO fades gracefully into mist and haze.
           (atm-clear (- 1.0 (distance-fog dist (swizzle fog-color :w))))
           (strength (* (clamp (+ (* 0.64 collar-ao) (* 0.32 canopy-ao))
                               0.0 0.78)
                        fade atm-clear))
           ;; Deep damp forest-floor peat/moss shadow tint scaled by live
           ;; ambient light so it darkens naturally day and night.
           (humus (* (swizzle ambient :xyz)
                     (mix (vec3 0.036 0.044 0.018)
                          (vec3 0.016 0.018 0.010)
                          (clamp (* collar-ao 1.3) 0.0 1.0)))))
      (when (< strength 0.008)
        (discard))
      (set-output color (vec4 humus strength))
      (set-output motion (- (clip-uv then) (clip-uv here))))))

(define-shader-program forest-root-ao
  :vertex forest-root-ao-vertex
  :fragment forest-root-ao-fragment)
(define-shader-program forest-root-ao-overlay
  :vertex forest-root-ao-vertex
  :fragment forest-root-ao-fragment-overlay)

;;; Folded branches and reduced crowns inherit the full mesh's normals,
;;; crown occlusion and colour. Only tier 2 has coherent spray UVs.
;;; Its triangles already leave space between branches, so sample
;;; the core of each spray to notch the outline and retain blade shade.
;;; Retire this detail by projected width before the last handoff.
(define-shader forest-opaque-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (surface-normal :vec3 :location 1)
               (albedo :vec3 :location 2)
               (crown-height :float :location 3)
               (foliage-flag :float :location 4 :interpolation :flat)
               (here :vec4 :location 5)
               (then :vec4 :location 6)
               (fade :float :location 7 :interpolation :flat)
               (spray :vec3 :location 8))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (visible :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (archetypes :storage-buffer :binding 5 :element :vec4)))
  (let* ((slot (+ (buffer-element candidates (uint (swizzle class :x)))
                  instance-index))
         (inst (* slot (uint 6)))
         (i0 (buffer-element visible inst))
         (i1 (buffer-element visible (+ inst (uint 1))))
         (i2 (buffer-element visible (+ inst (uint 2))))
         (i3 (buffer-element visible (+ inst (uint 3))))
         (i4 (buffer-element visible (+ inst (uint 4))))
         (i5 (buffer-element visible (+ inst (uint 5))))
         (root (swizzle i0 :xyz))
         (height (swizzle i0 :w))
         (right (swizzle i1 :xyz))
         (crown-radius (swizzle i1 :w))
         (up (swizzle i2 :xyz))
         (r-trunk (swizzle i2 :w))
         (forward (cross3 right up))
         (closure-lift (unpack-closure-lift (swizzle i3 :w)))
         (tree-kind (uint (+ (swizzle i4 :w) 0.5)))
         (base (* vertex-index (uint 3)))
         (v0 (buffer-element archetypes base))
         (v1 (buffer-element archetypes (+ base (uint 1))))
         (v2 (buffer-element archetypes (+ base (uint 2))))
         (part (swizzle v2 :w))
         (foliage (> part 1.5))
         (card (> part 2.5))
         (branch (and (> part 0.5) (not foliage)))
         (is-trunk (< (swizzle v0 :w) 0.5))
         (py (swizzle v0 :y))
         (y-pos (max py 0.0))
         (y-frac (+ py (if (> part 0.5)
                           (* (- 1.0 y-pos) y-pos closure-lift)
                           0.0)))
         (r-scale (if is-trunk r-trunk crown-radius))
         (offset (+ (* right (* (swizzle v0 :x) r-scale))
                    (* up (* y-frac height))
                    (* forward (* (swizzle v0 :z) r-scale))))
         (shear (root-shear i3 is-trunk (* y-frac height)))
         (local (+ offset (vec3 0.0 (dot offset shear) 0.0)))
         (point (+ root local))
         (n-local (+ (* right (swizzle v1 :x))
                     (* up (swizzle v1 :y))
                     (* forward (swizzle v1 :z))))
         (n-world (normalize (- n-local (* shear (swizzle n-local :y)))))
         (rise (clamp y-frac 0.0 1.0))
         (current-rel (+ (- root (swizzle camera-position :xyz)) local))
         (prev-rel (+ (- root (swizzle previous-camera-position :xyz)) local))
         (here-clip (* view-proj (vec4 current-rel 1.0)))
         (ruska (foliage-ruska-shift point relief))
         (i4-alt (vec4 (+ (swizzle i4 :x) ruska) (swizzle i4 :y)
                       (swizzle i4 :z) (swizzle i4 :w))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position point)
    (set-output surface-normal n-world)
    (set-output albedo (srgb (tree-archetype-albedo
                              tree-kind
                              (if card (- (swizzle v0 :w) 1.0) (swizzle v2 :x))
                              (if card (smoothstep 0.25 0.96 rise)
                                  (swizzle v2 :y)) rise
                              foliage branch i4-alt i5)))
    (set-output crown-height (swizzle v1 :w))
    (set-output foliage-flag (if foliage 1.0 0.0))
    (let* ((uv (swizzle v2 :xy))
           (centre (/ (+ (floor (* uv (spray-grid))) (vec2 0.5 0.5))
                      (spray-grid)))
           (depth (max (swizzle here-clip :w) 1.0))
           (px (* crown-radius (/ (frame-focal-scale view-right) depth)))
           (weight (if card (* (swizzle class :y) (smoothstep 4.2 11.5 px))
                       0.0)))
      (set-output spray
        (vec3 (mix centre uv (if (= tree-kind (uint 2)) 0.56 0.70)) weight)))
    (set-output fade (unpack-lod-fade (swizzle i3 :w)))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 prev-rel 1.0)))))

(define-surface-fragment forest-opaque-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (crown-height :float :location 3)
              (foliage-flag :float :location 4 :interpolation :flat)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (fade :float :location 7 :interpolation :flat)
              (spray :vec3 :location 8)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (foliage-atlas :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((dither (temporal-ign (floor (swizzle fragment :xy)) temporal))
         (weight (swizzle spray :z))
         ;; A whole folded bough can occupy only a few pixels. Filter
         ;; its coverage before testing alpha, even on a zoomed-out ride.
         (uv (swizzle spray :xy))
         (dx (derivative-x uv))
         (dy (derivative-y uv))
         (here-dx (derivative-x here))
         (here-dy (derivative-y here))
         (blade (only-where (> weight 0.01) (vec4 0.8 0.5 0.0 1.0)
                  (sample-level foliage-atlas linear-repeat
                                uv (max 3.0 (spray-mip dx dy))))))
    (when (or (and (> fade 0.001) (>= dither fade))
              (< dither (branch-cutaway here (swizzle view-forward :w)
                                       temporal (swizzle view-up :w)))
              (and (< fade -0.001) (< dither (* -1.0 fade)))
              (< (swizzle blade :w) (* 0.12 weight)))
      (discard))
    (let* ((foliage foliage-flag)
           (eye (swizzle camera-position :xyz))
           (to-eye (- eye world-position))
           (dist (max (sqrt (dot to-eye to-eye)) 0.001))
           (view (/ to-eye dist))
           (n (normalize surface-normal))
           (light (swizzle sun-direction :xyz))
           (ao crown-height)
           (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
           (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
           (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
           (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
           (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                          (if (> foliage 0.5) 0.045 0.015)))
           (opp-h (horizon-at ha hb (* -1.0 light)))
           (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                          world-gi))
           (crown-lift (* foliage ao 0.85))
           (shadow-bias (if (> foliage 0.5) 1.5 0.35))
           (lit (* (sun-lit-once shadow-map shadow-compare world-position
                                 shadow-bias)
                   h-lit))
           (visibility (mix 0.05 1.0 lit))
           (sun (if (> foliage 0.5)
                    (* (clamp (/ (+ (dot n light) 0.32) 1.32) 0.0 1.0)
                       (mix 0.56 1.0 ao))
                    (clamp (dot n light) 0.0 1.0)))
           (occlusion (if (> foliage 0.5) (crown-shade 0.38 ao near-canopy) (mix 0.66 0.92 ao)))
           (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
           (indirect (world-sky-indirect (swizzle ambient :xyz)
                                         (swizzle sun-diffuse :xyz) light
                                         (swizzle sky-sun :xyz) overcast n
                                         gi-sample (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         (default-bounce-albedo world-position
                                                                relief)
                                         lit crown-lift))
           (sun-light (swizzle sun-diffuse :xyz))
           (frost (* foliage (crown-frost (swizzle ambient :w)
                                          (swizzle sun-diffuse :w)
                                          world-position n ao relief
                                          (bough-face here-dx here-dy
                                                      (swizzle view-right :xyz)
                                                      (swizzle view-up :xyz)
                                                      (swizzle view-forward :xyz)
                                                      to-eye))))
           (detail (+ 0.49 (* 0.35 (swizzle blade :x))
                        (* 0.45 (swizzle blade :w))))
           (surface (* albedo (mix 1.0 detail weight)))
           (surface-lit (winter-crown surface frost))
           (shaded (* surface-lit (+ (* sun-light (* sun visibility
                                                     (+ 0.98 (* 0.32 frost))))
                                     (* occlusion
                                        (snow-skylight indirect frost)))))
           (accent (foliage-accent surface-lit sun-light (swizzle ambient :xyz)
                                   light view n visibility ao foliage frost
                                   0.0)))
      (set-output color (vec4 (hazed (+ shaded accent) world-position eye
                                     fog-color (swizzle sky-sun :xyz) relief)
                              1.0))
      (surface-motion (- (clip-uv then) (clip-uv here))
                      surface-lit n 0.80))))

(define-shader-program forest-opaque
  :vertex forest-opaque-vertex
  :fragment forest-opaque-fragment)
(define-shader-program forest-opaque-guided
  :vertex forest-opaque-vertex
  :fragment forest-opaque-fragment-guided)

;;; The same reduced crowns dissolve into the first stand ring.
(define-surface-fragment forest-handoff-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (crown-height :float :location 3)
              (foliage-flag :float :location 4 :interpolation :flat)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (fade :float :location 7 :interpolation :flat)
              (spray :vec3 :location 8)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((here-dx (derivative-x here))
         (here-dy (derivative-y here))
         (eye (swizzle camera-position :xyz))
         (to-eye (- eye world-position))
         (dist (max (sqrt (dot to-eye to-eye)) 0.001))
         (focal-scale (frame-focal-scale view-right))
         (w-far (* (far-forest-handoff dist focal-scale)
                   (swizzle world-gi :w)))
         (lens-px (floor (swizzle fragment :xy)))
         (lens-dither (temporal-ign lens-px temporal)))
    (when (or (and (> w-far 0.004) (>= lens-dither (- 1.0 w-far)))
              (and (> fade 0.001) (>= lens-dither fade)))
      (discard))
    (let* ((foliage foliage-flag)
           (view (/ to-eye dist))
           (n (normalize surface-normal))
           (light (swizzle sun-direction :xyz))
           (ao crown-height)
           (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
           (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
           (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
           (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
           (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                          (if (> foliage 0.5) 0.045 0.015)))
           (opp-h (horizon-at ha hb (* -1.0 light)))
           (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                          world-gi))
           (crown-lift (* foliage ao 0.85))
           (shadow-bias (if (> foliage 0.5) 1.5 0.35))
           (lit (* (sun-lit-once shadow-map shadow-compare world-position
                                 shadow-bias)
                   h-lit))
           (visibility (mix 0.05 1.0 lit))
           (sun (if (> foliage 0.5)
                    (* (clamp (/ (+ (dot n light) 0.32) 1.32) 0.0 1.0)
                       (mix 0.56 1.0 ao))
                    (clamp (dot n light) 0.0 1.0)))
           (occlusion (if (> foliage 0.5) (crown-shade 0.38 ao near-canopy) (mix 0.66 0.92 ao)))
           (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
           (indirect (world-sky-indirect (swizzle ambient :xyz)
                                         (swizzle sun-diffuse :xyz) light
                                         (swizzle sky-sun :xyz) overcast n
                                         gi-sample (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         (default-bounce-albedo world-position
                                                                relief)
                                         lit crown-lift))
           (sun-light (swizzle sun-diffuse :xyz))
           (frost (* foliage (crown-frost (swizzle ambient :w)
                                          (swizzle sun-diffuse :w)
                                          world-position n ao relief
                                          (bough-face here-dx here-dy
                                                      (swizzle view-right :xyz)
                                                      (swizzle view-up :xyz)
                                                      (swizzle view-forward :xyz)
                                                      to-eye))))
           (surface-lit (winter-crown albedo frost))
           (shaded (* surface-lit (+ (* sun-light (* sun visibility
                                                     (+ 0.98 (* 0.32 frost))))
                                     (* occlusion
                                        (snow-skylight indirect frost)))))
           (accent (foliage-accent surface-lit sun-light (swizzle ambient :xyz)
                                   light view n visibility ao foliage frost
                                   0.0)))
      (set-output color (vec4 (hazed (+ shaded accent) world-position eye
                                     fog-color (swizzle sky-sun :xyz) relief)
                              1.0))
      (surface-motion (- (clip-uv then) (clip-uv here))
                      surface-lit n 0.80))))

(define-shader-program forest-handoff
  :vertex forest-opaque-vertex
  :fragment forest-handoff-fragment)
(define-shader-program forest-handoff-guided
  :vertex forest-opaque-vertex
  :fragment forest-handoff-fragment-guided)

(define-shader forest-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((caster :uniform-block :binding 0 :members #.*caster*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (visible :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (archetypes :storage-buffer :binding 5 :element :vec4)))
  (let* ((slot (+ (buffer-element candidates (uint (swizzle class :x)))
                  instance-index))
         (inst (* slot (uint 6)))
         (i0 (buffer-element visible inst))
         (i1 (buffer-element visible (+ inst (uint 1))))
         (i2 (buffer-element visible (+ inst (uint 2))))
         (i3 (buffer-element visible (+ inst (uint 3))))
         (root (swizzle i0 :xyz))
         (height (swizzle i0 :w))
         (right (swizzle i1 :xyz))
         (crown-radius (swizzle i1 :w))
         (up (swizzle i2 :xyz))
         (r-trunk (swizzle i2 :w))
         (forward (cross3 right up))
         (closure-lift (unpack-closure-lift (swizzle i3 :w)))
         (base (* vertex-index (uint 3)))
         (v0 (buffer-element archetypes base))
         (v2 (buffer-element archetypes (+ base (uint 2))))
         (part (swizzle v2 :w))
         (is-trunk (< (swizzle v0 :w) 0.5))
         (py (swizzle v0 :y))
         (y-pos (max py 0.0))
         (y-frac (+ py (if (> part 0.5)
                           (* (- 1.0 y-pos) y-pos closure-lift)
                           0.0)))
         (r-scale (if is-trunk r-trunk crown-radius))
         (offset (+ (* right (* (swizzle v0 :x) r-scale))
                    (* up (* y-frac height))
                    (* forward (* (swizzle v0 :z) r-scale))))
         (shear (root-shear i3 is-trunk (* y-frac height)))
         (local (+ offset (vec3 0.0 (dot offset shear) 0.0)))
         (point (+ root local))
         (rise (clamp y-frac 0.0 1.0))
         (fade (swizzle (buffer-element visible (+ inst (uint 4))) :x))
         (sway (if (> fade 0.001)
                   (* (wind-offset root point (* 0.28 (* rise rise))
                                   (* (swizzle v2 :z) 0.28)
                                   (swizzle focus :w))
                      fade)
                   (vec3 0.0 0.0 0.0)))
         (swayed-rel (+ (- root (swizzle focus :xyz)) local sway)))
    (set-output clip-position
                (clip (* light-view (vec4 swayed-rel 1.0)) (vec2 0.0 0.0)))))

(define-shader-program forest-shadow
  :vertex forest-shadow-vertex)

;;; A tree in the far cascade, whose texels are metres wide: its crown as
;;; a six-sided double cone between the crown's base and the top, widest
;;; low on a spruce and halfway up a birch.  Vertex 0 is the top, 1 the
;;; bottom, and 2 to 7 the ring; growing the full tree for every vertex of
;;; tens of thousands of distant casters cost more than all the rest.
(define-shader forest-far-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((caster :uniform-block :binding 0 :members #.*caster*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (visible :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)))
  (let* ((slot (+ (buffer-element candidates (uint (swizzle class :x)))
                  instance-index))
         (inst (* slot (uint 6)))
         (i0 (buffer-element visible inst))
         (i1 (buffer-element visible (+ inst (uint 1))))
         (i2 (buffer-element visible (+ inst (uint 2))))
         (i3 (buffer-element visible (+ inst (uint 3))))
         (i4 (buffer-element visible (+ inst (uint 4))))
         (root (swizzle i0 :xyz))
         (top (swizzle i0 :w))
         (right (swizzle i1 :xyz))
         (crown-radius (swizzle i1 :w))
         (up (swizzle i2 :xyz))
         (forward (cross3 right up))
         (kind (uint (+ (swizzle i4 :w) 0.5)))
         (conifer (= kind (uint 1)))
         (pine (= kind (uint 2)))
         (fell (= kind (uint 3)))
         (snag (= kind (uint 4)))
         (base (* top (if snag 0.04
                          (if conifer 0.12 (if pine 0.56 (if fell 0.14
                              (if (= kind (uint 5)) 0.26
                                  (if (= kind (uint 6)) 0.31 0.44))))))))
         (waist (mix base top (if snag 0.45 (if conifer 0.15 0.5))))
         (radius (* crown-radius (if snag 0.12 (if conifer 1.05 1.0))))
         (corner (float (- vertex-index (uint 2))))
         (turn (* corner 1.0471976))
         (ring (* radius (+ (* (cos turn) right)
                            (* (sin turn) forward))))
         (along (if (= vertex-index (uint 0)) top
                    (if (= vertex-index (uint 1)) base waist)))
         (out (if (< vertex-index (uint 2)) (vec3 0.0 0.0 0.0) ring))
         (point-rel (+ (- root (swizzle focus :xyz)) (* along up) out)))
    (set-output clip-position
                (clip (* light-view (vec4 point-rel 1.0)) (vec2 0.0 0.0)))))

(define-shader-program forest-far-shadow
  :vertex forest-far-shadow-vertex)

;;; -- falling leaves -------------------------------------------------------
;;;
;;; In a grove that has turned, leaves drift down from the crowns, swaying and
;;; spinning on the way.  A window of 1.2-metre cells anchored to the world
;;; follows the camera; each cell owns one leaf whose whole fall is a function
;;; of its identity and the time, so nothing is simulated or stored.  The
;;; fallen-leaf raster -- the turned leaf area the birches hold -- decides
;;; which cells have a leaf, so leaves fall only under gold crowns.  Near the
;;; ground a leaf shrinks away: the litter is the leaves that have landed.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *leaves*
    '((window :vec4)               ; first cell x, z, cells per side, cell m
      (lattice :vec4)              ; 1/step x, 1/step z, height scale, samples
      (stand-field :vec4)          ; have litter, 1/period x, z, reach metres
      (fine-window :vec4)          ; the terrain's, for the refined ground
      (fine-mask :vec4))))

(define-shader-struct falling-leaf
  (centre :vec3) (across :vec3) (along :vec3) (radius :float))

;;; Where a cell's leaf is at a time, over the ground below it.  It falls
;;; from the crowns at about a metre a second, drifting downwind and swinging
;;; side to side, and turns over as it goes.
(define-shader-function leaf-flight (id time cell-metres)
  (let* ((drop (+ 6.0 (* 9.0 (plant-hash id (uint 1)))))
         (speed (+ 0.8 (* 0.5 (plant-hash id (uint 2)))))
         (fall (fract (+ (/ (* time speed) drop) (plant-hash id (uint 3)))))
         (swing-phase (* 6.2831853 (plant-hash id (uint 4))))
         (wind (vec2 0.79 0.53))
         (home (* (+ (vec2 (float (int (swizzle id :x)))
                           (float (int (swizzle id :y))))
                     (vec2 (plant-hash id (uint 5)) (plant-hash id (uint 6))))
                  cell-metres))
         (swing (* 0.55 (vec2 (sin (+ (* time 1.3) swing-phase))
                              (cos (+ (* time 1.1) (* 1.7 swing-phase))))))
         ;; Start upwind, so the leaf lands near its own cell.
         (xz (+ home (* wind (* 2.2 (- fall 0.5))) swing))
         (spin (+ (* time (+ 2.0 (* 3.0 (plant-hash id (uint 7)))))
                  swing-phase))
         (tumble (* time (+ 1.1 (* 1.5 (plant-hash id (uint 8))))))
         (axis (normalize (vec3 (cos tumble) (+ 0.6 (* 0.4 (sin tumble)))
                                (sin tumble))))
         (side (normalize (cross3 axis (vec3 (cos spin) 0.0 (sin spin)))))
         (height (* drop (- 1.0 fall)))
         (half-length (mix 0.046 0.082 (plant-hash id (uint 10)))))
    (make-falling-leaf
     :centre (vec3 (swizzle xz :x) height (swizzle xz :y))
     :across side :along (cross3 axis side)
     :radius (* half-length (smoothstep 0.0 0.35 height)
                (smoothstep 0.0 0.32 (* fall drop))))))

;;; Form the corners in eye space. In an 80 km world adding a 4 cm
;;; offset to the world position would quantise the blade as it turns.
(define-shader-function leaf-corner (leaf uv scale eye)
  (+ (- (falling-leaf-centre leaf) eye)
     (* (falling-leaf-radius leaf) scale
        (+ (* (swizzle uv :x) 0.67 (falling-leaf-across leaf))
           (* (swizzle uv :y) (falling-leaf-along leaf))))))

(define-shader leaves-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (leaf-normal :vec3 :location 1)
               (albedo :vec3 :location 2 :interpolation :flat)
               (here :vec4 :location 3)
               (then :vec4 :location 4)
               (leaf-uv :vec2 :location 5))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (leaves :uniform-block :binding 1 :members #.*leaves*)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (litter :texture-2d :binding 10)
                 (linear-repeat :sampler :binding 1)))
  (let* ((side (uint (swizzle window :z)))
         (cell (+ (swizzle window :xy)
                  (vec2 (float (mod instance-index side))
                        (float (/ instance-index side)))))
         (id (cell-identity cell))
         (cell-metres (swizzle window :w))
         (centre (* (+ cell (vec2 0.5 0.5)) cell-metres))
         (density (* (swizzle stand-field :x)
                     (swizzle (sample-level litter linear-repeat
                                            (* centre (swizzle stand-field :yz))
                                            0.0)
                              :x)))
         (away (- centre (swizzle camera-position :xz)))
         (reach (- 1.0 (smoothstep 0.70 1.0 (/ (sqrt (dot away away))
                                                (swizzle stand-field :w)))))
         (scale (if (< (plant-hash id (uint 0)) (* 0.85 density reach))
                    1.0 0.0))
         (time (swizzle camera-position :w))
         (now-flight (leaf-flight id time cell-metres))
         (before-flight (leaf-flight id (swizzle relief :z) cell-metres))
         (now-over (falling-leaf-centre now-flight))
         (before-over (falling-leaf-centre before-flight))
         (now (make-falling-leaf
               :centre (+ now-over
                          (vec3 0.0 (sample-ground-fine heights fine-heights
                                                        (swizzle now-over :xz)
                                                        lattice)
                                0.0))
               :across (falling-leaf-across now-flight)
               :along (falling-leaf-along now-flight)
               :radius (falling-leaf-radius now-flight)))
         (before (make-falling-leaf
                  :centre (+ before-over
                             (vec3 0.0 (sample-ground-fine heights fine-heights
                                                           (swizzle before-over
                                                                    :xz)
                                                           lattice)
                                   0.0))
                  :across (falling-leaf-across before-flight)
                  :along (falling-leaf-along before-flight)
                  :radius (falling-leaf-radius before-flight)))
         ;; Two triangles: corners 0 1 2 and 1 3 2.
         (k (mod vertex-index (uint 6)))
         (corner (if (= k (uint 3)) (uint 1)
                     (if (= k (uint 4)) (uint 3)
                         (if (= k (uint 5)) (uint 2) k))))
         (uv (vec2 (if (= (logand corner (uint 1)) (uint 1)) 1.0 -1.0)
                   (if (= (logand corner (uint 2)) (uint 2)) 1.0 -1.0)))
         (eye (swizzle camera-position :xyz))
         (last-eye (swizzle previous-camera-position :xyz))
         (point (leaf-corner now uv scale eye))
         ;; Start a new motion track when a fallen leaf recycles.
         (reset (> (swizzle now-over :y) (+ (swizzle before-over :y) 1.0)))
         (previous (if reset (+ point (- eye last-eye))
                       (leaf-corner before uv scale last-eye)))
         (side (falling-leaf-across now))
         (stem (falling-leaf-along now))
         (cup (+ (cross3 side stem) (* side (* 0.48 (swizzle uv :x)))
                 (* stem (* 0.30 (swizzle uv :y)))))
         (ripe (mix 0.51 0.97 (plant-hash id (uint 9))))
         (here-clip (* view-proj (vec4 point 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position (+ point eye))
    (set-output leaf-uv uv)
    (set-output leaf-normal cup)
    (set-output albedo (srgb (autumn-leaf ripe)))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 previous 1.0)))))

(define-surface-fragment leaves-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (leaf-normal :vec3 :location 1)
              (albedo :vec3 :location 2 :interpolation :flat)
              (here :vec4 :location 3)
              (then :vec4 :location 4)
              (leaf-uv :vec2 :location 5))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 11)
                 (horizon-a :texture-2d :binding 12)
                 (horizon-b :texture-2d :binding 13)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  ;; Slender petiole, broad shoulders, serrated taper. Resolve the
  ;; teeth and paired veins only on leaves passing close to the lens.
  (let* ((x (swizzle leaf-uv :x))
         (y (swizzle leaf-uv :y))
         (h (clamp (* (+ y 0.66) 0.6024) 0.0 1.0))
         (across (abs (+ x (* 0.11 h h (- 1.0 h)))))
         (foot (+ (abs (derivative-x y)) (abs (derivative-y y))
                  (abs (derivative-x x)) (abs (derivative-y x))))
         (crisp (- 1.0 (smoothstep 0.04 0.24 foot)))
         (teeth (- (fract (+ (* h 14.0) (* x 0.9))) 0.5))
         (rim (* (sqrt (max 0.0 (* h (- 1.0 h))))
                 (- 2.92 (* 2.2 h)) (+ 1.0 (* crisp 0.10 teeth))))
         (width (max rim (* 0.034 (- 1.0 h)))))
    (when (> across width)
      (discard))
    (let* ((eye (swizzle camera-position :xyz))
           (to-eye (- eye world-position))
           (view (/ to-eye (max (sqrt (dot to-eye to-eye)) 0.001)))
           (light (swizzle sun-direction :xyz))
           (n (normalize (if (< (dot leaf-normal view) 0.0)
                             (* -1.0 leaf-normal) leaf-normal)))
           (rachis (- 1.0 (smoothstep 0.014 0.05 across)))
           (curl (* 0.35 across (+ 0.72 across)))
           (ribs (abs (- (fract (+ (* 7.0 (- h curl)) 0.5)) 0.5)))
           (vein (* crisp (max rachis (- 1.0 (smoothstep 0.0 0.07 ribs)))))
           (base (* albedo (mix 0.73 1.08 (smoothstep 0.0 0.46 h))
                    (+ 1.0 (* vein 0.42) (* 0.13 x))))
           (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
           (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
           (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
           (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
           (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                         0.02))
           (opp-h (horizon-at ha hb (* -1.0 light)))
           (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                          world-gi))
           (lit (* (sun-lit-once shadow-map shadow-compare world-position 2.0)
                   h-lit))
           (visibility (mix 0.08 1.0 lit))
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
                                         lit 0.35))
           ;; A thin leaf is lit from either side and glows against the sun.
           (sun (abs (dot n light)))
           (shaded (+ (* base (+ (* sun-light (* sun visibility 0.95))
                                   (* 0.9 indirect)))
                      (* base sun-light visibility 0.5
                         (expt (clamp (dot (* -1.0 view) light)
                                      0.0 1.0) 3.0)))))
      (set-output color (vec4 (hazed shaded world-position eye fog-color
                                     (swizzle sky-sun :xyz) relief)
                              1.0))
      (surface-motion (- (clip-uv then) (clip-uv here))
                      base n 0.71))))

(define-shader-program leaves
  :vertex leaves-vertex
  :fragment leaves-fragment)
(define-shader-program leaves-guided
  :vertex leaves-vertex
  :fragment leaves-fragment-guided)
