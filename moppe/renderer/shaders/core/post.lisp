;;; -- temporal resolve and presentation ------------------------------------

;;; Follow the nearest surface back into the history, constrain its colour
;;; to this frame's neighbourhood in YCoCg, and accumulate jittered samples
;;; at their actual positions within the output pixel.

(define-shader-function scene-texel (centre dx dy size)
  (uvec2 (clamp (+ centre (vec2 dx dy)) (vec2 0.0 0.0)
                (- size (vec2 1.0 1.0)))))

(define-shader-function rgb-to-ycocg (rgb)
  (vec3 (+ (* (swizzle rgb :x) 0.25) (* (swizzle rgb :y) 0.5)
           (* (swizzle rgb :z) 0.25))
        (* 0.5 (- (swizzle rgb :x) (swizzle rgb :z)))
        (+ (* (swizzle rgb :x) -0.25) (* (swizzle rgb :y) 0.5)
           (* (swizzle rgb :z) -0.25))))

(define-shader-function ycocg-to-rgb (value)
  (vec3 (- (+ (swizzle value :x) (swizzle value :y)) (swizzle value :z))
        (+ (swizzle value :x) (swizzle value :z))
        (- (- (swizzle value :x) (swizzle value :y)) (swizzle value :z))))

;;; A texel carries the motion of the nearest surface touching it. Use a
;;; cross so a trunk extending into the next texel gets its own velocity,
;;; without pulling it onto the background at diagonal neighbours. Select
;;; by reversed depth first and read just the winning motion vector.
(define-shader-function nearer (a b)
  (if (> (swizzle a :z) (swizzle b :z)) a b))

(define-shader-abstraction nearest-motion (motion depth centre size)
  (flet ((tap (x y)
           `(let* ((at (scene-texel ,centre ,x ,y ,size)))
              (vec3 (vec2 at) (swizzle (texel-load ,depth at) :x)))))
    `(let* ((across (nearer ,(tap -1.0 0.0) ,(tap 1.0 0.0)))
            (along (nearer ,(tap 0.0 -1.0) ,(tap 0.0 1.0)))
            (front (nearer (nearer across along) ,(tap 0.0 0.0))))
       (swizzle (texel-load ,motion (uvec2 (swizzle front :xy))) :xy))))

;;; Collapse the two positive Catmull-Rom taps on each axis into one
;;; linear sample. At phase f the two outer weights sum to -k, the middle
;;; two to 1+k. Apply each axis's correction to the same central sample
;;; instead of multiplying the two filters. This keeps both one-dimensional
;;; kernels and their unit sum with five taps. Interpolate the sample count
;;; with positive weights only, so it cannot ring at a silhouette.
(define-shader-abstraction reproject (texture sampler position size)
  (flet ((tap (x y)
           `(swizzle (sample-level ,texture ,sampler
                                   (vec2 (swizzle ,x :x) (swizzle ,y :y))
                                   0.0)
                     :rgb)))
    `(let* ((one (vec2 1.0 1.0))
            (half-pixel (vec2 0.5 0.5))
            (middle (+ (floor (- ,position half-pixel)) half-pixel))
            (f (- ,position middle))
            (k (* 0.5 f (- one f)))
            (w0 (* k (- f one)))
            (w3 (* k f -1.0))
            (at0 (/ (- middle one) ,size))
            (at3 (/ (+ middle (vec2 2.0 2.0)) ,size))
            (shift (* (/ k (+ one k)) (- (* f 2.0) one)))
            (at12 (/ (+ ,position shift) ,size))
            (inner (sample-level ,texture ,sampler at12 0.0))
            (centre-weight (+ 1.0 (swizzle k :x) (swizzle k :y))))
       (vec4 (+ (* (swizzle inner :rgb) centre-weight)
                (* ,(tap 'at0 'at12) (swizzle w0 :x))
                (* ,(tap 'at3 'at12) (swizzle w3 :x))
                (* ,(tap 'at12 'at0) (swizzle w0 :y))
                (* ,(tap 'at12 'at3) (swizzle w3 :y)))
             (swizzle inner :w)))))

;;; Gather the nine colour samples and find the nearest motion once per
;;; scene texel. The resolve shares these bounds across all the output
;;; pixels in that texel. The two spare lanes carry the motion in UVs.
(define-shader neighbourhood-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((low :vec4 :location 0)
               (high :vec4 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (scene :texture-2d :binding 0)
                 (scene-motion :texture-2d :binding 1)
                 (scene-depth :depth-texture-2d :binding 2)))
  (let* ((size (swizzle temporal :xy))
         (centre (floor (swizzle pixel :xy)))
         (motion (nearest-motion scene-motion scene-depth centre size))
         (c0 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre -1.0 -1.0 size)) :rgb)))
         (c1 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre  0.0 -1.0 size)) :rgb)))
         (c2 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre  1.0 -1.0 size)) :rgb)))
         (c3 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre -1.0  0.0 size)) :rgb)))
         (c4 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre  0.0  0.0 size)) :rgb)))
         (c5 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre  1.0  0.0 size)) :rgb)))
         (c6 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre -1.0  1.0 size)) :rgb)))
         (c7 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre  0.0  1.0 size)) :rgb)))
         (c8 (rgb-to-ycocg (swizzle (texel-load scene (scene-texel centre  1.0  1.0 size)) :rgb)))
         (cmin (min (min (min c0 c1) (min c2 c3)) (min (min c4 c5) (min (min c6 c7) c8))))
         (cmax (max (max (max c0 c1) (max c2 c3)) (max (max c4 c5) (max (max c6 c7) c8))))
         (m1 (* (+ (+ (+ c0 c1) (+ c2 c3)) (+ (+ c4 c5) (+ (+ c6 c7) c8))) 0.11111111))
         (m2 (* (+ (+ (+ (* c0 c0) (* c1 c1)) (+ (* c2 c2) (* c3 c3)))
                   (+ (+ (* c4 c4) (* c5 c5)) (+ (+ (* c6 c6) (* c7 c7)) (* c8 c8))))
                0.11111111))
         (sigma (sqrt (max (- m2 (* m1 m1)) (vec3 0.0 0.0 0.0))))
         (lo (max cmin (- m1 (* sigma 1.75))))
         (hi (min cmax (+ m1 (* sigma 1.75)))))
    (set-output low (vec4 lo (swizzle motion :x)))
    (set-output high (vec4 hi (swizzle motion :y)))))

(define-shader resolve-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (ndc :vec2 :location 0)))
  (let* ((corner (fullscreen-corner (float vertex-index))))
    (set-output clip-position
                (vec4 (swizzle corner :x) (* -1.0 (swizzle corner :y))
                      0.0 1.0))
    (set-output ndc corner)))

;;; Across the jitter cycle each scene sample contributes to an output
;;; pixel according to its distance from the pixel centre. Along each axis
;;; use a cubed tent. For t in [0, 1/2], the nearest two weights are
;;; (1-t)^3 and t^3. Their sum q = 1 - 3 t (1-t) both positions one linear
;;; fetch and tells us how much to trust it. Each tent integrates to 1/2,
;;; so 4 q.x q.y has unit mean over the pixel.
(define-shader resolve-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (scene :texture-2d :binding 0)
                 (bounds-low :texture-2d :binding 1)
                 (bounds-high :texture-2d :binding 2)
                 (history :texture-2d :binding 3)
                 (linear-clamp :sampler :binding 0)))
  (let* ((size (swizzle temporal :xy))
         (half-pixel (vec2 0.5 0.5))
         (here (* (ndc-uv (+ ndc (swizzle temporal :zw))) size))
         (point (clamp here half-pixel (- size half-pixel)))
         (centre (floor point))
         (below (texel-load bounds-low (uvec2 centre)))
         (above (texel-load bounds-high (uvec2 centre)))
         (motion (vec2 (swizzle below :w) (swizzle above :w)))
         (output-size (swizzle temporal-blend :zw))
         (moved (* motion output-size))
         (previous (+ (swizzle pixel :xy) moved))
         (valid (and (< (swizzle temporal-blend :x) 0.5)
                     (>= (swizzle previous :x) 0.0)
                     (>= (swizzle previous :y) 0.0)
                     (<= (swizzle previous :x) (swizzle output-size :x))
                     (<= (swizzle previous :y) (swizzle output-size :y))))
         (offset (- point (+ centre half-pixel)))
         (t-axis (abs offset))
         (one (vec2 1.0 1.0))
         ;; A narrower fourth-power tent at large reconstruction ratios.
         ;; Its integral is 2/5, hence the factor of 2.5 on each axis.
         (narrow (smoothstep 1.65 2.3 (/ (swizzle output-size :y)
                                          (swizzle size :y))))
         (tent (* t-axis (- one t-axis)))
         (cube (- one (* 3.0 tent)))
         (quartic (+ (- one (* 4.0 tent)) (* 2.0 tent tent)))
         (q (mix (* 2.0 cube) (* 2.5 quartic) narrow))
         (phase (* (swizzle q :x) (swizzle q :y)))
         (weight (* offset offset offset
                    (mix (vec2 2.0 2.0) (* 2.5 t-axis) narrow)))
         ;; At a cut or a newly exposed border, start with the ordinary
         ;; linear sample. Clamp in the active rectangle before converting
         ;; to the larger allocation's UVs.
         (at (if valid (+ centre half-pixel (/ weight q))
                       point))
         (uv (* at (swizzle scene-extent :zw)))
         (fresh (swizzle (sample-level scene linear-clamp uv 0.0) :rgb))
         (past (if valid (reproject history linear-clamp previous output-size)
                         (vec4 0.0 0.0 0.0 0.0)))
         (clipped (clamp (rgb-to-ycocg (swizzle past :rgb))
                         (swizzle below :xyz) (swizzle above :xyz)))
         (remembered (ycocg-to-rgb clipped))
         ;; Alpha stores the effective sample count. A static edge can
         ;; average several jitter cycles. Limit its old weight as soon as
         ;; it moves and stop favouring a particular phase at high speed.
         (speed (clamp (* (sqrt (dot motion motion)) 36.0) 0.0 1.0))
         (moving (clamp (* 20.0 (dot moved moved)) 0.0 1.0))
         (share (mix (mix 0.03 0.08 moving) 1.0 (* speed 0.55)))
         (limit (- (/ 1.0 share) 1.0))
         ;; A hardware scaler supplies colour, with no sample count.
         (samples (if (> (swizzle temporal-blend :y) 0.5)
                      1.0 (swizzle past :w)))
         (retained (if valid (clamp samples 0.0 limit) 0.0))
         (incoming (if valid (mix phase 1.0 (min 1.0 (* speed 1.6))) 1.0))
         ;; Weight each colour by the reciprocal of 1 + 3Y. Cross-multiply
         ;; to keep a single bright sample from dominating an HDR edge.
         (fresh-y (max 0.0 (dot fresh (vec3 0.25 0.5 0.25))))
         (past-y (max 0.0 (swizzle clipped :x)))
         (a (* retained (+ 1.0 (* 3.0 fresh-y))))
         (b (* incoming (+ 1.0 (* 3.0 past-y))))
         (weight (/ b (+ a b))))
    (set-output color (vec4 (mix remembered fresh weight)
                            (+ retained incoming)))))

