;;; A horizon integral for diffuse colour transfer. Work in metres
;;; relative to the camera. The unjittered ray goes through the centre
;;; of the texel that won the depth test, even when the last 2x2 quad
;;; straddles the active viewport. Sky never participates as a surface.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *bounce*
    '((planes :vec4
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)
                    (:w :quantity :proportion :unit :one)))
      (gather :vec4)              ; active half size, debug view, sample phase
      (history-region :vec4)     ; old active width, height and jitter
      (trace-info :vec4)          ; tracing enabled, surface count
      (region :vec4
       :components ((:xy :quantity :plan-position :unit :metre)
                    (:z :quantity :inverse-length :unit ((:metre -1)))
                    (:w :quantity :distance :unit :metre))))))

(define-shader-function bounce-ray (at size jitter forward right up)
  (let* ((ndc (- (/ (* 2.0 (+ at (vec2 0.5 0.5))) size)
                 (vec2 1.0 1.0))))
    (+ forward (* right (- (swizzle ndc :x) (swizzle jitter :x)))
       (* up (- 0.0 (swizzle ndc :y) (swizzle jitter :y))))))

(define-shader-abstraction bounce-point (at depth)
  `(* (bounce-ray ,at (swizzle temporal :xy) (swizzle temporal :zw)
                  (swizzle view-forward :xyz) (swizzle view-right :xyz)
                  (swizzle view-up :xyz))
      ,depth))

;;; In a single slice sin²(elevation) is the accumulated cosine-weighted
;;; arc above the receiver's tangent. Only transfer the newly covered
;;; part. This also stops one long wall contributing once per tap.
(define-shader-abstraction bounce-slice (axis seed)
  `(let* ((slice
            (counted-fold (j (uint 4) acc (vec4 0.0 0.0 0.0 0.0))
              (let* ((u (* 0.25 (+ (float j) ,seed)))
                     (step (+ 1.75 (* u u reach)))
                     (delta (floor (+ (vec2 0.5 0.5) (* ,axis step))))
                     (sample-at (+ centre delta))
                     (at (clamp sample-at (vec2 0.0 0.0) last-pixel))
                     (edge (min sample-at (- last-pixel sample-at)))
                     (valid (smoothstep -0.5 5.0 (min (swizzle edge :x)
                                                      (swizzle edge :y))))
                     (depth-q (ao-depth at))
                     (v (- (bounce-point at depth-q) point))
                     (r2 (max 1.0e-6 (dot v v)))
                     (dir (/ v (sqrt r2)))
                     (rise (max 0.0 (dot normal dir)))
                     (facing (swizzle (texel-load normal-rough (uvec2 at)) :xyz))
                     (emits (smoothstep -0.08 0.38 (- (dot facing dir))))
                     (cover (* valid rise rise
                               (- 1.0 (smoothstep 1.0 radius2 r2))))
                     (weight (* emits (max 0.0 (- cover (swizzle acc :w)))))
                     ;; Soft knee on hot speculars. A chrome highlight is
                     ;; not a second headlamp shining out of the bumper.
                     (hdr (swizzle (texel-load scene (uvec2 at)) :xyz))
                     (radiance (/ hdr (+ 1.0 (* 0.36 (dot hdr
                                               (vec3 0.23 0.68 0.09)))))))
                (vec4 (+ (swizzle acc :xyz) (* weight radiance))
                      (max cover (swizzle acc :w)))))))
     (swizzle slice :xyz)))

