;;; The NHAL renderer's shaders: moppe's world drawn through NHAL, written
;;; in Luv's language and lowered by luv-shaderc to MSL and HLSL.
;;;
;;; Every world program reads the frame block at buffer binding 0.  The
;;; game's matrices are Metal's clip convention (y up, depth 0..1, reversed
;;; Z), while the language writes clip positions y-down, so CLIP turns one
;;; into the other.  Scene programs write colour and screen motion (last
;;; frame's place minus this frame's, in texture coordinates, unjittered)
;;; for the temporal resolve.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *frame*
    '((view-proj :mat4)            ; camera-relative to clip, unjittered
      (previous-view-proj :mat4)   ; last frame's camera-relative, for motion
      (camera-position :vec4)      ; w: seconds
      (previous-camera-position :vec4) ; last frame's eye; w: previous seconds
      (sun-direction :vec4)        ; toward the sun; w: cloud cover
      (sun-diffuse :vec4)          ; w: fresh snow on the crowns
      (sun-specular :vec4)
      (ambient :vec4)              ; w: winter snow down to sea level
      (fog-color :vec4)            ; w: fog scale
      (relief :vec4)               ; sea level, land relief, previous time,
                                   ; valley mist
      (view-right :vec4)           ; right * tan(fov x / 2), w: twice LOD focal px
      (view-up :vec4)              ; up * tan(fov y / 2); w: room opening
      (view-forward :vec4)         ; w: foreground cutaway depth, metres
      (temporal :vec4)             ; scene width, height, jitter x, y (NDC)
      (temporal-blend :vec4)       ; reset, hardware history, output size
      (scene-extent :vec4)         ; active/cap UV scale xy, inv cap size zw
      (sun-view :mat4)             ; world to the near cascade's clip
      (shadow :vec4)               ; strength, a cascade's texel size, and
                                   ; per metre of light depth: near, far
      (sun-view-far :mat4)         ; world to the far cascade's clip
      (sun-detail :vec4)           ; inset centre and zoom in near UVs
      ;; `sun-direction` is the key light, which at night is the moon.
      ;; These are the sky itself.
      (sky-sun :vec4)              ; toward the sun; w: the stars' turn
      (sky-moon :vec4)             ; toward the moon; w: its light, 0..1
      (sky-pole :vec4)             ; celestial pole, w: MOPPE_ROCK mode
      (lamp :vec4)                 ; a fire's place; w: its reach, metres
      (lamp-color :vec4)           ; its colour at full strength
      (light-grid :vec4)           ; cells, cells/m, air light count, wetness
      (world-gi :vec4)             ; inv period xz; have gi; have closure
      (near-canopy :vec4)          ; corner xz, metres; there; crown floor
      ;; Where the clouds' shadow grid lies: the x and z of its corner on
      ;; the cloud base, metres; its cells per metre; and how much of the
      ;; shadow to show, 0 for none (see CLOUD-LIT).
      (cloud-shadow :vec4)
      (room-centre :vec4           ; eye-relative floor centre, clear height
       :components ((:x :quantity :distance :unit :metre)
                    (:y :quantity :distance :unit :metre)
                    (:z :quantity :distance :unit :metre)
                    (:w :quantity :distance :unit :metre)))
      (room-plan :vec4             ; outward XZ and half extents
       :components ((:z :quantity :distance :unit :metre)
                    (:w :quantity :distance :unit :metre))))))