(define-shader-program resolve
  :vertex resolve-vertex
  :fragment resolve-fragment)

(define-shader-program neighbourhood
  :vertex resolve-vertex
  :fragment neighbourhood-fragment)

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *present*
    '((grade :vec4)                ; exposure bias, 1 when the drawable is
                                   ; 8-bit, seconds, bloom strength
      (sun-glare :vec4)            ; the sun's uv, its visibility, aspect
      (heat :vec4                  ; nearest hot column relative to the eye
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)
                    (:w :quantity :proportion :unit :one)))
      (cut-planes :vec4            ; near, far, headroom and detail recovery
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :dimensionless :unit :one)
                    (:w :quantity :proportion :unit :one))))))

;;; Auto-exposure, on the GPU alone: 256 wide taps of the resolved image,
;;; log-averaged, ease the stored exposure toward mid-grey -- clamped to
;;; about a stop either way so night stays night, and faster down than up,
;;; like eyes.  As MetalRenderer::update_exposure, without the readback.
(define-shader exposure-compute
    (:stage :compute
     :workgroup-size (256 1 1)
     :inputs ((local :uint :built-in :local-invocation-index))
     :shared ((brightness :vec2 256))
     :resources ((meter :uniform-block :binding 0
                        :members ((sun-glare :vec4)
                                  (scene-size :vec4) ; active pixels and jitter
                                  (aperture :vec4))) ; UV radii, cut, auto
                 (image :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (linear-clamp :sampler :binding 0)
                 (exposure :storage-buffer :binding 1 :element :float
                           :access :read-write)))
  (let* ((cell (vec2 (float (mod local (uint 16))) (float (/ local (uint 16)))))
         (uv (/ (+ cell (vec2 0.5 0.5)) 16.0))
         (o (vec2 0.008 0.014))
         (c (* 0.2 (+ (swizzle (sample-level image linear-clamp uv 0.0) :rgb)
                      (swizzle (sample-level image linear-clamp (+ uv o) 0.0)
                               :rgb)
                      (swizzle (sample-level image linear-clamp (- uv o) 0.0)
                               :rgb)
                      (swizzle (sample-level image linear-clamp
                                             (+ uv (vec2 (swizzle o :x)
                                                         (* -1.0 (swizzle o :y))))
                                             0.0)
                               :rgb)
                      (swizzle (sample-level image linear-clamp
                                             (+ uv (vec2 (* -1.0 (swizzle o :x))
                                                         (swizzle o :y)))
                                             0.0)
                               :rgb))))
         (luminance (dot c (vec3 0.2126 0.7152 0.0722)))
         ;; Reuse the same 16x16 group to meter the small patch around
         ;; the disc. Geometry masks a tap outright. Through gaps the
         ;; resolved HDR light also accounts for cloud and mist.
         (offset (- (* uv 2.0) (vec2 1.0 1.0)))
         (tap (+ (swizzle sun-glare :xy) (* offset (swizzle aperture :xy))))
         (inside (and (> (swizzle sun-glare :z) 0.0)
                      (> (swizzle tap :x) 0.0) (< (swizzle tap :x) 1.0)
                      (> (swizzle tap :y) 0.0) (< (swizzle tap :y) 1.0)))
         (open (only-where inside 0.0
                (let* ((size (swizzle scene-size :xy))
                       (at (+ tap (* (swizzle scene-size :zw) (vec2 0.5 -0.5))))
                       (px (uvec2 (clamp (* at size) (vec2 0.0 0.0)
                                         (- size (vec2 1.0 1.0)))))
                       (z (swizzle (texel-load scene-depth px) :x))
                       (c0 (swizzle (sample-level image linear-clamp tap 0.0)
                                    :rgb))
                       (energy (dot c0 (vec3 0.2126 0.7152 0.0722)))
                       (weight (- 1.0 (smoothstep 0.12 1.0 (dot offset offset)))))
                  (if (<= z 0.000001)
                      (* weight (smoothstep 0.24 2.25 energy)) 0.0)))))
    (set-shared-element brightness local (vec2 (log (max luminance 0.0001)) open))
    (workgroup-barrier)
    (when (= local (uint 0))
      (let* ((sum (counted-fold (index (uint 256) total (vec2 0.0 0.0))
                    (+ total (shared-element brightness index))))
             ;; 16x16 samples under the radial weight sum to 112.6.
             ;; Ease out faster when a trunk passes across the sun.
             (disc (clamp (/ (swizzle sum :y) 112.6) 0.0 1.0))
             (last (buffer-element exposure (uint 1)))
             (blend (if (> (swizzle aperture :z) 0.5) 1.0
                        (if (< disc last) 0.46 0.22)))
             (average (exp (/ (swizzle sum :x) 256.0)))
             (old (buffer-element exposure (uint 0)))
             ;; Keep sunlit snowfields genuinely HDR-bright white (floor 1.05
             ;; prevents snow metering down to mid-grey) while forests and
             ;; night adapt freely.
             (target (clamp (/ 0.25 average) 1.05 2.15))
             (rate (if (< target old) 0.10 0.04)))
        (set-buffer-element exposure (uint 1) (mix last disc blend))
        (set-buffer-element exposure (uint 0)
          (if (< (swizzle aperture :w) 0.5) 1.0
              (if (> average 0.00015) (+ old (* (- target old) rate)) old)))))))

(define-shader-program exposure
  :compute exposure-compute)

(define-shader present-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (uv :vec2 :location 0)))
  (let* ((corner (fullscreen-corner (float vertex-index))))
    (set-output clip-position
                (vec4 (swizzle corner :x) (* -1.0 (swizzle corner :y))
                      0.0 1.0))
    (set-output uv (ndc-uv corner))))

;;; -- the scene beneath the water ---------------------------------------------
;;;
;;; The opaque scene's colour and depth, copied out before the water is drawn
;;; over them so the water can read both.

(define-shader scene-copy-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (depth :vec4 :location 1))
     :resources ((scene :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)))
  (let* ((at (uvec2 (floor (swizzle pixel :xy))))
         (z (swizzle (texel-load scene-depth at) :x)))
    (set-output color (texel-load scene at))
    (set-output depth (vec4 z 0.0 0.0 1.0))))

(define-shader-program scene-copy
  :vertex present-vertex
  :fragment scene-copy-fragment)

;;; Bloom, as post.metal's: the exposed scene's bright parts at a quarter of
;;; the drawable's size, softened by a separable nine-tap Gaussian taken in
;;; five linear samples, then added before the tonemap.
(define-shader bloom-bright-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((present :uniform-block :binding 0 :members #.*present*)
                 (exposure :storage-buffer :binding 1 :element :float)
                 (image :texture-2d :binding 0)
                 (linear-clamp :sampler :binding 0)))
  (let* ((c (* (swizzle (sample image linear-clamp uv) :rgb)
               (* (buffer-element exposure (uint 0)) (swizzle grade :x))))
         (luma (dot c (vec3 0.2126 0.7152 0.0722)))
         (excess (max (- luma 1.35) 0.0))
         (knee (* (smoothstep 1.20 2.60 luma) (/ excess (+ excess 0.80)))))
    (set-output color (vec4 (* c knee 1.35) 1.0))))

(define-shader-program bloom-bright
  :vertex present-vertex
  :fragment bloom-bright-fragment)

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *blur*
    '((direction :vec4))))         ; texel step x, y

(define-shader bloom-blur-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((blur :uniform-block :binding 0 :members #.*blur*)
                 (source :texture-2d :binding 0)
                 (linear-clamp :sampler :binding 0)))
  (let* ((step (swizzle direction :xy))
         (near (* step 1.3846154))
         (far (* step 3.2307692))
         (c (+ (* (swizzle (sample source linear-clamp uv) :rgb) 0.227027)
               (* (+ (swizzle (sample source linear-clamp (+ uv near)) :rgb)
                     (swizzle (sample source linear-clamp (- uv near)) :rgb))
                  0.3162162)
               (* (+ (swizzle (sample source linear-clamp (+ uv far)) :rgb)
                     (swizzle (sample source linear-clamp (- uv far)) :rgb))
                  0.0702700))))
    (set-output color (vec4 c 1.0))))

(define-shader-program bloom-blur
  :vertex present-vertex
  :fragment bloom-blur-fragment)

;;; -- ambient occlusion and sun shafts --------------------------------------
;;;
;;; As post.metal's, over the jittered scene's depth, so both go into the
;;; scene's own colour before the temporal resolve: the occlusion's last
;;; blur multiplies it in and the shafts add to it.  Applied after the
;;; resolve, as they once were, they sat half a scene texel off the picture
;;; they shaded, a different half each frame, and their edges, computed
;;; afresh from each frame's samples, were never accumulated: the hiker's
;;; outline and the sward shimmered with them.  The camera basis has
;;; the frustum's half-extents folded into its right and up spans, so a
;;; pixel's view ray needs no matrix inverse.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *post*
    '((eye :vec4)                  ; camera position, footing count for AO
      (ray-forward :vec4)
      (ray-right :vec4)            ; right * tan(fov / 2) * aspect
      (ray-up :vec4)               ; up * tan(fov / 2)
      (occlusion :vec4             ; radius m, strength, near m, far m
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :proportion :unit :one)
                    (:z :quantity :distance :unit :metre)
                    (:w :quantity :distance :unit :metre)))
      (shafts :vec4                ; reach m, extinction / m (mist's for AO), steps, 0
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :extinction :unit ((:metre -1)))))
      (shaft-color :vec4)          ; sun colour times strength, rain for puddles
      (blur :vec4)                 ; AO scene size + jitter, else step + size
      (scene-extent :vec4))))      ; active/cap UV scale xy, inv cap size zw

(define-shader-function view-ray (uv forward right up)
  (normalize (+ forward (* right (- (* 2.0 (swizzle uv :x)) 1.0))
                (* up (- 1.0 (* 2.0 (swizzle uv :y)))))))

;;; Reversed-Z perspective: near maps to 1, far to 0.
(define-shader-function view-depth (z near far)
  (let* ((z-u (assume-quantity z :unit :one)))
    (interpret (/ (* near far) (+ (* z-u (- far near)) near))
               :quantity :distance :unit :metre)))

(define-shader-function interleaved-noise (pixel)
  (fract (* 52.9829189 (fract (+ (* 0.06711056 (swizzle pixel :x))
                                 (* 0.00583715 (swizzle pixel :y)))))))