;;; Sample both sides of one rotating axis. The neighbouring half-pixels
;;; and eight temporal phases share the remaining angular coverage.
(define-shader-abstraction screen-bounce ()
  `(let* ((noise (interleaved-noise (swizzle pixel :xy)))
          (phase (fract (* 0.375 (swizzle gather :w))))
          (rotation (* 3.14159265 (fract (+ noise phase))))
          (axis (vec2 (cos rotation) (sin rotation)))
          (span (swizzle view-up :xyz))
          (radius (representation (swizzle planes :z)))
          (radius2 (* radius radius))
          (metres (* depth (sqrt (dot span span))))
          (reach (clamp (/ (* radius (swizzle temporal :y) 0.5)
                           (max 0.001 metres)) 6.0 154.0))
          (last-pixel (- (swizzle temporal :xy) (vec2 1.0 1.0)))
          (light
            (counted-fold (i (uint 2) sum (vec3 0.0 0.0 0.0))
              (let* ((dir (* axis (- 1.0 (* 2.0 (float i)))))
                     (seed (+ 0.14 (* 0.76 (fract (+ (* 0.618 (float i))
                                                    (* noise 5.71)))))))
                (+ sum (bounce-slice dir seed))))))
     (* 0.5 light)))

;;; A uniform direction translated by the surface normal and normalized
;;; has the cosine distribution. Work on the actual half-resolution grid.
;;; Applying two transposed noise ramps to every *second* pixel folded
;;; both dimensions into visible, repeating diagonal bands on snow.
;;;
;;; The two lattice vectors push the low harmonics of the sample square
;;; into the stop band of the 5x5 filter and the history blend. Steps of
;;; 39/256 and 156/256 wrap cleanly at frame 256. A small fixed scramble
;;; per cell breaks up the remaining lines without jittering the lattice
;;; from frame to frame.
(define-shader-function bounce-direction (centre phase normal)
  (let* ((cell (* 0.5 centre))
         (key (tree-mix (logxor (* (uint (swizzle cell :x)) (uint #x9e3779b9))
                                (* (uint (swizzle cell :y)) (uint #x85ebca6b)))))
         (jitter-u (float (logand key (uint 65535))))
         (jitter-v (float (shift-right key (uint 16))))
         (p (/ (vec3 cell phase) 1024.0))
         (a (fract (+ (dot p (vec3 381.0 490.0 156.0))
                      (* jitter-u (/ 0.14 65536.0)))))
         (b (fract (+ (dot p (vec3 127.0 646.0 624.0))
                      (* jitter-v (/ 0.14 65536.0)))))
         (angle (* 6.28318531 a))
         (y (- (* 2.0 b) 1.0))
         (r (sqrt (max 0.0 (- 1.0 (* y y)))))
         (v (+ normal (vec3 (* r (cos angle)) y (* r (sin angle))))))
    (if (> (dot v v) 0.0001) (normalize v) normal)))

(define-shader-abstraction ground-address (p)
  `(* (+ (- (swizzle camera-position :xz)
            (representation (swizzle region :xy)))
         (swizzle ,p :xz))
      (representation (swizzle region :z))))

(define-shader-abstraction terrain-bounce (start ray bound)
  `(let* ((offset (- (swizzle camera-position :xz)
                     (representation (swizzle region :xy))))
          (cell (representation (swizzle region :w)))
          (t0 (ground-crossing ,start ,ray ,bound offset cell)))
     (only-where (> t0 0.0) (vec4 0.0 0.0 0.0 0.0)
       (let* ((p (+ ,start (* ,ray t0)))
              (address (ground-address p))
              (margin (min address (- (vec2 1.0 1.0) address)))
              (edge (smoothstep 0.0 0.045 (min (swizzle margin :x)
                                              (swizzle margin :y))))
              (field (sample-level radiance linear-clamp address 0.0))
              (weight (* edge (smoothstep 0.3 0.85 t0)
                         (- 1.0 (smoothstep 10.0 19.0 t0)))))
         (vec4 (* (swizzle field :xyz) weight) t0)))))

;;; A single finite ray per receiver. Inside a strong pool of light, spend
;;; it on direct visibility. Else estimate one diffuse bounce. Light
;;; selection follows the same per-cell spans as forward lighting, so a
;;; convoy costs work only where its beams actually reach.
(define-shader-function bounce-energy (rgb)
  (dot rgb (vec3 0.27 0.64 0.09)))

(define-shader-abstraction key-light (point normal)
  `(let* ((wp (+ ,point (swizzle camera-position :xyz)))
          (to-fire (- (swizzle lamp :xyz) wp))
          (fire (fire-light lamp lamp-color wp ,normal))
          (fallback (vec4 to-fire (bounce-energy fire)))
          (side (swizzle light-grid :x))
          (cell (floor (+ (vec2 (* 0.5 side) (* 0.5 side))
                          (* (swizzle ,point :xz) (swizzle light-grid :y)))))
          (cx (swizzle cell :x)) (cy (swizzle cell :y)))
     (only-where (and (>= (min cx cy) 0.0) (< (max cx cy) side))
         fallback
       (let* ((span (buffer-element light-data (uint (+ cx (* cy side))))))
         (counted-fold (i (uint (swizzle span :y)) best fallback)
           (let* ((idx (+ i (uint (swizzle span :x))))
                  (base (uint (swizzle (buffer-element light-data idx) :x)))
                  (src (buffer-element light-data base))
                  (axis (buffer-element light-data (+ base (uint 1))))
                  (tint (buffer-element light-data (+ base (uint 2))))
                  ;; Both the light-grid sources and the shading point
                  ;; use the eye as their origin. Only the fire uses wp.
                  (delta (- (swizzle src :xyz) ,point))
                  (power (* (bounce-energy (swizzle tint :xyz))
                            (local-fill (- delta) src axis ,normal
                                        (vec3 0.0 0.0 0.0) 0.0))))
             (if (> power (abs (swizzle best :w)))
                 (vec4 delta (if (> (swizzle axis :w) 0.5) (- power) power))
                 best)))))))