;;; A single scene shader body for the ordinary two targets and the
;;; four-target lighting pass. SURFACE-MOTION leaves material guides only
;;; where the surface wins depth. An overlay keeps the underlying surface:
;;; mask both writes in FrameContext, but still provide explicit zeros.
;;; On lavapipe, missing floating-point outputs can otherwise blend NaNs
;;; into a masked attachment. The default path has no extra stores.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defvar *writing-guides* nil)
  (defmacro define-scene-fragment (name roles options &body body)
    (let ((targets (copy-list options)))
      (setf (getf targets :outputs)
            (append (getf options :outputs)
                    '((base-metal :vec4 :location 2)
                      (normal-rough :vec4 :location 3))))
      `(progn
         (define-shader ,name ,options ,@body)
         ,@(when (member :surface roles)
             (let ((guided (intern (format nil "~A-GUIDED" name))))
               `((let ((*writing-guides* t))
                   (define-shader ,guided ,targets ,@body)))))
         ,@(when (member :overlay roles)
             (let ((overlay (intern (format nil "~A-OVERLAY" name))))
               `((define-shader ,overlay ,targets
                   (progn
                     (set-output base-metal (vec4 0.0 0.0 0.0 0.0))
                     (set-output normal-rough (vec4 0.0 0.0 0.0 0.0))
                     ,@body))))))))
  (defmacro define-surface-fragment (name &rest args)
    `(define-scene-fragment ,name (:surface) ,@args))
  (defmacro define-overlay-fragment (name &rest args)
    `(define-scene-fragment ,name (:overlay) ,@args)))

;;; -- shared ---------------------------------------------------------------

(define-shader-function room-local (offset facing)
  (vec2 (dot offset (vec2 (swizzle facing :y) (* -1.0 (swizzle facing :x))))
        (dot offset facing)))

(define-shader-function ndc-uv (ndc)
  (vec2 (+ (* (swizzle ndc :x) 0.5) 0.5) (- 0.5 (* (swizzle ndc :y) 0.5))))

(define-shader-function clip-uv (clip)
  (ndc-uv (vec2 (/ (swizzle clip :x) (swizzle clip :w))
                (/ (swizzle clip :y) (swizzle clip :w)))))

;;; How much of a surface is standing water that PUDDLE-MIRROR gives its
;;; reflection. The ground leaves out its own sky by this share, and leaves
;;; it behind in the scene's alpha, above the one that all else has there.
(define-shader-function mirror-share (rough up distance)
  (* (- 1.0 (smoothstep 0.33 0.48 rough)) (smoothstep 0.965 0.992 up)
     (- 1.0 (smoothstep 90.0 150.0 distance))))

;;; Where an unjittered clip position was drawn on this frame's jittered
;;; scene, for reading back what the scene drew there.
(define-shader-function scene-uv (clip jitter)
  (ndc-uv (+ (vec2 (/ (swizzle clip :x) (swizzle clip :w))
                   (/ (swizzle clip :y) (swizzle clip :w)))
             jitter)))

;;; A Metal-convention clip position, jittered for temporal upscaling, in
;;; the language's y-down convention.
(define-shader-function clip (position jitter)
  (vec4 (+ (swizzle position :x) (* (swizzle jitter :x) (swizzle position :w)))
        (* -1.0 (+ (swizzle position :y)
                   (* (swizzle jitter :y) (swizzle position :w))))
        (swizzle position :z)
        (swizzle position :w)))

(define-shader-function srgb (c)
  (vec3 (expt (swizzle c :x) 2.2) (expt (swizzle c :y) 2.2)
        (expt (swizzle c :z) 2.2)))

;;; Screen-space Interleaved Gradient Noise in [0, 1) and its TAA-jittered
;;; temporal counterpart driven by the frame's Halton jitter so volumetric ray
;;; marches and complementary dissolves accumulate smoothly without stippling.
(define-shader-function screen-ign (px)
  (fract (* 52.9829189
            (fract (+ (* 0.06711056 (swizzle px :x))
                      (* 0.00583715 (swizzle px :y)))))))

(define-shader-function temporal-ign (px temporal)
  ;; temporal.z * temporal.x equals 2 * jitter_x, whose 8-frame sequence visits
  ;; {-7,-5,-3,-1,+1,+3,+5,+7}/8 exactly once each; mapping to [0, 1) yields 8
  ;; uniform strata {1,3,5,7,9,11,13,15}/16 so TAA cancels spatial IGN cleanly.
  (let* ((jx (* (swizzle temporal :z) (swizzle temporal :x)))
         (phase (fract (+ (* jx 0.5) 0.5))))
    (fract (+ (screen-ign px) phase))))

(define-shader-function distance-fog (distance scale)
  (clamp (- 1.0 (exp (* -1.0 (expt (* distance scale) 1.5)))) 0.0 1.0))

;;; Keep expensive expressions inside the chosen arm on every backend.
(define-shader-abstraction only-where (test zero body)
  `(if ,test ,body ,zero))

;;; High ground rises above the valley haze.
(define-shader-function relief-haze (fog altitude sea-level land-relief)
  (* fog (mix 1.0 0.58 (smoothstep 0.36 0.82
                                   (/ (- altitude sea-level)
                                      (max land-relief 1.0))))))

(define-shader-function hemisphere-lobes (ambient normal overcast)
  (* ambient (mix (mix (srgb (vec3 0.92 0.74 0.58)) (srgb (vec3 0.72 0.70 0.66))
                       overcast)
                  (mix (srgb (vec3 0.74 0.92 1.12)) (srgb (vec3 0.90 0.92 0.94))
                       overcast)
                  (+ 0.5 (* 0.5 (swizzle (normalize normal) :y))))))

;;; The sky's light from above and the ground's from below, under a clear
;;; sky; HEMISPHERE-LOBES greys it as the cloud closes over.
(define-shader-function hemisphere-light (ambient normal)
  (hemisphere-lobes ambient normal 0.0))

;;; -- world global illumination and terrain horizons -----------------------
;;;
;;; A periodic 1024x1024 GPU-baked terrain GI field: SKY-GI carries the
;;; unoccluded sky's bent normal (x, z as signed bytes), cosine-weighted
;;; sky visibility (z), and mean horizon sine (w); HORIZON-A and HORIZON-B
;;; carry the terrain horizon sine along eight azimuths (0..315 deg).

(define-shader-function decode-signed-gi (m)
  (/ (- (* 255.0 m) 128.0) 127.0))

;;; Abramowitz-Stegun acos(s) on [0, 1], portable without trig intrinsics.
(define-shader-function acos-unit (s)
  (* (sqrt (max (- 1.0 s) 0.0))
     (+ 1.5707963 (* s (+ -0.2145988 (* s (+ 0.0889789 (* s -0.0501743))))))))

;;; Terrain horizon sine along the horizontal direction of DIR, interpolated
;;; cleanly between the two bracketing 45-degree azimuths without atan2.
(define-shader-function horizon-at (ha hb dir)
  (let* ((hl (sqrt (+ (* (swizzle dir :x) (swizzle dir :x))
                      (* (swizzle dir :z) (swizzle dir :z))))))
    (if (< hl 0.0001)
        0.0
        (let* ((hx (/ (swizzle dir :x) hl))
               (hz (/ (swizzle dir :z) hl))
               (c 0.70710678)
               (d0 (vec4 hx (* c (+ hx hz)) hz (* c (- hz hx))))
               (cut (vec4 0.707106 0.707106 0.707106 0.707106))
               (wa (max (- d0 cut) (vec4 0.0 0.0 0.0 0.0)))
               (wb (max (- (* -1.0 d0) cut) (vec4 0.0 0.0 0.0 0.0)))
               (total (+ (dot wa (vec4 1.0 1.0 1.0 1.0))
                         (dot wb (vec4 1.0 1.0 1.0 1.0)))))
          (/ (+ (dot wa ha) (dot wb hb)) (max total 0.0001))))))

;;; Long-range terrain self-shadowing from the horizon profile: 1 when the
;;; sun stands clear of every ridge in its azimuth, 0 behind a mountain,
;;; with a soft solar-disc penumbra.  BIAS lifts elevated points (crowns).
(define-shader-function horizon-sun-visibility (ha hb dir have-gi bias)
  (let* ((h (max (- (horizon-at ha hb dir) bias) 0.0))
         (lit (smoothstep (- h 0.022) (+ h 0.036) (swizzle dir :y))))
    (mix 1.0 lit have-gi)))

;;; Combined sky openness from the baked terrain+canopy sky visibility
;;; (weighted toward the bright horizon band under clear sky), lifted toward
;;; pure terrain sky visibility for elevated treetops (CROWN-LIFT).
(define-shader-function world-sky-open (gi-sample canopy-density have-gi
                                        have-closure overcast crown-lift)
  (let* ((total-vis (mix 1.0 (swizzle gi-sample :z) have-gi))
         (terr-vis (mix 1.0 (swizzle gi-sample :w) have-gi))
         (active-vis (mix total-vis terr-vis crown-lift))
         (rms-sin (sqrt (max (- 1.0 active-vis) 0.0)))
         (vis-clear (clamp (* active-vis (- 1.0 (* 0.55 rms-sin))) 0.0 1.0))
         (vis-eff (mix vis-clear active-vis overcast))
         ;; Subtle local sub-texel crown darkening where trees stand directly
         ;; overhead, faded out for exposed upper crowns.
         (local (mix 1.0 (- 1.0 (* 0.25 canopy-density have-closure))
                     (- 1.0 crown-lift))))
    (* vis-eff local)))

;;; Match the winter floor of the snow line even on draws without the
;;; terrain cache. The frame carries winter in the ambient alpha lane.
(define-shader-abstraction default-bounce-albedo (world relief)
  `(let* ((rise (/ (- (swizzle ,world :y) (swizzle ,relief :x))
                   (max (swizzle ,relief :y) 1.0)))
          (snow (smoothstep 0.54 0.78 (max rise (swizzle ambient :w)))))
     (mix (srgb (vec3 0.44 0.44 0.28)) (srgb (vec3 0.88 0.91 0.96)) snow)))

;;; Unified indirect illumination: directional sky light bent away from
;;; terrain ridges and forest walls, sunlit bounce off opposite valley walls,
;;; local ground-to-underside bounce, and directional species/autumn-tinted
;;; canopy bounce (golden birch vs cool spruce).
(define-shader-function world-sky-indirect (ambient sun-diffuse sun sky-sun
                                            overcast world-normal gi-sample
                                            canopy-density canopy-warmth
                                            have-gi have-closure horizon-lit
                                            opp-horizon bounce-albedo direct
                                            crown-lift)
  (let* ((bx (* (decode-signed-gi (swizzle gi-sample :x)) have-gi))
         (bz (* (decode-signed-gi (swizzle gi-sample :y)) have-gi))
         (by (sqrt (max (- 1.0 (+ (* bx bx) (* bz bz))) 0.0)))
         (bent (normalize (vec3 bx by bz)))
         (total-vis (mix 1.0 (swizzle gi-sample :z) have-gi))
         (terr-vis (mix 1.0 (swizzle gi-sample :w) have-gi))
         (active-vis (mix total-vis terr-vis crown-lift))
         ;; Clear sky luminance concentrates near the horizon, so ridges and
         ;; tall tree lines block more sky light on clear days than under
         ;; zenith-bright overcast.
         (rms-sin (sqrt (max (- 1.0 active-vis) 0.0)))
         (vis-clear (clamp (* active-vis (- 1.0 (* 0.55 rms-sin))) 0.0 1.0))
         (sky-base (mix vis-clear active-vis overcast))
         (canopy (* canopy-density have-closure))
         ;; The near map already counts the crowns overhead.
         (local-canopy (mix 1.0 (- 1.0 (* 0.10 canopy)) (- 1.0 crown-lift)))
         (sky-open (* sky-base local-canopy))
         ;; The gap in the trees colours the light but cannot turn an
         ;; underside into a sky-facing surface. Keep the two hemispheres
         ;; distinct even when the bent normal opposes the surface.
         (sky-dir (normalize (mix world-normal bent
                                  (* 0.42 (- 1.0 sky-open)))))
         ;; Warmer open sky toward the sun's half of the dome, cooler cobalt
         ;; opposite; flattens to neutral grey under cloud.
         (solar (clamp (+ 0.5 (* 0.5 (dot sky-dir sky-sun))) 0.0 1.0))
         (sky-tint (mix (mix (vec3 0.88 0.95 1.12) (vec3 1.16 1.05 0.88) solar)
                        (vec3 1.0 1.0 1.0) overcast))
         ;; Ambient already carries the almanac's blue sky. The lowest
         ;; band of clear sky warms the side looking into the sunrise.
         (low-sun (* (- 1.0 overcast) (smoothstep -0.12 0.0 (swizzle sky-sun :y))
                     (- 1.0 (smoothstep 0.04 0.32 (swizzle sky-sun :y))) solar))
         (dome (* ambient (mix (vec3 0.87 0.86 0.88)
                               (vec3 1.33 0.92 0.70) low-sun)))
         ;; Allow some diffuse interreflection in addition to the first
         ;; ground bounce. A snowfield returns more light than grass.
         (floor-light (* dome (mix bounce-albedo (vec3 1.0 1.0 1.0) 0.24)))
         (fill (mix floor-light dome (+ 0.5 (* 0.5 (swizzle world-normal :y)))))
         ;; Skylight that reaches the ground through leaves has their colour.
         (leaf-share (* 0.62 (clamp (- terr-vis active-vis) 0.0 1.0)))
         (leaf-tint (mix (vec3 1.0 1.0 1.0)
                         (mix (vec3 1.00 1.04 0.80) (vec3 1.22 1.03 0.66)
                              canopy-warmth)
                         leaf-share))
         (sky-fill (* sky-tint fill leaf-tint (mix 0.24 1.0 sky-open)))
         ;; Single-bounce sunlight off surrounding valley walls (pure terrain
         ;; occlusion plus opposite-ridge horizon).
         (daylight (smoothstep -0.04 0.14 (swizzle sun :y)))
         (terr-rms (sqrt (max (- 1.0 terr-vis) 0.0)))
         (terr-eff (mix (clamp (* terr-vis (- 1.0 (* 0.55 terr-rms))) 0.0 1.0)
                        terr-vis overcast))
         (terrain-occ (clamp (- 1.0 terr-eff) 0.0 1.0))
         (wall-n (normalize (vec3 (swizzle bent :x) 0.42 (swizzle bent :z))))
         (wall-lit (clamp (+ (* 0.85 (max (dot wall-n sun) 0.0))
                             (* 0.15 daylight))
                          0.0 1.0))
         (opp-wall (max (* terrain-occ wall-lit)
                        (* opp-horizon have-gi daylight 0.85)))
         (clear (- 1.0 (* 0.65 overcast)))
         (valley-bounce (* sun-diffuse bounce-albedo
                           (* opp-wall clear 0.72)))
         ;; Sunlit ground underneath lifts downward-facing surfaces when the
         ;; ground itself is not in mountain or dense canopy shade.
         (downward (clamp (- 0.44 (* 0.56 (swizzle world-normal :y))) 0.0 1.0))
         (ground-bounce (* sun-diffuse bounce-albedo
                           (* downward (smoothstep 0.0 0.45 (swizzle sun :y))
                              horizon-lit (mix 0.22 1.0 direct)
                              (mix 1.0 0.35 canopy) clear 0.36)))
         ;; Directional canopy bounce: combines lateral forest-edge occlusion
         ;; (TERR-VIS - ACTIVE-VIS) with overhead canopy density, tinted from
         ;; deep pine-olive under spruce to warm amber-gold beside turned
         ;; birch groves.  Porous crowns transmit ~30% light even backlit.
         (canopy-occ (clamp (- terr-vis active-vis) 0.0 1.0))
         (canopy-share (clamp (+ (* canopy-occ 0.70)
                                 (* canopy (- 1.0 crown-lift) 0.32))
                              0.0 1.0))
         (tree-wall-n (normalize (vec3 (swizzle bent :x) 0.35
                                       (swizzle bent :z))))
         (tree-sun (+ 0.30 (* 0.70 (max (dot tree-wall-n sun) 0.0))))
         (foliage-albedo (mix (vec3 0.18 0.28 0.11) (vec3 0.62 0.40 0.10)
                              canopy-warmth))
         (canopy-bounce (* sun-diffuse foliage-albedo
                           (* canopy-share tree-sun horizon-lit daylight
                              clear 0.62))))
    (+ sky-fill valley-bounce ground-bounce canopy-bounce)))

;;; The skylight left inside a crown. LEAST is what its darkest leaf gets.
(define-shader-function crown-shade (least ao near-canopy)
  (mix (* least (swizzle near-canopy :w)) 1.0 ao))

;;; The sky each place can see. Around the eye the forest's own crowns
;;; shade it at two metres a cell (NEAR-CANOPY-BAKE). That map lies under
;;; the world's in one sheet, so no shader needs another texture. Without
;;; it the sheet is the world's alone.
(define-shader-abstraction read-sky-gi (sky sampler uv)
  `(if (<= (swizzle near-canopy :z) 0.0)
       (sample-level ,sky ,sampler ,uv 0.0)
       (let* ((sg-inv (swizzle world-gi :xy))
              (sg-lap (- ,uv (floor ,uv)))
              (sg-far (sample-level ,sky ,sampler
                        (vec2 (swizzle sg-lap :x)
                              (/ (clamp (* 1024.0 (swizzle sg-lap :y))
                                        0.5 1023.5)
                                 1280.0))
                        0.0))
              (sg-off (- ,uv (* (swizzle near-canopy :xy) sg-inv)))
              (sg-at (/ (- sg-off (floor sg-off)) (* 512.0 sg-inv)))
              (sg-out (* 512.0 (max (abs (- (swizzle sg-at :x) 0.5))
                                    (abs (- (swizzle sg-at :y) 0.5)))))
              (sg-px (clamp (* 256.0 sg-at) (vec2 0.5 0.5)
                            (vec2 255.5 255.5))))
         (if (>= sg-out 240.0)
             sg-far
             (mix (sample-level ,sky ,sampler
                    (/ (+ sg-px (vec2 0.0 1024.0)) (vec2 1024.0 1280.0))
                    0.0)
                  sg-far (smoothstep 170.0 240.0 sg-out))))))

;;; Samples the RGBA8 canopy sheet at UV and 20 m into the blocking forest
;;; wall (-BENT), returning (closure, optical-density, autumn-warmth).
(define-shader-abstraction read-canopy-wall (canopy sampler uv gi-sample
                                             world-gi)
  `(let* ((cw-here (sample-level ,canopy ,sampler ,uv 0.0))
          (cw-bx (* (decode-signed-gi (swizzle ,gi-sample :x))
                    (swizzle ,world-gi :z)))
          (cw-bz (* (decode-signed-gi (swizzle ,gi-sample :y))
                    (swizzle ,world-gi :z)))
          (cw-wall (sample-level ,canopy ,sampler
                                 (- ,uv (* (vec2 cw-bx cw-bz) 20.0
                                           (swizzle ,world-gi :xy)))
                                 0.0)))
     (vec3 (swizzle cw-here :x)
           (swizzle cw-here :z)
           (max (swizzle cw-here :w) (swizzle cw-wall :w)))))

;;; A fire's light on a surface: falling off with the square of the
;;; distance and gone at its reach, wrapped a little round the form so a
;;; trunk or a face is not cut in half.  Nothing shadows it.
(define-shader-function fire-light (lamp lamp-color world normal)
  (let* ((to (- (swizzle lamp :xyz) world))
         (d2 (dot to to))
         (reach (max (swizzle lamp :w) 0.001))
         (within (clamp (- 1.0 (/ d2 (* reach reach))) 0.0 1.0))
         (facing (clamp (/ (+ (dot normal (/ to (sqrt (max d2 0.0001)))) 0.3)
                           1.3)
                        0.0 1.0)))
    (* (swizzle lamp-color :xyz)
       (* within within facing (/ 1.0 (+ 1.0 (* 0.5 d2)))
          (step 0.001 (swizzle lamp :w))))))

;;; A broad pool below the horizon and a longer, narrower throwing lobe.
;;; Dipping removes the latter and shields the eyes of approaching drivers.
(define-shader-function beam-profile (delta axis)
  (let* ((forward (swizzle axis :xyz))
         (z (dot forward delta))
         (off (- delta (* forward z)))
         (slope (/ off (max 0.35 z)))
         (y (swizzle slope :y))
         (wide (+ (dot slope slope) (* 2.0 y y)))
         (low (* (- 1.0 (smoothstep 0.02 0.38 wide))
                 (- 1.0 (smoothstep -0.035 0.004 y))))
         (high (* (step 1.5 (swizzle axis :w))
                  (- 1.0 (smoothstep 0.004 0.089 wide)))))
    (* (smoothstep 0.0 0.4 z) (+ low (* 1.65 high)))))

(define-shader-function local-beam (delta source axis)
  (let* ((d2 (dot delta delta))
         (r (swizzle source :w))
         (fade (max 0.0 (- 1.0 (/ d2 (* r r)))))
         (outward (/ delta (sqrt (max d2 0.0001))))
         (bore (< (swizzle axis :w) -2.5))
         (alignment (if bore (- 0.0 (swizzle outward :y))
                        (dot outward (swizzle axis :xyz))))
         ;; Tunnel lamps carry a wall normal. The road fixtures hang
         ;; over the centre. Rail fixtures alternate between the two
         ;; walls, each 2.91 m from the centre of a narrower vault.
         (inside
           (only-where bore 1.0
             (let* ((rail (< (swizzle axis :w) -3.5))
                    (across (+ (dot delta (swizzle axis :xyz))
                               (if rail 2.91 0.0)))
                    (wall (if rail 3.70 4.32))
                    (roof (if rail 3.16 0.55)))
               (* (- 1.0 (smoothstep wall (+ wall 0.19) (abs across)))
                  (- 1.0 (smoothstep roof (+ roof 0.30) (swizzle delta :y)))))))
         (spill (smoothstep -0.36 0.56 alignment))
         ;; A pendant's lip cuts off the upper hemisphere. Let a little
         ;; warm reflected light reach the vaulted birch above it.
         (shade (mix 0.085 1.15 (smoothstep -0.22 0.42 alignment)))
         (power (if (> (swizzle axis :w) 0.5)
                    (/ (* 6.0 (beam-profile delta axis)) (+ 1.0 (* 0.006 d2)))
                    (/ (if (< (swizzle axis :w) -1.5) shade
                           (if (< (swizzle axis :w) 0.0) 1.0 (* 3.0 spill)))
                       (+ 1.0 (* 0.65 d2))))))
    (vec4 outward (* power fade fade inside))))

(define-shader-function beam-fill (beam axis normal view wet)
  (let* ((outward (swizzle beam :xyz))
         (cosine (dot normal outward))
         ;; Keep the broad wrap for room lights. A headlamp skims the road:
         ;; lift grazing incidence without lighting the backs of ridges.
         (diffuse (if (> (swizzle axis :w) 0.5)
                      (sqrt (max 0.0 (- 0.04 cosine)))
                      (max 0.0 (- 0.25 cosine))))
         (bounce (- outward (* normal (* 2.0 cosine))))
         (sheen (* wet 1.7 (expt (max 0.0 (dot view bounce)) 32.0))))
    (* (swizzle beam :w) (+ diffuse sheen))))

(define-shader-function local-fill (delta source axis normal view wet)
  (beam-fill (local-beam delta source axis) axis normal view wet))

(define-shader-abstraction lamp-light (lamp tint point normal)
  `(lamp-light-on ,lamp ,tint ,point ,normal (swizzle light-grid :w)))

;;; A local film of water and the weather can both supply sheen.
;;; Reuse the same grid walk for terrain, foliage and finished timber.
(define-shader-abstraction lamp-light-on (lamp tint point normal wet)
  `(+ (fire-light ,lamp ,tint ,point ,normal)
      (lamp-grid (- (swizzle camera-position :xyz) ,point) ,normal ,wet nil)))

(define-shader-abstraction lamp-grid (to-eye normal wet finish
                                      &optional (response 'ground-beam))
  `(let* ((lg-side (swizzle light-grid :x))
          (lg-eye ,to-eye)
          (lg-half (* 0.5 lg-side))
          (lg-cell (floor (- (vec2 lg-half lg-half)
                             (* (swizzle lg-eye :xz) (swizzle light-grid :y)))))
          (lg-x (swizzle lg-cell :x)) (lg-z (swizzle lg-cell :y)))
     (only-where (and (>= (min lg-x lg-z) 0.0) (< (max lg-x lg-z) lg-side))
         (vec3 0.0 0.0 0.0)
       (let* ((lg-span (buffer-element light-data (uint (+ lg-x (* lg-side lg-z))))))
         (counted-fold (li (uint (swizzle lg-span :y)) fill (vec3 0.0 0.0 0.0))
           (let* ((entry (buffer-element light-data (+ li (uint (swizzle lg-span :x)))))
                  (base (uint (swizzle entry :x)))
                  (source (buffer-element light-data base))
                  (axis (buffer-element light-data (+ base (uint 1))))
                  (rgb (buffer-element light-data (+ base (uint 2))))
                  ;; The grid stores source minus eye. The point is
                  ;; already relative to the same eye with opposite sign.
                  (delta (- (* -1.0 lg-eye) (swizzle source :xyz))))
             (+ fill (* (swizzle rgb :xyz)
                        ,(if finish
                             `(,response (local-beam delta source axis)
                                         axis ,normal (normalize lg-eye)
                                         ,wet ,finish)
                             `(local-fill delta source axis ,normal
                                          (normalize lg-eye) ,wet))))))))))

;;; Haze warmed toward the sun and faintly blue away from it.
(define-shader-function warmed-fog (fog-color view sun)
  (let* ((daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.10 0.52 (swizzle sun :y)))))
         (toward (max (dot view sun) 0.0))
         (horizon (expt (max (- 1.0 (abs (swizzle view :y))) 0.0) 3.0))
         (sun-color (mix (srgb (vec3 1.0 0.96 0.84)) (srgb (vec3 1.0 0.56 0.26))
                         golden))
         (away (max (* -1.0 (dot view sun)) 0.0))
         (base (* fog-color (mix (vec3 1.0 1.0 1.0) (vec3 0.94 0.98 1.06)
                                 (* 0.45 (* away daylight))))))
    (+ base (* sun-color
               (* daylight
                  (+ (* (expt toward 5.0) (+ 0.06 (* 0.18 golden)))
                     (* (expt toward 24.0) (+ 0.04 (* 0.14 golden))))
                  (+ 0.35 (* 0.65 horizon)))))))