;;; Work in camera space (right, down, forward), in metres. In the high
;;; country the camera can be 80 km from the origin. Adding its position
;;; before taking differences lost as much as a whole texel near the eye.
;;; Reconstruct from the exact integer texel sampled, even at grazing angles.
(define-shader-abstraction ao-depth (at)
  `(representation
    (view-depth (swizzle (texel-load scene-depth (uvec2 ,at)) :x) near far)))

(define-shader-function ao-offset (ray pixel-step delta z0 z1)
  (+ (* ray (- z1 z0)) (vec3 (* pixel-step delta z1) 0.0)))

;;; At a silhouette prefer the side belonging to the centre surface.
;;; Extend an isolated foreground pixel as a front-facing plane.
(define-shader-abstraction depth-tangent (step)
  `(let* ((lo (- centre ,step))
          (hi (+ centre ,step))
          (zm (ao-depth (max lo (vec2 0.0 0.0))))
          (zp (ao-depth (min hi last-pixel)))
          (dm (if (< (min (swizzle lo :x) (swizzle lo :y)) 0.0)
                  1.0e6 (abs (- zm depth))))
          (over (- last-pixel hi))
          (dp (if (< (min (swizzle over :x) (swizzle over :y)) 0.0)
                  1.0e6 (abs (- zp depth))))
          (ahead (<= dp dm))
          (value (if (> (min dm dp) (* depth 0.06))
                     depth (if ahead zp zm)))
          (sign (if ahead 1.0 -1.0)))
     (* sign (ao-offset ray pixel-step (* ,step sign) depth value))))

(define-shader-function ao-angle (cosine)
  (let* ((a (acos-unit (abs cosine))))
    (if (< cosine 0.0) (- 3.14159265 a) a)))

;;; A half slice of the visible hemisphere. Integrate
;;; (nv*cos(t) + ns*sin(t))*sin(t) from the horizon to the tangent
;;; plane. The factor of two is folded into the azimuthal average.
(define-shader-function ao-arc (nv ns plane horizon)
  (let* ((sine (sqrt (max 0.0 (- 1.0 (* horizon horizon))))))
    (max 0.0 (+ (* nv horizon horizon)
                (* ns (+ (- (ao-angle plane) (ao-angle horizon))
                         (* sine horizon)))))))

;;; Search outwards in quadratic steps. One long surface crossing
;;; several taps obscures a direction just once. Ease distant hits back
;;; to an open horizon and reject samples below the receiving plane.
(define-shader-abstraction ao-slice (direction offset)
  `(let* ((axis (vec3 ,direction 0.0))
          (side (normalize (- axis (* view (dot view axis)))))
          (ns (dot normal side))
          (plane (/ (* -1.0 ns) (sqrt (max 1.0e-8 (+ (* nv nv) (* ns ns))))))
          (horizon
            (counted-fold (j (uint 3) h plane)
              (let* ((u (* 0.33333333 (+ (float j) ,offset)))
                     (step (+ 1.4 (* u u reach)))
                     (delta (floor (+ (vec2 0.5 0.5) (* ,direction step))))
                     (at (clamp (+ centre delta) (vec2 0.0 0.0) last-pixel))
                     (p (ao-offset ray pixel-step (- at centre) depth
                                   (ao-depth at)))
                     (r2 (max (dot p p) 1.0e-10))
                     (d (/ p (sqrt r2)))
                     (weight (* (max 0.0 (- 1.0 (* r2 inv-r2)))
                                (smoothstep 0.02 0.14 (dot normal d)))))
                (max h (mix plane (dot view d) weight))))))
     (ao-arc nv ns plane (clamp horizon -1.0 1.0))))

;;; The sky blocked by a long wall extends outside the screen-space
;;; search, especially at the bottom of the picture. Signed distance
;;; to the stone edge works across floor, sloping soil and masonry.
;;; Fade inside the sill and up the wall. Intersecting foundations
;;; share the same missing sky, so keep only the strongest at a pixel.
(define-shader-function footing-shade (point centre shape)
  (let* ((d (- point (swizzle centre :xyz)))
         (dir (swizzle shape :xy))
         (to-side (* (swizzle dir :yx) (vec2 1.0 -1.0)))
         (plan (swizzle d :xz))
         (local (vec2 (dot plan to-side) (dot plan dir)))
         (q (- (abs local) (swizzle shape :zw)))
         (outside (max q (vec2 0.0 0.0)))
         (edge (+ (sqrt (dot outside outside))
                  (min (max (swizzle q :x) (swizzle q :y)) 0.0)))
         (h (swizzle d :y))
         (section (* (smoothstep -1.4 -0.5 h)
                     (- 1.0 (smoothstep 0.08 1.1 h))))
         (seam (- 1.0 (smoothstep 0.0 0.52 (abs edge))))
         (apron (- 1.0 (smoothstep 0.0 2.45 (max 0.0 edge)))))
    (* (swizzle centre :w) section (+ (* 0.29 seam) (* 0.16 apron)))))

(define-shader-abstraction wall-shade ()
  `(only-where (and (< depth 74.0) (> (swizzle eye :w) 0.0)) 0.0
     (let* ((point (* depth (+ (swizzle ray-forward :xyz)
                               (* (normalize right) (swizzle ray :x))
                               (* (normalize up) (* -1.0 (swizzle ray :y)))))))
       (counted-fold (i (uint (swizzle eye :w)) shade 0.0)
         (let* ((index (* i (uint 2)))
                (base (buffer-element footings index))
                (shape (buffer-element footings (+ index (uint 1)))))
           (max shade (footing-shade point base shape)))))))

(define-shader gtao-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((post :uniform-block :binding 0 :members #.*post*)
                 (scene-depth :depth-texture-2d :binding 0)
                 (footings :storage-buffer :binding 1 :element :vec4)))
  (let* ((near (swizzle occlusion :z))
         (far (swizzle occlusion :w))
         (centre (* (floor (swizzle pixel :xy)) 2.0))
         (depth (ao-depth centre))
         (ao
           (only-where (< depth 145.0) 1.0
             (let* ((right (swizzle ray-right :xyz))
                    (up (swizzle ray-up :xyz))
                    (span (vec2 (sqrt (dot right right)) (sqrt (dot up up))))
                    (size (swizzle blur :xy))
                    (last-pixel (- size (vec2 1.0 1.0)))
                    (pixel-step (/ (* 2.0 span) size))
                    (jitter (* (swizzle blur :zw) (vec2 1.0 -1.0)))
                    (ray (vec3 (- (* (+ centre (vec2 0.5 0.5)) pixel-step)
                                  (* (+ jitter (vec2 1.0 1.0)) span))
                               1.0))
                    (view (* -1.0 (normalize ray)))
                    (dx (depth-tangent (vec2 1.0 0.0)))
                    (dy (depth-tangent (vec2 0.0 1.0)))
                    (face (cross3 dy dx))
                    (normal (/ face (sqrt (max 1.0e-24 (dot face face)))))
                    (nv (max 0.0 (dot normal view)))
                    ;; Bound the screen footprint and skip subpixel
                    ;; occlusion in the distance.
                    (metres (* (swizzle pixel-step :y) depth))
                    (radius (min (representation (swizzle occlusion :x))
                                 (* 0.14 (swizzle size :y) metres)))
                    (inv-r2 (/ 1.0 (* radius radius)))
                    (reach (/ radius metres))
                    (rotation (temporal-ign (swizzle pixel :xy) blur))
                    ;; Three diameters, three distances on each side.
                    ;; Rotate within one sector over the resolve cycle.
                    (sum
                      (counted-fold (i (uint 6) total 0.0)
                        (let* ((angle (* 1.04719755 (+ rotation (float i))))
                               (dir (vec2 (cos angle) (sin angle)))
                               (shift (fract (+ (* (float i) 0.618034)
                                                (* rotation 6.0))))
                               (start (+ 0.15 (* 0.8 shift))))
                          (+ total (ao-slice dir start)))))
                    ;; The scene is hazed already, and a crease shades no mist
                    ;; in front of it. Luminous mist outshines a surface in
                    ;; the woods about four to one.
                    (clear (exp (* -1.0 (representation (swizzle shafts :y))
                                   depth)))
                    (seen (/ clear (+ clear (* 4.0 (- 1.0 clear)))))
                    (strength (* (representation (swizzle occlusion :y)) seen
                                 (- 1.0 (smoothstep 65.0 145.0 depth)))))
               (* (- 1.0 (* (wall-shade) strength))
                  (- 1.0 (min 0.72 (* strength (/ sum 6.0)))))))))
    ;; Carry linear depth in green for the joint bilateral upsample.
    (set-output color (vec4 ao depth 0.0 1.0))))

(define-shader-program gtao
  :vertex present-vertex
  :fragment gtao-fragment)