;;; The first three lanes hold a vector to the lamp or a unit vector
;;; along the diffuse path. The magnitude of w is the selected power.
;;; The sign tags a full or dipped beam (negative), preserving the same
;;; four lanes for the compute and fragment paths. A diffuse ray has w=0.
(define-shader-abstraction bounce-choice (centre normal start)
  `(let* ((light (key-light ,start ,normal))
          (offset (swizzle light :xyz)))
     (if (and (> (abs (swizzle light :w)) 0.035) (> (dot offset offset) 0.25))
         light
         (vec4 (bounce-direction ,centre (swizzle gather :w) ,normal) 0.0))))

;;; Keep the endpoint clear of the lamp's own housing.
(define-shader-function lamp-limit (distance)
  (- distance 0.36))

(define-shader-function bounce-reach (choice)
  (let* ((delta (swizzle choice :xyz))
         (distance (sqrt (max 0.0001 (dot delta delta)))))
    (if (> (abs (swizzle choice :w)) 0.0)
        (vec4 (/ delta distance) (min 48.0 (lamp-limit distance)))
        (vec4 delta 19.0))))

;;; A shadow ray starts clear of the receiver's own fittings. For
;;; daylight the same margin would open a bright gap under each stone.
(define-shader-function bounce-origin (point normal choice)
  (if (> (abs (swizzle choice :w)) 0.0)
      (vec4 (+ point (* 0.065 normal)) 0.045)
      (vec4 (+ point (* 0.011 normal)) 0.005)))

;;; The hardware reads only the first 2N float4s. Retain the selected
;;; path after them so shading uses the exact direction that was traced.
(define-shader diffuse-rays-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (bounce :uniform-block :binding 1 :members #.*bounce*)
                 (scene-depth :depth-texture-2d :binding 1)
                 (normal-rough :texture-2d :binding 2)
                 (queries :storage-buffer :binding 2 :element :vec4
                          :access :read-write)
                 (light-data :storage-buffer :binding 11 :element :vec4)))
  (let* ((x (swizzle invocation :x))
         (y (swizzle invocation :y))
         (width (uint (swizzle gather :x)))
         (height (uint (swizzle gather :y))))
    (when (and (< x width) (< y height))
      (let* ((key (+ x (* width y)))
             (near (swizzle planes :x))
             (far (swizzle planes :y))
             (centre (* 2.0 (vec2 (float x) (float y))))
             (depth (ao-depth centre))
             (point (bounce-point centre depth))
             (normal (swizzle (texel-load normal-rough (uvec2 centre)) :xyz))
             (origin (+ point (* 0.065 normal)))
             (enabled (and (< depth 80.0) (> (dot normal normal) 0.5)))
             (choice (only-where enabled (vec4 0.0 0.0 0.0 0.0)
                       (bounce-choice centre normal origin)))
             (travel (if enabled (bounce-reach choice)
                         (vec4 0.0 1.0 0.0 0.0))))
        (set-buffer-element queries (* (uint 2) key)
                            (bounce-origin point normal choice))
        (set-buffer-element queries (+ (uint 1) (* (uint 2) key)) travel)
        (set-buffer-element queries (+ (* width height) key (* width height))
                            choice)))))

(define-shader-program diffuse-rays
  :compute diffuse-rays-compute)

;;; The CPU compacts normals as signed octahedral coordinates. All
;;; surfaces are two-sided for visibility. Orient the hit toward the ray.
(define-shader-function bounce-perpendicular (packed)
  (let* ((x (swizzle packed :x))
         (y (swizzle packed :y))
         (z (- 1.0 (abs x) (abs y)))
         (u (max 0.0 (- z))))
    (normalize (vec3 (+ x (if (< x 0.0) u (- u)))
                     (+ y (if (< y 0.0) u (- u))) z))))

(define-shader-abstraction mesh-outgoing (hit start dir)
  `(let* ((t0 (swizzle ,hit :x))
          (record (buffer-element surfaces (uint (swizzle ,hit :w))))
          (rg (swizzle record :z))
          (g (floor (/ rg 256.0)))
          (r (- rg (* g 256.0)))
          (base (vec3 (/ r 255.0) (/ g 255.0) (swizzle record :w)))
          (n (bounce-perpendicular record))
          (facing (if (> (dot n ,dir) 0.0) (- n) n))
          (p (+ ,start (* ,dir t0)))
          (world (+ p (swizzle camera-position :xyz)))
          (sunlight (* (swizzle sun-diffuse :xyz)
                       (max 0.0 (dot facing (swizzle sun-direction :xyz)))
                       (sun-lit-once shadow-map shadow-compare
                                     (+ world (* facing 0.06)) 1.4)))
          (sky (hemisphere-lobes (swizzle ambient :xyz) facing
                                 (smoothstep 0.6 0.95 (swizzle sun-direction :w))))
          (light (+ sky sunlight
                    (lamp-light lamp lamp-color world facing))))
     (* base light (smoothstep 0.05 0.22 t0)
        (- 1.0 (smoothstep 12.0 19.0 t0)))))