;;; Pure-arithmetic 2D value noise for organic wind-drifted valley mist banks
;;; and tendrils (shared by terrain haze and sky horizon mist).
(define-shader-function mist-hash2 (p)
  (let* ((p3 (fract (* (vec3 (swizzle p :x) (swizzle p :y) (swizzle p :x))
                       0.1031)))
         (s (dot p3 (+ (swizzle p3 :yzx) (vec3 33.33 33.33 33.33))))
         (q (+ p3 (vec3 s s s))))
    (fract (* (+ (swizzle q :x) (swizzle q :y)) (swizzle q :z)))))

(define-shader-function mist-noise2 (p)
  (let* ((i (floor p))
         (f0 (fract p))
         (f (* f0 (* f0 (- (vec2 3.0 3.0) (* f0 2.0)))))
         (a (mist-hash2 i))
         (b (mist-hash2 (+ i (vec2 1.0 0.0))))
         (c (mist-hash2 (+ i (vec2 0.0 1.0))))
         (d (mist-hash2 (+ i (vec2 1.0 1.0)))))
    (mix (mix a b (swizzle f :x)) (mix c d (swizzle f :x)) (swizzle f :y))))

;;; Two-octave slow-drifting domain-warped mist banks (~520 m pools warped into
;;; ~140 m wind-sheared curtains) so valley mist parts and billows naturally.
(define-shader-function mist-banks (xz time)
  (let* ((drift-a (* (vec2 1.1 0.45) time))
         (drift-b (* (vec2 2.2 -0.80) time))
         (n-pool (mist-noise2 (* (+ xz drift-a) 0.0019)))
         (warp (vec2 (* (- n-pool 0.5) 1.15) (* (- n-pool 0.5) 0.55)))
         (n-wisp (mist-noise2 (+ (* (+ xz drift-b) 0.0072) warp)))
         (raw (+ (* 0.60 n-pool) (* 0.40 n-wisp)))
         (shaped (smoothstep 0.18 0.84 raw)))
    (clamp (+ 0.22 (* 1.56 shaped)) 0.20 1.78)))