;;; Depth-aware 3x3 joint-bilateral blur and upsample of half-resolution
;;; occlusion directly into the full-resolution scene colour (premultiplied
;;; darkening).  Merging the bilateral filter into the apply pass avoids two
;;; extra half-res render passes and full-pipeline barriers.
(define-shader gtao-apply-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((post :uniform-block :binding 0 :members #.*post*)
                 (occluded :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (nearest-clamp :sampler :binding 2)))
  (let* ((z (swizzle (sample-level scene-depth nearest-clamp
                                   (* (swizzle pixel :xy)
                                      (swizzle scene-extent :zw))
                                   0.0)
                     :x))
         (ao
           (only-where (> z 0.000001) 1.0
             (let* ((near (swizzle occlusion :z))
                    (far (swizzle occlusion :w))
                    (centre (representation (view-depth z near far)))
                    (inv-c (/ 1.0 (max centre 0.001)))
                    (inv-half (swizzle blur :xy))
                    (half-max (- (swizzle blur :zw) (vec2 0.5 0.5)))
                    ;; Each half-res texel (hx, hy) sits at full-res pixel
                    ;; (2*hx, 2*hy), so full-res pixel (fx, fy) maps to
                    ;; (fx / 2, fy / 2) in half-res index space.
                    (pos (* (- (swizzle pixel :xy) (vec2 0.5 0.5)) 0.5))
                    (cell (floor (+ pos (vec2 0.5 0.5))))
                    (off (- pos cell))
                    ;; A subpixel strand may have no neighbour at its
                    ;; depth. Leave it lit instead of borrowing the
                    ;; background shadow, or vice versa.
                    (acc
                      (counted-fold (k (uint 9) state (vec2 0.0 0.0))
                        (let* ((dx (- (float (mod k (uint 3))) 1.0))
                               (dy (- (float (/ k (uint 3))) 1.0))
                               (at (* (clamp (+ cell (vec2 (+ dx 0.5)
                                                           (+ dy 0.5)))
                                             (vec2 0.5 0.5) half-max)
                                      inv-half))
                               (tap (swizzle (sample-level occluded
                                                           nearest-clamp at 0.0)
                                             :xy))
                               (delta (- (vec2 dx dy) off))
                               (r2 (dot delta delta))
                               (spatial (/ 1.0 (+ 1.0 (* 1.6 r2))))
                               (rel (* (abs (- (swizzle tap :y) centre)) inv-c))
                               (same (- 1.0 (smoothstep 0.004 0.035 rel)))
                               (w (* spatial same)))
                          (+ state (* w (vec2 (- 1.0 (swizzle tap :x))
                                              1.0)))))))
               (- 1.0 (/ (swizzle acc :x) (max 0.15 (swizzle acc :y))))))))
    (set-output color (vec4 0.0 0.0 0.0 (- 1.0 ao)))))

(define-shader-program gtao-apply
  :vertex present-vertex
  :fragment gtao-apply-fragment)

;;; Clip the eye ray to a plane through the lens, keeping its positive side.
(define-shader-function beam-clip (span origin ray plane)
  (let* ((rate (dot ray plane))
         (cut (/ (* -1.0 (dot origin plane))
                 (if (>= rate 0.0) (max rate 0.00001) (min rate -0.00001)))))
    (if (>= rate 0.0) (vec2 (max cut (swizzle span :x)) (swizzle span :y))
        (vec2 (swizzle span :x) (min cut (swizzle span :y))))))

;;; Sample only the lit interval, even for a narrow beam crossing the road
;;; fifty metres away. The scene depth stops the integral at the first leaf.
(define-shader-function beam-air (origin ray limit axis reach noise)
  (let* ((f (swizzle axis :xyz))
         (side (cross3 f (vec3 0.0 1.0 0.0)))
         (up (cross3 side f))
         (wide (* f 0.63)) (tall (* f 0.37))
         (a (beam-clip (vec2 0.0 (min limit (+ reach (sqrt (dot origin origin)))))
                       origin ray (+ wide side)))
         (b (beam-clip a origin ray (- wide side)))
         (c (beam-clip b origin ray (+ tall up)))
         (d (beam-clip c origin ray (- tall up)))
         (start (swizzle d :x))
         (stride (/ (- (swizzle d :y) start) 8.0))
         (toward (max 0.0 (* -1.0 (dot f ray)))))
    (only-where (> stride 0.0) 0.0
      (* stride (+ 0.55 (* 2.4 (expt toward 6.0)))
         (counted-fold (j (uint 8) sum 0.0)
           (let* ((t-ray (+ start (* stride (+ (float j) noise))))
                  (delta (+ origin (* ray t-ray)))
                  (d2 (dot delta delta))
                  (fade (max 0.0 (- 1.0 (/ d2 (* reach reach))))))
             (+ sum (/ (* fade fade (beam-profile delta axis))
                       (+ 1.0 (* 0.03 d2) (* 0.012 t-ray))))))))))

;;; Integrate a soft sphere around a flame without marching. Along a ray
;;; the density is separable: a Gaussian across it and a smooth CDF along
;;; it. Stop at the first surface, including when the eye is inside.
(define-shader-function fire-air (origin ray limit reach)
  (let* ((t0 (* -1.0 (dot origin ray)))
         (off (+ origin (* ray t0)))
         (radius (min 0.78 (* 0.15 reach)))
         (span (* 1.8 radius)))
    (* radius (exp (/ (* -1.4 (dot off off)) (* radius radius)))
       (- (smoothstep (- t0 span) (+ t0 span) limit)
          (smoothstep (- t0 span) (+ t0 span) 0.0)))))

;;; Sun shafts: march each view ray through the sun's shadow map and gather
;;; forward-scattered sunlight over its lit spans, stopping at the first
;;; surface; a Henyey-Greenstein lobe keeps the beams about the sun.  A
;;; step's clip position and its places in the sun's maps lie along lines
;;; from the eye, so the matrices are applied once a pixel, not once a step,
;;; and the light's extinction is a product carried along the march.  Runs at
;;; half scene resolution and carries linear depth in alpha for a bilateral
;;; upsample into the scene colour.
(define-shader shafts-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (post :uniform-block :binding 1 :members #.*post*)
                 (scene-depth :depth-texture-2d :binding 0)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (shadow-map :depth-texture-2d :binding 8)
                 (nearest-clamp :sampler :binding 2)
                 (shadow-compare :sampler :binding 3)))
  (let* ((sample-uv (* (+ (* (floor (swizzle pixel :xy)) 2.0) (vec2 0.5 0.5))
                       (swizzle blur :xy)))
         (ray (view-ray sample-uv (swizzle ray-forward :xyz)
                        (swizzle ray-right :xyz) (swizzle ray-up :xyz)))
         (camera (swizzle eye :xyz))
         (uv-max (- (vec2 1.0 1.0) (* (swizzle blur :xy) 0.5)))
         (surface (swizzle (sample scene-depth nearest-clamp
                                   (* (clamp sample-uv (vec2 0.0 0.0) uv-max)
                                      (swizzle scene-extent :xy)))
                           :x))
         (depth (representation
                 (view-depth surface (swizzle occlusion :z)
                             (swizzle occlusion :w))))
         (jitter (temporal-ign (floor (swizzle pixel :xy)) temporal))
         (limit (/ depth (max 0.01 (dot ray (swizzle ray-forward :xyz)))))
         (side (swizzle light-grid :x))
         (cam-rel (- camera (swizzle camera-position :xyz)))
         (beams
           (counted-fold (k (uint (swizzle light-grid :z)) fog (vec3 0.0 0.0 0.0))
             (let* ((base (+ (uint (* side side)) (* k (uint 3))))
                    (source (buffer-element light-data base))
                    (axis (buffer-element light-data (+ base (uint 1))))
                    (rgb (buffer-element light-data (+ base (uint 2))))
                    (origin (- cam-rel (swizzle source :xyz)))
                    (reach (swizzle source :w))
                    (fire (< (swizzle axis :w) 0.0)))
               (+ fog (* (swizzle rgb :xyz)
                         (+ (only-where fire 0.0 (fire-air origin ray limit reach))
                            (only-where (> (swizzle axis :w) 0.0) 0.0
                              (beam-air origin ray limit axis reach jitter))))))))
         (steps (swizzle (representation shafts) :z))
         ;; Spend every step before the surface. With a fixed stride two
         ;; neighbours could stop a whole step apart, hatching the road.
         (dt (/ (min (swizzle shafts :x)
                     (assume-quantity (max limit 0.05) :unit :metre
                                      :quantity :distance))
                (assume-quantity steps :unit :one)))
         (sigma (swizzle shafts :y))
         (sea (swizzle relief :x))
         (land-relief (max (swizzle relief :y) 1.0))
         (weather-mist (swizzle relief :w))
         (y0 (+ sea (* 0.03 land-relief)))
         (scale-h (clamp (* land-relief 0.145) 38.0 95.0))
         (clip-eye (* view-proj (vec4 cam-rel 1.0)))
         (clip-ray (* view-proj (vec4 ray 0.0)))
         (near-eye (sun-map-coordinate sun-view cam-rel))
         (near-ray (sun-map-direction sun-view ray))
         (far-eye (sun-map-coordinate sun-view-far cam-rel))
         (far-ray (sun-map-direction sun-view-far ray))
         ;; A stem's shadow has soft sides by the time it has crossed a
         ;; glade. Spread the steps level across the sunlight, or a camera
         ;; passing through one sees a hard dark plank flash by.
         (toward (swizzle sun-direction :xyz))
         (across (normalize (vec3 (swizzle toward :z) 0.0001
                                  (* -1.0 (swizzle toward :x)))))
         (near-across (sun-map-direction sun-view across))
         (far-across (sun-map-direction sun-view-far across))
         ;; The light gathered, whether the march has ended, how much of
         ;; the light at this step reaches the eye, and the optical depth
         ;; of the mist lying in shadow. HAZED lights the mist by the whole
         ;; sky, as over an open field. Take that veil back under trees.
         (march
           (counted-fold (i (uint (if (> (swizzle shaft-color :w) 0.0) steps 0.0)) state
                          (vec4 0.0 0.0
                                (representation
                                 (exp (* -1.0 sigma
                                         (assume-quantity jitter :unit :one)
                                         dt)))
                                0.0)
                          :until (> (swizzle state :y) 0.5))
             (let* ((distance (* (+ (float i) jitter) (representation dt)))
                    (c (+ clip-eye (* clip-ray distance)))
                    (beyond (or (<= (swizzle c :w) 0.0)
                                (< (/ (swizzle c :z) (swizzle c :w)) surface)))
                    (sample-pos (+ camera (* ray distance)))
                    (h-norm (max (/ (- (swizzle sample-pos :y) y0) scale-h) 0.0))
                    ;; Valley and river-basin mist amplifies crepuscular
                    ;; sunbeams inside low wooded hollows even on fair
                    ;; afternoons while leaving alpine peaks crystal-clear.
                    (basin-mist (* (+ 0.42 (* weather-mist 2.2))
                                   (exp (* -1.0 (min h-norm 18.0)))))
                    (mist-density (+ 1.0 basin-mist))
                    (step-sigma (* sigma
                                   (assume-quantity mist-density :unit :one)))
                    (fading (representation (exp (* -1.0 step-sigma dt))))
                    (aside (* 1.1 (- (fract (+ (* 7.0 jitter)
                                               (* 0.618034 (float i))))
                                     0.5)))
                    (direct (sun-lit-once-at shadow-map shadow-compare
                                             (+ near-eye (* near-ray distance)
                                                (* near-across aside))
                                             (+ far-eye (* far-ray distance)
                                                (* far-across aside))
                                             sample-pos 1.86))
                    ;; Lit haze all round it lights the shaded haze a little.
                    (lit (mix 0.07 1.0 direct)))
               (if beyond (vec4 (swizzle state :x) 1.0 (swizzle state :zw))
                   (vec4 (+ (swizzle state :x)
                            (* lit mist-density (swizzle state :z)))
                         0.0 (* (swizzle state :z) fading)
                         (+ (swizzle state :w)
                            (* (- 1.0 lit) (representation dt)
                               (exp (* -1.0 (min h-norm 18.0))))))))))
         ;; Well under the 0.0095 per metre of VALLEY-MIST, so the colour
         ;; left behind stays positive.
         ;; Open sky keeps its mist only near the horizon (MIST-SKY-BLEND).
         (veil (* 0.72 (smoothstep 0.02 0.17 (swizzle sun-direction :y))
                  (if (> surface 0.0) 1.0
                      (- 1.0 (smoothstep 0.02 0.20 (abs (swizzle ray :y)))))
                  (- 1.0 (exp (* -0.0056 weather-mist (swizzle march :w))))))
         (scatter (representation
                   (* (assume-quantity (swizzle march :x) :unit :one)
                      sigma dt)))
         (sun-dir (normalize (swizzle sun-direction :xyz)))
         (mu (dot ray sun-dir))
         (g1 0.64)
         (g2 0.22)
         (p1 (/ (- 1.0 (* g1 g1))
                (* 12.5663706 (expt (- (+ 1.0 (* g1 g1)) (* 2.0 g1 mu)) 1.5))))
         (p2 (/ (- 1.0 (* g2 g2))
                (* 12.5663706 (expt (- (+ 1.0 (* g2 g2)) (* 2.0 g2 mu)) 1.5))))
         (phase (+ (* 0.70 p1) (* 0.30 p2)))
         (golden (- 1.0 (smoothstep 0.08 0.42 (swizzle sun-dir :y))))
         ;; Mist is white: only around the sun does it take the sun's own
         ;; colour. Further off the light in it is mostly the wood's.
         (about-sun (mix 0.06 1.0 (smoothstep 0.80 0.985 mu)))
         ;; The strongest amber is in the forward-scattering cone.
         (afternoon (* (smoothstep 0.73 0.99 mu)
                       (- 1.0 (smoothstep 0.32 0.72 (swizzle sun-dir :y)))
                       (smoothstep 0.02 0.17 (swizzle sun-dir :y))))
         (shaft-tint (* (mix (vec3 1.0 0.99 0.96) (vec3 1.24 0.88 0.58)
                             (max (* golden about-sun) (* 0.88 afternoon)))
                        (+ 1.0 (* 0.48 golden) (* 0.28 afternoon)))))
    (set-output color (vec4 (+ (* (mix (swizzle shaft-color :xyz)
                                       (* (vec3 0.97 1.0 0.99)
                                          (dot (swizzle shaft-color :xyz)
                                               (vec3 0.2126 0.7152 0.0722)))
                                       (* 0.85 weather-mist
                                          (- 1.0 about-sun)))
                                  shaft-tint
                                  ;; Droplets scatter far more than haze.
                                  (mix (vec3 1.0 1.0 1.0)
                                       (mix (vec3 2.3 2.36 2.26)
                                            (vec3 3.0 2.48 1.75) about-sun)
                                       weather-mist)
                                  (* phase scatter))
                               ;; Shade takes the sun's glow out of the haze.
                               ;; What light is left came through leaves and
                               ;; keeps a little of their green.
                               (* -1.0 veil
                                  (mix (warmed-fog (swizzle fog-color :xyz)
                                                   ray (swizzle sky-sun :xyz))
                                       (mist-inscatter (swizzle fog-color :xyz)
                                                       ray
                                                       (swizzle sky-sun :xyz)
                                                       0.0)
                                       weather-mist)
                                  (vec3 0.94 0.895 0.925))
                               (* beams (+ 0.0025 (* 0.024 weather-mist)
                                           (* 0.006 (swizzle light-grid :w)))))
                            depth))))