;;; Approximate a finite headlamp with one visibility ray. A raised
;;; mudguard crossing the housing bias can cover only part of the lens.
;;; Ease in from the ray endpoint to full occlusion one metre from the
;;; lamp. Measure from the real source even when travel is capped at 48 m.
(define-shader-function lamp-cover (choice dir blocker)
  (if (< (swizzle choice :w) 0.0)
      (let* ((distance (dot (swizzle choice :xyz) dir)))
        (smoothstep 0.0 0.64 (- (lamp-limit distance) blocker)))
      1.0))

;;; One cosine-weighted trial of the light blocked by a nearby solid.
;;; Keep the distance measured along the actual ray. A block behind
;;; the eye still hides part of the sky. Fade into the existing sky
;;; and horizon maps beyond the local scene. Estimate the ambient
;;; share of the receiver's light so sunlit faces keep their contrast.
(define-shader-abstraction blocked-sky (distance direction)
  `(let* ((d ,distance)
          (interior (only-where have-field 0.0
                      (ground-interior
                        start ,direction
                        (- (swizzle camera-position :xz)
                           (representation (swizzle region :xy)))
                        (representation (swizzle region :w)))))
          (near (max interior
                     (if (> d 0.0) (- 1.0 (smoothstep 0.50 4.0 d)) 0.0)))
          (above (smoothstep -0.55 0.22 (swizzle ,direction :y)))
          ;; At contact even the lower hemisphere loses ground fill.
          (contact (if (> d 0.0) (- 1.0 (smoothstep 0.12 0.85 d)) 0.0))
          (cover (* near (mix 0.42 1.0 (max above contact)))))
     (only-where (> cover 0.0) 0.0
       (let* ((nl (max 0.0 (dot normal (swizzle sun-direction :xyz))))
              (world (+ point (swizzle camera-position :xyz)))
              (sun (only-where (> nl 0.0) 0.0
                     (* nl (bounce-energy (swizzle sun-diffuse :xyz))
                        (sun-lit-once shadow-map shadow-compare world 0.48))))
              (sky (bounce-energy (swizzle ambient :xyz)))
              (share (/ sky (+ 0.014 sky sun))))
         (if (> (swizzle gather :z) 5.5) near
             (if (> (swizzle gather :z) 4.5) 0.0 (* 0.64 share cover)))))))

;;; Stop a local beam at the earlier of the two intersections. Only its
;;; estimated share is removed from the scene. The sky and sun are still
;;; present, and emissive particles, water and fog are drawn afterwards.
(define-shader-abstraction bounce-shade (point normal depth centre)
  `(let* ((ss (screen-bounce))
          (traced (> (swizzle trace-info :x) 0.5))
          (have-field (> (representation (swizzle region :z)) 0.0))
          (work (and (or have-field traced) (> (dot ,normal ,normal) 0.5))))
     (only-where work (vec4 ss 0.0)
       (let* ((at (uvec2 (* 0.5 ,centre)))
              (width (uint (swizzle gather :x)))
              (key (+ (swizzle at :x) (* width (swizzle at :y))))
              (count (* width (uint (swizzle gather :y))))
              (choice (if traced
                          (buffer-element queries (+ count count key))
                          (bounce-choice ,centre ,normal
                                         (+ ,point (* 0.065 ,normal)))))
              (start (swizzle (bounce-origin ,point ,normal choice) :xyz))
              (path (bounce-reach choice))
              (dir (swizzle path :xyz))
              (power (abs (swizzle choice :w)))
              (hit (if traced (buffer-element hits key)
                       (vec4 -1.0 0.0 0.0 -1.0)))
              (t0 (swizzle hit :x))
              (blocked (and (> t0 0.0)
                            (< (swizzle hit :w) (swizzle trace-info :y))))
              (bound (if blocked t0 (swizzle path :w)))
              (soil (only-where have-field (vec4 0.0 0.0 0.0 0.0)
                      (terrain-bounce start dir bound)))
              (t1 (swizzle soil :w))
              (on-mesh (and blocked (<= t1 0.0)))
              (direct (> power 0.0))
              (indirect (only-where (and on-mesh (not direct))
                            (swizzle soil :xyz)
                          (mesh-outgoing hit start dir)))
              (limited (/ indirect (+ 1.0 (* 0.32 (bounce-energy indirect)))))
              (cover (if (or blocked (> t1 0.0)) 1.0 0.0))
              (day (+ (swizzle ambient :xyz)
                      (* (swizzle sun-diffuse :xyz)
                         (max 0.0 (dot ,normal (swizzle sun-direction :xyz))))))
              (share (/ power (+ 0.085 power (bounce-energy day))))
              (blocker (if on-mesh t0 t1))
              (shadowed (* cover share 0.89
                           (smoothstep 0.06 0.23 blocker)
                           (lamp-cover choice dir blocker))))
         ;; Alpha stores a positive lamp loss or a negative sky loss.
         ;; A ray only has one job and both travel with the light.
         (if direct
             (vec4 ss (if (> (swizzle gather :z) 5.5) 0.0 shadowed))
             (vec4 (+ (* ss (- 1.0 (* 0.35 cover))) (* 0.76 limited))
                   (- (blocked-sky blocker dir))))))))