;;; Exact overflow-safe analytical integral of exp(-h) along a ray between
;;; non-negative scaled heights HC and HW: (exp(-hc) - exp(-hw)) / (hw - hc).
(define-shader-function mist-height-integral (hc hw)
  (let* ((dh (- hw hc))
         (ehc (exp (* -1.0 (min hc 24.0))))
         (ehw (exp (* -1.0 (min hw 24.0)))))
    (if (> (abs dh) 0.002)
        (/ (- ehc ehw) dh)
        (exp (* -0.5 (min (+ hc hw) 48.0))))))

;;; Physically lit luminous valley mist radiance: anisotropic dual-lobe solar
;;; Mie glow toward low sun, velvety cool Nordic blue-slate opposite the sun,
;;; sunlit mist crests vs cool shadowed valley depths, and quiet night mist.
(define-shader-function mist-inscatter (fog-color view sun crest)
  (let* ((daylight (smoothstep -0.08 0.16 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.06 0.38 (swizzle sun :y)))))
         (toward (max (dot view sun) 0.0))
         (away (max (* -1.0 (dot view sun)) 0.0))
         ;; Cool Nordic glacial-blue shadow side, luminous warm-neutral crest.
         (cool-tint (mix (vec3 1.0 1.0 1.0) (vec3 0.86 0.94 1.10)
                         (* away daylight 0.65)))
         (crest-lift (mix 0.90 1.16 (clamp crest 0.0 1.0)))
         (base (* fog-color cool-tint (mix 0.88 crest-lift daylight)))
         ;; Dual-lobe solar Mie forward scatter: blazing apricot/gold at dawn
         ;; and sunset, crisp luminous silver-cream by midday.
         (mie-tint (mix (srgb (vec3 1.0 0.97 0.90))
                        (srgb (vec3 1.0 0.60 0.28))
                        golden))
         ;; Droplets are white. The low sun colours them only close around
         ;; itself: amber mist over dark spruces would turn them brown.
         (pale-tint (mix (srgb (vec3 1.0 0.97 0.90))
                         (srgb (vec3 1.0 0.90 0.76))
                         golden))
         (mie (+ (* pale-tint (* (expt toward 3.0) (+ 0.16 (* 0.40 golden))))
                 (* mie-tint (* (expt toward 16.0)
                                (+ 0.16 (* 0.72 golden)))))))
    (+ base (* mie (* daylight (+ 0.45 (* 0.55 crest)))))))