(define-shader-program shafts
  :vertex present-vertex
  :fragment shafts-fragment)

;;; Depth-aware 2x2 joint-bilateral upsample of half-resolution sun shafts into
;;; the full-resolution scene colour (additive).
(define-shader shafts-apply-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((post :uniform-block :binding 0 :members #.*post*)
                 (scattered :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (nearest-clamp :sampler :binding 2)))
  (let* ((near (swizzle occlusion :z))
         (far (swizzle occlusion :w))
         (z (swizzle (sample-level scene-depth nearest-clamp
                                   (* (swizzle pixel :xy)
                                      (swizzle scene-extent :zw))
                                   0.0)
                     :x))
         (centre (representation (view-depth z near far)))
         (inv-half (swizzle blur :xy))
         (half-max (- (swizzle blur :zw) (vec2 0.5 0.5)))
         (pos (* (- (swizzle pixel :xy) (vec2 0.5 0.5)) 0.5))
         (base (floor pos))
         (f (- pos base))
         (fx (swizzle f :x))
         (fy (swizzle f :y))
         (t00 (sample-level scattered nearest-clamp
                            (* (clamp (+ base (vec2 0.5 0.5))
                                      (vec2 0.5 0.5) half-max)
                               inv-half)
                            0.0))
         (t10 (sample-level scattered nearest-clamp
                            (* (clamp (+ base (vec2 1.5 0.5))
                                      (vec2 0.5 0.5) half-max)
                               inv-half)
                            0.0))
         (t01 (sample-level scattered nearest-clamp
                            (* (clamp (+ base (vec2 0.5 1.5))
                                      (vec2 0.5 0.5) half-max)
                               inv-half)
                            0.0))
         (t11 (sample-level scattered nearest-clamp
                            (* (clamp (+ base (vec2 1.5 1.5))
                                      (vec2 0.5 0.5) half-max)
                               inv-half)
                            0.0))
         (inv-c (/ 1.0 (max centre 0.001)))
         (r00 (* (abs (- (swizzle t00 :w) centre)) inv-c))
         (r10 (* (abs (- (swizzle t10 :w) centre)) inv-c))
         (r01 (* (abs (- (swizzle t01 :w) centre)) inv-c))
         (r11 (* (abs (- (swizzle t11 :w) centre)) inv-c))
         (w00 (* (- 1.0 fx) (- 1.0 fy) (clamp (- 1.0 (* 8.0 r00)) 0.0 1.0)))
         (w10 (* fx (- 1.0 fy) (clamp (- 1.0 (* 8.0 r10)) 0.0 1.0)))
         (w01 (* (- 1.0 fx) fy (clamp (- 1.0 (* 8.0 r01)) 0.0 1.0)))
         (w11 (* fx fy (clamp (- 1.0 (* 8.0 r11)) 0.0 1.0)))
         (wsum (+ (+ w00 w10) (+ w01 w11)))
         (vsum (+ (+ (* w00 (swizzle t00 :xyz)) (* w10 (swizzle t10 :xyz)))
                  (+ (* w01 (swizzle t01 :xyz)) (* w11 (swizzle t11 :xyz)))))
         (best-r0 (if (<= r00 r10) r00 r10))
         (best-v0 (if (<= r00 r10) (swizzle t00 :xyz) (swizzle t10 :xyz)))
         (best-r1 (if (<= r01 r11) r01 r11))
         (best-v1 (if (<= r01 r11) (swizzle t01 :xyz) (swizzle t11 :xyz)))
         (fallback (if (<= best-r0 best-r1) best-v0 best-v1))
         (light (if (> wsum 0.001) (/ vsum wsum) fallback)))
    (set-output color (vec4 light 1.0))))

(define-shader-program shafts-apply
  :vertex present-vertex
  :fragment shafts-apply-fragment)

;;; -- puddles ----------------------------------------------------------------
;;;
;;; Standing water mirrors what is on screen, as the lakes do. The ground
;;; marks its water in the scene's alpha. March the mirrored ray across the
;;; depth in strides that grow, and halve the last one onto what it met. A
;;; ray that meets nothing sees the picture where its bearing points, and one
;;; that leaves the picture what stands at the edge there: in the woods, more
;;; crowns. The result carries Fresnel's share, ready to lay over the scene.
(define-shader puddle-mirror-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (post :uniform-block :binding 1 :members #.*post*)
                 (scene :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (linear-clamp :sampler :binding 0)
                 (nearest-clamp :sampler :binding 2)))
  (let* ((at (swizzle pixel :xy))
         (texel (uvec2 at))
         (surface (swizzle (texel-load scene-depth texel) :x))
         (ray (view-ray (* at (swizzle blur :xy)) (swizzle ray-forward :xyz)
                        (swizzle ray-right :xyz) (swizzle ray-up :xyz)))
         (depth (representation
                 (view-depth surface (swizzle occlusion :z)
                             (swizzle occlusion :w))))
         (away (/ depth (max 0.01 (dot ray (swizzle ray-forward :xyz)))))
         (share (clamp (- (swizzle (texel-load scene texel) :w) 1.0) 0.0 1.0)))
    (set-output color
      (only-where (and (> surface 0.0) (> share 0.004)) (vec4 0.0 0.0 0.0 0.0)
        (let* ((place (+ (swizzle eye :xz) (* (swizzle ray :xz) away)))
               ;; Rain keeps the water trembling.
               (drift (* 3.0 (swizzle camera-position :w)))
               (tremble (* 0.09 (swizzle shaft-color :w)
                           (- 1.0 (smoothstep 8.0 30.0 away))))
               (n (normalize
                   (vec3 (* tremble
                            (- (mist-noise2 (+ (* 11.0 place)
                                               (vec2 drift 0.0)))
                               0.5))
                         1.0
                         (* tremble
                            (- (mist-noise2 (+ (* 11.0 place)
                                               (vec2 31.0 drift)))
                               0.5)))))
               (bounced (- ray (* 2.0 (dot ray n) n)))
               (dir (normalize (vec3 (swizzle bounced :x)
                                     (max 0.004 (swizzle bounced :y))
                                     (swizzle bounced :z))))
               (start (+ (- (swizzle eye :xyz) (swizzle camera-position :xyz))
                         (* ray away)))
               (clip-start (* view-proj (vec4 start 1.0)))
               (clip-dir (* view-proj (vec4 dir 0.0)))
               (uv-max (- (vec2 1.0 1.0) (* (swizzle blur :xy) 0.5)))
               ;; The strides are fixed: leaves that only some of a jittered
               ;; pixel's rays met would speckle the still water.
               ;; Clear the texels around the puddle itself, which cover
               ;; more ground the further off it is.
               (first (max 0.22 (* 0.03 away)))
               ;; The last clear place, the first behind the scene, and
               ;; whether the walk goes on, met something or left the screen.
               (march
                 (counted-fold (i (uint 38) state (vec3 0.0 0.0 0.0)
                                :until (> (swizzle state :z) 0.5))
                   (let* ((reach (* first (expt 1.23 (float i))))
                          (c (+ clip-start (* clip-dir reach)))
                          (w (max (swizzle c :w) 0.0001))
                          (seen-at (scene-uv c (swizzle temporal :zw)))
                          (out (or (<= (swizzle c :w) 0.0)
                                   (> (max (abs (- (swizzle seen-at :x) 0.5))
                                           (abs (- (swizzle seen-at :y) 0.5)))
                                      0.5)))
                          (ray-z (/ (swizzle c :z) w))
                          (scene-z (swizzle
                                    (sample-level scene-depth nearest-clamp
                                                  (* (clamp seen-at
                                                            (vec2 0.0 0.0)
                                                            uv-max)
                                                     (swizzle scene-extent :xy))
                                                  0.0)
                                    :x))
                          (gap (* w (- 1.0 (/ ray-z (max scene-z 1e-7)))))
                          (hit (and (> scene-z ray-z)
                                    (< gap (max (* 0.42 reach) 0.35)))))
                     (if out (vec3 (swizzle state :x) reach 2.0)
                         (if hit (vec3 (swizzle state :x) reach 1.0)
                             (vec3 reach reach 0.0))))))
               (met (and (> (swizzle march :z) 0.5) (< (swizzle march :z) 1.5)))
               (span
                 (counted-fold (j (if met (uint 5) (uint 0)) span
                                (swizzle march :xy))
                   (let* ((middle (* 0.5 (+ (swizzle span :x)
                                            (swizzle span :y))))
                          (c (+ clip-start (* clip-dir middle)))
                          (seen-at (scene-uv c (swizzle temporal :zw)))
                          (scene-z (swizzle
                                    (sample-level scene-depth nearest-clamp
                                                  (* (clamp seen-at
                                                            (vec2 0.0 0.0)
                                                            uv-max)
                                                     (swizzle scene-extent :xy))
                                                  0.0)
                                    :x)))
                     (if (> scene-z (/ (swizzle c :z)
                                       (max (swizzle c :w) 0.0001)))
                         (vec2 (swizzle span :x) middle)
                         (vec2 middle (swizzle span :y))))))
               (end (+ clip-start (* clip-dir (swizzle span :y))))
               (end-uv (clamp (scene-uv end (swizzle temporal :zw))
                              (vec2 0.0 0.0) uv-max))
               ;; A ray that has hardly risen has only grazed the road it
               ;; left, so it goes on like one that met nothing: to what
               ;; stands endlessly far along its bearing.
               (grazed (if met (- 1.0 (smoothstep
                                       0.10 0.30
                                       (* (swizzle dir :y) (swizzle span :y))))
                           1.0))
               (far-uv (scene-uv clip-dir (swizzle temporal :zw)))
               ;; Past the top edge the picture folds back on itself, so
               ;; the crowns go on instead of smearing into stripes. It
               ;; folds again above the horizon: looking down at a pool,
               ;; most of the picture is ground, which no water mirrors.
               (level (* view-proj
                         (vec4 (normalize (vec3 (swizzle dir :x) 0.0
                                                (swizzle dir :z)))
                               0.0)))
               (skyline (only-where (<= (swizzle level :w) 0.001) 0.0
                          (* 0.94 (swizzle (scene-uv level
                                                     (swizzle temporal :zw))
                                           :y))))
               (fold (clamp skyline 0.03 0.5))
               (past (/ (abs (swizzle far-uv :y)) fold))
               (past (- past (* 2.0 (floor (* 0.5 past)))))
               (sky-row (if (< (swizzle far-uv :y) 0.0)
                            (* fold (- 1.0 (abs (- 1.0 past))))
                            (min (swizzle far-uv :y) 0.5)))
               (far-uv (clamp (vec2 (- 1.0 (abs (- 1.0 (abs (swizzle far-uv
                                                                     :x)))))
                                    sky-row)
                              (vec2 0.0 0.0) uv-max))
               ;; With no sky in the picture there is only its light.
               (open-sky (smoothstep 0.02 0.10 skyline))
               (near-seen (swizzle (sample-level scene linear-clamp
                                                 (* end-uv
                                                    (swizzle scene-extent :xy))
                                                 0.0)
                                   :xyz))
               (far-seen (swizzle (sample-level scene linear-clamp
                                                (* far-uv
                                                   (swizzle scene-extent :xy))
                                                0.0)
                                  :xyz))
               (haze (warmed-fog (swizzle fog-color :xyz) dir
                                 (swizzle sky-sun :xyz)))
               (facing (clamp (* -1.0 (dot ray n)) 0.0 1.0))
               (weight (* share (+ 0.02 (* 0.98 (expt (- 1.0 facing) 5.0))))))
          ;; A spark behind a leaf would flash from frame to frame.
          (vec4 (* weight
                   (min (mix near-seen
                             (mix haze far-seen
                                  (* open-sky (step 0.0 (swizzle clip-dir :w))))
                             grazed)
                        (vec3 6.0 6.0 6.0)))
                weight))))))

(define-shader-program puddle-mirror
  :vertex present-vertex
  :fragment puddle-mirror-fragment)

(define-shader puddle-apply-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((mirrored :texture-2d :binding 0)))
  (let* ((texel (uvec2 (swizzle pixel :xy)))
         (held (texel-load mirrored texel))
         ;; Needles and leaves mirrored a pixel at a time would speckle:
         ;; soften the picture, but never the water's edge.
         (around
           (counted-fold (i (uint 9) sum (vec4 0.0 0.0 0.0 0.0))
             (let* ((n (float i))
                    (row (floor (/ (+ n 0.5) 3.0))))
               (+ sum
                  (texel-load mirrored
                              (uvec2 (max (vec2 0.0 0.0)
                                          (+ (floor (swizzle pixel :xy))
                                             (vec2 (- n (* 3.0 row) 1.0)
                                                   (- row 1.0)))))))))))
    (when (<= (swizzle held :w) 0.0) (discard))
    (set-output color
      (vec4 (* (swizzle around :xyz)
               (/ (swizzle held :w) (max (swizzle around :w) 1e-5)))
            (swizzle held :w)))))