(define-shader diffuse-gather-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((lighting :vec4 :location 0)
               (geometry :vec4 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (bounce :uniform-block :binding 1 :members #.*bounce*)
                 (scene :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (normal-rough :texture-2d :binding 2)
                 (radiance :texture-2d :binding 3)
                 (queries :storage-buffer :binding 2 :element :vec4)
                 (hits :storage-buffer :binding 3 :element :vec4)
                 (surfaces :storage-buffer :binding 4 :element :vec4)
                 (shadow-map :depth-texture-2d :binding 4)
                 (cells :storage-buffer :binding 5 :element :vec4)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (linear-clamp :sampler :binding 0)
                 (shadow-compare :sampler :binding 3)))
  (let* ((near (swizzle planes :x))
         (far (swizzle planes :y))
         (centre (* (floor (swizzle pixel :xy)) 2.0))
         (depth (ao-depth centre))
         (point (bounce-point centre depth))
         (normal (swizzle (texel-load normal-rough (uvec2 centre)) :xyz))
         (bounce-light
           (only-where (< depth 80.0) (vec4 0.0 0.0 0.0 0.0)
             (bounce-shade point normal depth centre))))
    (set-output lighting bounce-light)
    (set-output geometry (vec4 normal (min depth 1000.0)))))

(define-shader-program diffuse-gather
  :vertex present-vertex
  :fragment diffuse-gather-fragment)

;;; Reject neighbours across a depth or normal discontinuity. A subpixel
;;; strand with no matching receiver gets no extra light. Albedo belongs
;;; to the full-resolution receiver, so seams and lettering stay sharp.
;;; Do not average the signs: at the edge of a beam, lamp and sky
;;; shadows attenuate different fractions of the same light. Add their
;;; magnitudes. Keep the lamp tag for the temporal clamp alone.
(define-shader-function untag-light (value)
  (vec4 (swizzle value :xyz) (abs (swizzle value :w))))

(define-shader-struct diffuse-sum
  (signal :vec4)
  (weight :float)
  (lamp :float))

;;; Fit the neighbourhood to the receiver's tangent plane. A tilted road
;;; can span a depth range much wider than its distance to a shoe.
(define-shader-struct diffuse-moments
  (signal :vec4)
  (square :vec4)
  (weight :float)
  (lamp :float))

(define-shader-abstraction estimate-light ()
  `(let* ((end (- (swizzle gather :xy) (vec2 1.0 1.0)))
          (span (/ (* 4.0 depth) (swizzle temporal :y)))
          (tolerance (+ 0.007 (* 0.5 span)))
          (samples
            (counted-fold (k (uint 25) acc
               (make-diffuse-moments
                 :signal (vec4 0.0 0.0 0.0 0.0)
                 :square (vec4 0.0 0.0 0.0 0.0) :weight 0.0 :lamp 0.0))
              (let* ((dx (- (float (mod k (uint 5))) 2.0))
                     (dy (- (float (/ k (uint 5))) 2.0))
                     (offset (vec2 dx dy))
                     (at (clamp (+ cell offset) (vec2 0.0 0.0) end))
                     (surface (texel-load geometry (uvec2 at)))
                     (light (texel-load incident (uvec2 at)))
                     (face (dot normal (swizzle surface :xyz)))
                     (p (bounce-point (* 2.0 at) (swizzle surface :w)))
                     (distance (abs (dot normal (- p point))))
                     (plane (- 1.0 (smoothstep tolerance
                                               (* 3.5 tolerance) distance)))
                     (spatial (/ 1.0 (+ 1.0 (* 0.40 (dot offset offset)))))
                     (weight (* plane spatial (smoothstep 0.52 0.97 face))))
                (make-diffuse-moments
                  :signal (+ (diffuse-moments-signal acc)
                             (* weight (untag-light light)))
                  :square (+ (diffuse-moments-square acc)
                             (* weight light light))
                  :weight (+ (diffuse-moments-weight acc) weight)
                  :lamp (max (diffuse-moments-lamp acc)
                             (* weight (swizzle light :w))))))))
     samples))

;;; Reproject the centre of the depth winner. Motion lives in unjittered
;;; UV. Remove this frame's jitter and add the old one in the old grid.
;;; Accumulate only the bilinear taps that match this surface.
(define-shader-abstraction previous-light (flow)
  `(let* ((extent (swizzle history-region :xy))
          (half-step (vec2 0.5 -0.5))
          (uv (/ (+ centre (vec2 0.5 0.5)) (swizzle temporal :xy)))
          (delta (* half-step (- (swizzle history-region :zw)
                                 (swizzle temporal :zw))))
          (location (* 0.5 (- (* (+ uv ,flow delta) extent)
                              (vec2 0.5 0.5))))
          (edge (* 0.5 (- extent (vec2 1.0 1.0))))
          (low (floor location))
          (p (+ point (- (swizzle camera-position :xyz)
                         (swizzle previous-camera-position :xyz))))
          (projected (swizzle (* previous-view-proj (vec4 p 1.0)) :w))
          (tolerance (+ 0.02 (* 0.019 depth)))
          (valid (and (> (swizzle extent :x) 0.0) (> projected 0.0))))
     (counted-fold (k (uint 4) acc
        (make-diffuse-sum :signal (vec4 0.0 0.0 0.0 0.0) :weight 0.0
                          :lamp 0.0))
       (let* ((dx (float (mod k (uint 2))))
              (dy (float (/ k (uint 2))))
              (q (+ low (vec2 dx dy)))
              (inside (and valid (>= (swizzle q :x) 0.0)
                             (>= (swizzle q :y) 0.0)
                             (<= (swizzle q :x) (swizzle edge :x))
                             (<= (swizzle q :y) (swizzle edge :y))))
              (at (uvec2 (if inside q (vec2 0.0 0.0))))
              (surface (texel-load previous-geometry at))
              (light (texel-load history at))
              (face (dot normal (swizzle surface :xyz)))
              (dz (abs (- (swizzle surface :w) projected)))
              (z (- 1.0 (smoothstep tolerance (* 2.5 tolerance) dz)))
              (w (- (vec2 1.0 1.0) (abs (- location q))))
              (weight (* (swizzle w :x) (swizzle w :y)
                         z (smoothstep 0.65 0.96 face))))
         (make-diffuse-sum
           :signal (+ (diffuse-sum-signal acc)
                      (if inside (* weight (untag-light light))
                          (vec4 0.0 0.0 0.0 0.0)))
           :weight (+ (diffuse-sum-weight acc) (if inside weight 0.0))
           :lamp (max (diffuse-sum-lamp acc)
                      (if inside (* weight (swizzle light :w)) 0.0)))))))

;;; Estimate the current distribution even if all the history taps look
;;; valid. A vehicle's light can leave a patch of asphalt in one frame,
;;; long before that patch itself moves out of view.
;;;
;;; The diffuse ray is sparse. A whole 5x5 window can miss a patch of
;;; sunlit snow on a particular frame. Its sample variance is then zero
;;; and a conventional clamp erases all the accumulated indirect light.
;;; Leave room for roughly one sunlit tap in the filter. Reduce history
;;; on moving surfaces. Direct lamp visibility keeps its tight clamp.
(define-shader-abstraction filter-light ()
  `(let* ((point (bounce-point centre depth))
          (now (estimate-light))
          (flow (swizzle (texel-load motion (uvec2 centre)) :xy))
          (old (previous-light flow))
          (support (diffuse-sum-weight old))
          (denom (max 0.001 (diffuse-moments-weight now)))
          (mean (/ (diffuse-moments-signal now) denom))
          (second (/ (diffuse-moments-square now) denom))
          (variance (max (vec4 0.0 0.0 0.0 0.0) (- second (* mean mean))))
          (pixels (* flow (swizzle temporal :xy)))
          (moving (smoothstep 0.25 36.0 (dot pixels pixels)))
          (rays (or (> (swizzle trace-info :x) 0.5)
                    (> (representation (swizzle region :z)) 0.0)))
          (sky (+ (swizzle ambient :xyz) (swizzle sun-diffuse :xyz)))
          (tap (if rays (min 0.12 (* 0.08 (bounce-energy sky))) 0.0))
          (slack (+ 0.002 (* tap (mix 1.0 0.55 moving))))
          (past (/ (diffuse-sum-signal old) (max 0.001 support)))
          ;; A moving lamp needs a short memory. An ambient ray,
          ;; like reflected colour, samples a new direction each frame.
          (direct (> (diffuse-moments-lamp now) 0.0))
          (ambient-ray (and (not direct) (<= (diffuse-sum-lamp old) 0.0)))
          (leeway (if ambient-ray 0.115 0.002))
          (limits (vec4 1.5 1.5 1.5 (if ambient-ray 1.45 0.52)))
          (width (+ (vec4 slack slack slack leeway)
                    (* limits (sqrt variance))))
          (residual (clamp (- past mean) (- width) width))
          (history-mix (if rays (mix 0.94 0.84 moving) 0.89))
          (alpha-mix (if ambient-ray history-mix 0.56))
          (trust (smoothstep 0.04 0.68 support))
          (blend (vec4 history-mix history-mix history-mix alpha-mix))
          (filtered (+ mean (* blend trust residual)))
          (loss (swizzle filtered :w)))
     (vec4 (swizzle filtered :xyz) (if direct loss (- loss)))))

(define-shader diffuse-filter-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (bounce :uniform-block :binding 1 :members #.*bounce*)
                 (incident :texture-2d :binding 0)
                 (geometry :texture-2d :binding 1)
                 (history :texture-2d :binding 2)
                 (previous-geometry :texture-2d :binding 3)
                 (motion :texture-2d :binding 4)))
  (let* ((cell (floor (swizzle pixel :xy)))
         (centre (* 2.0 cell))
         (surface (texel-load geometry (uvec2 cell)))
         (normal (swizzle surface :xyz))
         (depth (swizzle surface :w))
         (valid (and (< depth 80.0) (> (dot normal normal) 0.5))))
    (set-output color
      (only-where valid (vec4 0.0 0.0 0.0 0.0) (filter-light)))))

(define-shader-program diffuse-filter
  :vertex present-vertex
  :fragment diffuse-filter-fragment)

(define-shader-abstraction gather-incident ()
  `(let* ((position (* 0.5 centre))
          (cell (floor (+ position (vec2 0.5 0.5))))
          (edge (- (swizzle gather :xy) (vec2 1.0 1.0)))
          (scale (/ 1.0 (max 0.18 depth)))
          (samples
            (counted-fold (k (uint 9) acc
               (make-diffuse-sum :signal (vec4 0.0 0.0 0.0 0.0)
                                 :weight 0.0 :lamp 0.0))
              (let* ((dx (- (float (mod k (uint 3))) 1.0))
                     (dy (- (float (/ k (uint 3))) 1.0))
                     (p (+ cell (vec2 dx dy)))
                     (at (uvec2 (clamp p (vec2 0.0 0.0) edge)))
                     (d (- p position))
                     (surface (texel-load geometry at))
                     (light (texel-load incident at))
                     (face (dot normal (swizzle surface :xyz)))
                     (rel (* (abs (- (swizzle surface :w) depth)) scale))
                     (same (* (- 1.0 (smoothstep 0.006 0.049 rel))
                              (smoothstep 0.48 0.94 face)))
                     (weight (/ same (+ 1.0 (* 1.45 (dot d d))))))
                (make-diffuse-sum
                  :signal (+ (diffuse-sum-signal acc)
                             (* weight (untag-light light)))
                  :weight (+ (diffuse-sum-weight acc) weight) :lamp 0.0)))))
     (/ (diffuse-sum-signal samples) (max 0.25 (diffuse-sum-weight samples)))))

(define-shader diffuse-apply-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((bounce :uniform-block :binding 1 :members #.*bounce*)
                 (incident :texture-2d :binding 0)
                 (geometry :texture-2d :binding 1)
                 (scene-depth :depth-texture-2d :binding 2)
                 (base-metal :texture-2d :binding 3)
                 (normal-rough :texture-2d :binding 4)))
  (let* ((near (swizzle planes :x))
         (far (swizzle planes :y))
         (centre (floor (swizzle pixel :xy)))
         (texel (uvec2 centre))
         (depth (ao-depth centre))
         (surface (texel-load normal-rough texel))
         (normal (swizzle surface :xyz))
         (material (texel-load base-metal texel))
         (diffuse (* (swizzle material :xyz) (- 1.0 (swizzle material :w))))
         (light (only-where (< depth 80.0) (vec4 0.0 0.0 0.0 0.0)
                  (gather-incident)))
         (fade (- 1.0 (smoothstep 40.0 80.0 depth)))
         (bounce-light (* diffuse (swizzle light :xyz) fade
                          (representation (swizzle planes :w))))
         (loss (* fade (swizzle light :w)))
         (view (swizzle gather :z))
         (gap (- 1.0 loss))
         (visibility (if (> view 5.5) (* gap gap gap) gap))
         (debug (if (< view 1.5) (swizzle material :xyz)
                    (if (< view 2.5) (+ (vec3 0.5 0.5 0.5) (* normal 0.5))
                        (if (< view 3.5) (* (vec3 1.0 1.0 1.0) (swizzle surface :w))
                            (if (< view 4.5) (* 6.0 bounce-light)
                                (* (vec3 1.0 1.0 1.0) visibility)))))))
    (set-output color (if (< view 0.5) (vec4 bounce-light loss)
                          (vec4 debug 1.0)))))

(define-shader-program diffuse-apply
  :vertex present-vertex
  :fragment diffuse-apply-fragment)