;;; Exponential valley mist anchored to the basin floor. Integrate the
;;; weather layers and naturally occurring vapour along the same ray.
(define-shader-function valley-mist
    (fogged world camera fog-color sun relief view distance vapor-range)
  (let* ((sea (swizzle relief :x))
         (land-relief (max (swizzle relief :y) 1.0))
         (time (swizzle relief :z))
         (weather-mist (swizzle relief :w))
         (y0 (+ sea (* 0.03 land-relief)))
         (scale-h (clamp (* land-relief 0.145) 38.0 95.0))
         (hc (max (/ (- (swizzle camera :y) y0) scale-h) 0.0))
         (hw (max (/ (- (swizzle world :y) y0) scale-h) 0.0))
         (h-int (mist-height-integral hc hw))
         ;; Natural dawn/golden-hour lowland lake vapor even on clear/fair days,
         ;; plus delicate pooling river-basin mist ribbons in authored mist.
         (daylight (smoothstep -0.04 0.16 (swizzle sun :y)))
         (dawn-boost (- 1.0 (* 0.62 (smoothstep 0.14 0.45 (swizzle sun :y)))))
         (h-int-low (mist-height-integral (* hc 1.55) (* hw 1.55)))
         (h-int-basin (mist-height-integral (* hc 2.35) (* hw 2.35)))
         (vapor-base (* 0.00028 daylight (+ 0.42 (* 0.95 dawn-boost))
                        vapor-range h-int-low distance))
         (weather-tau (* weather-mist 0.0040 distance h-int))
         (basin-tau (* weather-mist 0.0055 distance h-int-basin))
         (raw-tau (+ weather-tau basin-tau vapor-base))
         ;; Sample slow-drifting world-space mist banks near the valley segment
         ;; only when the ray actually traverses meaningful mist optical depth.
         (sample-t (clamp (/ (max hc 0.25) (+ hc hw 0.5)) 0.20 0.85))
         (sample-xz (mix (swizzle camera :xz) (swizzle world :xz) sample-t))
         (banks (only-where (> raw-tau 0.008) 1.0 (mist-banks sample-xz time)))
         (ribbons (smoothstep 0.62 1.35 banks))
         (tau-weather (+ (* weather-tau banks) (* basin-tau ribbons)))
         (tau-vapor (* vapor-base (+ 0.50 (* 0.50 banks))))
         (mist-weather (clamp (- 1.0 (exp (* -1.0 tau-weather))) 0.0 0.94))
         (mist-vapor (clamp (- 1.0 (exp (* -1.0 tau-vapor))) 0.0 0.36))
         (total-mist (clamp (max mist-weather mist-vapor) 0.0 0.94))
         (crest (smoothstep 0.0 1.8 (+ (min hc hw) (* 0.45 (abs (- hw hc))))))
         (mist-col (only-where (> total-mist 0.004) (swizzle fog-color :xyz)
                     (mist-inscatter (swizzle fog-color :xyz) view sun crest))))
    (mix fogged mist-col total-mist)))

;;; The haze over a point at a distance, coloured for the view direction,
;;; followed by analytically height-integrated drifting valley mist so high
;;; alpine ridges soar crisp above luminous pooling valley fog seas.
(define-shader-function hazed (color world camera fog-color sun relief)
  (let* ((rel (- world camera))
         (distance (sqrt (dot rel rel)))
         (view (/ rel (max distance 0.0001)))
         (sea (swizzle relief :x))
         (land-relief (max (swizzle relief :y) 1.0))
         (weather-mist (swizzle relief :w))
         (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                           (swizzle world :y) sea land-relief))
         (fogged (mix color (warmed-fog (swizzle fog-color :xyz) view sun)
                      (smoothstep 0.0 0.9 fog)))
         ;; In clear air, a short ray has neither source of mist.
         ;; Keep its distance fog and skip all three height integrals.
         (vapor-range (smoothstep 260.0 1100.0 distance)))
    (only-where (or (/= weather-mist 0.0) (> vapor-range 0.0)) fogged
      (valley-mist fogged world camera fog-color sun relief view distance
                   vapor-range))))

;;; Matching analytical valley mist layer for sky horizon rays so misty valleys
;;; dissolve seamlessly into the sky with identical Mie scatter and height falloff.
(define-shader-function mist-sky-blend (color ray eye fog-color sun relief)
  (let* ((sea (swizzle relief :x))
         (land-relief (max (swizzle relief :y) 1.0))
         (weather-mist (swizzle relief :w))
         (y0 (+ sea (* 0.03 land-relief)))
         (scale-h (clamp (* land-relief 0.145) 38.0 95.0))
         (hc (max (/ (- (swizzle eye :y) y0) scale-h) 0.0))
         (ehc (exp (* -1.0 (min hc 24.0))))
         (rise (max (swizzle ray :y) 0.0))
         ;; Ray-integral to infinity through exp(-(y - y0) / scale_h):
         ;; path length inside layer is scale_h / max(sin_elev, 0.035).
         (sky-path (/ scale-h (max rise 0.035)))
         (weather-tau (* weather-mist 0.0042 sky-path ehc
                         (- 1.0 (smoothstep 0.04 0.34 rise))))
         (daylight (smoothstep -0.04 0.16 (swizzle sun :y)))
         (dawn-boost (- 1.0 (* 0.62 (smoothstep 0.14 0.45 (swizzle sun :y)))))
         (vapor-tau (* 0.00024 daylight (+ 0.42 (* 0.95 dawn-boost))
                       (/ (* scale-h 0.68) (max rise 0.035))
                       (exp (* -1.45 (min hc 16.0)))
                       (- 1.0 (smoothstep 0.02 0.20 rise))))
         (mist-w (clamp (- 1.0 (exp (* -1.0 weather-tau))) 0.0 0.94))
         (vapor-w (clamp (- 1.0 (exp (* -1.0 vapor-tau))) 0.0 0.36))
         (total (clamp (max mist-w vapor-w) 0.0 0.94))
         (crest (smoothstep 0.0 0.14 rise))
         (mist-col (only-where (> total 0.004) (swizzle fog-color :xyz)
                     (mist-inscatter (swizzle fog-color :xyz) ray sun crest))))
    (mix color mist-col total)))