(define-shader-program puddle-apply
  :vertex present-vertex
  :fragment puddle-apply-fragment)

;;; -- motion blur -------------------------------------------------------------
;;;
;;; The resolved image smeared along the scene's own motion, so the world
;;; streaks past what the camera follows.  Each pixel averages taps spread
;;; over the streak of the scene texel it falls in -- its motion scaled to a
;;; share of the frame and capped -- taking as many as the streak is long,
;;; none where it barely moves, which leaves the followed machine and its
;;; rider sharp.  A tap on something nearer than the pixel counts only if
;;; its own streak reaches back over the pixel, so a sharp foreground is not
;;; dragged out over the background moving behind it, while the ground,
;;; whose nearer parts move faster, still blurs evenly.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *smear*
    '((streak :vec4                ; share of a frame's motion, longest
       :components ((:x :quantity :proportion :unit :one)
                    (:y :quantity :raster-length :unit :pixel)
                    (:w :quantity :raster-length :unit :pixel)))))) ; z = most taps

(define-shader motion-blur-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (smear :uniform-block :binding 1 :members #.*smear*)
                 (image :texture-2d :binding 0)
                 (scene-motion :texture-2d :binding 1)
                 (scene-depth :depth-texture-2d :binding 2)
                 (linear-clamp :sampler :binding 0)))
  (let* ((scene-size (swizzle temporal :xy))
         (output-size (swizzle temporal-blend :zw))
         (share (representation (swizzle streak :x)))
         (longest-px (swizzle streak :y))
         (longest (representation longest-px))
         ;; The jittered scene drew what lies at uv this far over.
         (jittered (* (swizzle temporal :zw) (vec2 0.5 -0.5)))
         (centre (scene-texel (floor (* (+ uv jittered) scene-size)) 0.0 0.0
                              scene-size))
         (depth (max (swizzle (texel-load scene-depth centre) :x) 1e-7))
         (motion (* (swizzle (texel-load scene-motion centre) :xy)
                    (* output-size share)))
         (extent-px (assume-quantity (sqrt (dot motion motion))
                                     :quantity :raster-length :unit :pixel))
         (reach-px (min extent-px longest-px))
         (reach (representation reach-px))
         (span (* motion (/ reach (max (representation extent-px) 0.0001))))
         (taps (uint (clamp (floor (representation
                                    (interpret (/ reach-px (swizzle streak :w))
                                               :unit :one)))
                            0.0 (swizzle (representation streak) :z))))
         (offset (interleaved-noise (swizzle pixel :xy)))
         (here (swizzle (sample-level image linear-clamp uv 0.0) :rgb))
         (gathered
           (counted-fold (i taps sum (vec4 here 1.0))
             (let* ((along (- (/ (+ (float i) offset) (float taps)) 0.5))
                    (at (+ uv (/ (* span along) output-size)))
                    (texel (scene-texel (floor (* (+ at jittered) scene-size))
                                        0.0 0.0 scene-size))
                    (tap-motion (* (swizzle (texel-load scene-motion texel)
                                            :xy)
                                   (* output-size share)))
                    (tap-reach (min (sqrt (dot tap-motion tap-motion))
                                    longest))
                    (nearer (smoothstep 1.02 1.1
                                        (/ (swizzle (texel-load scene-depth
                                                                texel)
                                                    :x)
                                           depth)))
                    (covers (clamp (+ (- (* 0.5 tap-reach)
                                         (* (abs along) reach))
                                      1.0)
                                   0.0 1.0))
                    (weight (mix 1.0 covers nearer)))
               (+ sum (vec4 (* (swizzle (sample-level image linear-clamp at
                                                      0.0)
                                        :rgb)
                               weight)
                            weight))))))
    (set-output color (vec4 (/ (swizzle gathered :xyz) (swizzle gathered :w))
                            1.0))))

(define-shader-program motion-blur
  :vertex present-vertex
  :fragment motion-blur-fragment)

;;; -- cinematic depth of field -----------------------------------------------
;;;
;;; A four or eight tap Vogel spiral gathers the resolved HDR image.
;;; A sharp deadband around the focus plane keeps the player and path
;;; crisp, while far background foliage and close foreground edges soften with
;;; highlight-preserving discs and depth-tested anti-bleed weighting so sharp
;;; silhouettes never pick up halos from blurred backgrounds.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *dof*
    '((lens :vec4                  ; focus m, max blur px, near m, far m
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :blur-radius :unit :pixel)
                    (:z :quantity :distance :unit :metre)
                    (:w :quantity :distance :unit :metre)))
      (curve :vec4                 ; near strength, far strength, inv w, inv h
       :components ((:x :quantity :proportion :unit :one)
                    (:y :quantity :proportion :unit :one))))))

(define-shader-function dof-radius-near (depth focus max-r near-s)
  (let* ((near-edge (* focus 0.68))
         (floor-d (quantity 0.45 :quantity :distance :unit :metre))
         (delta (clamp (/ (- near-edge depth) (max depth floor-d))
                       (quantity 0.0 :unit :one)
                       (quantity 1.0 :unit :one))))
    (interpret (* max-r near-s delta) :quantity :blur-radius :unit :pixel)))

(define-shader-function dof-radius-far (depth focus max-r far-s)
  (let* ((far-edge (* focus 1.85))
         (delta (clamp (/ (- depth far-edge) (+ depth (* focus 2.6)))
                       (quantity 0.0 :unit :one)
                       (quantity 1.0 :unit :one))))
    (interpret (* max-r far-s delta) :quantity :blur-radius :unit :pixel)))

;;; A disc may extend beyond the drawable. The colour sampler clamps to
;;; its edges. For depth, clamp once to the active scene rectangle. With
;;; less than half a texel of jitter this selects the same edge texel as
;;; clamping the UV first. The unsigned conversion floors after clamping.
(define-shader-function lens-texel (uv jittered size)
  (scene-texel (* (+ uv jittered) size) 0.0 0.0 size))

;;; Expand a four-tap group at a time. Both radii of a Vogel sample are
;;; known at shader construction. The outer group only runs for eight taps.
(define-shader-abstraction dof-tap (i)
  (let ((angle (* 2.3999632 i))
        (small (sqrt (/ (+ i 0.5) 4)))
        (large (sqrt (/ (+ i 0.5) 8))))
    `(let* ((rad-n ,(if (< i 4) `(if (= samples (uint 4)) ,small ,large)
                        large))
            (rad-px (interpret (* (assume-quantity rad-n :unit :one) probe-r)
                               :quantity :blur-radius :unit :pixel))
            (ray (+ (* spin ,(cos angle)) (* across ,(sin angle))))
            (tap-uv (+ uv (* ray (* (representation rad-px) inv-size))))
            (tap-tex (lens-texel tap-uv jittered scene-size))
            (tap-z (swizzle (texel-load scene-depth tap-tex) :x))
            (tap-rgb (swizzle (sample-level image linear-clamp tap-uv 0.0) :rgb))
            (tap-d (if (> tap-z 1e-6) (view-depth tap-z near-p far-p) far-p))
            (t-near (dof-radius-near tap-d focus max-r near-s))
            (t-far (dof-radius-far tap-d focus max-r far-s))
            ;; Smoothstep is monotone. Move the min and max outside it
            ;; so both tests share one evaluation per tap.
            (far-blur (smoothstep far-lo-px far-hi-px t-far))
            ;; Let a defocused foreground feather onto the background.
            ;; Keep sharp edges separate.
            (near-hit
              (representation
               (* (assume-quantity (step (representation rad-px)
                                         (representation (+ t-near pad-px)))
                                   :unit :one)
                  (smoothstep pad-px soft-hi-px t-near)
                  (assume-quantity (step (representation tap-d)
                                         (representation (- centre-d near-gap)))
                                   :unit :one))))
            (far-hit
              (representation
               (* (assume-quantity (step (representation rad-px)
                                         (representation (+ centre-r pad-px)))
                                   :unit :one)
                  (smoothstep pad-px soft-hi-px centre-r)
                  ;; Beyond the focus plane a blurred trunk can contribute to
                  ;; the forest around it, even when it is closer.
                  (max (smoothstep (- centre-d margin)
                                   (+ centre-d (* .25 margin)) tap-d)
                       (min centre-far-blur far-blur))
                  (max far-blur centre-near-blur))))
            (base-w (max (* near-hit 0.85) far-hit))
            (lum (dot tap-rgb (vec3 0.2126 0.7152 0.0722)))
            (bokeh (+ 1.0 (* 0.42 (smoothstep 0.85 2.4 lum) rad-n)))
            (w (* (if (> base-w 0.001) base-w 0.0) bokeh)))
       (vec4 (* tap-rgb w) w))))

(define-shader depth-of-field-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (dof :uniform-block :binding 1 :members #.*dof*)
                 (image :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (linear-clamp :sampler :binding 0)))
  (let* ((focus (swizzle lens :x))
         (max-r (swizzle lens :y))
         (near-p (swizzle lens :z))
         (far-p (swizzle lens :w))
         (near-s (swizzle curve :x))
         (far-s (swizzle curve :y))
         (inv-size (swizzle (representation curve) :zw))
         (scene-size (swizzle temporal :xy))
         (jittered (* (swizzle temporal :zw) (vec2 0.5 -0.5)))
         (centre-tex (lens-texel uv jittered scene-size))
         (centre-z (swizzle (texel-load scene-depth centre-tex) :x))
         (is-sky (<= centre-z 1e-6))
         (centre-d (if is-sky
                       far-p
                       (view-depth centre-z near-p far-p)))
         (c-near (dof-radius-near centre-d focus max-r near-s))
         (c-far (dof-radius-far centre-d focus max-r far-s))
         (centre-r (max c-near c-far))
         (here (swizzle (sample-level image linear-clamp uv 0.0) :rgb))
         ;; In a gap between leaves, the jittered depth alternates
         ;; between leaf and sky over already stable colour. Keep both
         ;; at the far radius. Skip open sky only where the resolved
         ;; quad is smooth too, so a twig between probes still blurs.
         (luma (dot here (vec3 0.2126 0.7152 0.0722)))
         (variation (max (abs (derivative-x luma)) (abs (derivative-y luma))))
         (open-sky (and is-sky (< variation (* 0.012 (max luma 0.015)))))
         (self-blur-r (if open-sky
                          (quantity 0.0 :quantity :blur-radius :unit :pixel)
                          centre-r))
         (cap-px (quantity 6.0 :quantity :blur-radius :unit :pixel))
         (min-px (quantity 0.35 :quantity :blur-radius :unit :pixel))
         (near-probe-r (min (interpret (* max-r near-s 0.55)
                                       :quantity :blur-radius :unit :pixel)
                            cap-px))
         ;; Test four directions for a defocused foreground or for
         ;; geometry bordering the sky before entering the gather loop.
         (probe-r (max centre-r near-probe-r))
         (edge-r
           (if (and (> max-r min-px) (<= self-blur-r min-px)
                    (> probe-r min-px))
               (let* ((step-uv (* (representation (min probe-r cap-px)) inv-size))
                      (dx (vec2 (swizzle step-uv :x) 0.0))
                      (dy (vec2 0.0 (swizzle step-uv :y)))
                      (p0 (lens-texel (+ uv dx) jittered scene-size))
                      (p1 (lens-texel (- uv dx) jittered scene-size))
                      (p2 (lens-texel (+ uv dy) jittered scene-size))
                      (p3 (lens-texel (- uv dy) jittered scene-size))
                      (z0 (swizzle (texel-load scene-depth p0) :x))
                      (z1 (swizzle (texel-load scene-depth p1) :x))
                      (z2 (swizzle (texel-load scene-depth p2) :x))
                      (z3 (swizzle (texel-load scene-depth p3) :x))
                      ;; Reversed-Z: larger z is closer to the camera.
                      (max-z (max (max z0 z1) (max z2 z3)))
                      (min-d (if (> max-z 1e-6)
                                 (view-depth max-z near-p far-p)
                                 far-p)))
                 (let* ((bleed (dof-radius-near min-d focus max-r near-s)))
                   (if (and is-sky (> max-z 1e-6))
                       (max bleed centre-r)
                       bleed)))
               self-blur-r))
         (focused
           (only-where (and (> max-r min-px)
                            (> (max self-blur-r edge-r) min-px))
             here
             (let* ((rot (* 6.2831853 (interleaved-noise (swizzle pixel :xy))))
                    (margin (max (quantity 0.45 :quantity :distance :unit :metre)
                                 (* centre-d 0.08)))
                    (pad-px (quantity 0.35 :quantity :blur-radius :unit :pixel))
                    (soft-hi-px (quantity 1.2 :quantity :blur-radius :unit :pixel))
                    (far-lo-px (quantity 0.20 :quantity :blur-radius :unit :pixel))
                    (far-hi-px (quantity 1.0 :quantity :blur-radius :unit :pixel))
                    (centre-far-blur (smoothstep far-lo-px far-hi-px c-far))
                    (centre-near-blur (smoothstep far-lo-px far-hi-px c-near))
                    (near-gap (quantity 0.12 :quantity :distance :unit :metre))
                    ;; A tiny disc is already reconstructed by the
                    ;; bilinear taps. Keep the same distribution in
                    ;; area with four strata, and the full spiral for
                    ;; larger highlights and foreground bleed.
                    (samples (if (< probe-r
                                    (quantity 1.85 :quantity :blur-radius
                                                   :unit :pixel))
                                 (uint 4) (uint 8)))
                    (spin (vec2 (cos rot) (sin rot)))
                    (across (vec2 (- 0.0 (swizzle spin :y)) (swizzle spin :x)))
                    (inner (+ (vec4 here 1.0)
                              (dof-tap 0) (dof-tap 1) (dof-tap 2) (dof-tap 3)))
                    (accum (only-where (= samples (uint 8)) inner
                             (+ inner (dof-tap 4) (dof-tap 5)
                                (dof-tap 6) (dof-tap 7)))))
               (/ (swizzle accum :xyz) (swizzle accum :w))))))
    (set-output color (vec4 focused 1.0))))

(define-shader-program depth-of-field
  :vertex present-vertex
  :fragment depth-of-field-fragment)

;;; Bring a colour too strong for the screen back inside it. The weakest
;;; channel's distance below the luminance is 0 for a grey and 1 when it
;;; reaches zero. Ordinary colours pass unchanged. Stronger ones ease
;;; towards a limit, all three channels together, so the hue holds and a
;;; shaded leaf keeps its shading. Clamping used to flatten one channel.
(define-shader-function hold-gamut (c)
  (let* ((luma (max (dot c (vec3 0.2126 0.7152 0.0722)) 1e-5))
         (least (min (swizzle c :x) (min (swizzle c :y) (swizzle c :z))))
         (reach (/ (- luma least) luma))
         (over (max (/ (- reach 0.45) 0.43) 0.0))
         (held (+ 0.45 (* 0.43 (/ over (+ 1.0 over)))))
         (share (if (> over 0.0) (/ held reach) 1.0)))
    (mix (vec3 luma luma luma) c share)))

;;; Cinematic AgX-inspired HDR filmic tonemap: insets bright primaries toward
;;; clean neutral white before an S-curve shoulder, then restores crisp cool
;;; blues, turquoises, and autumn golds without magenta highlight skew or
;;; muddy cream snow.
(define-shader-function agx-curve (x)
  (let* ((x2 (* x x))
         (x4 (* x2 x2)))
    (+ (* 15.5 (* x4 x2))
       (* -40.14 (* x4 x))
       (* 31.96 x4)
       (* -6.868 (* x2 x))
       (* 0.4298 x2)
       (* 0.1191 x)
       (vec3 -0.00232 -0.00232 -0.00232))))

(define-shader-function aces (x)
  (let* ((safe (max (* x 1.45) (vec3 1e-6 1e-6 1e-6)))
         ;; Inset matrix (Troy Sobotka AgX) pulls bright saturated HDR hues
         ;; cleanly toward pure white as intensity rises.
         (in-r (+ (* 0.84247906 (swizzle safe :x))
                  (* 0.07843360 (swizzle safe :y))
                  (* 0.07922375 (swizzle safe :z))))
         (in-g (+ (* 0.04232824 (swizzle safe :x))
                  (* 0.87846864 (swizzle safe :y))
                  (* 0.07916613 (swizzle safe :z))))
         (in-b (+ (* 0.04237565 (swizzle safe :x))
                  (* 0.07843360 (swizzle safe :y))
                  (* 0.87914297 (swizzle safe :z))))
         (inset (max (vec3 in-r in-g in-b) (vec3 1e-6 1e-6 1e-6)))
         ;; Log2 encoding spanning -11.25..+3.25 EV (14.5 stops of HDR):
         ;; keeps deep shadows crisp while sunlit snow & clouds land near
         ;; dazzling neutral white.
         (logged (clamp (/ (- (* (log inset) 1.44269504)
                              (vec3 -11.25 -11.25 -11.25))
                           14.5)
                        (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0)))
         (curved (clamp (agx-curve logged)
                        (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0)))
         ;; Outset matrix restores vivid sky cobalt, glacier teal, and gold.
         (out-r (+ (* 1.19687900 (swizzle curved :x))
                   (* -0.09802088 (swizzle curved :y))
                   (* -0.09902974 (swizzle curved :z))))
         (out-g (+ (* -0.05289685 (swizzle curved :x))
                   (* 1.15190313 (swizzle curved :y))
                   (* -0.09896118 (swizzle curved :z))))
         (out-b (+ (* -0.05297163 (swizzle curved :x))
                   (* -0.09804345 (swizzle curved :y))
                   (* 1.15107367 (swizzle curved :z))))
         (outset (clamp (hold-gamut (vec3 out-r out-g out-b))
                        (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0)))
         ;; Blender AgX Punchy Look (power 1.34 + clean chroma 1.16): turns
         ;; flat AgX base film into crisp cinematic contrast with deep shadows,
         ;; vivid sky/ice hues, and pure bright white highlights.
         (punchy (vec3 (expt (swizzle outset :x) 1.34)
                       (expt (swizzle outset :y) 1.34)
                       (expt (swizzle outset :z) 1.34)))
         (p-luma (dot punchy (vec3 0.2126 0.7152 0.0722)))
         (sat (clamp (hold-gamut
                      (mix (vec3 p-luma p-luma p-luma) punchy 1.16))
                     (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0))))
    ;; Already display-encoded from AgX Punchy, avoiding a redundant pow(2.2)
    ;; followed immediately by pow(1/2.2) on every output pixel.
    sat))