;;; Where a world point falls in the sun's shadow map: (u, v, depth).  The
;;; light matrix is Metal's clip convention, y up.
(define-shader-function sun-map-coordinate (sun-view world)
  (let* ((l (* sun-view (vec4 world 1.0))))
    (vec3 (+ (* (swizzle l :x) 0.5) 0.5) (- 0.5 (* (swizzle l :y) 0.5))
          (swizzle l :z))))

;;; How that place moves with a step along a direction: the sun's view is
;;; orthographic, so a ray's places in the map lie along a line.
(define-shader-function sun-map-direction (sun-view direction)
  (let* ((l (* sun-view (vec4 direction 0.0))))
    (vec3 (* (swizzle l :x) 0.5) (* (swizzle l :y) -0.5) (swizzle l :z))))

;;; 1 inside the map, 0 beyond it, where the sun is unshadowed.
(define-shader-function inside-sun-map (at)
  (* (step 0.0 (swizzle at :x)) (step (swizzle at :x) 1.0)
     (step 0.0 (swizzle at :y)) (step (swizzle at :y) 1.0)
     (step 0.0 (swizzle at :z)) (step (swizzle at :z) 1.0)))

;;; One atlas holds the near and far cascades and a magnified window
;;; about the camera. All three tiles are the full height of the atlas.
;;; Select a single set of comparison taps, stippling the seams.