(define-shader-function gamma-encode (c)
  (vec3 (expt (swizzle c :x) 0.4545454) (expt (swizzle c :y) 0.4545454)
        (expt (swizzle c :z) 0.4545454)))

;;; Reconstruct from the actual jittered depth texel. Keep the unnormalised
;;; ray since view-depth is distance along the optical axis. The axes turn
;;; with the building, so the floor stays put during an orbit or a zoom.
(define-shader-abstraction outside-room ()
  `(let* ((size (swizzle temporal :xy))
          (shift (* (swizzle temporal :zw) (vec2 0.5 -0.5)))
          (at (clamp (floor (* (+ uv shift) size)) (vec2 0.0 0.0)
                     (- size (vec2 1.0 1.0))))
          (z (swizzle (texel-load scene-depth (uvec2 at)) :x)))
     (only-where (and (> z 1e-6) (<= z 1.0)) 1.0
       (let* ((depth (representation
                      (view-depth z (swizzle cut-planes :x)
                                    (swizzle cut-planes :y))))
              (st (- (/ (+ at (vec2 0.5 0.5)) size) shift))
              (ray (+ (swizzle view-forward :xz)
                      (* (swizzle view-right :xz)
                         (- (* 2.0 (swizzle st :x)) 1.0))
                      (* (swizzle view-up :xz)
                         (- 1.0 (* 2.0 (swizzle st :y))))))
              (p (- (* depth ray) (swizzle (representation room-centre) :xz)))
              (basis (representation room-plan))
              (edge (- (abs (room-local p (swizzle basis :xy)))
                       (swizzle basis :zw))))
         (smoothstep -0.04 0.55 (max (swizzle edge :x) (swizzle edge :y)))))))

;;; A small four-tap shoulder around the normal centre sample. Keep the
;;; interior and HUD sharp; scale the blur with the display, not the
;;; dynamic resolution of the underlying scene.
(define-shader-abstraction soften-exterior ()
  `(let* ((size (swizzle temporal-blend :zw))
          (r (clamp (* 0.00155 (swizzle size :y)) 1.0 3.5))
          (a (/ (vec2 r r) size))
          (b (* a (vec2 1.0 -1.0)))
          (neighbours (+ (sample-level image linear-clamp (+ uv a) 0.0)
                         (sample-level image linear-clamp (- uv a) 0.0)
                         (sample-level image linear-clamp (+ uv b) 0.0)
                         (sample-level image linear-clamp (- uv b) 0.0))))
     (mix sharp (* 0.25 (swizzle neighbours :rgb)) (* 0.72 outside))))

;;; Refract only the background behind hot air. Two rising ripples
;;; displace the existing colour lookup by about a pixel at arm's length.
(define-shader-abstraction heat-haze ()
  `(let* ((p (swizzle (representation heat) :xyz))
          (f (swizzle view-forward :xyz))
          (d (dot p f))
          (ray (+ f (* (swizzle view-right :xyz) (- (* 2.0 (swizzle uv :x)) 1.0))
                    (* (swizzle view-up :xyz) (- 1.0 (* 2.0 (swizzle uv :y))))))
          (q (* (- (* d ray) p) (vec3 3.4 1.9 3.4)))
          (r2 (dot q q)))
     (only-where (< r2 1.0) uv
       (let* ((size (swizzle temporal :xy))
              (at (floor (* size (+ uv (* (swizzle temporal :zw) (vec2 0.5 -0.5))))))
              (tex (uvec2 (clamp at (vec2 0.0 0.0) (- size (vec2 1.0 1.0)))))
              (z (swizzle (texel-load scene-depth tex) :x))
              (depth (representation (view-depth z (swizzle cut-planes :x)
                                                    (swizzle cut-planes :y))))
              (y (swizzle q :y)) (clock (swizzle grade :z))
              (wave (sin (+ (* 11.0 y) (* -8.0 clock)
                            (* 2.0 (sin (- (dot q (vec3 5.0 8.0 4.0)) (* 13.0 clock)))))))
              (amount (* (swizzle (representation heat) :w) (- 1.0 r2)
                         (smoothstep d (+ d 0.3) depth)
                         (- 1.0 (smoothstep 2.0 9.0 d)))))
         (+ uv (vec2 (* 0.0011 wave amount) 0.0))))))

;;; Recover the local contrast lost across a large reconstruction step.
;;; This belongs in presentation, after temporal accumulation so neither
;;; the sharpening nor its noise feeds back into the next frame. Bound
;;; the correction in scene light, especially across a bright skyline.
(define-shader-abstraction restore-detail (centre uv)
  `(let* ((pixel (/ (vec2 1.4 1.4) (swizzle temporal-blend :zw)))
          (x (vec2 (swizzle pixel :x) 0.0))
          (y (vec2 0.0 (swizzle pixel :y)))
          (a (swizzle (sample-level image linear-clamp (+ ,uv x) 0.0) :rgb))
          (b (swizzle (sample-level image linear-clamp (- ,uv x) 0.0) :rgb))
          (c (swizzle (sample-level image linear-clamp (+ ,uv y) 0.0) :rgb))
          (d (swizzle (sample-level image linear-clamp (- ,uv y) 0.0) :rgb))
          (detail (- ,centre (* 0.25 (+ a b c d))))
          (limit (* 0.30 (max ,centre (vec3 0.0 0.0 0.0)))))
     (+ ,centre (* 1.20 strength (clamp detail (* -1.0 limit) limit)))))

;;; Present: snow-aware adapted HDR exposure, soft HDR bloom, AgX filmic
;;; tonemapping, crisp Nordic cool-shadow / clean-white-highlight punch,
;;; vibrance, subtle animated grain, and light vignette.
(define-shader present-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((present :uniform-block :binding 0 :members #.*present*)
                 (exposure :storage-buffer :binding 1 :element :float)
                 (frame :uniform-block :binding 2 :members #.*frame*)
                 (image :texture-2d :binding 0)
                 (bloom :texture-2d :binding 1)
                 (scene-depth :depth-texture-2d :binding 2)
                 (linear-clamp :sampler :binding 0)))
  (let* ((adapted (* (buffer-element exposure (uint 0)) (swizzle grade :x)))
         (bent (only-where (> (swizzle (representation heat) :w) 0.0) uv (heat-haze)))
         (base-colour (swizzle (sample image linear-clamp bent) :rgb))
         (strength (swizzle (representation cut-planes) :w))
         (sharp (only-where (> strength 0.0) base-colour
                  (restore-detail base-colour bent)))
         (amount (swizzle view-up :w))
         (outside (only-where (> amount 0.0) 0.0 (* amount (outside-room))))
         (lit (only-where (> outside 0.0) sharp (soften-exterior)))
         ;; A crisp solar halo when looking directly toward the sun.
         (from-sun (* (- uv (swizzle sun-glare :xy))
                      (vec2 (swizzle sun-glare :w) 1.0)))
         (disc (buffer-element exposure (uint 1)))
         (veil (* (vec3 1.0 0.872 0.65)
                  (* (exp (* -5.7 (sqrt (dot from-sun from-sun)))) 0.232
                     (swizzle sun-glare :z) disc)))
         (exposed (+ (* lit adapted) (* veil adapted)))
         ;; The bright pass saw the exposed scene, so HDR bloom adds cleanly
         ;; in the same linear units before AgX tonemapping.
         (glowing (if (> (swizzle grade :w) 0.0)
                      (+ exposed (* (swizzle (sample bloom linear-clamp uv)
                                             :rgb)
                                    (* 0.52 (swizzle grade :w))))
                      exposed))
         (display (aces glowing))
         ;; Clean Nordic cool shadow depth without warming bright snow highlights.
         (grade-luma (dot display (vec3 0.2126 0.7152 0.0722)))
         (toned (clamp (+ display
                          (* (vec3 -0.010 0.002 0.018)
                             (- 1.0 (smoothstep 0.06 0.42 grade-luma))))
                       (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0)))
         (luma (dot toned (vec3 0.2126 0.7152 0.0722)))
         (high (max (swizzle toned :x) (max (swizzle toned :y)
                                            (swizzle toned :z))))
         (low (min (swizzle toned :x) (min (swizzle toned :y)
                                           (swizzle toned :z))))
         (vibrant (mix (vec3 luma luma luma) toned
                       (+ 1.04 (* 0.12 (- 1.0 (- high low))))))
         (time (swizzle grade :z))
         (pixel (* uv (vec2 1920.0 1080.0)))
         (grain-at (- (+ pixel (vec2 (* time 173.0) (* time 251.0)))
                      (* (floor (/ (+ pixel (vec2 (* time 173.0)
                                                  (* time 251.0)))
                                   1024.0))
                         1024.0)))
         (grain (fract (* (sin (dot grain-at (vec2 12.9898 78.233)))
                          43758.5453)))
         (speck (* (- grain 0.5)
                   (* 0.016 (- 1.0 (* 0.70 (dot vibrant
                                                (vec3 0.2126 0.7152 0.0722)))))))
         ;; A cool, low-contrast print of the outside world. Compress
         ;; after AgX so even bright reflections remain subordinate.
         (printed (only-where (> outside 0.0) vibrant
                    (let* ((ink (+ (vec3 0.026 0.038 0.054)
                                   (* (vec3 0.255 0.298 0.330) luma)
                                   (* vibrant 0.084))))
                      (mix vibrant ink outside))))
         (grained (+ printed (vec3 speck speck speck)))
         (centred (* (- uv (vec2 0.5 0.5)) (vec2 1.0 0.72)))
         (vignette (- 1.0 (* 0.08 (smoothstep 0.24 0.74
                                              (dot centred centred)))))
         (final (clamp (* grained vignette) (vec3 0.0 0.0 0.0)
                       (vec3 1.0 1.0 1.0)))
         (base (mix (srgb final) final (swizzle grade :y)))
         (room (- (representation (swizzle cut-planes :z)) 1.0))
         (peak (max (swizzle glowing :x)
                    (max (swizzle glowing :y) (swizzle glowing :z))))
         ;; Add light from the clean print, leaving grain in the base alone.
         ;; Recover some pre-AgX colour at the same peak so hot sparks stay
         ;; warm without boosting white snow or exceeding the display limit.
         (mapped (only-where (and (> room 0.0) (> peak 1.0)) base
                   (let* ((excess (- peak 1.0))
                          (half-peak (* 2.0 room))
                          (lift (/ (* room excess) (+ half-peak excess)))
                          (clean (srgb (clamp (* printed vignette)
                                              (vec3 0.0 0.0 0.0)
                                              (vec3 1.0 1.0 1.0))))
                          (white (max (swizzle clean :x)
                                      (max (swizzle clean :y) (swizzle clean :z))))
                          (tint (* (max glowing (vec3 0.0 0.0 0.0)) (/ white peak)))
                          (chroma-recovery 0.40))
                     (+ base (* (mix clean tint chroma-recovery)
                                (* lift (- 1.0 outside))))))))
    (set-output color (vec4 mapped 1.0))))

(define-shader-program present
  :vertex present-vertex
  :fragment present-fragment)