(define-shader-function tree-mix (value)
  (let* ((a (* (logxor value (shift-right value (uint 16))) (uint #x7feb352d)))
         (b (* (logxor a (shift-right a (uint 15))) (uint #x846ca68b))))
    (logxor b (shift-right b (uint 16)))))

;;; Integer-hashed world-locked dither strictly inside (0, 1) so large world
;;; coordinates never overflow float32 trig and near-weight == 0 can never
;;; select the near cascade.
(define-shader-function shadow-dither (world)
  (let* ((p (floor (* world 3.0)))
         (ix (uint (int (swizzle p :x))))
         (iy (uint (int (swizzle p :y))))
         (iz (uint (int (swizzle p :z))))
         (h (tree-mix (logxor (* ix (uint #x9e3779b9))
                              (* iy (uint #x85ebca6b))
                              (* iz (uint #xc2b2ae35))))))
    (/ (+ (float (logand h (uint #x00ffffff))) 0.5) 16777216.0)))

;;; How far from a cascade's centre a point falls: 0 there, 1 at its edge.
(define-shader-function cascade-edge (at)
  (* 2.0 (max (abs (- (swizzle at :x) 0.5)) (abs (- (swizzle at :y) 0.5)))))

(define-shader-struct sun-place (at :vec4) (trust :float))

;;; Choose one tile. The inset shares the near map's depth but has
;;; at least six times the resolution. Keep receiver bias in proportion
;;; to the filter footprint, even for the low afternoon sun.
(define-shader-function sun-cascade-at (near-at far-at world bias shadow window)
  (let* ((dither (shadow-dither (* (if (< (cascade-edge near-at) 0.8)
                                        8.0 1.0) world)))
         (near-weight (* (- 1.0 (smoothstep 0.86 0.96 (cascade-edge near-at)))
                         (inside-sun-map near-at)))
         (near (if (> near-weight dither) 1.0 0.0))
         (zoom (swizzle window :zw))
         (inset (+ (vec2 0.5 0.5)
                   (* (- (swizzle near-at :xy) (swizzle window :xy)) zoom)))
         (edge (cascade-edge (vec3 inset 0.0)))
         ;; At maximum zoom the outer tree tap reaches 16.33 texels.
         ;; End the fade with 20.48 columns to spare on the narrow axis.
         (fine (* near (if (> (- 1.0 (smoothstep 0.82 0.96 edge)) dither)
                           1.0 0.0)))
         ;; A far depth scale of zero says the far cascade is off.
         (far-weight (* (- 1.0 (smoothstep 0.75 0.97 (cascade-edge far-at)))
                        (inside-sun-map far-at)
                        (step 0.0000001 (swizzle shadow :w))))
         (at (mix far-at near-at near))
         (uv (vec2 (* 0.4 (+ (swizzle at :x) (- 1.0 near))) (swizzle at :y)))
         (tight (vec2 (+ 0.8 (* 0.2 (swizzle inset :x))) (swizzle inset :y)))
         (depth-bias (mix (* (+ (* bias 1.5) 0.5) (swizzle shadow :w))
                          (* bias (swizzle shadow :z)
                             (mix 1.0 (mix (/ 1.0 (max 1.0 (swizzle zoom :y))) 1.0
                                           (smoothstep 0.4 1.5 bias)) fine))
                          near)))
    (make-sun-place
     :at (vec4 (mix uv tight fine) (- (swizzle at :z) depth-bias) fine)
     :trust (* (swizzle shadow :x) (mix far-weight 1.0 near)))))

(define-shader-function sun-cascade (world eye bias near-view far-view shadow
                                    window)
  (let* ((rel (- world eye)))
    (sun-cascade-at (sun-map-coordinate near-view rel)
                    (sun-map-coordinate far-view rel)
                    world bias shadow window)))

;;; One comparison tap DX, DY texels from a place. A texel is 1/2.5
;;; as wide in u as in v throughout the atlas.
(define-shader-function sun-tap-at (place dx dy texel)
  (let* ((at (sun-place-at place)))
    (vec3 (+ (swizzle at :x) (* 0.4 dx texel)) (+ (swizzle at :y) (* dy texel))
          (swizzle at :z))))

(define-shader-abstraction shadow-tap (map compare place dx dy)
  `(let* ((tap (sun-tap-at ,place ,dx ,dy (swizzle shadow :y))))
     (sample-compare ,map ,compare (swizzle tap :xy) (swizzle tap :z))))

(define-shader-abstraction shadow-pair (map compare place axis)
  `(let* ((d ,axis))
     (* 0.5 (+ (shadow-tap ,map ,compare ,place (swizzle d :x) (swizzle d :y))
               (shadow-tap ,map ,compare ,place (* -1.0 (swizzle d :x))
                           (* -1.0 (swizzle d :y)))))))

(define-shader-abstraction shadow-disk (map compare place axis)
  `(let* ((across (* (vec2 -1.0 1.0) (swizzle ,axis :yx))))
     (* 0.5 (+ (shadow-pair ,map ,compare ,place ,axis)
               (shadow-pair ,map ,compare ,place across)))))

;;; A stationary five-texel tent for fine silhouettes. In one dimension
;;; the weights 1,2,3,2,1 cover six texels after bilinear interpolation.
;;; Sum each consecutive pair and put a comparison at its barycentre.
;;; The separable product needs nine bilinear comparisons. Weights and
;;; offsets change together so crossing a texel never moves the kernel.
(define-shader-function tent-weights (s)
  (vec3 (- 3.0 (* 2.0 s)) 5.0 (+ 1.0 (* 2.0 s))))

(define-shader-function tent-offsets (s weights)
  (- (vec3 (- (/ (- 2.0 s) (swizzle weights :x)) 2.0)
           (* 0.2 (+ 2.0 s))
           (+ 2.0 (/ s (swizzle weights :z)))) (vec3 s s s)))

(define-shader-abstraction shadow-row (map compare place weight x dy)
  `(dot ,weight
        (vec3 (shadow-tap ,map ,compare ,place (swizzle ,x :x) ,dy)
              (shadow-tap ,map ,compare ,place (swizzle ,x :y) ,dy)
              (shadow-tap ,map ,compare ,place (swizzle ,x :z) ,dy))))

(define-shader-abstraction shadow-tent (map compare place wx wy x y)
  `(* (/ 1.0 81.0)
      (dot ,wy
           (vec3 (shadow-row ,map ,compare ,place ,wx ,x (swizzle ,y :x))
                 (shadow-row ,map ,compare ,place ,wx ,x (swizzle ,y :y))
                 (shadow-row ,map ,compare ,place ,wx ,x (swizzle ,y :z))))))

;;; Keep the larger tree penumbra in world units. Both the local and
;;; distant lookup use exactly the same footprint to isolate contact.
(define-shader-abstraction portrait-filter (map compare ground distant spread)
  `(let* ((pixel (/ (* (swizzle (sun-place-at ,ground) :xy) (vec2 2.5 1.0))
                    (swizzle shadow :y)))
          (phase (fract (- pixel (vec2 0.5 0.5))))
          (wx (tent-weights (swizzle phase :x)))
          (wy (tent-weights (swizzle phase :y)))
          (sx (tent-offsets (swizzle phase :x) wx))
          (sy (tent-offsets (swizzle phase :y) wy))
          (contact (- (shadow-tent ,map ,compare ,distant wx wy sx sy)
                      (shadow-tent ,map ,compare ,ground wx wy sx sy)))
          (trees (+ (* 0.38 (shadow-disk ,map ,compare ,distant
                                         (* ,spread (vec2 0.46 0.21))))
                    (* 0.38 (shadow-disk ,map ,compare ,distant
                                         (* ,spread (vec2 -0.27 0.89))))
                    (* 0.24 (shadow-disk ,map ,compare ,distant
                                         (* ,spread (vec2 0.62 1.12)))))))
     (* (- 1.0 contact) trees)))

;;; Fit a quadratic spline to the four bilinear comparisons. With
;;; s in [-.5,.5] from the nearest texel centre, a pair at opposite
;;; offsets .25+s*s has outer weights .5*(.5-s)^2 and .5*(.5+s)^2.
;;; The result follows moving edges in either direction without
;;; changing the split depth or rotating the pattern over time.
(define-shader-abstraction object-filter (map compare place distant)
  `(let* ((pixel (/ (* (swizzle (sun-place-at ,place) :xy) (vec2 2.5 1.0))
                    (swizzle shadow :y)))
          (s (- (fract pixel) (vec2 0.5 0.5)))
          (extent (+ (vec2 0.25 0.25) (* s s)))
          (other (* extent (vec2 -1.0 1.0)))
          (contact (* 0.5 (- (+ (shadow-pair ,map ,compare ,distant extent)
                                  (shadow-pair ,map ,compare ,distant other))
                               (+ (shadow-pair ,map ,compare ,place extent)
                                  (shadow-pair ,map ,compare ,place other)))))
          (trees (shadow-disk ,map ,compare ,distant (vec2 2.42 1.38))))
     (* (- 1.0 contact) trees)))

;;; Subtract the receiver's visibility from the visibility a few metres
;;; toward the sun to isolate nearby occluders. Filter the light beyond
;;; them over a wider disk. Varying the split over the resolve cycle
;;; opens the penumbra gradually, with no separate blocker search.
(define-shader-abstraction sun-filter (map compare place spread &optional pixel)
  `(let* ((at (sun-place-at ,place)))
     (if (> (swizzle at :w) 0.5)
         ;; A close receiver can span dozens of pixels per shadow texel.
         ;; Give those pixels their own strata where the raster position
         ;; is available. The inset grid otherwise prints across the dirt.
         (let* ((grid ,(or pixel
                        '(/ (* (swizzle at :xy) (vec2 10.0 4.0))
                            (swizzle shadow :y))))
                (phase (temporal-ign (floor grid) temporal))
                (turn (* 3.14159265 phase))
                (axis (vec2 (cos turn) (sin turn)))
                (split (+ 1.6 (* 9.0 (fract (+ 0.3 (* phase 3.0))))))
                (distant (make-sun-place
                          :at (- at (vec4 0.0 0.0 (* split (swizzle shadow :z))
                                         0.0))
                          :trust 1.0))
                (close (* 0.58 axis))
                (wide (* (+ 1.4 (* 0.40 split)) axis))
                (contact (- (shadow-pair ,map ,compare distant close)
                            (shadow-pair ,map ,compare ,place close))))
           (* (- 1.0 contact) (shadow-disk ,map ,compare distant wide)))
         (let* ((base (vec2 ,spread ,spread)))
           (shadow-disk ,map ,compare ,place base)))))

;;; -- cloud shadows ------------------------------------------------------
;;;
;;; The cumulus deck's shadow on the land.  Each frame CLOUD-SHADOW-COMPUTE
;;; (sky.lisp) marches the sky's own clouds along the key light from a
;;; 256x256 grid of points on the cloud base and keeps the light that gets
;;; through in CLOUD-SHADE, a buffer every sunlit program binds at 10.  A
;;; place on the ground follows the light up to the cloud base and reads
;;; the grid there, so the shade lands where the clouds overhead put it
;;; and slides across the hills as they drift.

;;; Where the key light from WORLD meets the cloud base, 1350 m up, in
;;; metres.
(define-shader-function cloud-base-entry (world key)
  (let* ((rise (max (swizzle key :y) 0.05))
         (below (max (- 1350.0 (swizzle world :y)) 0.0)))
    (+ (swizzle world :xz) (* (swizzle key :xz) (/ below rise)))))

;;; The fraction of the key light the clouds let through to WORLD, eased to
;;; 1 toward the grid's edge and wherever the frame shows no cloud shadow.
(define-shader-abstraction cloud-lit (world)
  `(only-where (> (swizzle cloud-shadow :w) 0.0) 1.0
     (let* ((cs-grid (- (* (- (cloud-base-entry ,world
                                                (swizzle sun-direction :xyz))
                              (swizzle cloud-shadow :xy))
                           (swizzle cloud-shadow :z))
                        (vec2 0.5 0.5)))
            (cs-last 254.0)
            (cs-cell (clamp (floor cs-grid) (vec2 0.0 0.0)
                            (vec2 cs-last cs-last)))
            (cs-f (clamp (- cs-grid cs-cell) (vec2 0.0 0.0) (vec2 1.0 1.0)))
            (cs-i (+ (* (uint (int (swizzle cs-cell :y)))
                        (uint 256))
                     (uint (int (swizzle cs-cell :x)))))
            (cs-a (buffer-element cloud-shade cs-i))
            (cs-b (buffer-element cloud-shade (+ cs-i (uint 1))))
            (cs-c (buffer-element cloud-shade
                                  (+ cs-i (uint 256))))
            (cs-d (buffer-element cloud-shade
                                  (+ cs-i (uint 257))))
            (cs-t (mix (mix cs-a cs-b (swizzle cs-f :x))
                       (mix cs-c cs-d (swizzle cs-f :x))
                       (swizzle cs-f :y)))
            (cs-half 128.0)
            (cs-edge (/ (max (abs (- (swizzle cs-grid :x) cs-half))
                             (abs (- (swizzle cs-grid :y) cs-half)))
                        cs-half))
            (cs-show (* (swizzle cloud-shadow :w)
                        (- 1.0 (smoothstep 0.82 0.98 cs-edge)))))
       (mix 1.0 cs-t cs-show))))

;;; Close terrain is tessellated at the finest spacing. A metre-scale
;;; receiver offset there skips right through benches and low stonework.
;;; Ease back to the coarse terrain allowance as its mesh coarsens.
(define-shader-function ground-shadow-bias (distance coarse)
  (* coarse (mix 0.065 1.0 (smoothstep 18.0 85.0 distance))))

;;; The fraction of sun reaching WORLD. Outside the inset the four
;;; comparison taps are SPREAD texels apart. BIAS is in metres along
;;; the light.
(define-shader-abstraction sun-lit (map compare world bias spread)
  `(* (cloud-lit ,world)
      (sun-lit-cascades ,map ,compare ,world ,bias ,spread)))

;;; Positions already relative to the camera stay relative through both
;;; light projections. Subtracting the eye again after adding it causes
;;; millimetre steps in the shadow of a close face on a large map.
(define-shader-abstraction sun-lit-relative (map compare rel world bias spread)
  `(let* ((place (sun-cascade-at (sun-map-coordinate sun-view ,rel)
                                 (sun-map-coordinate sun-view-far ,rel)
                                 ,world ,bias shadow sun-detail))
          (at (sun-place-at place))
          (zoom (swizzle sun-detail :w))
          (fine (> (swizzle at :w) 0.5))
          ;; The filter matches the inset grid. A second range switch
          ;; changes the penumbra partway across a single moving body.
          (portrait (> zoom 8.0))
          (taps (only-where (> (sun-place-trust place) 0.0) 1.0
                  (if fine
                      (let* ((wide (* 0.135 zoom))
                             (depth (* (if portrait 1.6 4.0)
                                       (swizzle shadow :z)))
                             (distant (make-sun-place
                                        :at (- at (vec4 0.0 0.0 depth 0.0))
                                        :trust 1.0)))
                        (if portrait
                            (portrait-filter ,map ,compare place distant wide)
                            (object-filter ,map ,compare place distant)))
                      (shadow-disk ,map ,compare place
                                   (vec2 ,spread ,spread))))))
     (* (cloud-lit ,world) (mix 1.0 taps (sun-place-trust place)))))

;;; As SUN-LIT, without the clouds.
(define-shader-abstraction sun-lit-cascades (map compare world bias spread)
  `(let* ((sun-place (sun-cascade ,world (swizzle camera-position :xyz) ,bias
                                  sun-view sun-view-far shadow sun-detail))
          (sun-taps (only-where (> (sun-place-trust sun-place) 0.0) 1.0
                      (sun-filter ,map ,compare sun-place ,spread))))
     (mix 1.0 sun-taps (sun-place-trust sun-place))))

;;; As SUN-LIT, returning (lit, cascade-trust) so distant canopy attenuation
;;; can hand off cleanly where the shadow cascades end. Interpolate
;;; camera-relative positions. The absolute position is for the cloud
;;; field and dither only, never for a millimetre receiver offset.
(define-shader-abstraction sun-lit-with-trust (map compare rel world bias spread
                                               &optional pixel)
  `(let* ((sun-place (sun-cascade-at (sun-map-coordinate sun-view ,rel)
                                     (sun-map-coordinate sun-view-far ,rel)
                                     ,world ,bias shadow sun-detail))
          (sun-taps (only-where (> (sun-place-trust sun-place) 0.0) 1.0
                      (sun-filter ,map ,compare sun-place ,spread ,pixel)))
          (sun-trust (sun-place-trust sun-place)))
     (vec2 (* (cloud-lit ,world) (mix 1.0 sun-taps sun-trust)) sun-trust)))

;;; As SUN-LIT, from a single tap.
(define-shader-abstraction sun-lit-once (map compare world bias)
  `(let* ((sun-place (sun-cascade ,world (swizzle camera-position :xyz) ,bias
                                  sun-view sun-view-far shadow sun-detail)))
     (* (cloud-lit ,world)
        (mix 1.0 (shadow-tap ,map ,compare sun-place 0.0 0.0)
             (sun-place-trust sun-place)))))

;;; As SUN-LIT-WITH-TRUST, from a single tap for far terrain and fine blades.
(define-shader-abstraction sun-lit-once-with-trust (map compare rel world bias)
  `(let* ((sun-place (sun-cascade-at (sun-map-coordinate sun-view ,rel)
                                     (sun-map-coordinate sun-view-far ,rel)
                                     ,world ,bias shadow sun-detail))
          (sun-trust (sun-place-trust sun-place))
          (sun-tap (shadow-tap ,map ,compare sun-place 0.0 0.0)))
     (vec2 (* (cloud-lit ,world) (mix 1.0 sun-tap sun-trust)) sun-trust)))

;;; As SUN-LIT-ONCE, for marches that read it many times and know where
;;; each step falls in the two cascades' maps; without the clouds, which
;;; the shafts' march does not bind.
(define-shader-abstraction sun-lit-once-at (map compare near-at far-at world
                                            bias)
  `(let* ((sun-place (sun-cascade-at ,near-at ,far-at ,world ,bias
                                     shadow sun-detail)))
     (mix 1.0 (shadow-tap ,map ,compare sun-place 0.0 0.0)
          (sun-place-trust sun-place))))

;;; -- noise ----------------------------------------------------------------

;;; Integer-hashed 2D lattice noise: immune to float32 trig overflow at
;;; 100+ km world coordinates where sin(dot(p, ...)) collapses to bands.
(define-shader-function hash12 (p)
  (let* ((ix (uint (int (floor (swizzle p :x)))))
         (iy (uint (int (floor (swizzle p :y)))))
         (h (tree-mix (logxor (* ix (uint #x9e3779b9))
                              (* iy (uint #x85ebca6b))))))
    (/ (float (logand h (uint #x00ffffff))) 16777216.0)))

(define-shader-function tree-hash (seed lane)
  (/ (float (logand (tree-mix (logxor seed (* lane (uint #x9e3779b9))))
                    (uint #x00ffffff)))
     16777216.0))

;;; The cell of the window's INDEXth tile, row by row.
(define-shader-function window-cell (window index)
  (let* ((side (uint (swizzle window :z))))
    (+ (swizzle window :xy)
       (vec2 (float (mod index side)) (float (/ index side))))))

(define-shader-function plant-hash (cell lane)
  (/ (float (logand (tree-mix (logxor (* (swizzle cell :x) (uint #x9e3779b9))
                                      (* (swizzle cell :y) (uint #x85ebca6b))
                                      (* lane (uint #xc2b2ae35))))
                    (uint #x00ffffff)))
     16777216.0))

;;; A world cell's lattice identity; two's-complement wrap keeps negative
;;; cells well defined.
(define-shader-function cell-identity (cell)
  (uvec2 (uint (int (swizzle cell :x))) (uint (int (swizzle cell :y)))))

(define-shader-function value-noise (p)
  (let* ((i (floor p))
         (f (fract p))
         (u (* f (* f (- (vec2 3.0 3.0) (* f 2.0)))))
         (a (hash12 i))
         (b (hash12 (+ i (vec2 1.0 0.0))))
         (c (hash12 (+ i (vec2 0.0 1.0))))
         (d (hash12 (+ i (vec2 1.0 1.0)))))
    (mix (mix a b (swizzle u :x)) (mix c d (swizzle u :x)) (swizzle u :y))))

;;; Value noise with its gradient, quintic-smoothed.
(define-shader-function value-noise-gradient (p)
  (let* ((i (floor p))
         (f (fract p))
         (u (* f f f (+ (* f (- (* f 6.0) (vec2 15.0 15.0)))
                        (vec2 10.0 10.0))))
         (du (* f f (+ (* f (- f (vec2 2.0 2.0))) (vec2 1.0 1.0)) 30.0))
         (a (hash12 i))
         (b (hash12 (+ i (vec2 1.0 0.0))))
         (c (hash12 (+ i (vec2 0.0 1.0))))
         (d (hash12 (+ i (vec2 1.0 1.0))))
         (k1 (- b a))
         (k2 (- c a))
         (k3 (+ (- a b c) d)))
    (vec3 (+ a (* k1 (swizzle u :x)) (* k2 (swizzle u :y))
             (* k3 (swizzle u :x) (swizzle u :y)))
          (* (swizzle du :x) (+ k1 (* k3 (swizzle u :y))))
          (* (swizzle du :y) (+ k2 (* k3 (swizzle u :x)))))))

;;; A material boundary cut from a coarse field: a narrow blend, never
;;; narrower than a pixel of the field's own rate of change.
(define-shader-function band (value threshold)
  (let* ((width (max (+ (abs (derivative-x value)) (abs (derivative-y value)))
                     0.04)))
    (smoothstep (- threshold width) (+ threshold width) value)))

(define-shader-function fullscreen-corner (index)
  (vec2 (if (= index 1.0) 3.0 -1.0)
        (if (= index 2.0) 3.0 -1.0)))

(define-shader-function cross3 (a b)
  (- (* (swizzle a :yzx) (swizzle b :zxy)) (* (swizzle a :zxy) (swizzle b :yzx))))

;;; -- the sun's shadow -----------------------------------------------------
;;;
;;; A 2048-texel depth map over the 160 metres around the rider, rendered
;;; each frame in the sun's orthographic view (conventional depth, nearer
;;; is smaller): the terrain at native detail and the trees, each species at
;;; its coarsest tier with a smaller, porous crown.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *caster*
    '((light-view :mat4)           ; world to the sun's clip
      (focus :vec4))))             ; the map's centre; w: seconds

(define-shader shadow-clear-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)))
  (set-output clip-position
              (vec4 (fullscreen-corner (float vertex-index)) 1.0 1.0)))

(define-shader-program shadow-clear
  :vertex shadow-clear-vertex)
