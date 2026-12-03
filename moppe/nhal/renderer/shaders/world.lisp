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
    '((view-proj :mat4)            ; world to clip, unjittered
      (previous-view-proj :mat4)   ; last frame's, for motion
      (camera-position :vec4)      ; w: seconds
      (sun-direction :vec4)        ; toward the sun; w: cloud cover
      (sun-diffuse :vec4)
      (sun-specular :vec4)
      (ambient :vec4)
      (fog-color :vec4)            ; w: fog scale
      (relief :vec4)               ; sea level, land relief, previous time,
                                   ; valley mist
      (view-right :vec4)           ; right * tan(fov x / 2), for view rays
      (view-up :vec4)              ; up * tan(fov y / 2)
      (view-forward :vec4)
      (temporal :vec4)             ; scene width, height, jitter x, y (NDC)
      (temporal-blend :vec4)       ; new frame's weight, 0, output size
      (scene-extent :vec4)         ; active/cap UV scale xy, inv cap size zw
      (sun-view :mat4)             ; world to the near cascade's clip
      (shadow :vec4)               ; strength, a cascade's texel size, and
                                   ; per metre of light depth: near, far
      (sun-view-far :mat4)         ; world to the far cascade's clip
      ;; `sun-direction` is the key light, which at night is the moon.
      ;; These are the sky itself.
      (sky-sun :vec4)              ; toward the sun; w: the stars' turn
      (sky-moon :vec4)             ; toward the moon; w: its light, 0..1
      (sky-pole :vec4)             ; the celestial pole
      (lamp :vec4)                 ; a fire's place; w: its reach, metres
      (lamp-color :vec4)           ; its colour at full strength
      (world-gi :vec4))))          ; inv period xz; have gi; have closure

;;; -- shared ---------------------------------------------------------------

(define-shader-function ndc-uv (ndc)
  (vec2 (+ (* (swizzle ndc :x) 0.5) 0.5) (- 0.5 (* (swizzle ndc :y) 0.5))))

(define-shader-function clip-uv (clip)
  (ndc-uv (vec2 (/ (swizzle clip :x) (swizzle clip :w))
                (/ (swizzle clip :y) (swizzle clip :w)))))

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

;;; Broad ground linear albedo estimate by altitude, for shaders that do
;;; not bind the terrain material cache.
(define-shader-function default-bounce-albedo (world relief)
  (let* ((rise (/ (- (swizzle world :y) (swizzle relief :x))
                  (max (swizzle relief :y) 1.0)))
         (snow (smoothstep 0.54 0.78 rise)))
    (mix (srgb (vec3 0.44 0.44 0.28)) (srgb (vec3 0.88 0.91 0.96)) snow)))

;;; Unified indirect illumination: directional sky light bent away from
;;; terrain ridges and forest walls, sunlit bounce off opposite valley walls,
;;; local ground-to-underside bounce, and directional species/autumn-tinted
;;; canopy bounce (golden birch vs cool spruce).  SHADE-FILL tints only the
;;; sky lobe so warm sunlight bounce stays warm inside cool sky shadows.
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
         (local-canopy (mix 1.0 (- 1.0 (* 0.25 canopy)) (- 1.0 crown-lift)))
         (sky-open (* sky-base local-canopy))
         (sky-dir (normalize (mix world-normal bent
                                  (clamp (- 1.0 sky-open) 0.0 0.84))))
         ;; Warmer open sky toward the sun's half of the dome, cooler cobalt
         ;; opposite; flattens to neutral grey under cloud.
         (solar (clamp (+ 0.5 (* 0.5 (dot sky-dir sky-sun))) 0.0 1.0))
         (sky-tint (mix (mix (vec3 0.88 0.95 1.12) (vec3 1.16 1.05 0.88) solar)
                        (vec3 1.0 1.0 1.0) overcast))
         (fill (mix (mix (vec3 0.88 0.95 1.07) (vec3 0.97 0.98 0.99) overcast)
                    (vec3 1.0 1.0 1.0) direct))
         (sky-fill (* (hemisphere-lobes ambient sky-dir overcast)
                      sky-tint fill (mix 0.18 1.0 sky-open)))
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
         (canopy-share (clamp (+ (* canopy-occ 1.45)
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
(define-shader-function lamp-light (lamp lamp-color world normal)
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

;;; Haze warmed toward the sun and faintly blue away from it.
(define-shader-function warmed-fog (fog-color view sun)
  (let* ((daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.15 0.65 (swizzle sun :y)))))
         (toward (max (dot view sun) 0.0))
         (horizon (expt (max (- 1.0 (abs (swizzle view :y))) 0.0) 3.0))
         (sun-color (mix (srgb (vec3 1.0 0.96 0.84)) (srgb (vec3 1.0 0.58 0.28))
                         golden))
         (away (max (* -1.0 (dot view sun)) 0.0))
         (base (* fog-color (mix (vec3 1.0 1.0 1.0) (vec3 0.95 0.98 1.05)
                                 (* 0.45 (* away daylight))))))
    (+ base (* sun-color
               (* daylight
                  (+ (* (expt toward 5.0) (+ 0.05 (* 0.14 horizon)))
                     (* (expt toward 24.0) (+ 0.04 (* 0.10 golden)))))))))

;;; The haze over a point at a distance, coloured for the view direction.
;;; Haze toward the warmed fog, then the authored valley mist: it lies in
;;; the low ground, below about two fifths of the land's relief, and thickens
;;; with the distance a ray travels through it.
(define-shader-function hazed (color world camera fog-color sun relief)
  (let* ((rel (- world camera))
         (distance (sqrt (dot rel rel)))
         (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                           (swizzle world :y) (swizzle relief :x)
                           (swizzle relief :y)))
         (fogged (mix color
                      (warmed-fog (swizzle fog-color :xyz)
                                  (/ rel (max distance 0.0001)) sun)
                      (smoothstep 0.0 0.9 fog)))
         (low (- 1.0 (smoothstep 0.10 0.42
                                 (/ (- (* 0.5 (+ (swizzle world :y)
                                                 (swizzle camera :y)))
                                       (swizzle relief :x))
                                    (max (swizzle relief :y) 1.0)))))
         (mist (* (swizzle relief :w) low
                  (- 1.0 (exp (/ (* -1.0 distance) 32.0)))))
         ;; Soft sunlit valley mist pooling gently over distant lowland lakes
         ;; while high mountain air stays crystal clear.
         (daylight (smoothstep -0.05 0.22 (swizzle sun :y)))
         (valley-low (- 1.0 (smoothstep 0.05 0.34
                                        (/ (- (swizzle world :y)
                                              (swizzle relief :x))
                                           (max (swizzle relief :y) 1.0)))))
         (valley-mist (* 0.24 daylight valley-low
                         (smoothstep 550.0 2600.0 distance)))
         (total-mist (clamp (max (* 0.92 mist) valley-mist) 0.0 0.92)))
    (mix fogged (* (swizzle fog-color :xyz) 1.18) total-mist)))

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

;;; The sun's shadow lives in two cascades side by side in one atlas: the
;;; near one, sharp, over the camera's neighbourhood on the left half, and
;;; the far one, coarse, reaching out to the haze on the right.  A point
;;; reads the near cascade inside it and the far one beyond, stippled
;;; across a band so the change of resolution has no seam, and the far
;;; one fades out toward its edge so no line marks where shadows end.

(define-shader-function shadow-dither (world)
  (fract (* (sin (dot (floor (* world 3.0)) (vec3 12.9898 78.233 37.719)))
            43758.5453)))

;;; How far from a cascade's centre a point falls: 0 there, 1 at its edge.
(define-shader-function cascade-edge (at)
  (* 2.0 (max (abs (- (swizzle at :x) 0.5)) (abs (- (swizzle at :y) 0.5)))))

(define-shader-struct sun-place (at :vec4) (trust :float))

;;; Where WORLD falls in the atlas, biased BIAS metres toward the sun:
;;; (u, v, depth, which), which 1 for the near cascade and 0 for the far;
;;; and how much of the shadow to trust there, 0 where neither sees.
;;; NEAR-AT and FAR-AT are its places in the two cascades' maps.
(define-shader-function sun-cascade-at (near-at far-at world bias shadow)
  (let* ((near-weight (* (- 1.0 (smoothstep 0.86 0.96 (cascade-edge near-at)))
                         (inside-sun-map near-at)))
         (near (step (shadow-dither world) near-weight))
         ;; A far depth scale of zero says the far cascade is off.
         (far-weight (* (- 1.0 (smoothstep 0.75 0.97 (cascade-edge far-at)))
                        (inside-sun-map far-at)
                        (step 0.0000001 (swizzle shadow :w))))
         (at (mix far-at near-at near))
         ;; The far cascade's texels are metres wide: its bias grows with
         ;; them.
         (depth-bias (mix (* (+ bias 3.0) (swizzle shadow :w))
                          (* bias (swizzle shadow :z)) near)))
    (make-sun-place
     :at (vec4 (* 0.5 (+ (swizzle at :x) (- 1.0 near))) (swizzle at :y)
               (- (swizzle at :z) depth-bias) near)
     :trust (* (swizzle shadow :x) (mix far-weight 1.0 near)))))

(define-shader-function sun-cascade (world bias near-view far-view shadow)
  (sun-cascade-at (sun-map-coordinate near-view world)
                  (sun-map-coordinate far-view world) world bias shadow))

;;; One comparison tap DX, DY texels from a place.  A cascade fills half
;;; the atlas's width, so its texels are half as wide in u.
(define-shader-function sun-tap-at (place dx dy texel)
  (let* ((at (sun-place-at place)))
    (vec3 (+ (swizzle at :x) (* 0.5 dx texel)) (+ (swizzle at :y) (* dy texel))
          (swizzle at :z))))

(define-shader-abstraction shadow-tap (map compare place dx dy)
  `(let* ((tap (sun-tap-at ,place ,dx ,dy (swizzle shadow :y))))
     (sample-compare ,map ,compare (swizzle tap :xy) (swizzle tap :z))))

;;; The fraction of the sun reaching WORLD: four comparison taps SPREAD
;;; texels apart, already eased to fully lit by the shadow's strength and
;;; wherever no cascade reaches.  BIAS is in metres along the light.
(define-shader-abstraction sun-lit (map compare world bias spread)
  `(let* ((sun-place (sun-cascade ,world ,bias sun-view sun-view-far shadow))
          (sun-spread ,spread)
          (sun-taps (* 0.25 (+ (shadow-tap ,map ,compare sun-place
                                           (* -1.0 sun-spread)
                                           (* -1.0 sun-spread))
                               (shadow-tap ,map ,compare sun-place
                                           sun-spread (* -1.0 sun-spread))
                               (shadow-tap ,map ,compare sun-place
                                           (* -1.0 sun-spread) sun-spread)
                               (shadow-tap ,map ,compare sun-place
                                           sun-spread sun-spread)))))
     (mix 1.0 sun-taps (sun-place-trust sun-place))))

;;; As SUN-LIT, returning (lit, cascade-trust) so distant canopy attenuation
;;; can hand off cleanly where the shadow cascades end.
(define-shader-abstraction sun-lit-with-trust (map compare world bias spread)
  `(let* ((sun-place (sun-cascade ,world ,bias sun-view sun-view-far shadow))
          (sun-spread ,spread)
          (sun-taps (* 0.25 (+ (shadow-tap ,map ,compare sun-place
                                           (* -1.0 sun-spread)
                                           (* -1.0 sun-spread))
                               (shadow-tap ,map ,compare sun-place
                                           sun-spread (* -1.0 sun-spread))
                               (shadow-tap ,map ,compare sun-place
                                           (* -1.0 sun-spread) sun-spread)
                               (shadow-tap ,map ,compare sun-place
                                           sun-spread sun-spread))))
          (sun-trust (sun-place-trust sun-place)))
     (vec2 (mix 1.0 sun-taps sun-trust) sun-trust)))

;;; As SUN-LIT, from a single tap.
(define-shader-abstraction sun-lit-once (map compare world bias)
  `(let* ((sun-place (sun-cascade ,world ,bias sun-view sun-view-far shadow)))
     (mix 1.0 (shadow-tap ,map ,compare sun-place 0.0 0.0)
          (sun-place-trust sun-place))))

;;; As SUN-LIT-ONCE, for marches that read it many times and know where
;;; each step falls in the two cascades' maps.
(define-shader-abstraction sun-lit-once-at (map compare near-at far-at world
                                            bias)
  `(let* ((sun-place (sun-cascade-at ,near-at ,far-at ,world ,bias shadow)))
     (mix 1.0 (shadow-tap ,map ,compare sun-place 0.0 0.0)
          (sun-place-trust sun-place))))

;;; -- terrain --------------------------------------------------------------

;;; Heights (R32F) and normals (RG16 snorm: x and z) follow the terrain grid;
;;; the world is periodic, so lattice reads wrap.  A chunk is a grid of
;;; vertices at a step of source samples; near the camera the step is a
;;; quarter sample.  Past its morph start a vertex slides onto the exact
;;; surface of the next coarser level, so levels meet without cracks.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *terrain*
    '((scale :vec4)                ; grid step x, height scale, step z, tex
      (fields :vec4)               ; have materials, have stand, 1 / period
      (size :vec4)                 ; terrain samples x,z; surf samples x,z
      (roads :vec4)                ; 0, buckets x, z, have roads
      (road-shape :vec4)           ; half width, shoulder, crown, blend
      (road-batter :vec4)          ; cut slope, fill slope, rain 0..1, 0
      (snow-window :vec4))))       ; origin x,z, inverse span, relief metres

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *chunk*
    '((placement :vec4)            ; origin x, origin z, step, vertices/row
      (morph :vec4)                ; start, end, parent step, 0
      (offset :vec4))))            ; periodic image offset x, 0, z, 0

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

;;; -- the roads ------------------------------------------------------------
;;;
;;; The built roads exactly (terrain/roads.hh's RoadSurface), finer than the
;;; height field: three rows a segment, (ax az bx bz), (height at a, at b,
;;; distance along at a, 0 road, 1 footpath, 2 a bridge's deck, 3 paved),
;;; and (the tangents of half the bends at a and at b, 0, 0), found through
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
  (let* ((a (clamp aside -5.0 5.0))
         (cut-a (max (* a (swizzle bends :x)) 0.0))
         (cut-b (max (* a (swizzle bends :y)) 0.0))
         (span (max (- length cut-a cut-b) (* 0.1 length))))
    (clamp (/ (- on cut-a) (max span 1.0e-6)) 0.0 1.0)))

;;; The nearest segment to XZ within the bucket's reach, a built road before
;;; any footpath: (rank, 0, 0, index), the index negative where there is
;;; none, or where WANT says not to look.
(define-shader-abstraction road-nearest (segments index xz want)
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
          (road-offset (if road-looking
                           (buffer-element ,index road-slot)
                           (uint 0)))
          (road-count (if road-looking
                          (min (buffer-element ,index (+ road-slot (uint 1)))
                               (uint 64))
                          (uint 0))))
     (counted-fold (k road-count best (vec4 1.0e6 0.0 0.0 -1.0))
       (let* ((s (buffer-element ,index (+ road-offset k)))
              (ends (buffer-element ,segments (* s (uint 3))))
              (more (buffer-element ,segments (+ (* s (uint 3)) (uint 1))))
              (pa (vec2 (road-seam (- (swizzle road-p :x) (swizzle ends :x))
                                   (swizzle road-period :x))
                        (road-seam (- (swizzle road-p :y) (swizzle ends :y))
                                   (swizzle road-period :y))))
              (dir (- (swizzle ends :zw) (swizzle ends :xy)))
              (at-t (clamp (/ (dot pa dir) (max (dot dir dir) 1.0e-6)) 0.0 1.0))
              (off (- pa (* dir at-t)))
              (dist (sqrt (dot off off)))
              ;; Kind 1 a footpath; 0 a road, 2 a bridge's deck, 3 paved.
              ;; Within 10 m, built roads take priority over footpaths;
              ;; beyond 10 m, distant roads in the same 16 m bucket must not
              ;; outrank a footpath right underfoot (yet remain visible to
              ;; earthwork batters where no footpath is closer).
              (is-path (- 1.0 (min (abs (- (swizzle more :w) 1.0)) 1.0)))
              (far-pen (* 60.0 (step 10.0 dist)))
              (rank (+ dist (* 40.0 is-path) far-pen)))
         (if (< rank (swizzle best :x))
             (vec4 rank 0.0 0.0 (float s))
             best)))))

(define-shader-struct road-point
  (found :float)                   ; 1 on a road or footpath's reach, else 0;
                                   ; 0 too over a bridge, whose deck is a mesh
  (footpath :float)                ; 1 a footpath, 0 a built road
  (deck :float)                    ; 1 over a bridge's span
  (paved :float)                   ; 1 a paved road, 0 gravel or a path
  (across :float)                  ; metres from the line, signed
  (along :float)                   ; metres along the road
  (dir :vec2)                      ; the way along, a unit vector over xz
  (centre :float)                  ; the line's height, metres
  (slope :vec2))                   ; the tread's rise per metre over xz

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
          (rp-pa (vec2 (road-seam (- (swizzle rp-p :x) (swizzle rp-ends :x))
                                  (swizzle rp-period :x))
                       (road-seam (- (swizzle rp-p :y) (swizzle rp-ends :y))
                                  (swizzle rp-period :y))))
          (rp-dir (- (swizzle rp-ends :zw) (swizzle rp-ends :xy)))
          (rp-length (sqrt (max (dot rp-dir rp-dir) 1.0e-6)))
          (rp-unit (/ rp-dir rp-length))
          (rp-t (clamp (/ (dot rp-pa rp-unit) rp-length) 0.0 1.0))
          (rp-off (- rp-pa (* rp-dir rp-t)))
          ;; How far from the segment, to the left of it or the right:
          ;; past its end that is the distance from the end, so a road
          ;; ends rounded where it ends and no further on.
          (rp-side (- (* (swizzle rp-unit :x) (swizzle rp-off :y))
                      (* (swizzle rp-unit :y) (swizzle rp-off :x))))
          (rp-across (* (- (* 2.0 (step 0.0 rp-side)) 1.0)
                        (sqrt (dot rp-off rp-off))))
          ;; Along the segment between its mitres, for the height.
          (rp-share (road-mitred
                     (dot rp-pa rp-unit)
                     (- (* (swizzle rp-unit :x) (swizzle rp-pa :y))
                        (* (swizzle rp-unit :y) (swizzle rp-pa :x)))
                     rp-length (swizzle rp-bends :xy)))
          (rp-grade (/ (- (swizzle rp-more :y) (swizzle rp-more :x))
                       rp-length))
          ;; Left of the way along, the side +across measures.
          (rp-left (vec2 (* -1.0 (swizzle rp-unit :y)) (swizzle rp-unit :x)))
          (rp-camber (* (swizzle road-shape :z)
                        (- 1.0 (* 2.0 (step 0.0 rp-across)))
                        (- 1.0 (step (swizzle road-shape :x)
                                     (abs rp-across))))))
     (make-road-point
      :found (if rp-have
                 (- 1.0 (* (step 1.5 (swizzle rp-more :w))
                           (- 1.0 (step 2.5 (swizzle rp-more :w)))))
                 0.0)
      :footpath (- 1.0 (min (abs (- (swizzle rp-more :w) 1.0)) 1.0))
      :deck (if rp-have
                (* (step 1.5 (swizzle rp-more :w))
                   (- 1.0 (step 2.5 (swizzle rp-more :w))))
                0.0)
      :paved (step 2.5 (swizzle rp-more :w))
      :across rp-across
      :along (+ (swizzle rp-more :z) (* rp-share rp-length))
      :dir rp-unit
      :centre (mix (swizzle rp-more :x) (swizzle rp-more :y) rp-share)
      :slope (+ (* rp-unit rp-grade) (* rp-left rp-camber)))))

;;; The crowned tread's height at a road point.
(define-shader-function road-tread-height (centre across shape)
  (- centre (* (swizzle shape :z) (min (abs across) (swizzle shape :x)))))

;;; How much of the ground's height a built road takes over: all of it to
;;; the shoulder's edge, blending back to the height field beyond.
(define-shader-function road-hold (found footpath across shape)
  (let* ((tread (+ (swizzle shape :x) (swizzle shape :y))))
    (* found (- 1.0 footpath)
       (- 1.0 (smoothstep tread (+ tread (swizzle shape :w)) (abs across))))))

(load (merge-pathnames "terrain-snow.lisp" *load-truename*))

(define-shader terrain-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world :vec3 :location 0)
               (surface-normal :vec3 :location 1)
               (field-uv :vec2 :location 2)
               (here :vec4 :location 3)
               (then :vec4 :location 4))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
                 (ground :texture-2d :binding 7)
                 (snow-pack :texture-2d :binding 13)
                 (linear-repeat :sampler :binding 1)))
  (let* ((row-length (uint (swizzle placement :w)))
         (stride (swizzle placement :z))
         (grid (+ (swizzle placement :xy)
                  (* (vec2 (float (mod vertex-index row-length))
                           (float (/ vertex-index row-length)))
                     stride)))
         (extent (swizzle size :xy))
         (field-height (if (< stride 1.0)
                         (height-between heights grid extent)
                         (height-at heights grid extent)))
         (own-normal (normal-at normals linear-repeat grid extent))
         ;; The parent level's lattice cell and this vertex's place in it.
         (parent (swizzle morph :z))
         (cell (* (floor (/ grid parent)) parent))
         (f (clamp (/ (- grid cell) parent) (vec2 0.0 0.0) (vec2 1.0 1.0)))
         (ground-xz (+ (* grid (vec2 (swizzle scale :x) (swizzle scale :z)))
                       (swizzle offset :xz)))
         ;; In the near field, finer than the height field's samples, the
         ;; built roads stand at their own exact heights.
         (road-found (road-nearest road-segments road-index ground-xz
                                   (< stride 1.0)))
         (road (road-point road-segments road-index ground-xz road-found))
         (road-weight (road-hold (road-point-found road)
                                 (road-point-footpath road)
                                 (road-point-across road) road-shape))
         (from-camera (- ground-xz (swizzle camera-position :xz)))
         ;; Where the road ribbon is laid over the tread the ground lies
         ;; five centimetres under it, so that the ribbon, which is the
         ;; surface there, never meets the ground's coarser facets: the
         ;; middle of the tread, where the ribbon is never broken off, as
         ;; far out as the ribbons are drawn.
         (road-sink (* 0.05 road-weight
                       (- 1.0 (smoothstep (- (swizzle road-shape :x) 1.0)
                                          (- (swizzle road-shape :x) 0.4)
                                          (abs (road-point-across road))))
                       (- 1.0 (smoothstep 70.0 95.0
                                          (sqrt (dot from-camera
                                                     from-camera))))))
         (own-height (mix field-height
                          (/ (- (road-tread-height (road-point-centre road)
                                                   (road-point-across road)
                                                   road-shape)
                                road-sink)
                             (swizzle scale :y))
                          road-weight))
         (morphing (* (step stride (- parent 0.001))
                      (step (swizzle morph :x) (- (swizzle morph :y) 0.001))))
         (blend (* morphing
                   (smoothstep (swizzle morph :x) (swizzle morph :y)
                               (sqrt (dot from-camera from-camera)))))
         ;; Parent samples only contribute inside the geomorph band.
         (h-parent (if (> blend 0.0)
                       (on-lattice
                         (height-at heights cell extent)
                         (height-at heights (+ cell (vec2 parent 0.0)) extent)
                         (height-at heights (+ cell (vec2 0.0 parent)) extent)
                         (height-at heights (+ cell (vec2 parent parent)) extent)
                         f)
                       own-height))
         (n-parent (if (> blend 0.0)
                       (on-lattice
                         (normal-at normals linear-repeat cell extent)
                         (normal-at normals linear-repeat
                                    (+ cell (vec2 parent 0.0)) extent)
                         (normal-at normals linear-repeat
                                    (+ cell (vec2 0.0 parent)) extent)
                         (normal-at normals linear-repeat
                                    (+ cell (vec2 parent parent)) extent)
                         f)
                       own-normal))
         (height (mix own-height h-parent blend))
         (normal (mix own-normal n-parent blend))
         (elevation (* height (swizzle scale :y)))
         (rise (/ (- elevation (swizzle relief :x)) (max 1.0 (swizzle relief :y))))
         (mantle (only-where (> rise 0.50) 0.0
                   (let* ((floor (sample-level ground linear-repeat
                                               (/ (+ grid (vec2 0.5 0.5)) extent) 0.0)))
                     (* (settled-powder rise normal floor)
                        (swizzle (drift-profile ground-xz) :x)))))
         (press (powder-height ground-xz))
         (position (vec3 (swizzle ground-xz :x)
                         (+ elevation (* (+ mantle press) (- 1.0 road-weight)))
                         (swizzle ground-xz :y)))
         (point (vec4 position 1.0))
         (current (* view-proj point)))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output world position)
    (set-output surface-normal normal)
    (set-output field-uv (/ grid extent))
    (set-output here current)
    (set-output then (* previous-view-proj point))))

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

;;; -- noise ----------------------------------------------------------------

(define-shader-function hash12 (p)
  (fract (* (sin (dot p (vec2 127.1 311.7))) 43758.5453)))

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

;;; -- the ground's detail ---------------------------------------------------
;;;
;;; Below the terrain's own samples the ground is read from one small tiling
;;; sheet (render/ground_detail.hh): grain, the slope of that grain, and a
;;; mosaic of stones.  A fragment reads it at four scales, each a whole
;;; number of tiles across the world so the world's seam stays shut, and
;;; each turned by a different lattice step so the scales never line up.
;;; Across a world five kilometres wide:
;;;
;;;   micro    2.7 m a tile   grain from 4 cm, pebbles of 8 cm
;;;   meso     17 m           hummocks from 27 cm, stones of half a metre
;;;   macro    110 m          patches from 1.7 m
;;;   region   700 m          drifts from 11 m
;;;
;;; The sheet has no mipmaps and needs none: nothing in it is finer than
;;; eight texels, and a scale fades to the sheet's mean as its finest
;;; wavelength nears the width of a pixel.  Four fetches so stand in for
;;; the dozen evaluations of noise the ground would otherwise ask for, and
;;; stay exact far from the origin, where a sine hash grows coarse.

(eval-when (:compile-toplevel :load-toplevel :execute)
  ;; Tiles across the world along x and along z; a scale's count is the
  ;; step's length.
  (defparameter *detail-micro* '(1851.0 0.0))
  (defparameter *detail-meso* '(263.0 129.0))
  (defparameter *detail-macro* '(40.0 21.0))
  (defparameter *detail-region* '(6.0 4.0))
  (defun detail-tiles (lattice)
    (sqrt (+ (* (first lattice) (first lattice))
             (* (second lattice) (second lattice))))))

(define-shader-function turn-uv (uv a b)
  (vec2 (- (* a (swizzle uv :x)) (* b (swizzle uv :y)))
        (+ (* b (swizzle uv :x)) (* a (swizzle uv :y)))))

(define-shader-abstraction read-detail (sheet sampler uv lattice extent
                                        footprint)
  (let ((a (first (symbol-value lattice)))
        (b (second (symbol-value lattice)))
        (tiles (detail-tiles (symbol-value lattice))))
    ;; The 512-texel tile stores several octaves in each channel. Sample
    ;; their filtered mean over the pixel's footprint at this scale.
    `(sample-level ,sheet ,sampler (turn-uv ,uv ,a ,b)
                   (* 1.442695 (log (max 1.0 (/ (* ,footprint ,(* tiles 512.0))
                                                 ,extent)))))))

;;; The relief's slope along the world's x and z at one root-mean-square a
;;; unit, from a read at that lattice step.
(define-shader-abstraction detail-slope (texel lattice)
  (let* ((a (first (symbol-value lattice)))
         (b (second (symbol-value lattice)))
         (tiles (detail-tiles (symbol-value lattice))))
    `(let* ((slope-uv (* (- (* (swizzle ,texel :yz) 2.0) (vec2 1.0 1.0))
                         ,(/ 4.0 tiles))))
       (vec2 (+ (* ,a (swizzle slope-uv :x)) (* ,b (swizzle slope-uv :y)))
             (- (* ,a (swizzle slope-uv :y)) (* ,b (swizzle slope-uv :x)))))))

;;; A stone's face (1) against its seams (0), and its own tone, 0 to 1.
(define-shader-function stone-face (stone)
  (smoothstep 0.10 0.34 stone))

(define-shader-function stone-tone (stone)
  (clamp (/ (- stone 0.4) 0.6) 0.0 1.0))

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
(define-shader-abstraction read-heath (sheet sampler uv)
  (flet ((grain (lattice)
           `(swizzle (sample-level ,sheet ,sampler
                                   (turn-uv heath-uv ,(first lattice)
                                            ,(second lattice))
                                   0.0)
                     :x)))
    `(let* ((heath-uv ,uv)
            (heath-drift ,(grain *detail-region*)))
       (vec2 (heath-plant ,(grain *detail-macro*) heath-drift 0.5 0.5)
             heath-drift))))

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
  (rough :float))                  ; its roughness, as a Principled BSDF's

;;; The shore lane as metres from the waterline, negative under water.
(define-shader-function shore-metres (lane)
  (* (- (* lane 2.0) 1.0) 8.0))

(define-shader-function turf-colour (lush grazed)
  (mix (mix (vec3 0.50 0.46 0.20) (vec3 0.28 0.41 0.14) lush)
       (vec3 0.48 0.47 0.21) (* 0.5 grazed)))

(define-shader-function shade-fill (visibility overcast)
  (mix (mix (vec3 0.88 0.95 1.07) (vec3 0.97 0.98 0.99) overcast)
       (vec3 1.0 1.0 1.0) visibility))

;;; LAND is moisture, erosion, deposition, forest cover; FLOOR is the
;;; signed shore lane, snow support, trail, home base; STAND the canopy's
;;; closure and the fallen leaves; PLANTS and MORE the field layer's shares
;;; (lichen, heather, bilberry, sphagnum; dwarf birch, sedge, alvar turf)
;;; and, in MORE's last lane, the limestone; SCARS what has happened to
;;; the ground (fireweed, grazing, how recently it burnt, how far it has
;;; recovered); BEDROCK the basement scoured bare and the spring fen.
;;; ABOVE-SEA is in metres.
(define-shader-function ground-surface (world normal land floor rise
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
         (mottle (* (+ 0.88 (* 0.24 fleck))
                    (mix 0.86 1.08 (smoothstep 0.30 0.70 grain))
                    (+ 0.93 (* 0.14 patch))))
         (shore (shore-metres (swizzle floor :x)))
         (sunk (smoothstep 0.0 0.5 (* -1.0 shore)))

         ;; Stones.  A bed of cobbles is every cell of the mosaic; ground
         ;; that merely has stones in it shows the palest cell in five.
         (pebble (swizzle micro :w))
         (block (swizzle meso :w))
         (cobbles (mix (vec3 0.27 0.26 0.25)
                       (mix (vec3 0.38 0.38 0.39) (vec3 0.60 0.57 0.51)
                            (stone-tone pebble))
                       (stone-face pebble)))
         (pebbled (* (stone-face pebble)
                     (smoothstep 0.74 0.80 (stone-tone pebble))))
         (pale-pebble (mix (vec3 0.47 0.46 0.45) (vec3 0.66 0.64 0.58)
                           (smoothstep 0.80 1.0 (stone-tone pebble))))
         ;; What grows is strewn with specks: dark sprigs in the grain's
         ;; hollows, and the mosaic's palest cell in eight a dry tuft.
         (sprig (- 1.0 (smoothstep 0.17 0.27 grain)))
         (tuft (* (stone-face pebble)
                  (smoothstep 0.86 0.92 (stone-tone pebble))))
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
         (ling-crown (swizzle (value-noise-gradient
                               (* (swizzle world :xz) 1.35))
                              :x))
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
         (bilberry (mix (mix (vec3 0.28 0.37 0.15) (vec3 0.42 0.30 0.15)
                             (* 0.6 turned))
                        (mix (vec3 0.50 0.15 0.11) (vec3 0.36 0.10 0.10) grain)
                        (* turned (smoothstep 0.35 0.65 fleck)
                           (smoothstep 0.25 0.55 grain))))
         (dwarf-birch (mix (mix (vec3 0.42 0.48 0.18) (vec3 0.78 0.56 0.18)
                                turned)
                           (vec3 0.66 0.30 0.12)
                           (* turned (smoothstep 0.55 0.85 patch))))
         ;; Reindeer lichen: a pale crunching carpet, broken by crowberry
         ;; and the brown of needles where it is worn.
         (lichen (mix (mix (vec3 0.70 0.70 0.58) (vec3 0.82 0.81 0.68)
                           (smoothstep 0.3 0.7 fleck))
                      (vec3 0.45 0.38 0.26) (* 0.7 sprig)))
         (sedge (mix (vec3 0.62 0.60 0.30) (vec3 0.48 0.50 0.24) grain))
         ;; Sphagnum: hummocks, ochre and green and rust red, and black water
         ;; standing in the hollows between them.
         (sphagnum (mix (mix (vec3 0.58 0.57 0.24) (vec3 0.44 0.50 0.20)
                             (smoothstep 0.3 0.7 grain))
                        (vec3 0.56 0.25 0.16)
                        (band (+ fleck (* 0.5 (- patch 0.5))) 0.64)))
         (bog-pool (* (smoothstep 0.35 0.75 sphagnum-share)
                      (- 1.0 (smoothstep 0.24 0.34
                                         (+ grain (* 0.6 (- fleck 0.5)))))))
         (bog (mix sphagnum (vec3 0.09 0.08 0.06) (* 0.9 bog-pool)))
         ;; Alvar: limestone pavement split by dark grikes, with a skin of
         ;; short dry turf in its hollows.
         (pavement (mix (vec3 0.30 0.29 0.27)
                        (mix (vec3 0.66 0.65 0.60) (vec3 0.80 0.79 0.73)
                             (stone-tone block))
                        (stone-face block)))
         (alvar (mix pavement (* (vec3 0.56 0.55 0.30) (- 1.0 (* 0.2 sprig)))
                     (band (+ patch (* 0.6 (- fleck 0.5))) 0.58)))
         ;; The spring fen: brown moss gone vivid green in the hard water,
         ;; sedge, the glossy leaves of marsh marigold, and the seep's
         ;; runnels, stained ochre where the spring's iron settles out.
         (runnel (* (smoothstep 0.45 0.75 fen-share)
                    (smoothstep 0.50 0.65 patch)
                    (- 1.0 (smoothstep 0.025 0.06
                                       (abs (- (+ fleck (* 0.5 (- patch 0.5)))
                                               0.5))))))
         (fen (mix (mix (mix (vec3 0.27 0.46 0.10) (vec3 0.40 0.56 0.14)
                             (smoothstep 0.3 0.7 grain))
                        (vec3 0.50 0.54 0.22)
                        (* 0.5 (smoothstep 0.55 0.85 patch)))
                   (mix (vec3 0.16 0.15 0.10) (vec3 0.56 0.32 0.11)
                        (smoothstep 0.55 0.85 patch))
                   (* 0.6 runnel)))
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
                          lichen
                          (band (+ lichen-share (* 0.5 edge)) 0.30))
                     bog
                     (band (+ sphagnum-share (* 0.5 edge)) 0.30))
                alvar
                (band (+ alvar-share (* 0.5 edge)) 0.30)))
         (fen-cover (band (+ fen-share (* 0.5 edge)) 0.26))
         (field-layer (mix field-cover fen fen-cover))
         ;; Fireweed on the ground something opened: its leaves gone
         ;; crimson for the autumn, and its seed blowing white from the
         ;; split pods.
         (fireweed (mix (mix (vec3 0.34 0.11 0.11) (vec3 0.50 0.18 0.13) grain)
                        (vec3 0.80 0.78 0.74)
                        (* 0.7 (smoothstep 0.76 0.92 fleck))))
         (opened (mix field-layer fireweed
                      (* (smoothstep 0.05 0.45 (+ (swizzle scars :x)
                                                  (* 0.4 edge)))
                         (mix 0.55 1.0 sprig))))
         (fell (clamp (+ heather-share dwarf-share) 0.0 1.0))

         ;; Higher still the plants give out on frost-shattered ground.
         (scree (mix (mix (vec3 0.45 0.42 0.37) pale-pebble pebbled)
                     flagstone flagged))
         (barren (band (+ (smoothstep 0.62 0.92 rise) (* 0.9 edge)
                          (* 0.25 (swizzle land :y)))
                       0.55))
         (upland (mix opened scree barren))

         ;; Under closed canopy: needle litter, and moss where it is damp.
         (litter (mix (* (mix (vec3 0.31 0.25 0.16) (vec3 0.23 0.29 0.13)
                              (band (+ fleck (* 0.30 (- moisture 0.5)))
                                    0.56))
                         (- 1.0 (* 0.26 sprig)))
                      (vec3 0.50 0.40 0.24) (* 0.6 tuft)))
         (forest-floor (mix upland litter
                            (band (+ (swizzle stand :x) (* 0.6 edge)) 0.68)))
         ;; Fallen birch leaves carpet the ground beneath turned groves.
         (leaves (mix forest-floor
                      (mix (vec3 0.70 0.52 0.21) (vec3 0.58 0.34 0.15) grain)
                      (band (+ (swizzle stand :y) (* 0.60 edge)) 0.24)))

         ;; A burn lies black for its first years, the char grey with
         ;; ash where it lies thin.
         (charred (mix leaves
                       (mix (vec3 0.07 0.065 0.06) (vec3 0.30 0.29 0.27)
                            (smoothstep 0.62 0.82 fleck))
                       (band (+ (swizzle scars :z) (* 0.6 edge)) 0.55)))
         ;; Bilberry holds the half-shade under the conifers too.
         (understory (mix charred bilberry
                      (* 0.8 (band (+ bilberry-share (* 0.5 edge)) 0.30)
                         (swizzle stand :x))))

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
         (striae (sin (+ (* 11.0 (dot (swizzle world :xz) (vec2 0.8 0.6)))
                         (* 3.0 grain))))
         (granite (* (mix (vec3 0.53 0.45 0.40) (vec3 0.70 0.61 0.54)
                          (smoothstep 0.25 0.80 (+ patch (* 0.3 drift))))
                     (mix 0.86 1.08 grain)
                     (+ 0.97 (* 0.03 striae))))
         ;; Two sets of joints, near square to each other, a few metres
         ;; apart, wandering a little; the frost has opened some of them
         ;; and left others hairlines.
         (joint-a (abs (- (fract (+ (* 0.19 (dot (swizzle world :xz)
                                                 (vec2 0.94 0.34)))
                                    (* 0.35 patch)))
                          0.5)))
         (joint-b (abs (- (fract (+ (* 0.13 (dot (swizzle world :xz)
                                                 (vec2 -0.30 0.95)))
                                    (* 0.45 drift) (* 0.15 fleck)))
                          0.5)))
         (opened-joint (max (* (- 1.0 (smoothstep 0.006 0.018 joint-a))
                               (smoothstep 0.35 0.60 fleck))
                            (* (- 1.0 (smoothstep 0.005 0.015 joint-b))
                               (smoothstep 0.45 0.70 patch))))
         ;; Lichen crusts the rock: grey rosettes most, the yellow-green of
         ;; map lichen in small spots, black rock tripe here and there.
         (crusted (mix (mix granite (vec3 0.66 0.66 0.61)
                            (* 0.7 (smoothstep 0.58 0.78 fleck)))
                       (vec3 0.60 0.62 0.36)
                       (* 0.7 (smoothstep 0.90 0.95 (+ fleck
                                                       (* 0.3 grain))))))
         (lichened (mix crusted (vec3 0.12 0.11 0.10)
                        (* 0.6 (smoothstep 0.90 0.95 (stone-tone pebble)))))
         (jointed (mix lichened (vec3 0.22 0.19 0.17) (* 0.85 opened-joint)))
         (bare-rock (band (+ rock-share (* 0.45 edge)) 0.45))
         (scoured (mix soil jointed bare-rock))
         (channel (- 1.0 (smoothstep 2.0 6.0 (abs shore))))
         (gravel (mix scoured cobbles
                      (band (+ (* (swizzle land :z) channel) (* 0.7 edge))
                            0.50)))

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
         (beach (mix cobbles (mix sand pale-pebble (* 0.7 pebbled))
                     (band (+ (swizzle land :z) (* 0.5 edge)
                              (- 1.0 (smoothstep 1.0 3.0 above-sea)))
                           0.42)))
         (bed (mix beach (vec3 0.33 0.32 0.26)
                   (smoothstep 2.0 7.0 (- (* 2.0 edge) shore))))
         (shoreline (mix gravel bed (band strand 0.5)))

         ;; Rock on faces too steep for soil: fractured, weathered gneiss on
         ;; basement slopes, and warm, subtly bedded pale limestone on
         ;; escarpments (never loud uniform stripes).
         (cliff (- 1.0 (band (+ up (* 0.20 edge)) 0.72)))
         (gneiss-tone (+ (* 0.55 patch) (* 0.30 drift) (* 0.15 grain)))
         (foliation (sin (+ (* (swizzle world :y) 0.22)
                            (* (swizzle world :x) 0.09)
                            (* 5.0 patch) (* 4.0 drift))))
         (gneiss-cliff
          (mix (* (mix (vec3 0.35 0.35 0.36) (vec3 0.49 0.47 0.44)
                       (smoothstep 0.20 0.85 gneiss-tone))
                  (+ 0.92 (* 0.08 foliation) (* 0.10 (- grain 0.5))))
               (vec3 0.22 0.21 0.20)
               (* 0.55 opened-joint)))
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
         (rocky (mix shoreline cliff-rock cliff))

         (trodden (mix rocky
                       ;; Warm enough to stay earth under the sky's blue
                       ;; where trees shade it.
                       (mix (vec3 0.56 0.45 0.30)
                            (* pale-pebble (vec3 1.06 1.0 0.86))
                            (* 0.8 pebbled))
                       (band (+ (swizzle floor :z) (* 0.12 edge)) 0.87)))

         ;; Snow lies where the ground is level enough to hold it, deeper
         ;; the higher it is and in wind-sheltered leeward cirques and
         ;; snow valleys; a trail is ridden through it.
         (frozen-shore (smoothstep 0.56 0.68 rise))
         (snow-sunk (mix sunk (smoothstep 0.35 1.10 (* -1.0 shore))
                         frozen-shore))
         (snow (* (snow-coverage normal rise (swizzle floor :y)
                                 (swizzle land :z) drift edge)
                  (- 1.0 cliff)
                  (- 1.0 snow-sunk)
                  (- 1.0 (band (swizzle floor :z) 0.80))))
         ;; Wind scours shallow flutes across the fell. Their spacing and
         ;; direction wander, so a distant snowfield doesn't read as stripes.
         (wind-snow (snow-tone world patch fleck))
         (snowy (mix trodden
                     (mix (vec3 0.90 0.95 1.0) (vec3 0.995 0.998 1.0)
                          (swizzle wind-snow :x))
                     snow))

         ;; The swash darkens whatever liquid water laps; frozen alpine tarns
         ;; meet clean dry snowbanks instead of muddy wet gravel.
         (swash (* (- 1.0 (smoothstep 0.3 2.0 (+ shore (* 1.5 edge))))
                   (max sunk (smoothstep 0.42 0.62 up))
                   (- 1.0 frozen-shore)))
         (stony (max cliff (* barren (- 1.0 snow))))
         ;; Sand and snow lie smooth.
         (smooth (max snow (* (band strand 0.5) (- 1.0 cliff)))))
    (make-ground-surface
     :powder (vec2 snow (* snow (swizzle wind-snow :y)))
     :albedo (* (mix snowy (* snowy (vec3 0.62 0.60 0.56)) swash)
                (mix mottle 1.0 (max (* 0.65 smooth) (* 0.98 snow))))
     :relief (+ 0.10 (* 0.04 fell) (* 0.14 stony) (* -0.06 smooth)
                (* 0.10 alvar-share) (* -0.06 bog-pool)
                (* -0.06 bare-rock) (* -0.04 fen-cover))
     ;; Turf, litter, and soil scatter all they do not take in; rock is
     ;; harder, the ice-polished whalebacks harder still; fresh snow lies
     ;; powdery, and whatever water lies on wets it smooth.
     :rough (mix (mix (mix (mix (mix (mix 0.95 0.72 stony) 0.45 bare-rock)
                                0.60 snow)
                           0.22 (* swash (- 1.0 sunk)))
                      0.08 bog-pool)
                 0.12 (* runnel fen-cover)))))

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

;;; -- asphalt ----------------------------------------------------------------
;;;
;;; An old paved lane's surface, in the road's own frame: ALONG and ACROSS
;;; metres.  Each feature's relief fades to its mean where a pixel
;;; (FOOTPRINT metres) is too wide to resolve it, and what it shaded then is
;;; left to the roughness: the potholes' and patches' walls, the edge where
;;; the asphalt breaks off onto the sand.  Cracks are lines box filtered to
;;; the pixel, so a crack far off thins to a faint tint, never a crawl.

(define-shader-struct asphalt
  (slope :vec2)                    ; rise per metre along and across
  (look :vec4)                     ; asphalt's share of the pixel (the rest
                                   ; is the sand edge), open crack, sealed
                                   ; crack, pothole
  (rough :float)                   ; roughness
  (grit :float))                   ; how rough its aggregate stands, 0..2

;;; How much of a feature FREQUENCY cycles a metre a pixel FOOTPRINT metres
;;; wide still resolves.
(define-shader-function resolved (frequency footprint)
  (- 1.0 (smoothstep 0.25 0.6 (* frequency footprint))))

;;; Noise for cracks: value noise at FREQ cycles a metre (along, across),
;;; roughened by two finer octaves so its isolines wander and jag as
;;; cracks do; (value, gradient per metre).  The finer octaves give way to
;;; their mean where a pixel would not resolve them.
(define-shader-function crack-noise (on freq offset footprint)
  (let* ((a (value-noise-gradient (+ (* on freq) offset)))
         (f2 (* freq 2.7))
         (f3 (* freq 7.3))
         (w2 (* 0.35 (resolved (swizzle f2 :y) footprint)))
         (w3 (* 0.16 (resolved (swizzle f3 :y) footprint)))
         (b (value-noise-gradient (+ (* on f2) (vec2 4.1 1.9) offset)))
         (c (value-noise-gradient (+ (* on f3) (vec2 9.7 6.3) offset))))
    (+ (vec3 (swizzle a :x) (* (swizzle a :yz) freq))
       (* w2 (vec3 (- (swizzle b :x) 0.5) (* (swizzle b :yz) f2)))
       (* w3 (vec3 (- (swizzle c :x) 0.5) (* (swizzle c :yz) f3))))))

;;; A crack along the isoline 0.5 of noise N (value, gradient per metre),
;;; HALF metres either side, filtered to FOOTPRINT.
(define-shader-function crack-line (n half footprint)
  (road-cover (/ (abs (- (swizzle n :x) 0.5))
                 (max (sqrt (dot (swizzle n :yz) (swizzle n :yz))) 0.001))
              half (* 0.5 footprint)))

;;; The slope of SMOOTHSTEP (LOW, HIGH, N) for noise N (value, gradient).
(define-shader-function step-slope (n low high)
  (let* ((k (clamp (/ (- (swizzle n :x) low) (- high low)) 0.0 1.0)))
    (* (/ (* 6.0 k (- 1.0 k)) (- high low)) (swizzle n :yz))))

(define-shader-function asphalt (along across half-width footprint)
  (let* ((on (vec2 along across))
         (d (abs across))
         (outward (- (* 2.0 (step 0.0 across)) 1.0))
         ;; Where it is old, and the wheel paths.
         (old (smoothstep 0.35 0.55 (value-noise (+ (* on 0.08)
                                                    (vec2 3.7 9.1)))))
         (lane (+ 1.2 (* 0.12 (sin (* along 0.11)))))
         (wear (- 1.0 (smoothstep 0.30 0.60 (abs (- d lane)))))
         ;; The edge, crumbling into the sand, and the ravelled strip
         ;; inside it where the stones have come loose.
         (crumble (+ half-width
                     (* 0.25 (- (value-noise (vec2 (* along 0.8) 3.0)) 0.5))))
         (cover (road-cover d crumble (max (* 0.5 footprint) 0.01)))
         (lip (* -0.5 (road-cover (- d crumble) 0.04
                                  (max (* 0.5 footprint) 0.005))))
         (ravel (* (- 1.0 (smoothstep 0.1 0.6 (- crumble d)))
                   (+ 0.4 (* 0.6 old))))
         ;; Patches, cut in and laid newer, standing a little proud.
         (pn (value-noise-gradient (+ (* on (vec2 0.07 0.3)) (vec2 5.1 2.3))))
         (pn (vec3 (swizzle pn :x) (* (swizzle pn :yz) (vec2 0.07 0.3))))
         (patch (smoothstep 0.68 0.74 (swizzle pn :x)))
         (patch-slope (* 0.006 (step-slope pn 0.68 0.74)))
         ;; Potholes in the wheel paths and by the edge, where it is old.
         (hn (crack-noise on (vec2 0.9 0.9) (vec2 1.3 7.7) footprint))
         (where (* (max wear (smoothstep (- half-width 1.0)
                                         (- half-width 0.3) d))
                   old (- 1.0 patch)))
         ;; A hole's edge is broken sharp, as wide as a pixel allows.
         (hole-edge (max (* 0.5 footprint (sqrt (dot (swizzle hn :yz)
                                                     (swizzle hn :yz))))
                         0.006))
         (hole (* where (smoothstep (- 0.93 hole-edge) (+ 0.93 hole-edge)
                                    (swizzle hn :x))))
         (hole-slope (* -0.12 where (step-slope hn 0.91 0.95)
                        (- 1.0 (smoothstep 0.05 0.2 footprint))))
         ;; Cracks: blocks where it is old, alligator in the wheel paths,
         ;; a wandering joint down the middle, and one along each edge.
         ;; Along some stretches they have been sealed with bitumen.
         (seal (smoothstep 0.68 0.74 (value-noise (vec2 (* along 0.02) 1.7))))
         ;; Sealing is poured by hand, wider and narrower as it goes.
         (half (mix 0.0025 (mix 0.008 0.016 (value-noise (* on 1.3))) seal))
         (blocks (* old old (crack-line (crack-noise on (vec2 0.5 0.9)
                                                 (vec2 8.2 0.4) footprint)
                                    half footprint)
                    (resolved 0.9 footprint)))
         (alligator (* old wear
                       (crack-line (crack-noise on (vec2 1.6 2.4)
                                                (vec2 2.9 6.1) footprint)
                                   half footprint)
                       (resolved 2.4 footprint)))
         (joint (* (smoothstep 0.70 0.78 (value-noise (vec2 (* along 0.05)
                                                            4.4)))
                   (road-cover (- across (* 0.2 (- (value-noise
                                                    (vec2 (* along 0.15) 2.2))
                                                   0.5)))
                               half (* 0.5 footprint))))
         (edge-crack (* old
                        (road-cover (- d (- half-width 0.45)
                                       (* 0.16 (- (value-noise
                                                   (vec2 (* along 0.3) 5.5))
                                                  0.5)))
                                    half (* 0.5 footprint))))
         (crack (* (- 1.0 hole) cover
                   (max (max blocks alligator) (max joint edge-crack))))
         (rough (mix (mix (mix (mix (mix 0.74 0.56 wear) 0.62 patch)
                               0.88 ravel)
                          0.32 (* crack seal))
                     0.92 hole)))
    (make-asphalt
     :slope (+ (* (+ patch-slope hole-slope) cover)
               (vec2 0.0 (* lip outward)))
     :look (vec4 cover (* crack (- 1.0 seal)) (* crack seal) hole)
     :rough (mix 0.9 rough cover)
     :grit (* (+ 1.0 (* 1.5 ravel) (* -0.5 wear) (* -0.4 patch)
                 (* 1.0 hole))
              cover))))

;;; A gravel forest road seen from above: two wheel tracks worn smooth and
;;; dark, loose stone thrown up between them and along the edges, the
;;; shoulders going over to grass, and the edge a hand's breadth wide.
;;; GROUND is what lies there otherwise, in display space.
(define-shader-function road-albedo (ground across along half-width shoulder
                                     paved look micro meso edge-width)
  (let* ((d (abs across))
         (grain (swizzle micro :x))
         (fleck (swizzle meso :x))
         (pebble (swizzle micro :w))
         (stone (mix (vec3 0.50 0.46 0.40) (vec3 0.64 0.60 0.53)
                     (stone-tone pebble)))
         ;; Gravel, not paving: a stone in three shows, and those dimly.
         (loose (mix (* (vec3 0.45 0.41 0.35) (mix 0.94 1.04 grain)) stone
                     (* 0.55 (stone-face pebble)
                        (smoothstep 0.55 0.70 (stone-tone pebble)))))
         (packed (* (mix (vec3 0.40 0.36 0.30) (vec3 0.47 0.42 0.35) fleck)
                    (mix 0.92 1.04 grain)))
         ;; The tracks wander a little along the road, as wheels do, and
         ;; fade where a pixel spans them.
         (lane (+ 1.2 (* 0.12 (sin (* along 0.11)))))
         (track (* (- 1.0 (smoothstep 0.42 0.62 (abs (- d lane))))
                   (smoothstep 0.25 0.60 (abs across))
                   (- 1.0 (smoothstep 0.15 0.5 edge-width))))
         ;; From afar, where a pixel spans the tracks, the dust the wheels
         ;; raise pales the whole tread, and the shoulder is lost in it.
         (far (smoothstep 0.3 1.5 edge-width))
         (gravel (mix (mix loose packed (* 0.85 track))
                      (* (vec3 0.70 0.66 0.58) (mix 0.94 1.04 fleck))
                      far))
         ;; A paved lane: old asphalt bleached pale by the sun, its stones
         ;; showing through, darker where it has been patched or lies damp,
         ;; worn lighter in the wheel paths, with fallen leaves drifted
         ;; toward its edges; the edge crumbles into a strip of sand.
         (on (vec2 along across))
         (tone (value-noise (* on 0.35)))
         (mended (* 0.8 (smoothstep 0.68 0.74
                                    (value-noise (+ (* on (vec2 0.07 0.3))
                                                    (vec2 5.1 2.3))))))
         (tar (mix (* (mix (vec3 0.40 0.39 0.36) (vec3 0.47 0.45 0.42) tone)
                      (mix 0.93 1.05 grain)
                      (+ 1.0 (* 0.08 track)))
                   (vec3 0.35 0.345 0.33) (* 0.7 mended)))
         (tar (mix tar (vec3 0.56 0.54 0.51)
                   (* 0.12 (stone-face pebble)
                      (smoothstep 0.75 0.90 (stone-tone pebble)))))
         ;; Leaves a hand or two across, fewer where the wheels sweep the lane,
         ;; given up where a pixel spans several.
         (fallen (* (smoothstep 0.80 0.84 (value-noise (* on 19.0)))
                    (+ 0.1 (* 0.9 (smoothstep 1.0 2.5 d)))
                    (smoothstep 0.3 0.8 (value-noise (* on 0.5)))
                    (- 1.0 (smoothstep 0.015 0.05 edge-width))))
         ;; Its cracks: open ones dark, sealed ones a band of black
         ;; bitumen; a pothole's floor the gravel under it.
         (tar (* tar (- 1.0 (* 0.22 (swizzle look :y)))))
         (tar (mix tar (vec3 0.24 0.235 0.225) (* 0.8 (swizzle look :z))))
         ;; A pothole's floor is the dusty base course, dimmer under its
         ;; broken rim, which shadows the edge inside it.
         (tar (mix tar (* (mix (vec3 0.29 0.27 0.23) (vec3 0.35 0.33 0.29)
                               fleck)
                          (mix 0.85 1.12 grain)
                          (- 1.0 (* 0.45 (- 1.0 (smoothstep 0.3 1.0
                                                            (swizzle look
                                                                     :w))))))
                   (swizzle look :w)))
         (tar (mix tar (mix (vec3 0.34 0.21 0.12) (vec3 0.52 0.36 0.18)
                            (value-noise (* on 5.3)))
                   (* fallen (- 1.0 (swizzle look :w)))))
         (sand (* (mix (vec3 0.58 0.51 0.39) (vec3 0.67 0.59 0.46) fleck)
                  (mix 0.90 1.05 grain)))
         (lane-top (mix (mix sand tar (swizzle look :x))
                        (* (vec3 0.64 0.63 0.60) (mix 0.96 1.03 fleck))
                        far))
         (carriage (mix gravel lane-top paved))
         (verge (mix carriage ground
                     (* (clamp (+ (* 1.6 (smoothstep half-width
                                                     (+ half-width shoulder)
                                                     d))
                                  ;; Grass shows among gravel, not through
                                  ;; asphalt.
                                  (* 0.5 (- grain 0.5) (- 1.0 paved)))
                               0.0 1.0)
                        (- 1.0 far))))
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

;;; How bare a built road's batters leave XZ, as EARTHWORK-FACES, from the
;;; ground's HEIGHT there and the road ROAD-NEAREST found (or none), with
;;; the metres along the road and out from its line.
(define-shader-abstraction road-faces (segments index xz height found)
  `(let* ((rf-road (road-point ,segments ,index ,xz ,found))
          (rf-across (abs (road-point-across rf-road)))
          ;; The formation is the tread, or a lattice cell where that is
          ;; wider (road_formation.cc).
          (rf-formation (max (+ (swizzle road-shape :x)
                                (swizzle road-shape :y))
                             (* 1.01 (swizzle scale :x)))))
     (vec4 (* (road-point-found rf-road) (- 1.0 (road-point-footpath rf-road))
              (step rf-formation rf-across)
              (earthwork-faces ,xz
                               (- ,height
                                  (- (road-point-centre rf-road)
                                     (* (swizzle road-shape :z)
                                        (swizzle road-shape :x))))
                               (- rf-across rf-formation) road-batter))
           (road-point-along rf-road) rf-across)))

;;; A built road's tread (x: 1 on it, and under a bridge's deck, where
;;; nothing grows up through the planks) and its verge (y), kept mown and
;;; trodden for a couple of metres past the shoulder, frayed at its outer
;;; edge, at XZ for the road ROAD-NEAREST found there (or none).
(define-shader-abstraction road-verge (segments index xz found)
  `(let* ((rv-road (road-point ,segments ,index ,xz ,found))
          (rv-d (abs (road-point-across rv-road)))
          (rv-built (* (road-point-found rv-road)
                       (- 1.0 (road-point-footpath rv-road))))
          (rv-tread (+ (swizzle road-shape :x) (swizzle road-shape :y)))
          (rv-fray (* 0.9 (- (value-noise (* ,xz 0.7)) 0.5))))
     (vec2 (* (max rv-built (road-point-deck rv-road))
              (- 1.0 (step (- rv-tread 0.05) rv-d)))
           (* rv-built
              (- 1.0 (smoothstep (+ rv-tread 1.6) (+ rv-tread 3.0)
                                 (+ rv-d rv-fray)))))))

;;; A footpath: earth worn through whatever grows, frayed at its sides.
(define-shader-function footpath-albedo (ground across micro meso edge-width)
  (let* ((d (+ (abs across) (* 0.25 (- (swizzle meso :x) 0.5))))
         (earth (* (mix (vec3 0.42 0.34 0.25) (vec3 0.50 0.41 0.30)
                        (swizzle micro :x))
                   1.0)))
    (mix ground earth (line-cover d 0.7 edge-width))))

;;; -- sky -------------------------------------------------------------------

(define-shader-function fullscreen-corner (index)
  (vec2 (if (= index 1.0) 3.0 -1.0)
        (if (= index 2.0) 3.0 -1.0)))

(define-shader sky-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (ndc :vec2 :location 0)))
  (let* ((corner (fullscreen-corner (float vertex-index))))
    (set-output clip-position
                (vec4 (swizzle corner :x) (* -1.0 (swizzle corner :y))
                      0.0 1.0))
    (set-output ndc corner)))

;;; A provisional sky: the haze at the horizon deepening to blue overhead,
;;; and the sun.  Behind everything, at the reversed-Z far plane.
;;; As in sky.metal: a three-stop atmosphere with Mie lobes about the sun,
;;; high cirrus veils, a cumulus deck of value-noise fBm, the sun's disc,
;;; corona, and bloom, and at night the moon and the turning stars.

(define-shader-function sky-hash (n)
  (fract (* (sin n) 43758.5453)))

(define-shader-function sky-noise (p)
  (let* ((i (floor p))
         (f0 (fract p))
         (f (* f0 (* f0 (- (vec3 3.0 3.0 3.0) (* f0 2.0)))))
         (n (+ (swizzle i :x) (* (swizzle i :y) 57.0) (* (swizzle i :z) 113.0)))
         (fx (swizzle f :x))
         (fy (swizzle f :y)))
    (mix (mix (mix (sky-hash n) (sky-hash (+ n 1.0)) fx)
              (mix (sky-hash (+ n 57.0)) (sky-hash (+ n 58.0)) fx) fy)
         (mix (mix (sky-hash (+ n 113.0)) (sky-hash (+ n 114.0)) fx)
              (mix (sky-hash (+ n 170.0)) (sky-hash (+ n 171.0)) fx) fy)
         (swizzle f :z))))

;;; The fBm's domain turns between octaves to break the lattice's grain.
(define-shader-function sky-octave (p)
  (* 2.03 (vec3 (+ (* 0.8 (swizzle p :x)) (* 0.6 (swizzle p :z)))
                (+ (swizzle p :y) 7.31)
                (+ (* -0.6 (swizzle p :x)) (* 0.8 (swizzle p :z))))))

(define-shader-function sky-fbm (p0)
  (let* ((p1 (sky-octave p0))
         (p2 (sky-octave p1))
         (p3 (sky-octave p2)))
    (+ (* 0.5 (sky-noise p0)) (* 0.25 (sky-noise p1))
       (* 0.125 (sky-noise p2)) (* 0.0625 (sky-noise p3)))))

(define-shader-function sky-atmosphere (ray sun)
  (let* ((daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.08 0.34 (swizzle sun :y)))))
         (thickness (- 1.0 (abs (swizzle ray :y))))
         ;; Crisp Scandinavian alpine sky: deep cobalt zenith grading through
         ;; clean cerulean to a luminous glacial-blue horizon.
         (zenith (mix (srgb (vec3 0.015 0.030 0.10)) (srgb (vec3 0.024 0.14 0.54))
                      daylight))
         (middle (mix (srgb (vec3 0.022 0.042 0.12)) (srgb (vec3 0.13 0.40 0.84))
                      daylight))
         (horizon (mix (srgb (vec3 0.032 0.046 0.10))
                       (srgb (vec3 0.58 0.78 0.96)) daylight))
         (t0 (expt thickness 0.72))
         (gradient (if (< t0 0.62) (mix zenith middle (/ t0 0.62))
                       (mix middle horizon (/ (- t0 0.62) 0.38))))
         (band (expt thickness 4.0))
         (warmed (mix gradient (srgb (vec3 0.94 0.52 0.26))
                      (* 0.14 golden band)))
         (toward (max (dot ray sun) 0.0))
         (scatter (mix (srgb (vec3 1.0 0.98 0.90)) (srgb (vec3 1.0 0.62 0.32))
                       golden))
         (above (+ warmed
                   (* scatter
                      (* daylight
                         (+ (* (expt toward 4.0) (+ 0.08 (* 0.12 golden)))
                            (* (expt toward 32.0) (+ 0.14 (* 0.24 golden))
                               (+ 0.4 (* 0.6 band))))))))
         (below (mix (* (srgb (vec3 0.08 0.09 0.13)) (+ 0.2 (* 0.8 daylight)))
                     horizon (expt thickness 8.0))))
    (if (>= (swizzle ray :y) 0.0) above below)))

;;; The detail only moves a cloud's edge: it adds less than a fifth, so
;;; where the base alone falls that far short of the edge, or already past
;;; it, the answer is clear sky or solid cloud without it.
(define-shader-function cloud-shape (p coverage time)
  (let* ((base (sky-fbm (* p 0.3)))
         (edge (mix 0.68 0.38 (clamp coverage 0.0 1.0)))
         (near-edge (and (> base (- edge 0.22)) (< base (+ edge 0.16))))
         (detail (counted-fold (once (if near-edge (uint 1) (uint 0)) unused
                                0.0)
                   (sky-fbm (+ (* p 1.35)
                               (vec3 (* time 0.05) 0.0 (* time 0.03)))))))
    (smoothstep edge (+ edge 0.14) (+ base (* detail 0.22)))))

(define-shader-function cloud-light (density ray sun)
  (let* ((daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.08 0.34 (swizzle sun :y)))))
         (sunset (* golden golden))
         ;; True HDR sunlit cumulus crowns with crisp blue-slate undersides
         ;; and a bright forward-scattered silver lining toward the sun.
         (lit (mix (* (srgb (vec3 1.0 1.0 1.0)) 2.15)
                   (* (srgb (vec3 1.0 0.84 0.62)) 1.70)
                   sunset))
         (shade (mix (srgb (vec3 0.36 0.48 0.68)) (srgb (vec3 0.40 0.42 0.60))
                     sunset))
         (core (expt (clamp density 0.0 1.0) 0.78))
         (toward (expt (max (dot ray sun) 0.0) 12.0))
         (cloud (+ (mix lit shade (* 0.65 core))
                   (* lit (* toward (+ 0.35 (* 0.65 (- 1.0 core)))
                             (+ 0.60 (* 0.70 golden))
                             daylight)))))
    (mix (* cloud (vec3 0.030 0.038 0.060)) cloud daylight)))

;;; The night sky, after Luv's: a hash of a whole lattice site without a
;;; sine (a collapsed x + 57y + 113z sine hash streaks at the stars'
;;; frequencies), and value noise over it.
(define-shader-function lattice-hash (site)
  (let* ((scattered (fract (* site 0.1031)))
         (shift (dot scattered (+ (swizzle scattered :zyx)
                                  (vec3 31.32 31.32 31.32))))
         (folded (+ scattered (vec3 shift shift shift))))
    (fract (* (+ (swizzle folded :x) (swizzle folded :y))
              (swizzle folded :z)))))

(define-shader-function lattice-noise (p)
  (let* ((i (floor p))
         (f0 (fract p))
         (f (* f0 (* f0 (- (vec3 3.0 3.0 3.0) (* f0 2.0)))))
         (fx (swizzle f :x))
         (fy (swizzle f :y)))
    (mix (mix (mix (lattice-hash i)
                   (lattice-hash (+ i (vec3 1.0 0.0 0.0))) fx)
              (mix (lattice-hash (+ i (vec3 0.0 1.0 0.0)))
                   (lattice-hash (+ i (vec3 1.0 1.0 0.0))) fx) fy)
         (mix (mix (lattice-hash (+ i (vec3 0.0 0.0 1.0)))
                   (lattice-hash (+ i (vec3 1.0 0.0 1.0))) fx)
              (mix (lattice-hash (+ i (vec3 0.0 1.0 1.0)))
                   (lattice-hash (+ i (vec3 1.0 1.0 1.0))) fx) fy)
         (swizzle f :z))))

;;; A direction turned about a unit axis by an angle.
(define-shader-function turned (v axis angle)
  (let* ((c (cos angle))
         (across (vec3 (- (* (swizzle axis :y) (swizzle v :z))
                          (* (swizzle axis :z) (swizzle v :y)))
                       (- (* (swizzle axis :z) (swizzle v :x))
                          (* (swizzle axis :x) (swizzle v :z)))
                       (- (* (swizzle axis :x) (swizzle v :y))
                          (* (swizzle axis :y) (swizzle v :x))))))
    (+ (* v c) (* across (sin angle))
       (* axis (* (dot axis v) (- 1.0 c))))))

;;; One layer of stars: the sky's directions fall into a lattice of cells,
;;; one star in each, kept clear of its cell's walls so its glow is never
;;; cut.  A few are bright and most faint; each twinkles on its own phase.
;;; Returns the light in x and a hash to colour it by in y.
(define-shader-function star-layer (direction cells sharpness time)
  (let* ((point (* direction cells))
         (cell (floor point))
         (local (fract point))
         (place-x (lattice-hash (+ cell (vec3 19.7 5.3 11.1))))
         (place-y (lattice-hash (+ cell (vec3 3.1 23.9 7.7))))
         (place-z (lattice-hash (+ cell (vec3 41.3 13.7 29.5))))
         (bright (lattice-hash (+ cell (vec3 7.9 31.1 17.3))))
         (centre (+ (vec3 0.25 0.25 0.25)
                    (* (vec3 place-x place-y place-z) 0.5)))
         (offset (- local centre))
         (magnitude (expt bright 9.0))
         (twinkle (+ 0.74 (* 0.26 (sin (+ (* time 2.3) (* place-x 43.0)))))))
    (vec2 (* magnitude twinkle (exp (* -1.0 sharpness (dot offset offset))))
          place-y)))

;;; The night: stars in two layers, the Milky Way's band with its dust
;;; lane, and the moon, its face lit from wherever the sun is.  `stars-at`
;;; is the view ray carried back to where the stars stood at midnight.
(define-shader-function night-sky (ray stars-at sun moon moonlight daylight
                                   time)
  (let* ((rise (swizzle ray :y))
         (night (- 1.0 (smoothstep 0.0 0.30 daylight)))
         (clear (* night (smoothstep -0.02 0.16 rise)
                   (- 1.0 (* 0.4 moonlight))))
         ;; The moon: a disc drawn larger than life, shaded as the sphere
         ;; it is.
         (radius 0.017)
         (along (dot ray moon))
         (face (/ (- ray (* moon along)) radius))
         (r2 (dot face face))
         (disc (* (- 1.0 (smoothstep 0.86 1.0 r2)) (step 0.0 along)))
         ;; By day, below the horizon, and behind the moon no star shows,
         ;; and none is looked for.
         (starry (> (* clear (- 1.0 disc)) 0.0))
         (starlight
           (counted-fold (once (if starry (uint 1) (uint 0)) unused
                          (vec3 0.0 0.0 0.0))
             (let* ((galaxy-axis (vec3 0.42 0.55 -0.72))
                    (off-band (dot stars-at galaxy-axis))
                    (band (exp (* -20.0 (* off-band off-band))))
                    (structure (+ (* 0.58 (lattice-noise (* stars-at 15.0)))
                                  (* 0.42 (lattice-noise (* stars-at 44.0)))))
                    (galaxy (* band (+ 0.10 (* 1.25 structure))
                               (- 1.0 (* 0.55 (smoothstep
                                               0.42 0.66
                                               (lattice-noise
                                                (* stars-at 7.0)))))))
                    (near (star-layer stars-at 46.0 150.0 time))
                    (far (star-layer stars-at 110.0 190.0 time))
                    (tint (mix (vec3 0.72 0.82 1.0) (vec3 1.0 0.86 0.68)
                               (smoothstep 0.35 0.95 (swizzle near :y)))))
               (+ (* tint (* 2.6 (swizzle near :x)))
                  (* (vec3 0.90 0.93 1.0)
                     (* 1.1 (swizzle far :x) (+ 1.0 (* 1.6 band))))
                  (* (vec3 0.60 0.66 0.94) (* 0.085 galaxy))))))
         (normal (- face (* moon (sqrt (max (- 1.0 r2) 0.0)))))
         (lit (smoothstep -0.05 0.20 (dot normal sun)))
         (maria (counted-fold (once (if (> disc 0.0) (uint 1) (uint 0)) unused
                               0.0)
                  (lattice-noise (+ (* face 1.8) (vec3 13.0 5.0 9.0)))))
         (surface (* (+ 0.66 (* 0.50 maria)) (+ 0.05 (* 0.95 lit))))
         (up (smoothstep -0.03 0.03 (swizzle moon :y)))
         (moon-light (* (vec3 0.94 0.95 1.0) up
                        (+ (* disc surface (mix 0.42 2.4 night))
                           (* moonlight
                              (+ (* 0.30 (expt (max along 0.0) 260.0))
                                 (* 0.05 (expt (max along 0.0) 18.0))))))))
    (+ (* starlight clear (- 1.0 disc)) moon-light)))

(define-shader sky-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)))
  (let* (;; The direction this sample looks along is the jittered camera's,
         ;; as the geometry's is: unjittered, the sky would stay on the
         ;; raster's grid while everything before it moved, and slip by
         ;; the jitter against it once resolved.
         (looking (- ndc (swizzle temporal :zw)))
         (ray (normalize (+ (swizzle view-forward :xyz)
                            (* (swizzle view-right :xyz) (swizzle looking :x))
                            (* (swizzle view-up :xyz) (swizzle looking :y)))))
         (sun (normalize (swizzle sky-sun :xyz)))
         (moon (normalize (swizzle sky-moon :xyz)))
         (time (swizzle camera-position :w))
         (cloudiness (swizzle sun-direction :w))
         (rise (swizzle ray :y))
         (lifted (max rise 0.05))
         (daylight (smoothstep -0.08 0.18 (swizzle sun :y)))
         (golden (* daylight (- 1.0 (smoothstep 0.08 0.34 (swizzle sun :y)))))
         ;; The stars turn about the pole with the hours; the clouds pass
         ;; in front of them and of the moon.
         (stars-at (turned ray (normalize (swizzle sky-pole :xyz))
                           (swizzle sky-sun :w)))
         (atmosphere (+ (sky-atmosphere ray sun)
                        (night-sky ray stars-at sun moon (swizzle sky-moon :w)
                                   daylight time)))
         ;; High cirrus: soft wind-sheared veils far above the deck.
         (cirrus-at (+ (* ray (/ 900.0 lifted))
                       (vec3 (* time 0.6) 0.0 (* time 0.25))))
         (streak (* (smoothstep 0.48 0.85
                                (sky-fbm (* cirrus-at
                                            (vec3 0.0035 0.008 0.0065))))
                    (smoothstep 0.08 0.25 rise)
                    (+ 0.10 (* 0.08 cloudiness))))
         (cirrus (mix (srgb (vec3 0.9 0.95 1.05)) (srgb (vec3 1.0 0.9 0.8))
                      (expt (max (dot ray sun) 0.0) 4.0)))
         (veiled (mix atmosphere (* cirrus (+ 0.05 (* 0.95 daylight)))
                      (* streak (+ 0.25 (* 0.75 daylight)))))
         ;; The cumulus deck, projected onto a dome.
         (deck-at (+ (* ray (/ 200.0 lifted))
                     (vec3 (* time 2.0) 0.0 (* time 1.0))))
         (clouds (* (cloud-shape (* deck-at 0.01) cloudiness time)
                    (smoothstep 0.05 0.1 rise)))
         (clouded (mix veiled (cloud-light clouds ray sun) (* clouds 0.9)))
         ;; The horizon meets the exact fog colour the ground fades to.
         (fogged (mix clouded (swizzle fog-color :xyz)
                      (expt (- 1.0 (clamp rise 0.0 1.0)) 6.0)))
         (toward (max (dot ray sun) 0.0))
         (sun-color (mix (srgb (vec3 1.0 0.96 0.84)) (srgb (vec3 1.0 0.58 0.28))
                         golden))
         (occlude (- 1.0 (* (clamp clouds 0.0 1.0) 0.92)))
         (sunlit (+ fogged
                    (* sun-color
                       (+ (* occlude (+ (* (expt toward 2400.0) 7.5)
                                        (* (expt toward 140.0) 0.75)))
                          (* (expt toward 12.0) 0.11 daylight)))))
         ;; A heavy overcast closes into a soft grey, its brightness falling
         ;; toward the horizon, and hides the sun.
         (overcast (smoothstep 0.70 1.0 cloudiness))
         (grey (* (swizzle fog-color :xyz)
                  (+ 0.92 (* 0.14 (clamp rise 0.0 1.0)))))
         (closed (mix sunlit grey (* overcast 0.9)))
         (misted (mix closed (* (swizzle fog-color :xyz) 1.06)
                      (* (swizzle relief :w)
                         (- 1.0 (smoothstep -0.02 0.22 rise)))))
         (far (vec4 ray 0.0)))
    (set-output color (vec4 misted 1.0))
    (set-output motion (- (clip-uv (* previous-view-proj far))
                          (clip-uv (* view-proj far))))))

(define-shader-program sky
  :vertex sky-vertex
  :fragment sky-fragment)

;;; -- draw lists and meshes ------------------------------------------------

;;; A streamed vertex is eleven words: position, normal, uv as floats, then
;;; RGBA8 colour, four flag bytes (lit, fogged, wind, flutter), and four
;;; bytes of what the surface is made of (render::Surface: metallic,
;;; roughness, clear coat, and sheen above a flag that it is a material).
;;; The rows below are the layout's one statement: CMake reads them into
;;; the header whose static_asserts hold render::Vertex to them
;;; (nhal_renderer.cc), so a field moved on one side stops the build.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *streamed-vertex*
    '((:stride 11)
      (:px 0) (:py 1) (:pz 2)
      (:nx 3) (:ny 4) (:nz 5)
      (:u 6) (:v 7)
      (:color 8)
      (:lit 9)                          ; with fogged, wind, flutter
      (:surface 10)))                   ; render::Surface

  (defun vertex-offset (field)
    (float (second (assoc field *streamed-vertex*)))))

(define-shader-abstraction vertex-first (index)
  `(* ,index (uint ,(vertex-offset :stride))))

(define-shader-abstraction vertex-word (vertices first field)
  `(buffer-element ,vertices (+ ,first (uint ,(vertex-offset field)))))

(define-shader-abstraction vertex-float (vertices first field)
  `(bit-cast :float (vertex-word ,vertices ,first ,field)))

(define-shader-function byte-of (word shift)
  (/ (float (logand (shift-right word shift) (uint 255.0))) 255.0))

;;; Plants lean with the gust and their boughs shake.
(define-shader-function in-wind (world bend flutter time)
  (let* ((phase (+ (* (swizzle world :x) 0.043) (* (swizzle world :z) 0.051)))
         (gust (+ (sin (+ (* time 1.13) phase))
                  (* 0.45 (sin (+ (* time 2.63) (* phase 1.7) 1.3)))))
         (bough (sin (+ (* time 3.9) (* phase 2.3) 0.7)))
         (flick (sin (+ (* time 8.4) (* phase 13.0) (* (swizzle world :y) 1.9))))
         (lean (* 0.26 bend))
         (shake (* 0.11 (* flutter (+ 0.55 (* 0.45 (abs gust)))))))
    (+ world
       (vec3 (+ (* 0.79 (* gust lean))
                (* (+ (* 0.62 bough) (* 0.44 flick)) shake))
             (* -1.0 (+ (* 0.15 (* (abs gust) lean))
                        (* 0.10 (* (abs bough) shake))))
             (+ (* 0.53 (* gust lean))
                (* (- (* 0.47 bough) (* 0.38 flick)) shake))))))

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *draw*
    '((model :mat4)
      (previous-model :mat4)
      (normal-x :vec4)             ; the model's normal matrix, by columns;
                                   ; w 1 where last frame's vertices are
                                   ; bound beside these
      (normal-y :vec4)             ; w 1 for meshes with wind or streamed lists
      (normal-z :vec4))))

(define-shader uber-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world :vec3 :location 0)
               (surface-normal :vec3 :location 1)
               (uv :vec2 :location 2)
               (tint :vec4 :location 3)
               (shading :vec4 :location 4)   ; lit, fogged, foliage, 0
               (here :vec4 :location 5)
               (then :vec4 :location 6)
               (made :vec4 :location 7)
               (finish-extra :vec2 :location 8))        ; coat roughness, AO
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (vertices :storage-buffer :binding 1 :element :uint)
                 (draw :uniform-block :binding 2 :members #.*draw*)
                 (vertices-before :storage-buffer :binding 3 :element :uint)))
  (let* ((first (vertex-first vertex-index))
         (local (vec4 (vertex-float vertices first :px)
                      (vertex-float vertices first :py)
                      (vertex-float vertices first :pz)
                      1.0))
         ;; Streamed lists rebuilt each frame (the CPU-skinned figure)
         ;; bring last frame's vertices for their motion.
         (local-before (if (> (swizzle normal-x :w) 0.5)
                           (vec4 (vertex-float vertices-before first :px)
                                 (vertex-float vertices-before first :py)
                                 (vertex-float vertices-before first :pz)
                                 1.0)
                           local))
         (normal (vec3 (vertex-float vertices first :nx)
                       (vertex-float vertices first :ny)
                       (vertex-float vertices first :nz)))
         (packed (vertex-word vertices first :color))
         (flags (vertex-word vertices first :lit))
         (stuff (vertex-word vertices first :surface))
         (is-material (step 0.5 (byte-of stuff (uint 24.0))))
         (raw-bend (byte-of flags (uint 16.0)))
         ;; Material vertices reuse the wind byte for baked ambient occlusion
         ;; darkness (0 = open); plain vertices carry plant bend there.
         (bend (* raw-bend (- 1.0 is-material)))
         (ao (if (> is-material 0.5) (- 1.0 raw-bend) 1.0))
         (flutter (* (byte-of flags (uint 24.0)) (- 1.0 is-material)))
         (time (swizzle camera-position :w))
         (placed (swizzle (* model local) :xyz))
         (windy (> (swizzle normal-y :w) 0.5))
         (position (if windy (in-wind placed bend flutter time) placed))
         (previous (swizzle (* previous-model local-before) :xyz))
         (before (if windy (in-wind previous bend flutter (swizzle relief :z))
                     previous))
         (current (* view-proj (vec4 position 1.0))))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output world position)
    (set-output surface-normal
                (+ (* (swizzle normal-x :xyz) (swizzle normal :x))
                   (* (swizzle normal-y :xyz) (swizzle normal :y))
                   (* (swizzle normal-z :xyz) (swizzle normal :z))))
    (set-output uv (vec2 (vertex-float vertices first :u)
                         (vertex-float vertices first :v)))
    (set-output tint (vec4 (srgb (vec3 (byte-of packed (uint 0.0))
                                       (byte-of packed (uint 8.0))
                                       (byte-of packed (uint 16.0))))
                           (byte-of packed (uint 24.0))))
    (set-output finish-extra
                (vec2 (/ (float (logand (shift-right flags (uint 9))
                                        (uint 127))) 127.0)
                      ao))
    ;; Bit 8 carries fog. Lit values above 1 carry wear;
    ;; lit above 1 is a weathered film, worn (lit - 2) / 253, which the
    ;; fourth lane carries as one more than its wear.
    (set-output shading (vec4 (min (* 255.0 (byte-of flags (uint 0.0))) 1.0)
                              (float (logand (shift-right flags (uint 8)) (uint 1)))
                              flutter
                              (* (step 1.5 (* 255.0 (byte-of flags
                                                             (uint 0.0))))
                                 (+ 1.0 (/ (- (* 255.0 (byte-of flags
                                                                (uint 0.0)))
                                              2.0)
                                           253.0)))))
    (set-output here current)
    (set-output then (* previous-view-proj (vec4 before 1.0)))
    (set-output made (vec4 (byte-of stuff (uint 0.0))
                           (byte-of stuff (uint 8.0))
                           (byte-of stuff (uint 16.0))
                           (byte-of stuff (uint 24.0))))))

;;; The sky seen in the water: the sky program's atmosphere, haze, overcast,
;;; and valley mist, without the clouds' detail, which ripples would break.
(define-shader-function water-sky (ray sun fog cloudiness mist)
  (let* ((rise (swizzle ray :y))
         (atmosphere (sky-atmosphere ray sun))
         (fogged (mix atmosphere fog
                      (expt (- 1.0 (clamp rise 0.0 1.0)) 6.0)))
         (veiled (mix fogged (* fog 1.08)
                      (* 0.35 cloudiness (smoothstep 0.05 0.3 rise))))
         (overcast (smoothstep 0.70 1.0 cloudiness))
         (grey (* fog (+ 0.92 (* 0.14 (clamp rise 0.0 1.0)))))
         (closed (mix veiled grey (* overcast 0.9))))
    (mix atmosphere
         (mix closed (* fog 1.06)
              (* mist (- 1.0 (smoothstep -0.02 0.22 rise))))
         (smoothstep -0.24 0.0 rise))))

;;; GGX's distribution of microfacet normals, for alpha = roughness
;;; squared, and the height-correlated Smith visibility that goes with it.
(define-shader-function ggx (n-dot-h a2)
  (let* ((d (+ (* n-dot-h n-dot-h (- a2 1.0)) 1.0)))
    (/ a2 (* 3.14159265 (* d d)))))

(define-shader-function smith (n-dot-l n-dot-v a2)
  (/ 0.5 (+ (* n-dot-l (sqrt (+ (* n-dot-v n-dot-v (- 1.0 a2)) a2)))
            (* n-dot-v (sqrt (+ (* n-dot-l n-dot-l (- 1.0 a2)) a2)))
            0.00001)))

;;; A material's light, as a Principled BSDF has it: the diffuse body
;;; (none where it is metal) in the same light as everything else, the
;;; sun's highlight from GGX microfacets, the sky reflected in the mirror
;;; direction and blurred toward the light all round as the surface
;;; roughens, and over it all a clear coat, a second sharp and colourless
;;; reflection, as on a car's paint. The sun is not a point, so no
;;; highlight is ever sharper than its disc allows. Returns the light
;;; reflected (rgb) and how much of it is the mirror's (a), so that glass
;;; can let the rest through.  SEEN is how much of the sky the mirror
;;; sees, 0 to 1: the ground's own facets and whatever shades it hide some.
(define-shader-function material-light (albedo made n eye sun diffuse-light
                                        sun-light sky-light sky-dir fog cloud
                                        mist seen body-opacity coat-rough)
  (let* ((metallic (swizzle made :x))
         (rough (max (swizzle made :y) 0.03))
         (coat (swizzle made :z))
         (sheen (clamp (* (- (swizzle made :w) 0.502) 2.008) 0.0 1.0))
         (n-dot-v (max (dot n eye) 0.001))
         (n-dot-l (clamp (dot n sun) 0.0 1.0))
         (half-way (normalize (+ sun eye)))
         (n-dot-h (max (dot n half-way) 0.0))
         (v-dot-h (max (dot eye half-way) 0.0))
         (f0 (mix (vec3 0.04 0.04 0.04) albedo metallic))
         ;; Two unit vectors' dot can round past 1, and a power of the
         ;; tiny negative left is NaN under Metal's fast math: looking
         ;; straight away from the sun, one pixel's NaN would spread
         ;; through the bloom and the temporal history into a black stain.
         (schlick (expt (max (- 1.0 v-dot-h) 0.0) 5.0))
         (grazing (expt (max (- 1.0 n-dot-v) 0.0) 5.0))
         (r-sun (max rough 0.2))
         (a2 (* r-sun r-sun r-sun r-sun))
         (f-sun (+ f0 (* (- (vec3 1.0 1.0 1.0) f0) schlick)))
         ;; Diffuse light here carries no 1/pi, so neither does this.
         (glint (* f-sun (* 3.14159265 (ggx n-dot-h a2)
                            (smith n-dot-l n-dot-v a2) n-dot-l)))
         (reflected (normalize (- (* (* 2.0 n-dot-v) n) eye)))
         (sky-seen (water-sky reflected sky-dir fog cloud mist))
         (blurred (mix sky-seen (hemisphere-lobes sky-light reflected
                                                 (smoothstep 0.6 0.95 cloud))
                       (smoothstep 0.02 0.5 rough)))
         (smooth (- 1.0 rough))
         (f-env (+ f0 (* (- (max (vec3 smooth smooth smooth) f0) f0)
                         grazing)))
         (body (* (* albedo (- 1.0 metallic)) diffuse-light
                  (- (vec3 1.0 1.0 1.0) f-env)))
         (mirror (* f-env blurred))
         (fc (* coat (+ 0.04 (* (max 0.0 (- 0.96 coat-rough)) grazing))))
         (rc (max 0.18 coat-rough))
         (a2c (* rc rc rc rc))
         (coat-sky (mix sky-seen (hemisphere-lobes sky-light reflected
                                                   (smoothstep 0.6 0.95 cloud))
                        (smoothstep 0.02 0.5 coat-rough)))
         (coat-glint (* coat (* (+ 0.04 (* 0.96 schlick))
                                (* 3.14159265 (ggx n-dot-h a2c)
                                   (smith n-dot-l n-dot-v a2c) n-dot-l))))
         (cloth (* sheen (* 0.35 (expt (max (- 1.0 n-dot-v) 0.0) 3.0))
                   (mix albedo (vec3 1.0 1.0 1.0) 0.4) diffuse-light))
         (base-light (+ (* body-opacity body) (* glint sun-light)))
         (reflection (* seen (+ (* mirror (- 1.0 fc)) (* fc coat-sky)))))
    (vec4 (+ (* base-light (- 1.0 fc)) (* coat-glint sun-light) cloth
             reflection)
          (clamp (+ (* (swizzle f-env :y) (- 1.0 fc)) fc) 0.0 1.0))))

;;; A sea-only, periodic travel-time field (game/shore_surf.cc), sampled at
;;; the same lattice sites as the ground but at its own bounded resolution.
;;; The direction's length carries the coastal/coherence mask, not a unit
;;; vector across a headland's conflicting arrivals. This shapes materials
;;; only: the shared CPU/GPU Gerstner surface remains the physical water.
(define-shader-abstraction shore-field (xz)
  `(only-where (> (swizzle size :z) 0.0) (vec4 0.0 0.0 0.0 0.0)
     (sample-level shore-surf linear-repeat
                    (+ (/ ,xz (* (swizzle size :xy)
                                  (vec2 (swizzle scale :x)
                                        (swizzle scale :z))))
                       (/ (vec2 0.5 0.5) (max (swizzle size :zw)
                                              (vec2 1.0 1.0))))
                    0.0)))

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
;;; potential, and fine-grain slope strength) are baked into a four-attachment
;;; 1024x2048 atlas:
;;;
;;;   Local rings 0..3: four 512x512 tiles in the top half (y 0..1024), each
;;;   holding 510x510 toroidal texels plus a 1-texel wrap border on all four
;;;   sides so hardware bilinear filtering wraps cleanly with zero bleed.
;;;   Global ring 4: one 1024x1024 periodic world tile in the bottom half
;;;   (y 1024..2048), holding 1022x1022 texels plus a 1-texel wrap border.
;;;
;;; Both terrain and road-ribbon fragments read the same cached dry surface,
;;; add fine micro-detail slope at the live camera pixel's footprint, and then
;;; apply rain, coastal swash, vehicle snow tracks, shadows, lighting, and haze.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *ground-cache*
    '((level0 :vec4)               ; origin x, origin z, span, 1 / span
      (level1 :vec4)
      (level2 :vec4)
      (level3 :vec4))))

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

(define-shader-function cache-radius (xz level)
  (let* ((off (abs (- (* (- xz (swizzle level :xy)) (swizzle level :w))
                      (vec2 0.5 0.5)))))
    (max (swizzle off :x) (swizzle off :y))))

(define-shader-function cache-ring-uv (xz slot-xy inv-span)
  (let* ((ring (* (fract (* xz inv-span)) 510.0)))
    (/ (+ slot-xy ring (vec2 1.0 1.0)) (vec2 1024.0 2048.0))))

(define-shader-function cache-world-uv (xz period)
  (let* ((ring (* (fract (/ xz period)) 1022.0)))
    (/ (+ (vec2 0.0 1024.0) ring (vec2 1.0 1.0)) (vec2 1024.0 2048.0))))

(define-shader-struct dry-ground
  (path-ground :vec3)
  (base-rough :float)
  (dry-slope :vec2)
  (powder :vec2)
  (normal :vec3)
  (wet-darkening :float)
  (puddle-pot :float)
  (grain-strength :float)
  (closure :float)
  (canopy-density :float)
  (canopy-warmth :float))

;;; Evaluate the complete static ground and road surface at WORLD-XZ / FIELD-UV
;;; over FOOTPRINT metres.  When SNAP-HEIGHT is true (the world-space bake
;;; pass), WORLD-Y is sampled from the height field and lifted onto crowned
;;; built roads so earthwork batters and strata match the live terrain.
(define-shader-abstraction eval-dry-ground (world-xz world-y field-uv footprint
                                            road-reach-expr snap-height)
  `(let* ((extent (swizzle size :xy))
          (road-reach ,road-reach-expr)
          (road-found (road-nearest road-segments road-index ,world-xz
                                    (>= road-reach 0.0)))
          (road (road-point road-segments road-index ,world-xz road-found))
          (road-across (road-point-across road))
          (road-built (* (road-point-found road)
                         (- 1.0 (road-point-footpath road))))
          (road-tread (+ (swizzle road-shape :x) (swizzle road-shape :y)))
          ;; Where a road is drawn exactly, the coarse lane's soft fringe
          ;; beside it gives way to what grows there.
          (road-owns (* (road-point-found road)
                        (- 1.0 (smoothstep (+ road-tread 3.0)
                                           (+ road-tread 6.0)
                                           (abs road-across)))))
          (road-slope (road-point-slope road))
          (road-normal (normalize (vec3 (* -1.0 (swizzle road-slope :x)) 1.0
                                        (* -1.0 (swizzle road-slope :y)))))
          (road-flat (* road-reach
                        (road-hold road-built 0.0 road-across road-shape)))
          (eval-y ,(if snap-height
                       `(mix ,world-y
                             (road-tread-height (road-point-centre road)
                                                road-across road-shape)
                             road-flat)
                       world-y))
          (eval-world (vec3 (swizzle ,world-xz :x) eval-y
                            (swizzle ,world-xz :y)))
          (field-at (+ ,field-uv (/ (vec2 0.5 0.5) extent)))
          ;; Lit and classified from the full-resolution normal, never the
          ;; lattice's, which changes with the level of detail; over a
          ;; road's tread, the road's own.
          (field-normal (normalize
                         (unpack-normal
                          (swizzle (sample normals linear-repeat field-at)
                                   :xy))))
          (normal (normalize (mix field-normal road-normal road-flat)))
          (have-fields (swizzle fields :x))
          (land (mix (vec4 0.5 0.0 0.0 0.0)
                     (sample landscape linear-repeat field-at) have-fields))
          (floor-sheet (mix (vec4 1.0 (swizzle normal :y) 0.0 0.0)
                            (sample ground linear-repeat field-at)
                            have-fields))
          (floor-fields (vec4 (swizzle floor-sheet :xy)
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
              (swizzle (road-verge road-segments road-index ,world-xz
                                   road-found)
                       :y)))
          (plants-here (* plants-here (- 1.0 mown)))
          (more-here (vec4 (* (swizzle more-here :xyz) (- 1.0 mown))
                           (swizzle more-here :w)))
          (scars-here (vec4 (* (swizzle scars-here :x) (- 1.0 mown))
                            (max (swizzle scars-here :y) (* 0.8 mown))
                            (swizzle scars-here :zw)))
          (above-sea (- eval-y (swizzle relief :x)))
          (rise (/ above-sea (max (swizzle relief :y) 1.0)))
          (stand (read-stand closure litter linear-repeat ,world-xz
                             (swizzle fields :y) (swizzle fields :zw)
                             (swizzle land :w)))
          (canopy-raw (* (sample-level closure linear-repeat
                                       (* ,world-xz (swizzle fields :zw)) 0.0)
                         (swizzle fields :y)))
          (metres (* (swizzle scale :x) (swizzle extent :x)))
          (micro (read-detail detail linear-repeat ,field-uv *detail-micro*
                              metres ,footprint))
          (meso (read-detail detail linear-repeat ,field-uv *detail-meso*
                             metres ,footprint))
          (macro (read-detail detail linear-repeat ,field-uv *detail-macro*
                              metres ,footprint))
          (region (read-detail detail linear-repeat ,field-uv *detail-region*
                               metres ,footprint))
          (surface (ground-surface eval-world normal land floor-fields rise
                                   above-sea stand plants-here more-here
                                   scars-here bedrock-here micro meso macro
                                   region))
          ;; An edge as sharp as a pixel's width on the ground allows.
          (road-edge (max (* 0.75 ,footprint) 0.04))
          ;; A paved lane's own surface, over its tread.
          (asphalt-here
            ;; IF accepts scalar and vector results. This fold also carries
            ;; the asphalt structure across its conditional.
            (counted-fold (once (if (> (* (road-point-paved road) road-built)
                                       0.0)
                                    (uint 1) (uint 0)) unused
              (make-asphalt :slope (vec2 0.0 0.0)
                            :look (vec4 0.0 0.0 0.0 0.0)
                            :rough 0.9 :grit 0.0))
              (asphalt (road-point-along road) road-across
                       (swizzle road-shape :x) ,footprint)))
          (paved-tread (* (road-point-paved road) road-built
                          (road-hold road-built 0.0 road-across road-shape)))
          (look (asphalt-look asphalt-here))
          ;; Beside a built road, its batters.
          (worked-ground
            (only-where (> road-built 0.0) (ground-surface-albedo surface)
              (earthwork-albedo (ground-surface-albedo surface)
                                (road-faces road-segments road-index
                                            ,world-xz eval-y road-found)
                                micro meso)))
          (road-ground
            (only-where (> road-built 0.0) worked-ground
              (road-albedo worked-ground road-across
                           (road-point-along road) (swizzle road-shape :x)
                           (swizzle road-shape :y) (road-point-paved road)
                           look micro meso road-edge)))
          (path-ground
            (mix road-ground
                 (footpath-albedo road-ground road-across micro meso
                                  road-edge)
                 (* (road-point-found road) (road-point-footpath road))))
          (tread-share (road-hold road-built 0.0 road-across road-shape))
          (powder (* (- 1.0 road-flat) (ground-surface-powder surface)))
          (wet-darkening (mix (mix 0.25 0.55
                                   (smoothstep 0.92 0.6
                                               (ground-surface-rough surface)))
                              0.4 tread-share))
          (puddle-pot (* paved-tread (smoothstep 0.3 0.7 (swizzle look :w))))
          ;; Separate the fine micro-detail slope strength from the macro/meso
          ;; relief and asphalt cracks so screen fragments can evaluate micro
          ;; grain at the live camera pixel's anisotropic footprint.
          (grain-strength (mix (* 0.35 (ground-surface-relief surface)
                                  (- 1.0 (* 0.6 road-flat)))
                               (* 0.07 (asphalt-grit asphalt-here))
                               paved-tread))
          (road-dir (road-point-dir road))
          (road-left (vec2 (* -1.0 (swizzle road-dir :y)) (swizzle road-dir :x)))
          (asphalt-base-slope (+ (* (swizzle (asphalt-slope asphalt-here) :x)
                                    road-dir)
                                 (* (swizzle (asphalt-slope asphalt-here) :y)
                                    road-left)))
          (meso-slope (* 0.65 (detail-slope meso *detail-meso*)
                         (ground-surface-relief surface)
                         (- 1.0 (* 0.6 road-flat))))
          (dry-slope (mix meso-slope asphalt-base-slope paved-tread))
          (road-rough (mix 0.88 (asphalt-rough asphalt-here)
                           (road-point-paved road)))
          (base-rough (mix (ground-surface-rough surface) road-rough
                           tread-share)))
     (make-dry-ground
      :path-ground path-ground
      :base-rough base-rough
      :dry-slope dry-slope
      :powder powder
      :normal normal
      :wet-darkening wet-darkening
      :puddle-pot puddle-pot
      :grain-strength grain-strength
      :closure (swizzle stand :x)
      :canopy-density (swizzle canopy-raw :z)
      :canopy-warmth (swizzle canopy-raw :w))))

;;; Apply live fine grain, weather wetness, coastal swash, vehicle snow tracks,
;;; sun shadows, PBR lighting, and atmospheric haze to a DRY-GROUND surface.
(define-shader-abstraction shade-ground-dynamic (dry footprint gi-sample
                                                 horizon-lit opp-horizon
                                                 wall-warmth bounce-albedo)
  `(let* ((extent (swizzle size :xy))
          (eye (swizzle camera-position :xyz))
          (distance (sqrt (dot (- world eye) (- world eye))))
          (xz (swizzle world :xz))
          (above-sea (- (swizzle world :y) (swizzle relief :x)))
          (field-at (+ field-uv (/ (vec2 0.5 0.5) extent)))
          (metres (* (swizzle scale :x) (swizzle extent :x)))
          (micro (read-detail detail linear-repeat field-uv *detail-micro*
                              metres ,footprint))
          (rain (swizzle road-batter :z))
          (puddle (* rain (dry-ground-puddle-pot ,dry)))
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
                     (wash (swizzle (shore-cycle
                                      (swizzle coast :x)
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
          (wet (max rain (* 0.9 swash)))
          (press (powder-height xz))
          (powder (dry-ground-powder ,dry))
          (snow-share (swizzle powder :x))
          (packed (* snow-share (smoothstep 0.0 0.13 (- 0.0 press))))
          (albedo (* (srgb (max (dry-ground-path-ground ,dry)
                                (vec3 0.0 0.0 0.0)))
                     (mix (vec3 1.0 1.0 1.0) (vec3 0.55 0.74 0.94) packed)
                     (- 1.0 (* wet (dry-ground-wet-darkening ,dry)))
                     (- 1.0 (* 0.45 puddle))))
          ;; Still water lies flat; fine micro grain evaluates at the camera
          ;; pixel's true footprint using the cached aggregate/relief strength.
          (slope (* (+ (dry-ground-dry-slope ,dry)
                       (* (dry-ground-grain-strength ,dry)
                          (detail-slope micro *detail-micro*)))
                    (- 1.0 puddle)))
          (near-slope
            (snow-detail-slope xz ,footprint snow-share powder packed))
          (normal (dry-ground-normal ,dry))
          (tilt (vec3 (+ (swizzle slope :x) (swizzle near-slope :x)) 0.0
                      (+ (swizzle slope :y) (swizzle near-slope :y))))
          (shaded (normalize (- normal (- tilt (* normal (dot tilt normal))))))
          (sun (swizzle sun-direction :xyz))
          ;; The relief brightens and dims the sun the ground itself
          ;; catches, more where that is little, and never puts it out:
          ;; one tilted normal stands for a pixel's worth of facets.
          (facing (clamp (/ (+ (dot normal sun) 0.08) 1.08) 0.0 1.0))
          (lambert-base (* facing
                           (+ 1.0 (clamp (/ (- (dot shaded sun)
                                               (dot normal sun))
                                            (+ facing 0.35))
                                         -0.75 0.90))))
          (sastrugi-lit (snow-self-shadow xz ,footprint snow-share sun packed))
          ;; The sun's shadow: a slope-scaled bias against acne on raking
          ;; ground, combined with long-range mountain horizons and distant
          ;; canopy closure where the cascades end.
          (shadow-sample (sun-lit-with-trust
                           shadow-map shadow-compare world
                           (+ 0.75 (* 3.1 (- 1.0 (max (dot normal sun) 0.0))))
                           1.0))
          (taps (swizzle shadow-sample :x))
          (shadow-trust (swizzle shadow-sample :y))
          (closure-here (dry-ground-closure ,dry))
          (canopy-far (mix 1.0 (- 1.0 (* 0.62 closure-here))
                           (* (- 1.0 shadow-trust) (swizzle world-gi :w))))
          (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                            (swizzle world :y) (swizzle relief :x)
                            (swizzle relief :y)))
          (direct (* (mix 1.0 (expt taps 1.3)
                          (clamp (* 2.5 (- 1.0 fog)) 0.0 1.0))
                     ,horizon-lit canopy-far sastrugi-lit))
          ;; Shade is lit by the sky alone: bluer than the sun's light
          ;; under a clear sky, but only grey under cloud.
          (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
          (fill (shade-fill direct overcast))
          (to-eye (/ (- eye world) (max distance 0.0001)))
          (flash (snow-flash xz ,footprint snow-share packed direct
                             overcast shaded sun to-eye))
          (dry-rough (mix (dry-ground-base-rough ,dry) 0.28 packed))
          (rough (mix (* dry-rough
                         (- 1.0 (* 0.35 wet (smoothstep 0.95 0.70 dry-rough))))
                      0.03 puddle))
          (bend (+ (dot (derivative-x shaded) (derivative-x shaded))
                   (dot (derivative-y shaded) (derivative-y shaded))))
          (alpha (* rough rough))
          (rough-seen (sqrt (sqrt (+ (* alpha alpha) (min (* 0.5 bend) 0.18)))))
          ;; How far above the horizon the mirror direction rises.
          (mirror-rise (- (* 2.0 (max (dot shaded to-eye) 0.0)
                             (swizzle shaded :y))
                          (swizzle to-eye :y)))
          (response (snow-light snow-share packed press shaded sun to-eye
                                lambert-base direct overcast))
          (indirect (world-sky-indirect (swizzle ambient :xyz)
                                        (swizzle sun-diffuse :xyz) sun
                                        (swizzle sky-sun :xyz) overcast shaded
                                        ,gi-sample
                                        (dry-ground-canopy-density ,dry)
                                        (max (dry-ground-canopy-warmth ,dry)
                                             ,wall-warmth)
                                        (swizzle world-gi :z)
                                        (swizzle world-gi :w)
                                        ,horizon-lit ,opp-horizon
                                        ,bounce-albedo direct 0.0))
          (sky-open (world-sky-open ,gi-sample
                                    (dry-ground-canopy-density ,dry)
                                    (swizzle world-gi :z)
                                    (swizzle world-gi :w) overcast 0.0))
          (diffuse-light (+ (* indirect (swizzle response :xyz))
                            (* (swizzle sun-diffuse :xyz)
                               (swizzle response :w))
                            (lamp-light lamp lamp-color world shaded)))
          (lit (swizzle (material-light albedo (vec4 0.0 rough-seen 0.0 0.0)
                                        shaded to-eye sun diffuse-light
                                        (* (swizzle sun-specular :xyz) direct)
                                        (swizzle ambient :xyz)
                                        (swizzle sky-sun :xyz)
                                        (swizzle fog-color :xyz)
                                        (swizzle sun-direction :w)
                                        (swizzle relief :w)
                                        (* (mix 0.4 1.0 direct)
                                           (mix 0.30 1.0 sky-open)
                                           (- 1.0 (* 0.75 (smoothstep
                                                           0.35 0.9 rough)))
                                           (mix 1.0 (smoothstep 0.0 0.3
                                                                mirror-rise)
                                                (smoothstep 0.15 0.5
                                                            rough))) 1.0 0.0)
                        :xyz)))
     (set-output color (vec4 (hazed (+ lit (* (swizzle sun-specular :xyz)
                                              (vec3 0.92 0.97 1.06) flash 3.2))
                                    world eye fog-color
                                    (swizzle sky-sun :xyz) relief)
                             1.0))
     (set-output motion (- (clip-uv then) (clip-uv here)))))

;;; Sample one atlas texture across the active fine level and its coarse
;;; neighbour inside the 0.40..0.495 transition band.
(define-shader-abstraction sample-cache-atlas (atlas uv-fine uv-coarse blend)
  `(let* ((fine (sample-level ,atlas linear-clamp ,uv-fine 0.0)))
     (if (> ,blend 0.0)
         (mix fine (sample-level ,atlas linear-clamp ,uv-coarse 0.0) ,blend)
         fine)))

;;; Shade ground or road ribbon from the four-attachment 1024x2048 world-space
;;; material cache.
(define-shader-abstraction shade-ground-cached ()
  `(let* ((across (derivative-x world))
          (along (derivative-y world))
          (footprint (expt (* (dot across across) (dot along along)) 0.25))
          (xz (swizzle world :xz))
          (period (* (swizzle size :xy)
                     (vec2 (swizzle scale :x) (swizzle scale :z))))
          (r0 (cache-radius xz level0))
          (r1 (cache-radius xz level1))
          (r2 (cache-radius xz level2))
          (r3 (cache-radius xz level3))
          (in0 (< r0 0.495))
          (in1 (and (not in0) (< r1 0.495)))
          (in2 (and (not in0) (not in1) (< r2 0.495)))
          (in3 (and (not in0) (not in1) (not in2) (< r3 0.495)))
          (uv-fine
            (if in0 (cache-ring-uv xz (vec2 0.0 0.0) (swizzle level0 :w))
                (if in1 (cache-ring-uv xz (vec2 512.0 0.0) (swizzle level1 :w))
                    (if in2 (cache-ring-uv xz (vec2 0.0 512.0)
                                           (swizzle level2 :w))
                        (if in3 (cache-ring-uv xz (vec2 512.0 512.0)
                                               (swizzle level3 :w))
                            (cache-world-uv xz period))))))
          (blend
            (if in0 (smoothstep 0.40 0.495 r0)
                (if in1 (smoothstep 0.40 0.495 r1)
                    (if in2 (smoothstep 0.40 0.495 r2)
                        (if in3 (smoothstep 0.40 0.495 r3)
                            0.0)))))
          (uv-coarse
            (if (> blend 0.0)
                (if in0 (cache-ring-uv xz (vec2 512.0 0.0) (swizzle level1 :w))
                    (if in1 (cache-ring-uv xz (vec2 0.0 512.0)
                                           (swizzle level2 :w))
                        (if in2 (cache-ring-uv xz (vec2 512.0 512.0)
                                               (swizzle level3 :w))
                            (cache-world-uv xz period))))
                uv-fine))
          (m0 (sample-cache-atlas cache-albedo uv-fine uv-coarse blend))
          (m1 (sample-cache-atlas cache-slope uv-fine uv-coarse blend))
          (m2 (sample-cache-atlas cache-normal uv-fine uv-coarse blend))
          (m3 (sample-cache-atlas cache-grain uv-fine uv-coarse blend))
          (nxz (vec2 (decode-signed-byte (swizzle m2 :x))
                     (decode-signed-byte (swizzle m2 :y))))
          (dry (make-dry-ground
                :path-ground (swizzle m0 :xyz)
                :base-rough (swizzle m0 :w)
                :dry-slope (decode-slope (swizzle m1 :xy))
                :powder (vec2 (swizzle m1 :z)
                              (* (decode-signed-byte (swizzle m1 :w)) 0.045))
                :normal (normalize
                         (vec3 (swizzle nxz :x)
                               (sqrt (max 0.0 (- 1.0 (dot nxz nxz))))
                               (swizzle nxz :y)))
                :wet-darkening (swizzle m2 :z)
                :puddle-pot (swizzle m2 :w)
                :grain-strength (* 0.25 (swizzle m3 :x))
                :closure (swizzle m3 :y)
                :canopy-density (swizzle m3 :z)
                :canopy-warmth (swizzle m3 :w)))
          (gi-uv (* xz (swizzle world-gi :xy)))
          (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
          (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
          (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
          (h-lit (horizon-sun-visibility ha hb (swizzle sun-direction :xyz)
                                         (swizzle world-gi :z) 0.0))
          (opp-h (horizon-at ha hb (* -1.0 (swizzle sun-direction :xyz))))
          (bent-xz (* (vec2 (decode-signed-byte (swizzle gi-sample :x))
                            (decode-signed-byte (swizzle gi-sample :y)))
                      (swizzle world-gi :z)))
          ;; Opposite slope's colour from the global world tile in cache-albedo,
          ;; and blocking forest wall's autumn warmth 20 m into -BENT.
          (opp-uv (cache-world-uv (- xz (* bent-xz 160.0)) period))
          (wall-uv (cache-world-uv (- xz (* bent-xz 20.0)) period))
          (wall-warmth (swizzle (sample-level cache-grain linear-clamp wall-uv
                                              0.0)
                                :w))
          (bounce-albedo
            (srgb (max (swizzle (sample-level cache-albedo linear-clamp opp-uv
                                              0.0)
                                :xyz)
                       (vec3 0.0 0.0 0.0)))))
     (shade-ground-dynamic dry footprint gi-sample h-lit opp-h wall-warmth
                           bounce-albedo)))

;;; Live evaluation of the full ground and road material (for MOPPE_TERRAIN_CACHE=0).
(define-shader-abstraction shade-ground-live ()
  `(let* ((eye (swizzle camera-position :xyz))
          (distance (sqrt (dot (- world eye) (- world eye))))
          (across (derivative-x world))
          (along (derivative-y world))
          (footprint (expt (* (dot across across) (dot along along)) 0.25))
          (dry (eval-dry-ground (swizzle world :xz) (swizzle world :y) field-uv
                                footprint
                                (- 1.0 (smoothstep 450.0 650.0 distance))
                                nil))
          (gi-uv (* (swizzle world :xz) (swizzle world-gi :xy)))
          (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
          (bent-xz (* (vec2 (decode-signed-byte (swizzle gi-sample :x))
                            (decode-signed-byte (swizzle gi-sample :y)))
                      (swizzle world-gi :z)))
          (wall-warmth (swizzle (sample-level closure linear-repeat
                                              (- gi-uv (* bent-xz 20.0
                                                          (swizzle world-gi :xy)))
                                              0.0)
                                :w)))
     (shade-ground-dynamic dry footprint gi-sample 1.0 0.0 wall-warmth
                           (default-bounce-albedo world relief))))

;;; Instanced strip quads into the 1024x2048 ground material cache atlas.
;;; Each strip is three vec4s: rect (x0, y0, x1, y1 in atlas pixels), slot
;;; (slot-x, slot-y, active-side, footprint), and window (origin-x, origin-z,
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
         (nx (- (* (/ px 1024.0) 2.0) 1.0))
         ;; Luv's clip space is y-down: -1 is pixel.y = 0, +1 is pixel.y = 2048.
         (ny (- (* (/ py 2048.0) 2.0) 1.0)))
    (set-output clip-position (vec4 nx ny 0.0 1.0))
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
                 (detail :texture-2d :binding 3)
                 (more-plants :texture-2d :binding 4)
                 (plants :texture-2d :binding 5)
                 (landscape :texture-2d :binding 6)
                 (ground :texture-2d :binding 7)
                 (closure :texture-2d :binding 9)
                 (litter :texture-2d :binding 10)
                 (scars :texture-2d :binding 11)
                 (bedrock :texture-2d :binding 12)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (linear-repeat :sampler :binding 1)))
  (let* ((extent (swizzle size :xy))
         (period (* extent (vec2 (swizzle scale :x) (swizzle scale :z))))
         (ring-uv (fract (/ (- (- (swizzle pixel :xy) (swizzle slot :xy))
                               (vec2 1.0 1.0))
                            (swizzle slot :z))))
         (span (swizzle window :z))
         (baked-xz (if (> span 0.0)
                       (+ (swizzle window :xy)
                          (* (fract (- ring-uv (/ (swizzle window :xy) span)))
                             span))
                       (* ring-uv period)))
         (baked-uv (/ baked-xz period))
         (baked-y (* (height-between heights (* baked-uv extent) extent)
                     (swizzle scale :y)))
         (dry (eval-dry-ground baked-xz baked-y baked-uv (swizzle slot :w)
                               (swizzle window :w) t))
         (n (dry-ground-normal dry))
         (p (dry-ground-powder dry)))
    (set-output albedo-rough (vec4 (dry-ground-path-ground dry)
                                   (dry-ground-base-rough dry)))
    (set-output slope-powder (vec4 (encode-slope (dry-ground-dry-slope dry))
                                   (swizzle p :x)
                                   (encode-signed-byte (/ (swizzle p :y)
                                                          0.045))))
    (set-output normal-wet (vec4 (encode-signed-byte (swizzle n :x))
                                 (encode-signed-byte (swizzle n :z))
                                 (dry-ground-wet-darkening dry)
                                 (dry-ground-puddle-pot dry)))
    (set-output grain-strength (vec4 (clamp (* (dry-ground-grain-strength dry)
                                               4.0)
                                            0.0 1.0)
                                     (dry-ground-closure dry)
                                     (dry-ground-canopy-density dry)
                                     (dry-ground-canopy-warmth dry)))))

(define-shader-program terrain-bake
  :vertex terrain-bake-vertex
  :fragment terrain-bake-fragment)

;;; -- terrain GI and horizon bake ------------------------------------------
;;;
;;; Runs once per world load (and when the forest updates) over the periodic
;;; heightfield and RGBA8 canopy raster, marching 48 geometric steps along
;;; eight azimuths (0..315 deg) to bake:
;;;   sky-gi:    RG bent normal xz (terrain + porous canopy),
;;;              B  total sky visibility (terrain + porous canopy),
;;;              A  pure bare-earth sky visibility (for upper tree crowns)
;;;   horizon-a: bare-earth horizon sines for azimuths 0..3 (0..135 deg)
;;;   horizon-b: bare-earth horizon sines for azimuths 4..7 (180..315 deg)

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *gi-bake*
    '((dims :vec4)                 ; extent x, extent z, scale x, scale z
      (params :vec4)               ; height scale, r start, r ratio, gi size
      (canopy :vec4))))            ; max canopy height m, have canopy, 0, 0

(define-shader-function bent-weight-h (s)
  (let* ((c (sqrt (max (- 1.0 (* s s)) 0.0))))
    (* 0.5 (- (acos-unit s) (* s c)))))

;;; Dual bare-earth + porous-canopy sweep along one azimuth DIR-XZ, returning
;;; (terr-sin, eff-sin, final-dist).  TERR-SIN is opaque bare earth; EFF-SIN
;;; adds Beer-Lambert angular canopy attenuation from tree heights and
;;; species optical densities so forest walls bend sky light and cast soft
;;; lateral shade without turning individual trees into solid rock cliffs.
(define-shader-abstraction horizon-sweep (heights canopy-tex sampler uv grid
                                          extent inv-scale inv-period h0
                                          height-scale max-canopy have-canopy
                                          dir-xz r-start r-ratio)
  `(counted-fold (k (uint 48) state (vec3 0.0 0.0 ,r-start))
     (let* ((terr-sin (swizzle state :x))
            (eff-sin (swizzle state :y))
            (dist (swizzle state :z))
            (at (floor (+ ,grid (* ,dir-xz (* dist ,inv-scale))
                          (vec2 0.5 0.5))))
            (h-terr (* (height-at ,heights at ,extent) ,height-scale))
            (dh-terr (- h-terr ,h0))
            (s-terr (clamp (/ dh-terr
                              (sqrt (+ (* dh-terr dh-terr) (* dist dist))))
                           0.0 1.0))
            (next-terr (max terr-sin s-terr))
            (c-uv (+ ,uv (* ,dir-xz (* dist ,inv-period))))
            (c-tex (sample-level ,canopy-tex ,sampler c-uv 0.0))
            (c-h (* (swizzle c-tex :y) ,max-canopy ,have-canopy))
            (c-dens (* (swizzle c-tex :z) ,have-canopy))
            (dh-top (- (+ h-terr c-h) ,h0))
            (s-top (clamp (/ dh-top
                             (sqrt (+ (* dh-top dh-top) (* dist dist))))
                          0.0 1.0))
            (step-len (min (* dist (- ,r-ratio 1.0)) 24.0))
            (alpha (- 1.0 (exp (* -1.0 (* c-dens (/ step-len 14.0))))))
            (base-eff (max eff-sin next-terr))
            (next-eff (if (> s-top base-eff)
                          (mix base-eff s-top alpha)
                          base-eff)))
       (vec3 next-terr next-eff (* dist ,r-ratio)))))

(define-shader terrain-gi-bake-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)))
  (let* ((corner (fullscreen-corner (float vertex-index))))
    (set-output clip-position (vec4 (swizzle corner :x) (swizzle corner :y)
                                    0.0 1.0))))

(define-shader terrain-gi-bake-fragment
    (:stage :fragment
     :inputs ((pixel :vec4 :built-in :frag-coord))
     :outputs ((sky-gi :vec4 :location 0)
               (horizon-a :vec4 :location 1)
               (horizon-b :vec4 :location 2))
     :resources ((gi-bake :uniform-block :binding 0 :members #.*gi-bake*)
                 (heights :texture-2d :binding 0)
                 (canopy-tex :texture-2d :binding 1)
                 (linear-repeat :sampler :binding 1)))
  (let* ((extent (swizzle dims :xy))
         (inv-scale (/ (vec2 1.0 1.0) (swizzle dims :zw)))
         (inv-period (/ (vec2 1.0 1.0) (* extent (swizzle dims :zw))))
         (height-scale (swizzle params :x))
         (r-start (swizzle params :y))
         (r-ratio (swizzle params :z))
         (max-canopy (swizzle canopy :x))
         (have-canopy (swizzle canopy :y))
         (uv (/ (swizzle pixel :xy) (swizzle params :w)))
         (grid (* uv extent))
         (h0 (* (height-between heights grid extent) height-scale))
         (c 0.70710678)
         (r0 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 1.0 0.0) r-start r-ratio))
         (r1 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 c c) r-start r-ratio))
         (r2 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 0.0 1.0) r-start r-ratio))
         (r3 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 (* -1.0 c) c) r-start r-ratio))
         (r4 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 -1.0 0.0) r-start r-ratio))
         (r5 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 (* -1.0 c) (* -1.0 c))
                            r-start r-ratio))
         (r6 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 0.0 -1.0) r-start r-ratio))
         (r7 (horizon-sweep heights canopy-tex linear-repeat uv grid extent
                            inv-scale inv-period h0 height-scale max-canopy
                            have-canopy (vec2 c (* -1.0 c)) r-start r-ratio))
         (t0 (swizzle r0 :x)) (t1 (swizzle r1 :x))
         (t2 (swizzle r2 :x)) (t3 (swizzle r3 :x))
         (t4 (swizzle r4 :x)) (t5 (swizzle r5 :x))
         (t6 (swizzle r6 :x)) (t7 (swizzle r7 :x))
         (e0 (swizzle r0 :y)) (e1 (swizzle r1 :y))
         (e2 (swizzle r2 :y)) (e3 (swizzle r3 :y))
         (e4 (swizzle r4 :y)) (e5 (swizzle r5 :y))
         (e6 (swizzle r6 :y)) (e7 (swizzle r7 :y))
         (terr-vis (* 0.125 (+ (- 1.0 (* t0 t0)) (- 1.0 (* t1 t1))
                               (- 1.0 (* t2 t2)) (- 1.0 (* t3 t3))
                               (- 1.0 (* t4 t4)) (- 1.0 (* t5 t5))
                               (- 1.0 (* t6 t6)) (- 1.0 (* t7 t7)))))
         (total-vis (* 0.125 (+ (- 1.0 (* e0 e0)) (- 1.0 (* e1 e1))
                                (- 1.0 (* e2 e2)) (- 1.0 (* e3 e3))
                                (- 1.0 (* e4 e4)) (- 1.0 (* e5 e5))
                                (- 1.0 (* e6 e6)) (- 1.0 (* e7 e7)))))
         (w0 (bent-weight-h e0)) (w1 (bent-weight-h e1))
         (w2 (bent-weight-h e2)) (w3 (bent-weight-h e3))
         (w4 (bent-weight-h e4)) (w5 (bent-weight-h e5))
         (w6 (bent-weight-h e6)) (w7 (bent-weight-h e7))
         (bx (+ (- w0 w4) (* c (+ (- w1 w3) (- w7 w5)))))
         (bz (+ (- w2 w6) (* c (- (+ w1 w3) (+ w5 w7)))))
         (by (max (* 4.0 total-vis) 0.001))
         (bent (normalize (vec3 bx by bz))))
    (set-output sky-gi (vec4 (encode-signed-byte (swizzle bent :x))
                             (encode-signed-byte (swizzle bent :z))
                             total-vis terr-vis))
    (set-output horizon-a (vec4 t0 t1 t2 t3))
    (set-output horizon-b (vec4 t4 t5 t6 t7))))

(define-shader-program terrain-gi-bake
  :vertex terrain-gi-bake-vertex
  :fragment terrain-gi-bake-fragment)

(define-shader terrain-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (cache :uniform-block :binding 5 :members #.*ground-cache*)
                 (detail :texture-2d :binding 3)
                 (cache-albedo :texture-2d :binding 4)
                 (cache-slope :texture-2d :binding 5)
                 (cache-normal :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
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
  (shade-ground-cached))

(define-shader-program terrain
  :vertex terrain-vertex
  :fragment terrain-fragment)

(define-shader terrain-live-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (normals :texture-2d :binding 1)
                 (sky-gi :texture-2d :binding 2)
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
                 (closure :texture-2d :binding 9)
                 (litter :texture-2d :binding 10)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (shade-ground-live))

(define-shader-program terrain-live
  :vertex terrain-vertex
  :fragment terrain-live-fragment)

;;; -- the road ribbon --------------------------------------------------------
;;;
;;; Near the camera each built road's tread is laid again as geometry an
;;; eighth of a metre fine, one strip a segment, on the same ground the
;;; terrain's near field gives it: a paved lane's asphalt as the layer it
;;; is, some four and a half centimetres thick, with its lip where it breaks
;;; off onto the sand and its potholes sunk into it; a gravel road's crown
;;; with the wheels' ruts in it.  It only ever stands above the terrain
;;; under it, so it needs no hole cut there, and where it would lie on it
;;; it is not drawn.  The strips meet mitred at the bends.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *ribbon*
    '((segment :vec4)              ; its index, image offset x, z, segments
      (grid :vec4))))              ; rows, columns, half its span, 0

;;; The way to the left of a direction over xz.
(define-shader-function ribbon-left (dir)
  (normalize (vec2 (* -1.0 (swizzle dir :y)) (swizzle dir :x))))

;;; How far apart two points are across the world's seam.
(define-shader-function ribbon-gap (delta period)
  (let* ((d (vec2 (road-seam (swizzle delta :x) (swizzle period :x))
                  (road-seam (swizzle delta :y) (swizzle period :y)))))
    (sqrt (dot d d))))

;;; How far a road's surface stands above its formed tread, metres: the
;;; asphalt layer where it is paved, a gravel crown where it is not.
(define-shader-function road-relief (along across half-width paved)
  (let* ((d (abs across))
         (on (vec2 along across))
         (look (asphalt-look (asphalt along across half-width 0.06)))
         ;; Frost has heaved it a little, here and there.
         (heave (* 0.006 (- (value-noise (* on (vec2 0.21 0.5))) 0.5)))
         (lane (+ 1.2 (* 0.12 (sin (* along 0.11)))))
         (rut (- 1.0 (smoothstep 0.15 0.45 (abs (- d lane)))))
         (layer (* (swizzle look :x)
                   (+ 0.045 heave (* -0.034 (swizzle look :w)))))
         (gravel (* (- 1.0 (smoothstep (- half-width 0.3) (+ half-width 0.6)
                                       d))
                    (+ 0.03 heave (* -0.014 rut)
                       (* 0.006 (- (value-noise (* on 5.0)) 0.5))))))
    (mix gravel layer paved)))

(define-shader road-ribbon-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world :vec3 :location 0)
               (surface-normal :vec3 :location 1)
               (field-uv :vec2 :location 2)
               (here :vec4 :location 3)
               (then :vec4 :location 4)
               (lift :float :location 5))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (ribbon :uniform-block :binding 2 :members #.*ribbon*)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)))
  (let* ((columns (uint (swizzle grid :y)))
         (row (float (/ vertex-index columns)))
         (column (float (mod vertex-index columns)))
         (along-t (/ row (- (swizzle grid :x) 1.0)))
         ;; Columns run from left to right, as the terrain's run along x.
         (across (* (swizzle grid :z)
                    (- 1.0 (* 2.0 (/ column (- (swizzle grid :y) 1.0))))))
         (period (* (swizzle size :xy) (vec2 (swizzle scale :x)
                                             (swizzle scale :z))))
         (seg (swizzle segment :x))
         (final (- (swizzle segment :w) 1.0))
         (ends (buffer-element road-segments (* (uint seg) (uint 3))))
         (start (swizzle ends :xy))
         (finish (swizzle ends :zw))
         (dir (- finish start))
         (left (ribbon-left dir))
         (before (buffer-element road-segments
                                 (* (uint (max (- seg 1.0) 0.0)) (uint 3))))
         (after (buffer-element road-segments
                                (* (uint (min (+ seg 1.0) final)) (uint 3))))
         ;; The neighbours along the same road, where they meet this one.
         (joins-before (* (step 0.5 seg)
                          (- 1.0 (step 0.05 (ribbon-gap
                                             (- (swizzle before :zw) start)
                                             period)))))
         (joins-after (* (step (+ seg 0.5) final)
                         (- 1.0 (step 0.05 (ribbon-gap
                                            (- (swizzle after :xy) finish)
                                            period)))))
         (left-a (normalize (+ left (* joins-before
                                       (ribbon-left
                                        (- (swizzle before :zw)
                                           (swizzle before :xy)))))))
         (left-b (normalize (+ left (* joins-after
                                       (ribbon-left
                                        (- (swizzle after :zw)
                                           (swizzle after :xy)))))))
         (mitre (normalize (mix left-a left-b along-t)))
         (xz (+ start (* dir along-t)
                (* mitre (/ across (max (dot mitre left) 0.5)))
                (swizzle segment :yz)))
         (found (road-nearest road-segments road-index xz (>= seg 0.0)))
         (road (road-point road-segments road-index xz found))
         (road-across (road-point-across road))
         (built (* (road-point-found road) (- 1.0 (road-point-footpath road))))
         (relief (road-relief (road-point-along road) road-across
                              (swizzle road-shape :x) (road-point-paved road)))
         (position (vec3 (swizzle xz :x)
                         (+ (road-tread-height (road-point-centre road)
                                               road-across road-shape)
                            relief)
                         (swizzle xz :y)))
         (point (vec4 position 1.0))
         (current (* view-proj point)))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output world position)
    (set-output surface-normal (vec3 0.0 1.0 0.0))
    (set-output field-uv (/ xz period))
    (set-output here current)
    (set-output then (* previous-view-proj point))
    (set-output lift (mix -1.0 relief built))))

(define-shader road-ribbon-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4)
              (lift :float :location 5))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (cache :uniform-block :binding 5 :members #.*ground-cache*)
                 (detail :texture-2d :binding 3)
                 (cache-albedo :texture-2d :binding 4)
                 (cache-slope :texture-2d :binding 5)
                 (cache-normal :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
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
  (let* ((above lift))
    (when (< above 0.004)
      (discard))
    (shade-ground-cached)))

(define-shader-program road-ribbon
  :vertex road-ribbon-vertex
  :fragment road-ribbon-fragment)

(define-shader road-ribbon-live-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (field-uv :vec2 :location 2)
              (here :vec4 :location 3)
              (then :vec4 :location 4)
              (lift :float :location 5))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (normals :texture-2d :binding 1)
                 (sky-gi :texture-2d :binding 2)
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
                 (closure :texture-2d :binding 9)
                 (litter :texture-2d :binding 10)
                 (road-segments :storage-buffer :binding 3 :element :vec4)
                 (road-index :storage-buffer :binding 4 :element :uint)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((above lift))
    (when (< above 0.004)
      (discard))
    (shade-ground-live)))

(define-shader-program road-ribbon-live
  :vertex road-ribbon-vertex
  :fragment road-ribbon-live-fragment)

;;; The boat's plywood: its dark phenolic film under glass cloth and epoxy,
;;; worn through where the boat is dragged, beached, and stood on. The wear
;;; the model gives each vertex (tools/figure/boat.py), pushed over a
;;; threshold by a fine, rough noise in the film's own coordinates (`flat`,
;;; metres, along the boat first), frays into ragged scuffs; fine
;;; scratches run fore and aft; and the film's sheen comes and goes. Each
;;; octave fades to its mean before it is finer than a few pixels, so the
;;; scuffs' edges do not shimmer. Returns how far the film is worn through
;;; (x) and how much rougher the film itself is (y).
(define-shader-function film-octave (flat frequency pixel offset)
  (mix (value-noise (+ (* flat frequency) offset)) 0.5
       (smoothstep 0.2 0.45 (* pixel frequency))))

(define-shader-function worn-film (flat wear)
  (let* ((dx (derivative-x flat))
         (dy (derivative-y flat))
         (pixel (max (+ (abs (swizzle dx :x)) (abs (swizzle dy :x)))
                     (+ (abs (swizzle dx :y)) (abs (swizzle dy :y)))))
         (fray (/ (+ (film-octave flat 22.0 pixel (vec2 0.0 0.0))
                     (* 0.7 (film-octave flat 47.0 pixel (vec2 13.7 5.1)))
                     (* 0.49 (film-octave flat 101.0 pixel (vec2 3.3 29.9)))
                     (* 0.34 (film-octave flat 213.0 pixel (vec2 41.2 7.7)))
                     (* 0.24 (film-octave flat 449.0 pixel
                                          (vec2 17.9 53.4))))
                  2.77))
         ;; fBm of value noise gathers toward its mean; spread it out again,
         ;; but never so far that film the model calls unworn scuffs.
         (scuff (band (+ (* wear 0.75) (* (- fray 0.5) 1.8)) 0.55))
         (streak (value-noise (+ (* flat (vec2 4.0 70.0)) (vec2 7.1 2.3))))
         (blur (+ (abs (derivative-x streak)) (abs (derivative-y streak))))
         (line (* (- 1.0 (smoothstep 0.004 (+ 0.012 blur)
                                     (abs (- streak 0.5))))
                  (/ 0.012 (+ 0.012 blur))))
         (scratch (* line (smoothstep 0.15 0.5 wear)))
         (matte (+ (* 0.6 (value-noise (* flat 3.0)))
                   (* 0.4 (value-noise (+ (* flat 7.0) (vec2 9.4 1.6)))))))
    (vec2 (max scuff (* 0.8 scratch))
          (mix -0.12 0.15 (smoothstep 0.35 0.65 matte)))))

(define-shader-function dither (point)
  (fract (* (sin (dot point (vec3 12.9898 78.233 37.719))) 43758.5453)))

(define-shader uber-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (uv :vec2 :location 2)
              (tint :vec4 :location 3)
              (shading :vec4 :location 4)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (made :vec4 :location 7)
              (finish-extra :vec2 :location 8))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (picture :texture-2d :binding 0)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((base (* tint (sample picture linear-repeat uv)))
         (foliage (swizzle shading :z))
         ;; Translucent foliage becomes a stipple of opaque fragments, so
         ;; it needs no sorting and keeps its depth.
         (stippled (* (step 0.001 foliage) (step 0.999 (- 1.0 (swizzle base :w)))))
         (threshold (dither (floor (* world 24.0))))
         ;; Unlit geometry may carry no normal at all, and normalizing
         ;; zero is NaN, which survives even the unlit mix below.
         (n (normalize (+ surface-normal (vec3 0.0 0.00001 0.0))))
         (sun (swizzle sun-direction :xyz))
         (camera (swizzle camera-position :xyz))
         (eye (normalize (- camera world)))
         (lambert (clamp (dot n sun) 0.0 1.0))
         (half-way (normalize (+ sun eye)))
         (shine (* (smoothstep 0.82 0.98 (swizzle base :w)) (- 1.0 foliage)))
         (rim (* (expt (max (- 1.0 (max (dot n eye) 0.0)) 0.0) 3.0)
                 (+ 0.35 (* 0.65 (max (swizzle n :y) 0.0)))))
         ;; A weathered film (the boat's plywood) shows the glass cloth
         ;; where it is worn through, rougher and with no coat left.
         (worn (if (> (swizzle shading :w) 0.5)
                   (worn-film uv (- (swizzle shading :w) 1.0))
                   (vec2 0.0 0.0)))
         (albedo (mix (swizzle base :xyz) (vec3 0.27 0.235 0.20)
                      (swizzle worn :x)))
         (dx (derivative-x n))
         (dy (derivative-y n))
         (variance (min 0.18 (* 0.25 (+ (dot dx dx) (dot dy dy)))))
         (base-rough (mix (clamp (+ (swizzle made :y) (swizzle worn :y))
                                 0.0 1.0) 0.85 (swizzle worn :x)))
         (finish (vec4 (swizzle made :x)
                       (min 1.0 (sqrt (+ (* base-rough base-rough) variance)))
                       (mix (swizzle made :z) 0.05 (swizzle worn :x))
                       (swizzle made :w)))
         ;; The rider, the bike, and the props stand in the same sun, mountain
         ;; horizon, valley bounce, and forest canopy as the ground.
         (gi-uv (* (swizzle world :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb sun (swizzle world-gi :z) 0.015))
         (opp-h (horizon-at ha hb (* -1.0 sun)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         (direct (* (sun-lit shadow-map shadow-compare world
                             (mix 0.18 0.045 lambert) 0.5)
                    h-lit))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (sun-light (* (swizzle sun-diffuse :xyz) direct))
         (coat-roughness (swizzle finish-extra :x))
         (ao (swizzle finish-extra :y))
         (indirect (world-sky-indirect (swizzle ambient :xyz)
                                       (swizzle sun-diffuse :xyz) sun
                                       (swizzle sky-sun :xyz) overcast n
                                       gi-sample (swizzle canopy-info :y)
                                       (swizzle canopy-info :z)
                                       (swizzle world-gi :z)
                                       (swizzle world-gi :w) h-lit opp-h
                                       (default-bounce-albedo world relief)
                                       direct 0.0))
         (sky-open (world-sky-open gi-sample (swizzle canopy-info :y)
                                   (swizzle world-gi :z)
                                   (swizzle world-gi :w) overcast 0.0))
         (diffuse-light (+ (* indirect (mix 0.18 1.0 ao))
                           (* sun-light lambert)
                           (lamp-light lamp lamp-color world n)))
         (sky-rim (* albedo (* (vec3 0.025 0.04 0.065) sky-open
                               (* rim (- 1.0 (* 0.75 foliage))))))
         (plain (+ (* albedo diffuse-light)
                   (* (mix albedo (vec3 1.0 1.0 1.0) 0.2)
                      (* (swizzle sun-specular :xyz) direct
                         (* 0.10 (* (expt (max (dot n half-way) 0.0) 48.0)
                                    shine))))
                   sky-rim))
         ;; A material (render::Surface) says so in its top bit.
         (is-material (step 0.5 (swizzle made :w)))
         (made-light (material-light albedo finish n eye sun diffuse-light
                                     (* (swizzle sun-specular :xyz) direct)
                                     (swizzle ambient :xyz)
                                     (swizzle sky-sun :xyz)
                                     (swizzle fog-color :xyz)
                                     (swizzle sun-direction :w)
                                     (swizzle relief :w)
                                     (* (mix 0.55 1.0 direct)
                                        (mix 0.30 1.0 sky-open)
                                        (mix 0.15 1.0 ao))
                                     (swizzle base :w)
                                     (min 1.0 (sqrt (+ (* coat-roughness
                                                         coat-roughness)
                                                      variance)))))
         ;; See-through, it lets through what its tint and its mirror do
         ;; not stop: drawn blended, the more opaque the more it reflects.
         (clear (* is-material (step (swizzle base :w) 0.99)))
         (opacity (mix (swizzle base :w)
                       (+ (swizzle base :w)
                          (* (swizzle made-light :w)
                             (- 1.0 (swizzle base :w))))
                       clear))
         ;; Blended as src-alpha over what lies behind, the reflection
         ;; must come out undimmed by its own opacity.
         (made-lit (swizzle made-light :xyz))
         (through (/ made-lit (max opacity 0.05)))
         (lit (mix plain through is-material))
         (shaded (mix albedo lit (swizzle shading :x)))
         (fogged (mix shaded
                      (hazed shaded world camera fog-color
                             (swizzle sky-sun :xyz) relief)
                      (swizzle shading :y))))
    (when (> stippled 0.5)
      (when (<= (swizzle base :w) threshold)
        (discard)))
    (set-output color (vec4 fogged (max (mix (swizzle base :w) opacity
                                              is-material)
                                         stippled)))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program uber
  :vertex uber-vertex
  :fragment uber-fragment)

;;; -- the heads-up display --------------------------------------------------

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *hud*
    '((projection :mat4)           ; points to clip, y down
      (output :vec4))))            ; x: 1 if the drawable is linear;
                                   ; y: pixels per point

(define-shader hud-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (uv :vec2 :location 0)
               (tint :vec4 :location 1))
     :resources ((hud :uniform-block :binding 0 :members #.*hud*)
                 (vertices :storage-buffer :binding 1 :element :uint)))
  (let* ((first (vertex-first vertex-index))
         (packed (vertex-word vertices first :color))
         (position (* projection
                      (vec4 (vertex-float vertices first :px)
                            (vertex-float vertices first :py)
                            (vertex-float vertices first :pz)
                            1.0))))
    (set-output clip-position (clip position (vec2 0.0 0.0)))
    (set-output uv (vec2 (vertex-float vertices first :u)
                         (vertex-float vertices first :v)))
    (set-output tint (vec4 (byte-of packed (uint 0.0))
                           (byte-of packed (uint 8.0))
                           (byte-of packed (uint 16.0))
                           (byte-of packed (uint 24.0))))))

(define-shader hud-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (tint :vec4 :location 1))
     :outputs ((color :vec4 :location 0))
     :resources ((hud :uniform-block :binding 0 :members #.*hud*)
                 (picture :texture-2d :binding 0)
                 (linear-clamp :sampler :binding 0)))
  (let* ((c (* tint (sample picture linear-clamp uv))))
    (set-output color (vec4 (mix (swizzle c :xyz) (srgb (swizzle c :xyz))
                                 (swizzle output :x))
                            (swizzle c :w)))))

(define-shader-program hud
  :vertex hud-vertex
  :fragment hud-fragment)

;;; -- the trunk forest -----------------------------------------------------
;;;
;;; As in forest_trunks.metal: each individual is one tapered trunk and a
;;; few faceted crown masses -- stacked cones for a spruce, leaf clumps on
;;; ascending branches for a birch -- generated by vertex pulling from its
;;; record against its (species, detail tier) class's shared index buffer.
;;; Here the GPU chooses the candidates: FOREST-CULL tests every individual
;;; against a view and appends it to its class's list, counting the class's
;;; indexed indirect draw.  The camera's view sorts trees into eighteen
;;; classes, six tiers each of birch (pine shares its topology), spruce, and
;;; fell birch; the sun's shadow view into three, one each at the coarsest
;;; tier.
;;;
;;; A record is four vec4 rows: root xyz and height; ground normal and
;;; crown radius; cover, moisture, stand closure, autumn; and the seed and
;;; species as uint bits.  A candidate is two words: the record's index and
;;; its projected height in pixels as float bits, which names its tier.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *forest*
    '((view :mat4)                 ; world to the culling view's clip
      (eye :vec4)                  ; the view's centre, toward which trees wrap
      (world :vec4)                ; period x, period z, count, class capacity
      (cull :vec4)                 ; |row x|, |row y|, |row w|, scene height
      (mode :vec4)))               ; x: 1 for the sun's near cascade, 2
                                   ; for its far one
  (defparameter *forest-class*
    '((class :vec4))))             ; first candidate, 0, 0, 0

(define-shader-function cross3 (a b)
  (- (* (swizzle a :yzx) (swizzle b :zxy)) (* (swizzle a :zxy) (swizzle b :yzx))))

(define-shader-function tree-mix (value)
  (let* ((a (* (logxor value (shift-right value (uint 16))) (uint #x7feb352d)))
         (b (* (logxor a (shift-right a (uint 15))) (uint #x846ca68b))))
    (logxor b (shift-right b (uint 16)))))

(define-shader-function tree-hash (seed lane)
  (/ (float (logand (tree-mix (logxor seed (* lane (uint #x9e3779b9))))
                    (uint #x00ffffff)))
     16777216.0))

;;; The tree classes' shape, shared between world.lisp and C++ via CMake's
;;; generated tree_steps.hh: five ecological species (Birch, Spruce, Pine,
;;; FellBirch, Snag), each with multiple pre-generated botanical archetype
;;; variants across coverage-conserving LOD tiers.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *tree-steps*
    '((:tree-species 5)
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

;;; The world is periodic: each individual wraps toward the view.
(define-shader-function tree-root (root period eye)
  (+ root (vec3 (* (swizzle period :x)
                   (floor (+ (/ (- (swizzle eye :x) (swizzle root :x))
                                (max (swizzle period :x) 0.001))
                             0.5)))
                0.0
                (* (swizzle period :y)
                   (floor (+ (/ (- (swizzle eye :z) (swizzle root :z))
                                (max (swizzle period :y) 0.001))
                             0.5))))))

;;; -- hierarchical Z-buffer (HZB) occlusion pyramid --------------------------
;;;
;;; A flat 512x256 reversed-Z min-depth pyramid (mips 0..8 down to 2x1,
;;; 174,762 floats = 699 KB) built from the completed scene depth buffer and
;;; queried in the next frame's visibility culling passes (forest, boulders).
;;; Because reversed-Z stores 1 at the near plane and 0 at the far plane,
;;; conservative min-reduction keeps the farthest occluder in each footprint;
;;; anything whose padded near-depth is strictly farther than that value (and
;;; safely inside the previous frame's viewport) is occluded with zero pop-in.
(defparameter *hzb-build*
  '((dims :vec4)))                  ; scene_w, scene_h, hzb_w (512), hzb_h (256)

(defparameter *hzb-reduce*
  '((params :vec4)))                ; dst_w, dst_h, src_offset, dst_offset

(defparameter *hzb-cull*
  '((hzb-view :mat4)                ; previous frame unjittered view-proj
    (hzb-eye :vec4)                 ; prev eye xyz, w = 1 when valid
    (hzb-cull :vec4)))              ; row0, row1, row3 lengths of hzb-view

(define-shader-function hzb-mip-offset (m)
  (if (= m (uint 0)) (uint 0)
      (if (= m (uint 1)) (uint 131072)
          (if (= m (uint 2)) (uint 163840)
              (if (= m (uint 3)) (uint 172032)
                  (if (= m (uint 4)) (uint 174080)
                      (if (= m (uint 5)) (uint 174592)
                          (if (= m (uint 6)) (uint 174720)
                              (if (= m (uint 7)) (uint 174752)
                                  (uint 174760))))))))))

(define-shader-function hzb-mip-w (m)
  (if (= m (uint 0)) (uint 512)
      (if (= m (uint 1)) (uint 256)
          (if (= m (uint 2)) (uint 128)
              (if (= m (uint 3)) (uint 64)
                  (if (= m (uint 4)) (uint 32)
                      (if (= m (uint 5)) (uint 16)
                          (if (= m (uint 6)) (uint 8)
                              (if (= m (uint 7)) (uint 4)
                                  (uint 2))))))))))

(define-shader-function hzb-mip-h (m)
  (if (= m (uint 0)) (uint 256)
      (if (= m (uint 1)) (uint 128)
          (if (= m (uint 2)) (uint 64)
              (if (= m (uint 3)) (uint 32)
                  (if (= m (uint 4)) (uint 16)
                      (if (= m (uint 5)) (uint 8)
                          (if (= m (uint 6)) (uint 4)
                              (if (= m (uint 7)) (uint 2)
                                  (uint 1))))))))))

(define-shader-abstraction hzb-min-block (depth sx0 sx1 sy0 sy1)
  (let ((acc '1.0))
    (dotimes (oy 5)
      (dotimes (ox 5)
        (setf acc `(min ,acc
                        (swizzle
                         (texel-load ,depth
                                     (uvec2 (min (+ ,sx0 (uint ,ox)) ,sx1)
                                            (min (+ ,sy0 (uint ,oy)) ,sy1)))
                         :x)))))
    acc))

(define-shader hzb-build-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((build :uniform-block :binding 0 :members #.*hzb-build*)
                 (scene-depth :depth-texture-2d :binding 0)
                 (hzb :storage-buffer :binding 1 :element :float
                      :access :read-write)))
  (let* ((x (swizzle invocation :x))
         (y (swizzle invocation :y)))
    (when (and (< x (uint 512)) (< y (uint 256)))
      (let* ((sw (uint (swizzle dims :x)))
             (sh (uint (swizzle dims :y)))
             (sx0 (/ (* x sw) (uint 512)))
             (sy0 (/ (* y sh) (uint 256)))
             (rx1 (/ (+ (* (+ x (uint 1)) sw) (uint 511)) (uint 512)))
             (ry1 (/ (+ (* (+ y (uint 1)) sh) (uint 255)) (uint 256)))
             (sx1 (min (- sw (uint 1))
                       (max sx0 (if (> rx1 (uint 0)) (- rx1 (uint 1)) (uint 0)))))
             (sy1 (min (- sh (uint 1))
                       (max sy0 (if (> ry1 (uint 0)) (- ry1 (uint 1)) (uint 0)))))
             (d (hzb-min-block scene-depth sx0 sx1 sy0 sy1)))
        (set-buffer-element hzb (+ (* y (uint 512)) x) d)))))

(define-shader-program hzb-build
  :compute hzb-build-compute)

(define-shader hzb-reduce-compute
    (:stage :compute
     :workgroup-size (8 8 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((reduce :uniform-block :binding 0 :members #.*hzb-reduce*)
                 (hzb :storage-buffer :binding 1 :element :float
                      :access :read-write)))
  (let* ((x (swizzle invocation :x))
         (y (swizzle invocation :y))
         (dw (uint (swizzle params :x)))
         (dh (uint (swizzle params :y))))
    (when (and (< x dw) (< y dh))
      (let* ((sw (* dw (uint 2)))
             (soff (uint (swizzle params :z)))
             (doff (uint (swizzle params :w)))
             (sx (* x (uint 2)))
             (sy (* y (uint 2)))
             (r0 (+ soff (* sy sw)))
             (r1 (+ soff (* (+ sy (uint 1)) sw)))
             (d00 (buffer-element hzb (+ r0 sx)))
             (d10 (buffer-element hzb (+ r0 (+ sx (uint 1)))))
             (d01 (buffer-element hzb (+ r1 sx)))
             (d11 (buffer-element hzb (+ r1 (+ sx (uint 1)))))
             (d (min (min d00 d10) (min d01 d11))))
        (set-buffer-element hzb (+ doff (+ (* y dw) x)) d)))))

(define-shader-program hzb-reduce
  :compute hzb-reduce-compute)

;;; True only when the padded bounding sphere (CENTRE, RADIUS) was strictly
;;; inside the previous frame's viewport and strictly behind the farthest
;;; occluder depth across its screen-space footprint (reversed-Z: near=1).
(define-shader-abstraction hzb-occluded (centre radius hzb-view hzb-eye
                                         hzb-cull hzb)
  `(let* ((hzb-on (> (swizzle ,hzb-eye :w) 0.5))
          (hzb-r ,radius)
          (hzb-to (- ,centre (swizzle ,hzb-eye :xyz)))
          (hzb-dist (sqrt (dot hzb-to hzb-to)))
          (hzb-pclip (* ,hzb-view (vec4 ,centre 1.0)))
          (hzb-pw (swizzle hzb-pclip :w))
          (hzb-inv-w (/ 1.0 (max hzb-pw 0.001)))
          (hzb-inv-near (/ 1.0 (max (- hzb-pw hzb-r) 0.5)))
          (hzb-nx (* (swizzle hzb-pclip :x) hzb-inv-w))
          (hzb-ny (* (swizzle hzb-pclip :y) hzb-inv-w))
          (hzb-rx (* (* hzb-r (swizzle ,hzb-cull :x)) hzb-inv-near))
          (hzb-ry (* (* hzb-r (swizzle ,hzb-cull :y)) hzb-inv-near))
          (hzb-u0 (+ (* (- hzb-nx hzb-rx) 0.5) 0.5))
          (hzb-u1 (+ (* (+ hzb-nx hzb-rx) 0.5) 0.5))
          (hzb-v0 (- 0.5 (* (+ hzb-ny hzb-ry) 0.5)))
          (hzb-v1 (- 0.5 (* (- hzb-ny hzb-ry) 0.5)))
          (hzb-near-pt (- ,centre (* hzb-to (/ hzb-r (max hzb-dist 0.001)))))
          (hzb-nclip (* ,hzb-view (vec4 hzb-near-pt 1.0)))
          (hzb-nw (swizzle hzb-nclip :w))
          (hzb-valid (and hzb-on
                          (> hzb-dist (+ hzb-r 1.5))
                          (> hzb-pw (+ hzb-r 1.0))
                          (> hzb-nw 0.1)
                          (> hzb-u0 0.02) (< hzb-u1 0.98)
                          (> hzb-v0 0.02) (< hzb-v1 0.98))))
     (and hzb-valid
          (let* ((hzb-span (max (* (- hzb-u1 hzb-u0) 512.0)
                                (* (- hzb-v1 hzb-v0) 256.0)))
                 (hzb-m (uint (clamp (floor (+ (* 1.442695
                                                  (log (max hzb-span 1.0)))
                                               0.999))
                                     0.0 8.0)))
                 (hzb-mw (hzb-mip-w hzb-m))
                 (hzb-mh (hzb-mip-h hzb-m))
                 (hzb-off (hzb-mip-offset hzb-m))
                 (hzb-fw (float hzb-mw))
                 (hzb-fh (float hzb-mh))
                 (hzb-x0 (min (- hzb-mw (uint 1))
                              (uint (max 0.0 (floor (* hzb-u0 hzb-fw))))))
                 (hzb-x1 (min (- hzb-mw (uint 1))
                              (uint (max 0.0 (floor (* hzb-u1 hzb-fw))))))
                 (hzb-y0 (min (- hzb-mh (uint 1))
                              (uint (max 0.0 (floor (* hzb-v0 hzb-fh))))))
                 (hzb-y1 (min (- hzb-mh (uint 1))
                              (uint (max 0.0 (floor (* hzb-v1 hzb-fh))))))
                 (hzb-r0 (+ hzb-off (* hzb-y0 hzb-mw)))
                 (hzb-r1 (+ hzb-off (* hzb-y1 hzb-mw)))
                 (hzb-far (min (min (buffer-element ,hzb (+ hzb-r0 hzb-x0))
                                    (buffer-element ,hzb (+ hzb-r0 hzb-x1)))
                               (min (buffer-element ,hzb (+ hzb-r1 hzb-x0))
                                    (buffer-element ,hzb (+ hzb-r1 hzb-x1)))))
                 (hzb-z-near (/ (swizzle hzb-nclip :z) hzb-nw)))
            (< hzb-z-near (* hzb-far 0.992))))))

;;; One individual's local frame and proportions, transforming a pre-generated
;;; botanical archetype (tree_archetypes.cc) into the world with its own yaw,
;;; lean, height, crown width, trunk girth, and ecological state.
(define-shader-struct tree-frame
  (root :vec3) (up :vec3) (right :vec3) (forward :vec3)
  (height :float) (crown-radius :float) (trunk-radius :float)
  (closure :float) (seed :uint) (kind :uint))

(define-shader-function make-tree-instance (root-height up-radius ecology
                                            identity root crown-scale)
  (let* ((seed (bit-cast :uint (swizzle identity :x)))
         (kind (bit-cast :uint (swizzle identity :y)))
         (conifer (= kind (uint 1)))
         (pine (= kind (uint 2)))
         (fell (= kind (uint 3)))
         (snag (= kind (uint 4)))
         (lean-turn (* 6.2831853 (tree-hash seed (uint 3))))
         (lean (* (if pine 0.09 (if fell 0.14 (if snag 0.11 0.055)))
                  (tree-hash seed (uint 4))))
         (up (normalize (+ (vec3 0.0 1.0 0.0)
                           (* 0.08 (vec3 (swizzle up-radius :x) 0.0
                                         (swizzle up-radius :z)))
                           (* lean (vec3 (cos lean-turn) 0.0
                                         (sin lean-turn))))))
         (right0 (normalize (cross3 up (vec3 0.0 0.0 1.0))))
         (fwd0 (cross3 right0 up))
         (yaw (* 6.2831853 (tree-hash seed (uint 7))))
         (cy (cos yaw))
         (sy (sin yaw))
         (right (+ (* right0 cy) (* fwd0 sy)))
         (forward (- (* fwd0 cy) (* right0 sy)))
         (height (swizzle root-height :w))
         (closure (smoothstep 0.12 0.42 (swizzle ecology :z))))
    (make-tree-frame
     :root root :up up :right right :forward forward
     :height height
     :crown-radius (* (swizzle up-radius :w) crown-scale
                      (if pine 1.22 (if snag 0.78 1.0)))
     :trunk-radius (* height (if (or conifer snag) 0.0078
                                 (if fell 0.014 0.0085))
                      (+ 0.85 (* 0.30 (tree-hash seed (uint 6)))))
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
             (first (tree-step :tree-tiers)))))

(define-shader-abstraction forest-class-start (class)
  (loop with count = (* (first (tree-step :tree-species))
                        (first (tree-step :tree-variants))
                        (first (tree-step :tree-tiers)))
        with start = '(uint 0)
        for i below (1- count)
        do (setf start `(+ ,start
                           (if (> ,class (uint ,i))
                               (buffer-element arguments (uint ,(+ 1 (* 5 i))))
                               (uint 0))))
        finally (return start)))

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
                 (hzb :storage-buffer :binding 9 :element :float)))
  (let* ((lane (swizzle invocation :x))
         (block (* (/ lane (uint 64)) (uint 2)))
         (item (mod lane (uint 64)))
         (index (+ (buffer-element blocks block) item)))
    (when (< (swizzle mode :y) 0.5)
      (set-buffer-element classified lane (uint 0))
      (when (< item (buffer-element blocks (+ block (uint 1))))
        (let* ((row (* index (uint 4)))
               (root-height (buffer-element trees row))
               (crown (swizzle (buffer-element trees (+ row (uint 1))) :w))
               (id-row (buffer-element trees (+ row (uint 3))))
               (seed (bit-cast :uint (swizzle id-row :x)))
               (kind (bit-cast :uint (swizzle id-row :y)))
               (shadow (> (swizzle mode :x) 0.5))
               (height (swizzle root-height :w))
               (centre-of (swizzle eye :xyz))
               (root (tree-root (swizzle root-height :xyz) (swizzle world :xy)
                                centre-of))
               (centre (+ root (vec3 0.0 (* 0.52 height) 0.0)))
               (radius (+ (* 0.55 height) (* 1.4 crown)))
               (clip (* view (vec4 centre 1.0)))
               (w (swizzle clip :w))
               (inside (and (> w (* -1.0 radius))
                            (< (abs (swizzle clip :x))
                               (+ w (* radius (swizzle cull :x))))
                            (< (abs (swizzle clip :y))
                               (+ w (* radius (swizzle cull :y))))))
               (offset (- centre centre-of))
               (distance (max (sqrt (dot offset offset)) 0.6))
               (scale (/ (* (swizzle cull :y) (swizzle cull :w)) distance))
               (crown-pixels (* crown scale)))
          ;; The far cascade's texels are a metre and a half: a sapling's
          ;; crown is under one and casts nothing there.
          (when (and inside
                     (or (and shadow (or (< (swizzle mode :x) 1.5)
                                         (> crown 1.2)))
                         (and (>= crown-pixels 4.0)
                              (not (hzb-occluded centre
                                                 (max (* 0.58 height)
                                                      (* 1.35 crown))
                                                 hzb-view hzb-eye
                                                 hzb-cull hzb)))))
            (let* ((identity (bit-cast :uint (swizzle id-row :w)))
                   (stagger (+ 0.88 (* 0.24 (tree-hash identity (uint 63)))))
                   (pixels (* 0.5 height scale stagger))
                   ;; Size-invariant completion distance (docs/forest-lod.md):
                   ;; saplings finish upgrading at the same distance as tall
                   ;; trees rather than waiting until beside the walker.
                   (measure (* pixels (clamp (/ 22.5 (max height 1.0)) 1.0 3.5)))
                   (species (min kind (- (tree-species) (uint 1))))
                   (variant (mod seed (tree-variants)))
                   (tier (uint (+ (step 32.0 measure) (step 105.0 measure))))
                   (slot-base (+ (* species (tree-variants)) variant))
                   (class (if shadow slot-base
                              (+ (* slot-base (tree-tiers)) tier)))
                   (slot (atomic-add arguments (+ (* class (uint 5)) (uint 1))
                                     (uint 1)))
                   (rank (+ (uint 1) (+ class (* slot (forest-class-count))))))
              (set-buffer-element classified lane rank))))))
    (when (and (> (swizzle mode :y) 0.5) (< (swizzle mode :y) 1.5)
               (< lane (forest-class-count)))
      (set-buffer-element candidates lane (forest-class-start lane)))
    (when (> (swizzle mode :y) 1.5)
      (let* ((mark (buffer-element classified lane)))
        (when (> mark (uint 0))
          (let* ((rank (- mark (uint 1)))
                 (class (mod rank (forest-class-count)))
                 (slot (+ (buffer-element candidates class)
                          (/ rank (forest-class-count))))
                 (out (* slot (uint 6)))
                 (row (* index (uint 4)))
                 (root-height (buffer-element trees row))
                 (up-radius (buffer-element trees (+ row (uint 1))))
                 (ecology (buffer-element trees (+ row (uint 2))))
                 (id-row (buffer-element trees (+ row (uint 3))))
                 (shadow (> (swizzle mode :x) 0.5))
                 (near-shadow (and shadow (< (swizzle mode :x) 1.5)))
                 (centre-of (swizzle eye :xyz))
                 (root (tree-root (swizzle root-height :xyz) (swizzle world :xy)
                                  centre-of))
                 (tf (make-tree-instance root-height up-radius ecology id-row
                                         root (if near-shadow 0.80 1.0)))
                 (kind (tree-frame-kind tf))
                 (seed (tree-frame-seed tf))
                 (fell (= kind (uint 3)))
                 (tr (tree-frame-trunk-radius tf))
                 (to-eye (- root centre-of))
                 (dist (sqrt (dot to-eye to-eye)))
                 (pixel (swizzle mode :z))
                 (wide-r (max tr (* 0.40 dist pixel)))
                 (trunk-kept (< (tree-hash seed (uint 330))
                                (/ tr (max wide-r 0.0001))))
                 (r-trunk (if shadow tr (if trunk-kept wide-r 0.0)))
                 (closure-lift (if fell 0.0 (* 0.14 (tree-frame-closure tf)))))
            (set-buffer-element visible out
                                (vec4 root (tree-frame-height tf)))
            (set-buffer-element visible (+ out (uint 1))
                                (vec4 (tree-frame-right tf)
                                      (tree-frame-crown-radius tf)))
            (set-buffer-element visible (+ out (uint 2))
                                (vec4 (tree-frame-up tf) r-trunk))
            (set-buffer-element visible (+ out (uint 3))
                                (vec4 (tree-frame-forward tf) closure-lift))
            (when shadow
              (set-buffer-element visible (+ out (uint 4))
                                  (vec4 0.0 0.0 0.0 (float kind))))
            (when (not shadow)
              (let* ((conifer (= kind (uint 1)))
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
                     (needle (vec3 (+ 0.17 (* 0.05 hue))
                                   (+ 0.34 (* 0.06 moisture))
                                   (+ 0.19 (* 0.02 hue))))
                     (pine-needle (vec3 (+ 0.22 (* 0.04 hue))
                                        (+ 0.35 (* 0.04 hue))
                                        0.26))
                     (green (vec3 (+ 0.40 (* 0.08 hue))
                                  (+ 0.58 (* 0.05 moisture))
                                  0.21))
                     (foliage-base (if conifer needle
                                       (if pine pine-needle green))))
                (set-buffer-element visible (+ out (uint 4))
                                    (vec4 turn-base reach-base shade-base
                                          (float kind)))
                (set-buffer-element visible (+ out (uint 5))
                                    (vec4 foliage-base hue))))))))))

(define-shader-program forest-cull
  :compute forest-cull-compute)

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
         (shade (+ shade-base (* 0.12 crown-h) (* 0.16 clump-var)))
         (pine-bark (mix (vec3 0.36 0.30 0.26) (vec3 0.80 0.46 0.26)
                         (smoothstep 0.25 0.55 y-frac)))
         (fell-bark (vec3 (+ 0.80 (* 0.04 hue)) (+ 0.77 (* 0.03 hue)) 0.71))
         (snag-wood (mix (vec3 0.11 0.10 0.09)
                         (vec3 (+ 0.68 (* 0.05 hue)) (+ 0.66 (* 0.04 hue))
                               (+ 0.62 (* 0.02 hue)))
                         (smoothstep 0.04 0.30 (+ y-frac (* 0.06 clump-var)))))
         (reach (+ reach-base (* 0.24 clump-var)))
         (turning (clamp (+ turn-base (* 0.34 clump-var)
                            (* 0.30 (- crown-h 0.45)))
                         0.0 1.0))
         (ripe (* turning reach))
         (leaf (mix foliage-base (autumn-leaf ripe)
                    (clamp (/ ripe 0.25) 0.0 1.0))))
    (if foliage
        (* (if (or conifer pine) foliage-base leaf) shade)
        (if snag snag-wood
            (if branch
                (if pine (vec3 0.62 0.38 0.24)
                    (if fell fell-bark (vec3 0.34 0.31 0.29)))
                (if conifer (vec3 0.38 0.30 0.24)
                    (if pine pine-bark
                        (if fell fell-bark (vec3 0.80 0.78 0.72)))))))))

;;; Wind sways the crown about its base; the trunk only bends near the top.
(define-shader-function wind-offset (world bend flutter time)
  (let* ((ph (+ (* (swizzle world :x) 0.043) (* (swizzle world :z) 0.051)))
         (gust (+ (sin (+ (* time 1.13) ph))
                  (* 0.45 (sin (+ (* time 2.63) (* ph 1.7) 1.3)))))
         (bough (sin (+ (* time 3.90) (* ph 2.3) 0.7)))
         (flick (sin (+ (* time 8.40) (* ph 13.0) (* (swizzle world :y) 1.9))))
         (driven (+ 0.55 (* 0.45 (abs gust))))
         (lean (* 0.26 bend))
         (shake (* 0.11 (* flutter driven))))
    (vec3 (+ (* 0.79 gust lean) (* (+ (* 0.62 bough) (* 0.44 flick)) shake))
          (* -1.0 (+ (* 0.15 (abs gust) lean) (* 0.10 (abs bough) shake)))
          (+ (* 0.53 gust lean) (* (- (* 0.47 bough) (* 0.38 flick)) shake)))))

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
               (kind :vec2 :location 5 :interpolation :flat)
               (here :vec4 :location 6)
               (then :vec4 :location 7))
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
         (forward (swizzle i3 :xyz))
         (closure-lift (swizzle i3 :w))
         (tree-kind (uint (+ (swizzle i4 :w) 0.5)))
         (base (* vertex-index (uint 3)))
         (v0 (buffer-element archetypes base))
         (v1 (buffer-element archetypes (+ base (uint 1))))
         (v2 (buffer-element archetypes (+ base (uint 2))))
         (part (swizzle v2 :w))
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
         (local (+ (* right (* (swizzle v0 :x) r-scale))
                   (* up (* y-frac height))
                   (* forward (* (swizzle v0 :z) r-scale))))
         (point (+ root local))
         (n-world (normalize (+ (* right (swizzle v1 :x))
                                (* up (swizzle v1 :y))
                                (* forward (swizzle v1 :z)))))
         (rise (clamp y-frac 0.0 1.0))
         (bend (* 0.28 (* rise rise)))
         (flutter (* (swizzle v2 :z) 0.28))
         (current (+ point (wind-offset point bend flutter
                                        (swizzle camera-position :w))))
         (previous (+ point (wind-offset point bend flutter
                                         (swizzle relief :z))))
         (here-clip (* view-proj (vec4 current 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position current)
    (set-output surface-normal n-world)
    (set-output albedo (srgb (tree-archetype-albedo
                              tree-kind (swizzle v2 :x) (swizzle v2 :y) rise
                              foliage branch i4 i5)))
    (set-output bark (vec2 (* (swizzle v2 :x) r-scale)
                           (* y-frac height)))
    (set-output crown-height (swizzle v1 :w))
    (set-output kind (vec2 (if foliage 1.0 0.0)
                           (if (or (= tree-kind (uint 1))
                                   (= tree-kind (uint 4)))
                               1.0
                               (if (= tree-kind (uint 2)) 2.0 0.0))))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 previous 1.0)))))

;;; Bark: value noise stretched along the trunk -- deep vertical furrows on
;;; a spruce, dark horizontal lenticels on pale birch.
(define-shader-function bark-shade (bark conifer)
  (let* ((furrows (value-noise (vec2 (* (swizzle bark :x) 9.0)
                                     (* (swizzle bark :y) 0.9))))
         (plates (value-noise (vec2 (* (swizzle bark :x) 3.0)
                                    (* (swizzle bark :y) 0.35))))
         (marks (value-noise (vec2 (* (swizzle bark :x) 3.5)
                                   (* (swizzle bark :y) 5.0))))
         (lenticel (smoothstep 0.70 0.82 marks))
         (scar (smoothstep 0.80 0.92
                           (value-noise (vec2 (* (swizzle bark :x) 1.2)
                                              (* (swizzle bark :y) 0.6)))))
         (birch (* (- 1.0 (* 0.80 (max lenticel scar)))
                   (+ 0.92 (* 0.08 (value-noise (* bark 12.0))))))
         (spruce (* (+ 0.62 (* 0.45 furrows)) (+ 0.85 (* 0.3 plates)))))
    (mix birch spruce conifer)))

(define-shader forest-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (bark :vec2 :location 3)
              (crown-height :float :location 4)
              (kind :vec2 :location 5 :interpolation :flat)
              (here :vec4 :location 6)
              (then :vec4 :location 7))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((foliage (swizzle kind :x))
         ;; Species: 0 birch, 1 spruce, 2 pine, whose bark is plated like
         ;; a spruce's.
         (furrowed (min (swizzle kind :y) 1.0))
         (eye (swizzle camera-position :xyz))
         (to-eye (- eye world-position))
         (dist (max (sqrt (dot to-eye to-eye)) 0.001))
         (view (/ to-eye dist))
         (light (swizzle sun-direction :xyz))
         ;; The vertex normal blends crown-wide dome and local cluster relief.
         (n (normalize surface-normal))
         ;; Baked 3D volumetric crown ambient occlusion from the archetype.
         (ao crown-height)
         ;; Close-up leaf-cluster micro-relief (value + normal perturbation)
         ;; that collapses smoothly to the macro crown normal at distance so
         ;; far stands stay calm under TAA.
         (near-fade (smoothstep 120.0 16.0 dist))
         (lp (vec2 (+ (* (swizzle world-position :x) 2.5)
                      (* (swizzle world-position :y) 1.8))
                   (+ (* (swizzle world-position :z) 2.5)
                      (* (swizzle world-position :y) 1.2))))
         (l0 (value-noise lp))
         (lx (value-noise (+ lp (vec2 0.25 0.0))))
         (lz (value-noise (+ lp (vec2 0.0 0.25))))
         (l2 (value-noise (* lp 2.2)))
         (leaf-bump (* (vec3 (- l0 lx) (* 0.45 (- l2 0.5)) (- l0 lz))
                       (* 1.45 near-fade foliage)))
         (n (normalize (+ n leaf-bump)))
         (dapple (mix 1.0 (+ 0.82 (* 0.24 l0) (* 0.14 l2)) near-fade))
         ;; Where the trunk meets the ground the light fails and the bark
         ;; changes: moss climbs a spruce's buttresses, and a birch's pale
         ;; bark gives way to its dark, fissured base.
         (base (- 1.0 (smoothstep -0.1 1.4 (swizzle bark :y))))
         (rooted (mix (mix (srgb (vec3 0.24 0.22 0.20))
                           (srgb (vec3 0.27 0.34 0.15)) furrowed)
                      albedo (- 1.0 (* 0.75 base))))
         (surface (if (> foliage 0.5) (* albedo dapple)
                      (* rooted (bark-shade bark furrowed)
                         (mix 1.0 0.55 (* base base)))))
         ;; Crowns keep metres of light-depth margin so a crown does not
         ;; shadow itself solid; trunks stay precise.  Horizon shadowing gives
         ;; elevated crowns a small bias so sunlit treetops can catch rim sun
         ;; over shallow ridges while trunks sit in the valley's shade.
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z)
                                        (if (> foliage 0.5) 0.045 0.015)))
         (opp-h (horizon-at ha hb (* -1.0 light)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         ;; Upper crowns rise above the forest floor's canopy horizon; trunks
         ;; and shaded lower boughs sit inside the stand's full canopy shade.
         (crown-lift (* foliage ao 0.85))
         (lit (* (sun-lit shadow-map shadow-compare world-position
                          (if (> foliage 0.5) 1.5 0.35) 0.5)
                 h-lit))
         (visibility (mix 0.05 1.0 lit))
         ;; Foliage wraps the light a little: a crown is porous, while deep
         ;; interiors carry cool volumetric shade.
         (sun (if (> foliage 0.5)
                  (* (clamp (/ (+ (dot n light) 0.35) 1.35) 0.0 1.0)
                     (mix 0.62 1.0 ao))
                  (clamp (dot n light) 0.0 1.0)))
         (occlusion (if (> foliage 0.5) (mix 0.42 1.0 ao) (mix 0.68 0.92 ao)))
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
         (shaded (* surface (+ (* sun-light (* sun visibility 0.98))
                               (* indirect occlusion)
                               (lamp-light lamp lamp-color world-position
                                           n))))
         ;; Against the sun, outer needles and leaves glow with warm
         ;; transmitted light; deep shaded interiors stay cool.
         (glow (* surface sun-light
                  (* foliage visibility ao 0.40
                     (expt (clamp (dot (* -1.0 view) light) 0.0 1.0) 3.5)))))
    (set-output color (vec4 (hazed (+ shaded glow) world-position eye fog-color
                                   (swizzle sky-sun :xyz) relief)
                            1.0))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program forest
  :vertex forest-vertex
  :fragment forest-fragment)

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

(define-shader terrain-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((caster :uniform-block :binding 0 :members #.*caster*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (heights :texture-2d :binding 0)))
  (let* ((row-length (uint (swizzle placement :w)))
         (grid (+ (swizzle placement :xy)
                  (* (vec2 (float (mod vertex-index row-length))
                           (float (/ vertex-index row-length)))
                     (swizzle placement :z))))
         (ground-xz (+ (* grid (vec2 (swizzle scale :x) (swizzle scale :z)))
                       (swizzle offset :xz)))
         (height (height-at heights grid (swizzle size :xy)))
         (point (vec4 (swizzle ground-xz :x) (* height (swizzle scale :y))
                      (swizzle ground-xz :y) 1.0)))
    (set-output clip-position (clip (* light-view point) (vec2 0.0 0.0)))))

(define-shader-program terrain-shadow
  :vertex terrain-shadow-vertex)

;;; A baked mesh's opaque runs into the sun's map, from the same streamed
;;; vertices the uber program draws.
(define-shader mesh-shadow-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position))
     :resources ((caster :uniform-block :binding 0 :members #.*caster*)
                 (vertices :storage-buffer :binding 1 :element :uint)
                 (draw :uniform-block :binding 2 :members #.*draw*)))
  (let* ((first (vertex-first vertex-index))
         (local (vec4 (vertex-float vertices first :px)
                      (vertex-float vertices first :py)
                      (vertex-float vertices first :pz)
                      1.0)))
    (set-output clip-position
                (clip (* light-view (* model local)) (vec2 0.0 0.0)))))

(define-shader-program mesh-shadow
  :vertex mesh-shadow-vertex)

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
         (forward (swizzle i3 :xyz))
         (closure-lift (swizzle i3 :w))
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
         (local (+ (* right (* (swizzle v0 :x) r-scale))
                   (* up (* y-frac height))
                   (* forward (* (swizzle v0 :z) r-scale))))
         (point (+ root local))
         (rise (clamp y-frac 0.0 1.0))
         (swayed (+ point (wind-offset point (* 0.28 (* rise rise))
                                       (* (swizzle v2 :z) 0.28)
                                       (swizzle focus :w)))))
    (set-output clip-position
                (clip (* light-view (vec4 swayed 1.0)) (vec2 0.0 0.0)))))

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
         (forward (swizzle i3 :xyz))
         (kind (uint (+ (swizzle i4 :w) 0.5)))
         (conifer (= kind (uint 1)))
         (pine (= kind (uint 2)))
         (fell (= kind (uint 3)))
         (base (* top (if conifer 0.12 (if pine 0.56 (if fell 0.14 0.44)))))
         (waist (mix base top (if conifer 0.15 0.5)))
         (radius (* crown-radius (if conifer 1.05 1.0)))
         (corner (float (- vertex-index (uint 2))))
         (turn (* corner 1.0471976))
         (ring (* radius (+ (* (cos turn) right)
                            (* (sin turn) forward))))
         (along (if (= vertex-index (uint 0)) top
                    (if (= vertex-index (uint 1)) base waist)))
         (out (if (< vertex-index (uint 2)) (vec3 0.0 0.0 0.0) ring))
         (point (+ root (* along up) out)))
    (set-output clip-position
                (clip (* light-view (vec4 point 1.0)) (vec2 0.0 0.0)))))

(define-shader-program forest-far-shadow
  :vertex forest-far-shadow-vertex)

;;; -- grass ------------------------------------------------------------------
;;;
;;; As undergrowth.metal's grass, without its mesh stages.  Nothing is
;;; stored: a window of 0.6-metre ground tiles anchored to the world lattice
;;; surrounds the camera, and GRASS-TILES keeps those in view that the grass
;;; medium says carry blades -- light and water, no trail worn across, ground
;;; a root could hold -- appending each with its blade count and counting it
;;; into its class's indexed indirect draw.  A tile is an instance of up to
;;; 32 four-section blades, which GRASS-VERTEX grows from hashes and the
;;; terrain's own fields, so the sward cannot drift from the ground it
;;; stands on.  A blade's count and shape follow its projected width: the
;;; field thins blade by blade into the ground's own turf colour.
;;;
;;; A tile's shoots are ordered, the first few standing where the field has
;;; thinned, so a tile's class is how many it draws: 1, 2, 4, 8, 16, or 32,
;;; the least that holds its live ones.  Most tiles in view are far and
;;; keep a shoot or two; drawing each as all 32 and collapsing the rest
;;; grew sixteen times the blades anyone saw.  A tile's record is one word:
;;; its index in the window, and its live shoots above bit 18.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *grass*
    '((window :vec4)               ; first cell x, z, tiles per side, tile m
      (lattice :vec4)              ; 1/step x, 1/step z, height scale, samples
      (habitat :vec4)              ; window reach, density, 0, focal pixels
      (interaction :vec4)          ; the mover's position, footprint radius
      (stand-field :vec4)          ; have stand, 1 / period x, z, 0
      (bare :vec4)                 ; a floor's middle x, z, its length's x, z
      (bare-size :vec4)            ; its half length, half width, 0, 0
      (yard :vec4)                 ; a barn's floor, as BARE
      (yard-size :vec4)))          ; as BARE-SIZE, and its trodden margin
  (defparameter *grass-class*
    '((class :vec4))))             ; first record, 0, 0, 0

;;; The class of a tile with this many live shoots, 0 to 5: it draws two to
;;; that power.
(define-shader-function grass-class (shoots)
  (+ (if (> shoots (uint 1)) (uint 1) (uint 0))
     (if (> shoots (uint 2)) (uint 1) (uint 0))
     (if (> shoots (uint 4)) (uint 1) (uint 0))
     (if (> shoots (uint 8)) (uint 1) (uint 0))
     (if (> shoots (uint 16)) (uint 1) (uint 0))))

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

(define-shader-function field-uv (xz lattice)
  (/ (* xz (swizzle lattice :xy)) (swizzle lattice :w)))

;;; The ground's height under a world point, bilinear between samples.
(define-shader-abstraction sample-ground (heights xz lattice)
  `(* (height-between ,heights
                      (* ,xz (swizzle ,lattice :xy))
                      (vec2 (swizzle ,lattice :w) (swizzle ,lattice :w)))
      (swizzle ,lattice :z)))

(define-shader-struct grass-medium
  (leaf-area :float) (moisture :float) (forest-cover :float)
  (riparian :float) (clump :float) (canopy-height :float)
  (blade-tint :vec3) (heather :float))

;;; How much sward one patch carries, as moppe_grass_medium: closed canopy
;;; thins it, soil water sets how lush it is, a trail clears it, a slope
;;; past what roots hold sheds it, and the high fells give way to heath.
(define-shader-function read-grass-medium (xz land floor up rise density
                                           stand heath plants more scars
                                           bedrock)
  (let* ((moisture (clamp (swizzle land :x) 0.0 1.0))
         (canopy (clamp (swizzle stand :x) 0.0 1.0))
         ;; Fallen leaves smother some of the sward beneath a turned grove.
         (smothered (- 1.0 (* 0.45 (clamp (swizzle stand :y) 0.0 1.0))))
         (clump (+ (* 0.55 (value-noise (* xz 0.085)))
                   (* 0.45 (value-noise (+ (* xz 0.021) (vec2 17.3 4.1))))))
         (light (max 0.07 (expt (- 1.0 canopy) 3.2)))
         (damp (+ 0.75 (* 0.25 (smoothstep 0.02 0.48 moisture))))
         (standable (smoothstep 0.52 0.78 up))
         (cleared (* (- 1.0 (smoothstep 0.80 0.86 (swizzle floor :z)))
                     (- 1.0 (clamp (* (swizzle floor :w) 1.6) 0.0 1.0))))
         (variation (+ 0.88 (* 0.24 (smoothstep 0.18 0.72 clump))))
         (snow (snow-reach rise (swizzle floor :y) 0.0 (swizzle land :z) 0.0))
         (alpine (- 1.0 (smoothstep 0.50 0.67 rise)))
         ;; Nothing roots under water, or on the strand beside it.
         (ashore (smoothstep 1.0 2.4 (+ (shore-metres (swizzle floor :x))
                                        (* 1.6 (- clump 0.5)))))
         (rooted (* smothered light damp standable cleared variation alpine
                    (- 1.0 snow) ashore))
         (cover (clamp (* rooted density) 0.0 1.0))
         ;; Grass is a turf or it is not there, never a scatter of single
         ;; stalks. Whether roots hold -- the slope, bare rock or dirt,
         ;; snow, the fells -- is a threshold: past it the sward closes,
         ;; below it the ground is bare, and the clump noise moves the
         ;; threshold so marginal ground breaks into ragged patches. How
         ;; lush the turf grows -- shade, water -- only thins it toward a
         ;; floor that still reads as a sward.
         ;; Lichen, sphagnum, and the alvar's pavement hold their ground
         ;; against it; grass keeps to their hollows.
         (holds (* standable cleared alpine (- 1.0 snow) ashore
                   (- 1.0 (* 0.85 (smoothstep 0.15 0.45 (swizzle plants :x))))
                   (- 1.0 (* 0.60 (smoothstep 0.15 0.45 (swizzle plants :w))))
                   (- 1.0 (* 0.70 (smoothstep 0.15 0.45 (swizzle more :z))))
                   ;; A fresh burn is bare until the fireweed comes.
                   (- 1.0 (* 0.75 (smoothstep 0.35 0.75 (swizzle scars :z))))
                   ;; Nothing roots on the bare rock but in its cracks.
                   (- 1.0 (* 0.92 (smoothstep 0.30 0.60 (swizzle bedrock :x))))))
         ;; The spring fen's sedge stands lush and green.
         (fen (smoothstep 0.12 0.45 (swizzle bedrock :y)))
         ;; Fireweed stands tall among the blades; grazing crops them.
         (fireweed (smoothstep 0.10 0.45 (swizzle scars :x)))
         ;; Heather, crowberry, and dwarf birch stand among the blades and
         ;; give them their colour.
         (shrubs (smoothstep 0.15 0.45 (+ (swizzle plants :y)
                                          (swizzle more :x))))
         (turned (smoothstep 0.45 0.80 (+ rise (* 0.2 (- (swizzle heath :y)
                                                         0.5)))))
         ;; Ling: its foliage and faded spikes, seen together.
         (ling (smoothstep 0.15 0.45 (swizzle plants :y)))
         (ling-tint (ling-colour (ling-bloom rise (swizzle heath :y))
                                       0.5 0.55))
         (edge (mix 0.25 0.60 clump))
         (turf (* (smoothstep (- edge 0.05) (+ edge 0.05) holds)
                  (step 0.001 density)
                  (mix 0.38 1.0 cover)))
         (tint (turf-colour (smoothstep 0.08 0.62 moisture)
                            (swizzle scars :y))))
    (make-grass-medium
     ;; Ling holds its ground as a closed carpet wherever it roots.
     ;; Ling holds its ground as a closed carpet wherever it roots, a
     ;; little above where the grass gives out; the high fjäll's heath is
     ;; too wind-clipped to stand up, and none stands near the snow.
     :leaf-area (max turf (* 0.95 ling
                             (smoothstep (- edge 0.05) (+ edge 0.05)
                                         (* standable cleared ashore
                                            (- 1.0 (smoothstep 0.58 0.72
                                                               rise))
                                            (- 1.0 (smoothstep 0.0 0.15
                                                               snow))))
                             (step 0.001 density)))
     :moisture moisture
     :forest-cover canopy
     :riparian 0.0
     :clump clump
     :canopy-height (* 0.42 (+ 0.72 (* 0.22 moisture)) (+ 0.88 (* 0.12 clump))
                       (- 1.0 (* 0.55 (swizzle more :z)))
                       (- 1.0 (* 0.45 shrubs))
                       (+ 1.0 (* 1.6 fireweed))
                       (+ 1.0 (* 0.5 fen))
                       (- 1.0 (* 0.55 (swizzle scars :y)))
                       (mix 0.36 1.0 (smoothstep 0.06 0.46
                                                 (clamp (* rooted density)
                                                        0.0 1.0))))
     ;; Under a turned grove the grass is drying toward straw too.
     ;; Sedge is straw-green, the alvar's turf parched, and among the
     ;; dwarf birch and heather the blades take their ruska.
     :blade-tint (mix (mix
                  (mix (mix (mix (mix tint (vec3 0.56 0.58 0.26)
                                     (smoothstep 0.1 0.4 (swizzle more :y)))
                                (vec3 0.58 0.55 0.30)
                                (smoothstep 0.1 0.4 (swizzle more :z)))
                           (mix (mix (* (heath-colour (swizzle heath :x)
                                                            moisture 0.04)
                                        0.92)
                                     ling-tint (* 0.85 ling))
                                (vec3 0.80 0.52 0.15)
                                (* turned
                                   (smoothstep 0.1 0.4 (swizzle more :x))))
                           shrubs)
                      (vec3 0.50 0.46 0.24)
                      (* 0.6 (clamp (swizzle stand :y) 0.0 1.0)))
                  (vec3 0.46 0.14 0.13) (* 0.80 fireweed))
                  (vec3 0.30 0.52 0.12) (* 0.85 fen))
     :heather ling)))

;;; Meadow flowers arrive in single-species colonies, never as confetti:
;;; an 11-metre lattice, warped so no border runs straight, decides where a
;;; drift lies and which species it is, and a finer noise shapes its edge.
;;; Petal tints are display-space.
(define-shader-struct flower-drift
  (presence :float) (tint :vec3) (head :float) (stem :float))

(define-shader-function read-flower-drift (xz moisture forest-cover leaf-area)
  (let* ((wander (value-noise (* xz 0.117)))
         (warped (+ xz (* (vec2 7.9 -6.1) (- wander 0.5))))
         (id (cell-identity (floor (/ warped 11.0))))
         (choice (plant-hash id (uint 29)))
         (rich (plant-hash id (uint 31)))
         (field (value-noise (* warped 0.22)))
         (colony (smoothstep (mix 0.70 0.36 rich) (mix 0.85 0.54 rich) field))
         (open-sky (- 1.0 (smoothstep 0.10 0.45 forest-cover)))
         (damp-band (* (smoothstep 0.06 0.20 moisture)
                       (- 1.0 (smoothstep 0.82 0.99 moisture))))
         (sward (smoothstep 0.12 0.40 leaf-area)))
    (make-flower-drift
     :presence (* colony open-sky damp-band sward)
     ;; Oxeye daisy, buttercup, harebell, red campion.
     :tint (if (< choice 0.30) (vec3 0.93 0.93 0.86)
               (if (< choice 0.56) (vec3 0.97 0.78 0.14)
                   (if (< choice 0.80) (vec3 0.44 0.46 0.88)
                       (vec3 0.88 0.46 0.62))))
     :head (if (< choice 0.30) 0.026
               (if (< choice 0.56) 0.016 (if (< choice 0.80) 0.019 0.020)))
     :stem (if (< choice 0.30) 1.15
               (if (< choice 0.56) 0.95 (if (< choice 0.80) 1.02 1.08))))))

;;; The chromaticity a drift keeps once its heads are too small to resolve.
(define-shader-function flower-wash (tint)
  (let* ((luma (dot tint (vec3 0.299 0.587 0.114))))
    (mix (vec3 luma luma luma) tint 0.55)))

(define-shader-function feature-pixels (metres focal distance)
  (/ (* metres focal) (max distance 0.5)))

(define-shader-function flower-resolved (pixels)
  (smoothstep 0.45 1.5 pixels))

(define-shader-function blade-pixels (focal distance)
  (/ (* 0.018 focal) (max distance 0.5)))

(define-shader-function blade-resolved (pixels)
  (smoothstep 0.16 0.95 pixels))

;;; Each world tile owns one phase for thinning its ordered shoots.
(define-shader-function lod-phase (cell)
  (plant-hash cell (uint #x51a7)))

(define-shader-function lod-shoots (wanted cell)
  (min (uint (* -1.0 (floor (* -1.0 (max (+ (- wanted (lod-phase cell)) 0.52)
                                         0.0)))))
       (uint 32)))

(define-shader-function lod-presence (wanted shoot cell)
  (let* ((threshold (+ (float shoot) (lod-phase cell))))
    (* (smoothstep (- threshold 0.52) (+ threshold 0.52) wanted)
       (smoothstep 0.0 0.52 wanted))))

(define-shader-function pad-distance (xz frame half-size)
  (let* ((d (- xz (swizzle frame :xy)))
         (axis (swizzle frame :zw))
         (local (vec2 (dot d axis)
                      (- (* (swizzle d :y) (swizzle axis :x))
                         (* (swizzle d :x) (swizzle axis :y))))))
    (- (abs local) (swizzle half-size :xy))))

(define-shader-function yard-cover (xz house house-size barn barn-size)
  (let* ((h (pad-distance xz house house-size))
         (b (pad-distance xz barn barn-size))
         (outside (max b (vec2 0.0 0.0)))
         (margin (swizzle barn-size :z)))
    (* (step 0.0 (max (swizzle h :x) (swizzle h :y)))
       (step 0.0 (max (swizzle b :x) (swizzle b :y)))
       (if (> margin 0.0)
           (mix 0.12 1.0 (smoothstep 0.0 (max margin 0.001)
                                      (sqrt (dot outside outside))))
           1.0))))

(define-shader grass-tiles-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint
                        :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (heights :texture-2d :binding 0)
                 (normals :texture-2d :binding 1)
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
         (side (uint (swizzle window :z))))
    (when (< index (* side side))
      (let* ((tile (swizzle window :w))
             (cell (window-cell window index))
             (centre (* (+ cell (vec2 0.5 0.5)) tile))
             (eye (swizzle camera-position :xyz))
             (across (- centre (swizzle eye :xz)))
             (horizontal (sqrt (dot across across)))
             (reach (swizzle habitat :x))
             (height (sample-ground heights centre lattice))
             (clip (* view-proj (vec4 (swizzle centre :x) (+ height 0.5)
                                      (swizzle centre :y) 1.0)))
             (w (swizzle clip :w))
             (margin (+ (* 1.25 w) (* 2.0 tile)))
             (inside (and (< horizontal (+ reach (* 0.75 tile)))
                          (> w (* -1.0 tile))
                          (< (abs (swizzle clip :x)) margin)
                          (< (abs (swizzle clip :y)) margin)))
             (uv (+ (field-uv centre lattice) (/ (vec2 0.5 0.5) (swizzle lattice :w))))
             (normal (unpack-normal
                      (swizzle (sample-level normals linear-repeat uv 0.0)
                               :xy)))
             (near-road (road-nearest road-segments road-index centre
                                      (< horizontal 300.0)))
             (verge (road-verge road-segments road-index centre near-road))
             (medium (read-grass-medium
                      centre (sample-level landscape linear-repeat uv 0.0)
                      ;; The coarse trail lane does not clear a verge.
                      (* (sample-level ground linear-repeat uv 0.0)
                         (vec4 1.0 1.0 (- 1.0 (swizzle verge :y)) 1.0))
                      (swizzle normal :y)
                      (/ (- height (swizzle relief :x))
                         (max (swizzle relief :y) 1.0))
                      (swizzle habitat :y)
                      (read-stand closure litter linear-repeat centre
                                  (swizzle stand-field :x)
                                  (swizzle stand-field :yz)
                                  (swizzle (sample-level landscape
                                                         linear-repeat uv 0.0)
                                           :w))
                      ;; A tile's count asks nothing of its blades' tint.
                      (vec2 0.5 0.5)
                      (* (sample-level plants linear-repeat uv 0.0)
                         (- 1.0 (swizzle verge :y)))
                      (* (sample-level more-plants linear-repeat uv 0.0)
                         (vec4 (- 1.0 (swizzle verge :y))
                               (- 1.0 (swizzle verge :y))
                               (- 1.0 (swizzle verge :y)) 1.0))
                      (* (sample-level scars linear-repeat uv 0.0)
                         (vec4 (- 1.0 (swizzle verge :y)) 1.0 1.0 1.0))
                      (sample-level bedrock linear-repeat uv 0.0)))
             (offset (- (vec3 (swizzle centre :x) height (swizzle centre :y))
                        eye))
             (distance (sqrt (dot offset offset)))
             (pixels (blade-pixels (swizzle habitat :w) distance))
             (fade (- 1.0 (smoothstep (* 0.84 reach) (* 0.99 reach)
                                      horizontal)))
             (leaf (grass-medium-leaf-area medium))
             ;; A drift tile stays alive for its heads after its blades
             ;; retire: each family prices itself by its own feature.
             (drift (read-flower-drift centre (grass-medium-moisture medium)
                                       (grass-medium-forest-cover medium)
                                       (* leaf (- 1.0 (grass-medium-heather
                                                       medium)))))
             (heads (* leaf (flower-resolved
                             (feature-pixels (* 2.0 (flower-drift-head drift))
                                             (swizzle habitat :w) distance))
                       (smoothstep 0.02 0.10 (flower-drift-presence drift))))
             ;; Nothing roots on a road's bared batters, or its tread.
             (faces (road-faces road-segments road-index centre height
                                near-road))
             (clear (* (- 1.0 (max (swizzle faces :x) (swizzle faces :y)))
                       (- 1.0 (swizzle verge :x))
                       (yard-cover centre bare bare-size yard yard-size)))
             (wanted (* (max (* leaf (blade-resolved pixels)) heads)
                        fade 32.0 clear))
             (identity (cell-identity cell))
             (shoots (lod-shoots wanted identity)))
        (when (and inside (> wanted 0.0) (> shoots (uint 0)))
          (let* ((class (grass-class shoots))
                 (slot (atomic-add arguments (+ (* class (uint 5)) (uint 1))
                                   (uint 1))))
            (set-buffer-element tiles (+ (* class side side) slot)
                                ;; The tile's index, its shoots, and how
                                ;; clear of the road it is, for the blades.
                                (+ index (* shoots (uint 262144))
                                   (* (uint (+ (* clear 255.0) 0.5))
                                      (uint 16777216))))))))))

(define-shader-program grass-tiles
  :compute grass-tiles-compute)

;;; moppe_wind for a blade: the gust and bough at its root, the flick per
;;; section.
(define-shader-function blade-sway (spine root bend flutter time)
  (let* ((root-phase (+ (* (swizzle root :x) 0.043)
                        (* (swizzle root :z) 0.051)))
         (gust (+ (sin (+ (* time 1.13) root-phase))
                  (* 0.45 (sin (+ (* time 2.63) (* root-phase 1.7) 1.3)))))
         (bough (sin (+ (* time 3.90) (* root-phase 2.3) 0.7)))
         (phase (+ (* (swizzle spine :x) 0.043) (* (swizzle spine :z) 0.051)))
         (flick (sin (+ (* time 8.40) (* phase 13.0)
                        (* (swizzle spine :y) 1.9))))
         (driven (+ 0.55 (* 0.45 (abs gust))))
         (lean (* 0.26 bend))
         (shake (* 0.11 flutter driven)))
    (vec3 (+ (* 0.79 gust lean) (* (+ (* 0.62 bough) (* 0.44 flick)) shake))
          (- (* -0.15 (abs gust) lean) (* 0.10 (abs bough) shake))
          (+ (* 0.53 gust lean) (* (- (* 0.47 bough) (* 0.38 flick)) shake)))))

(define-shader grass-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (blade-normal :vec3 :location 1)
               (albedo :vec3 :location 2)
               (exposure :float :location 3)
               (shade :float :location 4 :interpolation :flat)
               (here :vec4 :location 5)
               (then :vec4 :location 6)
               (petals :float :location 7)
               (blade :float :location 8 :interpolation :flat))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint)
                 (draw :uniform-block :binding 3 :members #.*grass-class*)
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
  (let* ((record (buffer-element tiles (+ (uint (swizzle class :x))
                                          instance-index)))
         (cell (window-cell window (logand record (uint 262143))))
         (shoots (logand (shift-right record (uint 18)) (uint 63)))
         ;; The road the cull kept the tile's grass off: its blades grow on
         ;; it no more than the cull let the tile ask for.
         (clear (/ (float (shift-right record (uint 24))) 255.0))
         (shoot (/ vertex-index (uint 8)))
         (corner (mod vertex-index (uint 8)))
         (section (float (/ corner (uint 2))))
         (right-edge (if (= (mod corner (uint 2)) (uint 1)) 1.0 -1.0))
         (tile (swizzle window :w))
         (id (cell-identity cell))
         (identity (uvec2 (+ (* (swizzle id :x) (uint 73856093)) shoot)
                          (+ (* (swizzle id :y) (uint 19349663))
                             (* shoot (uint 83492791)))))
         ;; Where the blade stands, jittered inside its own tile.
         (root-xz (+ (* cell tile)
                     (* (vec2 (+ 0.03 (* 0.94 (plant-hash identity (uint 1))))
                              (+ 0.03 (* 0.94 (plant-hash identity (uint 2)))))
                        tile)))
         (detail-uv (field-uv root-xz lattice))
         (uv (+ detail-uv (/ (vec2 0.5 0.5) (swizzle lattice :w))))
         (ground-normal (normalize
                         (unpack-normal
                          (swizzle (sample-level normals linear-repeat uv 0.0)
                                   :xy))))
         (height (sample-ground heights root-xz lattice))
         (medium (read-grass-medium
                  root-xz (sample-level landscape linear-repeat uv 0.0)
                  (sample-level ground linear-repeat uv 0.0)
                  (swizzle ground-normal :y)
                  (/ (- height (swizzle relief :x))
                     (max (swizzle relief :y) 1.0))
                  (swizzle habitat :y)
                  (read-stand closure litter linear-repeat root-xz
                              (swizzle stand-field :x)
                              (swizzle stand-field :yz)
                              (swizzle (sample-level landscape linear-repeat
                                                     uv 0.0)
                                       :w))
                  (read-heath detail linear-repeat detail-uv)
                  (sample-level plants linear-repeat uv 0.0)
                  (sample-level more-plants linear-repeat uv 0.0)
                  (sample-level scars linear-repeat uv 0.0)
                  (sample-level bedrock linear-repeat uv 0.0)))
         (wet (grass-medium-moisture medium))
         (canopy (grass-medium-forest-cover medium))
         (root (vec3 (swizzle root-xz :x) height (swizzle root-xz :y)))
         (eye (swizzle camera-position :xyz))
         (offset (- root eye))
         (distance (sqrt (dot offset offset)))
         (focal (swizzle habitat :w))
         (pixels (blade-pixels focal distance))
         (resolved (blade-resolved pixels))
         ;; Grass is the ordinary answer; a flower takes the shoot where a
         ;; drift claims the ground.
         ;; No meadow flowers where the ling holds the ground.
         (drift (read-flower-drift root-xz wet canopy
                                   (* (grass-medium-leaf-area medium)
                                      (- 1.0 (grass-medium-heather medium)))))
         (flower (< (plant-hash identity (uint 3))
                    (* 0.55 (flower-drift-presence drift))))
         ;; Where heather holds the ground a shoot is a sprig of ling: stiff,
         ;; upright, woody, and grown in rounded cushions with gaps
         ;; between them.
         (ling (and (not flower)
                    (< (plant-hash identity (uint 7))
                       (grass-medium-heather medium))))
         (crown (value-noise-gradient (* root-xz 1.35)))
         (ling-old (ling-age root-xz))
         (ling-young (- 1.0 (smoothstep 0.25 0.40 ling-old)))
         (cushion (ling-cushion (swizzle crown :x) ling-old))
         (bloom-rise (/ (- height (swizzle relief :x))
                        (max (swizzle relief :y) 1.0)))
         (head-pixels (feature-pixels (* 2.0 (flower-drift-head drift))
                                      focal distance))
         (micro (smoothstep 1.5 4.0 pixels))
         (reach (swizzle habitat :x))
         (across-eye (- root-xz (swizzle eye :xz)))
         (fade (- 1.0 (smoothstep (* 0.84 reach) (* 0.99 reach)
                                  (sqrt (dot across-eye across-eye)))))
         ;; A blade straddles its threshold by growing into or out of the
         ;; ground, never by fading.
         (presence (lod-presence (* (grass-medium-leaf-area medium)
                                    (if flower (flower-resolved head-pixels)
                                        resolved)
                                    ;; Bare peaty ground between cushions.
                                    (if ling (smoothstep 0.10 0.35 cushion)
                                        1.0)
                                    fade clear 32.0)
                                 shoot (cell-identity cell)))
         (vigour (plant-hash identity (uint 4)))
         (scale (* (sqrt presence)
                   (+ 0.60 (* 0.35 wet) (* 0.08 (- 1.0 canopy)))
                   (+ 0.65 (* 0.65 vigour vigour))
                   (if flower 1.0
                       (- 1.0 (* 0.32 (smoothstep 0.40 0.95 canopy))))))
         (up (normalize (mix ground-normal (vec3 0.0 1.0 0.0)
                             (if flower 0.85 (if ling 0.82 0.72)))))
         (turn (+ (* 6.2831853 (plant-hash identity (uint 5)))
                  (* 0.55 (- (plant-hash identity (uint 6)) 0.5))))
         (sideways (normalize (+ (cross3 up (vec3 0.0 0.0 1.0))
                                 (vec3 0.001 0.0 0.0))))
         (along (normalize (cross3 sideways up)))
         (any-way (normalize (+ (* sideways (cos turn)) (* along (sin turn)))))
         ;; A ling shoot splays out from its cushion's crown, so the dome
         ;; is a fan of shoots, steepest at the rim.
         (downhill (vec3 (* -1.0 (swizzle crown :y)) 0.0
                         (* -1.0 (swizzle crown :z))))
         (fall (sqrt (dot downhill downhill)))
         (out (if ling
                  (normalize (+ any-way
                                (* (/ downhill (max fall 0.001)) 0.7
                                   (smoothstep 0.05 0.40 fall))))
                  any-way))
         (spread (+ 0.80 (* 0.45 (plant-hash identity (uint 11)))))
         (blade-tint (grass-medium-blade-tint medium))
         ;; A flower stem stands relative to the sward; once the sward has
         ;; retired it crouches with it, and it never goes thinner than
         ;; the head it carries can be seen.
         (blade-reach (* scale (if flower 0.07
                                   (if ling (* 0.15 spread
                                               (- 1.25 cushion))
                                       (* 0.16 spread)))))
         (climb (if flower
                    (* scale (flower-drift-stem drift)
                       (+ 0.80 (* 0.30 (plant-hash identity (uint 12))))
                       (mix 0.30 1.0 resolved))
                    (if ling
                        (* scale 0.46 (+ 0.25 (* 0.75 cushion))
                           ;; A young stand is low.
                           (- 1.0 (* 0.40 ling-young))
                           ;; Clipped low by the wind on the fjäll.
                           (- 1.0 (* 0.45 (smoothstep 0.45 0.80 bloom-rise)))
                           (+ 0.85 (* 0.30 (plant-hash identity (uint 12)))))
                        (* (sqrt presence) (grass-medium-canopy-height medium)
                           (+ 0.65 (* 0.65 vigour vigour)) spread 1.55))))
         (stem-width (* scale 0.010))
         (width (if flower
                    (* stem-width
                       (clamp (/ 0.7 (max (feature-pixels (* 2.0 stem-width)
                                                          focal distance)
                                          0.05))
                              1.0 3.5))
                    (* scale (if ling 0.042 0.018))))
         (lift (if (or flower ling) 1.0 1.22))
         (arch (if flower 0.0 (if ling 0.06 0.20)))
         ;; The head keeps its species colour while it spans pixels a
         ;; jittered sample can revisit; past that it widens, dims, and
         ;; collapses toward its drift's wash.
         (footprint (clamp (/ 1.35 (max head-pixels 0.05)) 1.0 2.4))
         (head (* (flower-drift-head drift)
                  (+ 0.80 (* 0.35 (plant-hash identity (uint 13))))
                  (smoothstep 0.05 0.50 presence) footprint))
         (head-tint (/ (* (mix (mix blade-tint
                                    (flower-wash (flower-drift-tint drift))
                                    0.85)
                               (flower-drift-tint drift)
                               (smoothstep 1.1 3.2 head-pixels))
                          (+ 0.92 (* 0.16 (plant-hash identity (uint 29)))))
                       footprint))
         ;; Blade-to-blade variation stays subordinate to the habitat, and
         ;; settles to the field's colour as the blade's pixels run out.
         (olive (- (plant-hash identity (uint 17)) 0.5))
         (own (* (if flower (* blade-tint 0.88) blade-tint)
                 (vec3 (+ 1.0 (* 0.18 olive)) 1.0 (- 1.0 (* 0.16 olive)))
                 (+ 0.96 (* 0.11 (plant-hash identity (uint 19))))))
         (ensemble (mix blade-tint
                        (* (flower-wash (flower-drift-tint drift)) 0.60)
                        (min 0.32 (* 0.32 (flower-drift-presence drift)))))
         (tint (if flower own (mix ensemble own resolved)))
         ;; A sprig of ling: foliage below, its spike above, each sprig's
         ;; flowers faded, rusted, or gone over by its own lot.
         (bloom (clamp (+ (ling-bloom bloom-rise 0.5) (* 0.5 ling-young))
                       0.0 1.0))
         ;; An old stand's wood shows grey through its thinning foliage.
         (ling-leaf (mix (mix (vec3 0.28 0.31 0.17)
                                    (vec3 0.40 0.33 0.21)
                                    (plant-hash identity (uint 31)))
                               (vec3 0.40 0.38 0.35)
                               (* 0.6 (smoothstep 0.70 0.85 ling-old))))
         (ling-spike (mix (mix (vec3 0.58 0.40 0.54)
                                     (vec3 0.43 0.27 0.24)
                                     (smoothstep 0.65 0.95
                                                 (plant-hash identity
                                                             (uint 33))))
                                (vec3 0.52 0.48 0.46)
                                (smoothstep (- bloom 0.15) (+ bloom 0.15)
                                            (plant-hash identity
                                                        (uint 37)))))
         ;; The mover parts the field: upper sections lean away and lie
         ;; down toward the centre of its footprint.
         (from-mover (- root-xz (swizzle interaction :xz)))
         (mover-distance (sqrt (dot from-mover from-mover)))
         (radius (swizzle interaction :w))
         (response (if (> radius 0.0)
                       (- 1.0 (smoothstep (* 0.18 radius) radius
                                          mover-distance))
                       0.0))
         (away (/ from-mover (max mover-distance 0.08)))
         ;; The spine leaves the root steeply, then falls away to a point.
         ;; A flower runs its stem over the first two sections; the last
         ;; two are the lower and upper edges of its head.
         (in-head (and flower (>= section 2.0)))
         (t0 (if flower (min section 1.0) (/ section 3.0)))
         (rise (- (* lift t0) (* arch t0 t0)))
         (upper (* (smoothstep 0.0 0.58 t0) response))
         (stalk (- (+ root (* out (* blade-reach t0)) (* up (* climb rise))
                      (* (vec3 (swizzle away :x) 0.0 (swizzle away :y))
                         (* 0.42 upper)))
                   (* up (* climb rise 0.72 response))))
         ;; The head is a disc tilted between the stem's up and the camera,
         ;; each rolled to its own angle so a drift is not a fall of
         ;; identical confetti.
         (to-camera (normalize (- eye stalk)))
         (facing (normalize (+ up (* to-camera 1.25))))
         (roll (* 6.2831853 (plant-hash identity (uint 41))))
         (axis-r (normalize (cross3 facing out)))
         (axis-u (cross3 axis-r facing))
         (disc-r (+ (* axis-r (cos roll)) (* axis-u (sin roll))))
         (disc-u (- (* axis-u (cos roll)) (* axis-r (sin roll))))
         (lower-edge (= section 2.0))
         (spine (if in-head
                    (+ stalk (* facing 0.012) (* up (* 0.30 head))
                       (* disc-u (* head (if lower-edge -0.62 0.66))))
                    stalk))
         (half-width (if in-head (* head (if lower-edge 0.98 0.80))
                         (if (and (not flower) (not ling) (>= t0 0.999)) 0.0
                             ;; A ling shoot tapers to its spike.
                             (* width (if ling (- 1.0 (* 0.45 t0 t0))
                                          (+ 0.72 (* 0.28 (sin (* 3.1415927
                                                                  t0)))))))))
         (side (normalize (cross3 out up)))
         (face (if in-head facing
                   (normalize (+ up (* out (* 0.55 rise))
                                 (* side (* 0.12
                                            (sin (+ (* 6.2831853
                                                       (plant-hash identity
                                                                   (uint 23)))
                                                    (* 2.2 t0)))))))))
         (edge (if in-head disc-r (normalize (cross3 face out))))
         (petal (if in-head 1.0 0.0))
         ;; Ling is wiry: it hardly bends to the wind.
         (stiff (if ling 0.3 1.0))
         (bend (* stiff (+ 0.18 (* 0.50 t0))))
         (flutter (* stiff (+ 0.06 (* 0.18 t0)) micro (- 1.0 petal)))
         (rest (+ spine (* edge (* half-width right-edge))))
         (current (+ rest (blade-sway spine root bend flutter
                                      (swizzle camera-position :w))))
         (previous (+ rest (blade-sway spine root bend flutter
                                       (swizzle relief :z))))
         ;; Exposure stands in for how much sky this part of the blade
         ;; sees; far blades settle to the field's mean.
         (ramp (+ 0.12 (* 0.88 t0)))
         (light (if in-head 1.0
                    (mix 0.72 ramp (if flower 1.0
                                       (smoothstep 0.35 0.95 pixels)))))
         (section-tint (if in-head (* head-tint (if lower-edge 0.84 1.05))
                           (if ling
                               (mix blade-tint
                                    (mix ling-leaf ling-spike
                                         (smoothstep 0.55 1.0 t0))
                                    resolved)
                               tint)))
         (alive (and (< shoot shoots) (> presence 0.001)))
         (here-clip (* view-proj (vec4 current 1.0))))
    (set-output clip-position
                (if alive (clip here-clip (swizzle temporal :zw))
                    (vec4 0.0 0.0 2.0 1.0)))
    (set-output world-position current)
    (set-output blade-normal face)
    (set-output albedo (srgb (* section-tint (+ 0.58 (* 0.66 light)))))
    (set-output exposure light)
    (set-output shade canopy)
    ;; A ling spike glows against the sun in its own colour, as a petal
    ;; does, not green as a blade does.
    (set-output petals (if ling (* 0.8 (smoothstep 0.55 1.0 t0)) petal))
    (set-output blade (if flower 0.0 1.0))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 previous 1.0)))))

(define-shader grass-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (blade-normal :vec3 :location 1)
              (albedo :vec3 :location 2)
              (exposure :float :location 3)
              (shade :float :location 4 :interpolation :flat)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (petals :float :location 7)
              (blade :float :location 8 :interpolation :flat))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (to-fragment (- world-position eye))
         (distance (sqrt (dot to-fragment to-fragment)))
         (view (/ to-fragment (max distance 0.0001)))
         ;; A leaf has no back: it faces whoever looks at it.
         (n0 (normalize blade-normal))
         (n (if (> (dot n0 view) 0.0) (* -1.0 n0) n0))
         (l (swizzle sun-direction :xyz))
         (pixels (blade-pixels (swizzle habitat :w) distance))
         ;; Only a grass blade settles to the ensemble; a flower's parts
         ;; keep their own shading.
         (resolved (mix 1.0 (blade-resolved pixels) blade))
         (resolvable (smoothstep 1.5 4.0 pixels))
         (petal (step 0.5 petals))
         ;; The sun's shadow, four taps, combined with terrain horizons and
         ;; canopy closure outside shadow-cascade reach.
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
         (opp-h (horizon-at ha hb (* -1.0 l)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         (shadow-sample (sun-lit-with-trust shadow-map shadow-compare
                                            world-position 1.86 0.5))
         (taps (swizzle shadow-sample :x))
         (shadow-trust (swizzle shadow-sample :y))
         (canopy-far (mix 1.0 (- 1.0 (* 0.62 (swizzle canopy-info :x)))
                          (* (- 1.0 shadow-trust) (swizzle world-gi :w))))
         (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                           (swizzle world-position :y) (swizzle relief :x)
                           (swizzle relief :y)))
         (cast (* (mix 1.0 taps (clamp (* 2.5 (- 1.0 fog)) 0.0 1.0))
                  h-lit canopy-far))
         ;; Once a blade is too thin to revisit, its twist stops choosing a
         ;; full-contrast lighting sample: the terms settle to the leaf
         ;; distribution's symmetric means.
         (lambert (mix (+ 0.30 (* 0.46 (abs (swizzle l :y))))
                       (clamp (/ (+ (dot n l) 0.10) 1.10) 0.0 1.0)
                       resolved))
         ;; One leaf thick: against the sun it glows, Beer-Lambert pinning
         ;; the glow to the thin lit fringe.
         (back (mix 0.30 (expt (max (dot (* -1.0 n) l) 0.0) 1.8) resolvable))
         (transmitted (mix (* (/ 0.14 3.2) cast)
                           (* back (exp (* -2.0 (- 1.0 exposure))) cast)
                           resolved))
         (toward (clamp (dot view l) 0.0 1.0))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (bounce-albedo (default-bounce-albedo world-position relief))
         (sky (world-sky-indirect (swizzle ambient :xyz)
                                  (swizzle sun-diffuse :xyz) l
                                  (swizzle sky-sun :xyz) overcast n gi-sample
                                  (swizzle canopy-info :y)
                                  (swizzle canopy-info :z)
                                  (swizzle world-gi :z)
                                  (swizzle world-gi :w) h-lit opp-h
                                  bounce-albedo cast 0.0))
         (back-sky (world-sky-indirect (swizzle ambient :xyz)
                                       (swizzle sun-diffuse :xyz) l
                                       (swizzle sky-sun :xyz) overcast
                                       (* -1.0 n) gi-sample
                                       (swizzle canopy-info :y)
                                       (swizzle canopy-info :z)
                                       (swizzle world-gi :z)
                                       (swizzle world-gi :w) h-lit opp-h
                                       bounce-albedo cast 0.0))
         (ensemble-sky (* 0.5 (+ sky back-sky)))
         (sun-light (swizzle sun-diffuse :xyz))
         (lit (* albedo (+ (mix ensemble-sky sky resolved)
                           (* sun-light (* lambert cast
                                           (- 1.0 (* 0.45 transmitted))))
                           (lamp-light lamp lamp-color world-position
                                       (vec3 0.0 1.0 0.0)))))
         ;; Chlorophyll passes green-yellow; a backlit petal glows warm in
         ;; roughly its own colour, a little less fiercely.
         (glow (* (vec3 (sqrt (swizzle albedo :x)) (sqrt (swizzle albedo :y))
                        (sqrt (swizzle albedo :z)))
                  sun-light (mix (vec3 0.92 1.0 0.24) (vec3 1.0 0.90 0.74)
                                 petal)
                  (* transmitted (+ 0.20 (* 0.80 toward toward toward))
                     (mix 3.2 2.1 petal))))
         ;; A waxy blade glints along its axis (Kajiya-Kay), the streak
         ;; widening and steadying as the blade's pixels run out.
         (wobble (* 0.25 resolvable))
         (axis (normalize (vec3 (* wobble (swizzle n :x)) 1.0
                                (* wobble (swizzle n :z)))))
         (half (normalize (- l view)))
         (axial (dot axis half))
         (glint (* (expt (sqrt (clamp (- 1.0 (* axial axial)) 0.0 1.0))
                         (mix 10.0 64.0 resolvable))
                   (+ 0.10 (* 0.90 toward toward))))
         (sheen (* (swizzle sun-specular :xyz)
                   (* glint cast (smoothstep 0.40 2.0 pixels)
                      (mix 0.40 1.0 resolvable)
                      (+ 0.30 (* 0.70 exposure)) 2.4
                      (- 1.0 (* 0.78 petal))))))
    (set-output color (vec4 (hazed (+ lit glow sheen) world-position eye
                                   fog-color (swizzle sky-sun :xyz) relief)
                            1.0))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program grass
  :vertex grass-vertex
  :fragment grass-fragment)

;;; -- the sward canopy -------------------------------------------------------
;;;
;;; As undergrowth.metal's mesoscale canopy: one sampled surface over the
;;; grass medium, not a coarser population of plants, rising where single
;;; blades cease to be repeatable and sinking back once the whole sward is
;;; subpixel.  SWARD-PATCHES keeps the 16-metre patches in view; each is an
;;; instance of a 4x4 grid lifted to the sward's height, whose fragments
;;; march a short ray down through the canopy volume and integrate its
;;; extinction front to back.  The terrain stays untouched below.  The
;;; grass block's habitat z is the ground texture scale, and its interaction
;;; lanes carry the projection's x and y scale for the patch cull.

(define-shader-function grass-gust (xz time)
  (let* ((phase (+ (* (swizzle xz :x) 0.043) (* (swizzle xz :y) 0.051))))
    (+ (sin (+ (* time 1.13) phase))
       (* 0.45 (sin (+ (* time 2.63) (* phase 1.7) 1.3))))))

(define-shader-function ensemble-axis (xz ground-normal time)
  (normalize (+ (mix (normalize ground-normal) (vec3 0.0 1.0 0.0) 0.72)
                (* (vec3 0.79 0.0 0.53) (* 0.14 (grass-gust xz time))))))

;;; The middle rung: what single blades no longer carry, while the sward's
;;; whole height still spans a pixel.
(define-shader-function canopy-fraction (pixels focal distance)
  (* (- 1.0 (blade-resolved pixels))
     (smoothstep 0.28 1.15 (feature-pixels 0.42 focal distance))))

;;; The patches in view, in the window's own order.  An atomic append
;;; would order them as the GPU's threads happened to run, and the canopy
;;; blends, so its overlaps would round differently from run to run.
;;; SWARD-CELLS marks each cell in view and counts each group of 64;
;;; SWARD-PATCHES then puts a marked cell after every marked cell before
;;; it: the groups' counts before its own, then its own group's marks.
(define-shader sward-cells-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id)
              (local :uint :built-in :local-invocation-index))
     :shared ((seen :uint 64))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (marks :storage-buffer :binding 2 :element :uint
                        :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (heights :texture-2d :binding 0)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z)))
         (cells (* side side))
         (patch (swizzle window :w))
         (cell (+ (swizzle window :xy)
                  (vec2 (float (mod index side)) (float (/ index side)))))
         (centre (* (+ cell (vec2 0.5 0.5)) patch))
         (radius (+ (* 0.72 patch) 0.6))
         (across (- centre (swizzle camera-position :xz)))
         (height (sample-ground heights centre lattice))
         (clip (* view-proj (vec4 (swizzle centre :x) (+ height 0.3)
                                  (swizzle centre :y) 1.0)))
         (w (swizzle clip :w))
         (visible (and (< index cells)
                       (< (sqrt (dot across across))
                          (+ (swizzle habitat :x) radius))
                       (> w (* -1.0 radius))
                       (< (abs (swizzle clip :x))
                          (+ w (* radius (swizzle interaction :x))))
                       (< (abs (swizzle clip :y))
                          (+ w (* radius (swizzle interaction :y))))))
         (mark (if visible (uint 1) (uint 0))))
    (set-shared-element seen local mark)
    (workgroup-barrier)
    (when (< index cells)
      (set-buffer-element marks index mark))
    (when (= local (uint 0))
      (let* ((count (counted-fold (i (uint 64) total (uint 0))
                      (+ total (shared-element seen i)))))
        (set-buffer-element marks (+ cells (/ index (uint 64))) count)
        (atomic-add arguments (uint 1) count)))))

(define-shader-program sward-cells
  :compute sward-cells-compute)

(define-shader sward-patches-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((grass :uniform-block :binding 1 :members #.*grass*)
                 (marks :storage-buffer :binding 2 :element :uint)
                 (tiles :storage-buffer :binding 3 :element :uint
                        :access :read-write)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z)))
         (cells (* side side)))
    (when (and (< index cells) (> (buffer-element marks index) (uint 0)))
      (let* ((group-index (/ index (uint 64)))
             (group-start (* group-index (uint 64)))
             (before (counted-fold (g group-index total (uint 0))
                       (+ total (buffer-element marks (+ cells g)))))
             (slot (counted-fold (j (- index group-start) total before)
                     (+ total (buffer-element marks (+ group-start j)))))
             (cell (+ (swizzle window :xy)
                      (vec2 (float (mod index side)) (float (/ index side)))))
             (at (* slot (uint 2))))
        (set-buffer-element tiles at (bit-cast :uint (swizzle cell :x)))
        (set-buffer-element tiles (+ at (uint 1))
                            (bit-cast :uint (swizzle cell :y)))))))

(define-shader-program sward-patches
  :compute sward-patches-compute)

(define-shader sward-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (ground-position :vec3 :location 1)
               (ground-normal :vec3 :location 2)
               (sway-axis :vec3 :location 3)
               (tint :vec3 :location 4)
               (field-xz :vec2 :location 5)
               (medium :vec4 :location 6)
               (density-fraction :float :location 7)
               (here :vec4 :location 8)
               (then :vec4 :location 9))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (tiles :storage-buffer :binding 2 :element :uint)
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
  (let* ((at (* instance-index (uint 2)))
         (cell (vec2 (bit-cast :float (buffer-element tiles at))
                     (bit-cast :float (buffer-element tiles
                                                      (+ at (uint 1))))))
         (corner (vec2 (float (mod vertex-index (uint 5)))
                       (float (/ vertex-index (uint 5)))))
         (xz (* (+ cell (/ corner 4.0)) (swizzle window :w)))
         (detail-uv (field-uv xz lattice))
         (uv (+ detail-uv (/ (vec2 0.5 0.5) (swizzle lattice :w))))
         (normal (normalize
                  (unpack-normal
                   (swizzle (sample-level normals linear-repeat uv 0.0) :xy))))
         (height (sample-ground heights xz lattice))
         (grass-here (read-grass-medium
                      xz (sample-level landscape linear-repeat uv 0.0)
                      (sample-level ground linear-repeat uv 0.0)
                      (swizzle normal :y)
                      (/ (- height (swizzle relief :x))
                         (max (swizzle relief :y) 1.0))
                      (swizzle habitat :y)
                      (read-stand closure litter linear-repeat xz
                                  (swizzle stand-field :x)
                                  (swizzle stand-field :yz)
                                  (swizzle (sample-level landscape
                                                         linear-repeat uv 0.0)
                                           :w))
                      (read-heath detail linear-repeat detail-uv)
                  (sample-level plants linear-repeat uv 0.0)
                  (sample-level more-plants linear-repeat uv 0.0)
                  (sample-level scars linear-repeat uv 0.0)
                  (sample-level bedrock linear-repeat uv 0.0)))
         (drift (read-flower-drift xz (grass-medium-moisture grass-here)
                                   (grass-medium-forest-cover grass-here)
                                   (* (grass-medium-leaf-area grass-here)
                                      (- 1.0 (grass-medium-heather
                                              grass-here)))))
         (eye (swizzle camera-position :xyz))
         (ground-point (vec3 (swizzle xz :x) height (swizzle xz :y)))
         (offset (- ground-point eye))
         (distance (sqrt (dot offset offset)))
         (focal (swizzle habitat :w))
         (across (- xz (swizzle eye :xz)))
         (reach (swizzle habitat :x))
         (weight (* (canopy-fraction (blade-pixels focal distance) focal
                                     distance)
                    (- 1.0 (smoothstep (* 0.90 reach) (* 0.995 reach)
                                       (sqrt (dot across across))))))
         (lift (grass-medium-canopy-height grass-here))
         (axis (ensemble-axis xz normal (swizzle camera-position :w)))
         (previous-axis (ensemble-axis xz normal (swizzle relief :z)))
         (current (+ ground-point (vec3 (* (swizzle axis :x) lift 0.24) lift
                                        (* (swizzle axis :z) lift 0.24))))
         (previous (+ ground-point
                      (vec3 (* (swizzle previous-axis :x) lift 0.24) lift
                            (* (swizzle previous-axis :z) lift 0.24))))
         (here-clip (* view-proj (vec4 current 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position current)
    (set-output ground-position ground-point)
    (set-output ground-normal normal)
    (set-output sway-axis axis)
    (set-output tint (mix (grass-medium-blade-tint grass-here)
                          (* (flower-wash (flower-drift-tint drift)) 0.60)
                          (min 0.32 (* 0.32 (flower-drift-presence drift)))))
    (set-output field-xz xz)
    (set-output medium (vec4 (grass-medium-leaf-area grass-here)
                             (grass-medium-clump grass-here)
                             (grass-medium-forest-cover grass-here) lift))
    (set-output density-fraction weight)
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 previous 1.0)))))

;;; The mean projected leaf area along a ray through a clump, its grazing
;;; path capped by the clump's finite width.
(define-shader-function sward-path (axis ray clump)
  (let* ((mu (abs (dot (normalize axis) (normalize ray))))
         (area (mix 0.22 0.68 (sqrt (clamp (- 1.0 (* mu mu)) 0.0 1.0))))
         (limited (/ area (mix 2.55 3.15 (clamp clump 0.0 1.0)))))
    (/ area (sqrt (+ (* mu mu) (* limited limited))))))

(define-shader-function sward-extinction (leaf clump)
  (* 3.65 (clamp leaf 0.0 1.0) (mix 0.88 1.12 (clamp clump 0.0 1.0))))

(define-shader-function mean-transmission (depth)
  (if (< depth 0.001) 1.0 (/ (- 1.0 (exp (* -1.0 depth))) depth)))

;;; The light a symmetric, two-sided leaf-normal distribution returns: four
;;; lobes of one tilt around the axis, weighted by how squarely each faces
;;; the viewer, never a sampled normal.
(define-shader-function sward-radiance (tint axis sun view sun-light
                                        sun-shine sky cast visibility
                                        sun-mean overcast lamp-fill)
  (let* ((base (srgb (* tint (+ 0.58 (* 0.66 0.72)))))
         (up (normalize axis))
         (helper (if (< (abs (swizzle up :y)) 0.92) (vec3 0.0 1.0 0.0)
                     (vec3 1.0 0.0 0.0)))
         (tangent (normalize (cross3 helper up)))
         (bitangent (normalize (cross3 up tangent)))
         (up-view (* 0.872506 (dot up view)))
         (t-view (* 0.488603 (dot tangent view)))
         (b-view (* 0.488603 (dot bitangent view)))
         (view-weight (+ (vec4 0.12 0.12 0.12 0.12)
                         (abs (vec4 (+ up-view t-view) (+ up-view b-view)
                                    (- up-view t-view) (- up-view b-view)))))
         (up-sun (* 0.872506 (dot up sun)))
         (t-sun (* 0.488603 (dot tangent sun)))
         (b-sun (* 0.488603 (dot bitangent sun)))
         (facing (abs (vec4 (+ up-sun t-sun) (+ up-sun b-sun)
                            (- up-sun t-sun) (- up-sun b-sun))))
         (mean-sun (/ (dot view-weight facing)
                      (max (dot view-weight (vec4 1.0 1.0 1.0 1.0)) 0.001)))
         (toward (clamp (dot view sun) 0.0 1.0))
         (reflected (* base sun-light (* mean-sun sun-mean)))
         (transmitted (* (vec3 (sqrt (swizzle base :x)) (sqrt (swizzle base :y))
                               (sqrt (swizzle base :z)))
                         sun-light (vec3 0.92 1.0 0.24)
                         (* 0.14 sun-mean
                            (+ 0.20 (* 0.80 toward toward toward)))))
         (half (normalize (- sun view)))
         (along (dot up half))
         (axial (sqrt (clamp (- 1.0 (* along along)) 0.0 1.0)))
         (sheen (* (expt axial 10.0) (+ 0.12 (* 0.88 toward toward)))))
    (+ (* base (+ sky lamp-fill))
       (* (+ reflected transmitted
             (* sun-shine (* 0.055 sheen sun-mean)))
          visibility))))

;;; One sample of the canopy column: density (denser toward the basal mat,
;;; with an upper-leaf shoulder), its lateral gradient, and its height.
(define-shader-function sward-sample (start view along ground-point normal
                                      column axis lift clump)
  (let* ((point (+ start (* view along)))
         (h (clamp (/ (dot (- point ground-point) normal) column) 0.0 1.0))
         (rest (- (swizzle point :xz) (* (swizzle axis :xz) (* lift h 0.24))))
         (basal (+ 0.62 (* 0.88 (- 1.0 h))))
         (upper (* 0.34 (smoothstep 0.48 0.82 h)))
         (warp (vec2 (* 3.7 h) (* -2.9 h)))
         (fine (value-noise-gradient (+ (* rest 1.35) warp)))
         (broad (value-noise (- (+ (* rest 0.31) (vec2 11.3 7.1))
                                (* warp 0.42))))
         (density (max (* (+ basal upper) (mix 0.72 1.28 (swizzle fine :x))
                          (mix 0.86 1.14 broad) (mix 0.94 1.06 clump))
                       0.02))
         (gradient (* (swizzle fine :yz) (* 1.35 (+ basal upper) 0.56))))
    (vec4 density gradient h)))

;;; What one sample adds before extinction: the canopy's radiance, shaded
;;; by height and by its clump's own facing.
(define-shader-function sward-source (radiance sample axis sun)
  (let* ((density (swizzle sample :x))
         (clump-normal (normalize (- axis (* (vec3 (swizzle sample :y) 0.0
                                                   (swizzle sample :z))
                                             0.38))))
         (reference (+ 0.28 (* 0.72 (clamp (/ (+ (dot axis sun) 0.12) 1.12)
                                           0.0 1.0))))
         (local (+ 0.28 (* 0.72 (clamp (/ (+ (dot clump-normal sun) 0.12)
                                          1.12)
                                       0.0 1.0)))))
    (* radiance (mix 0.46 1.0 (swizzle sample :w))
       (mix 1.08 0.86 (clamp (/ density 2.2) 0.0 1.0))
       (clamp (/ local reference) 0.68 1.32))))

;;; The canopy's mottle shares the terrain's: an octave near pixel scale
;;; across the whole traversal range.
(define-shader-function sward-grain (xz footprint)
  (let* ((fine-visible (- 1.0 (smoothstep 30.0 110.0 footprint)))
         (mid-visible (* (smoothstep 40.0 120.0 footprint)
                         (- 1.0 (smoothstep 400.0 900.0 footprint))))
         (broad-visible (smoothstep 250.0 700.0 footprint)))
    (* (+ 1.0 (* 0.44 (- (value-noise (+ (* xz 0.16) (vec2 31.7 8.3))) 0.5)))
       (+ 1.0 (* 0.36 (- (value-noise (* xz 1.9)) 0.5) fine-visible))
       (+ 1.0 (* 0.40 (- (value-noise (+ (* xz 0.31) (vec2 7.1 43.9))) 0.5)
             mid-visible))
       (+ 1.0 (* 0.32 (- (value-noise (+ (* xz 0.037) (vec2 11.3 71.7))) 0.5)
             broad-visible)))))

(define-shader sward-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (ground-position :vec3 :location 1)
              (ground-normal :vec3 :location 2)
              (sway-axis :vec3 :location 3)
              (tint :vec3 :location 4)
              (field-xz :vec2 :location 5)
              (medium :vec4 :location 6)
              (density-fraction :float :location 7)
              (here :vec4 :location 8)
              (then :vec4 :location 9))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (grass-texture :texture-2d :binding 2)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 13)
                 (horizon-a :texture-2d :binding 14)
                 (horizon-b :texture-2d :binding 15)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((leaf (swizzle medium :x))
         (clump (swizzle medium :y))
         (forest (swizzle medium :z))
         (lift (swizzle medium :w)))
    ;; Reject empty, bare, or blade-owned pixels before road search,
    ;; shadow taps, canopy marching, and detail noise.
    (when (or (< lift 0.006) (< leaf 0.001) (< density-fraction 0.001))
      (discard))
    (let* ((eye (swizzle camera-position :xyz))
           (to-fragment (- world-position eye))
           (distance (sqrt (dot to-fragment to-fragment)))
           (view (/ to-fragment (max distance 0.0001)))
           (axis (normalize sway-axis))
           ;; Nothing grows on a road's tread or its bared batters: the
           ;; canopy's vertices are metres apart, wider than the tread, so
           ;; each fragment asks for itself, as the blades' cull does.
           (road-found (road-nearest road-segments road-index field-xz
                                     (< distance 400.0)))
           (faces (road-faces road-segments road-index field-xz
                              (swizzle ground-position :y) road-found))
           (verge (road-verge road-segments road-index field-xz road-found))
           (open (* (yard-cover field-xz bare bare-size yard yard-size)
                    (- 1.0 (max (swizzle faces :x) (swizzle faces :y)))
                    (- 1.0 (swizzle verge :x))))
           ;; Beer-Lambert coverage of the upper leaves this rung owns.
           (fraction (* (clamp density-fraction 0.0 1.0) open))
           (extinction (sward-extinction leaf clump))
           (depth (* extinction fraction (sward-path axis view clump)))
           (coverage-limit (- 1.0 (exp (* -1.0 depth)))))
      (when (or (< fraction 0.001) (< coverage-limit 0.002))
        (discard))
      (let* ((l (swizzle sun-direction :xyz))
             (fog (relief-haze (distance-fog distance (swizzle fog-color :w))
                               (swizzle world-position :y) (swizzle relief :x)
                               (swizzle relief :y)))
             (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
             (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
             (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
             (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
             (h-lit (horizon-sun-visibility ha hb l (swizzle world-gi :z) 0.0))
             (opp-h (horizon-at ha hb (* -1.0 l)))
             (canopy-info (read-canopy-wall closure linear-repeat gi-uv
                                            gi-sample world-gi))
             (shadow-sample (sun-lit-with-trust shadow-map shadow-compare
                                                world-position 1.86 0.5))
             (taps (swizzle shadow-sample :x))
             (shadow-trust (swizzle shadow-sample :y))
             (canopy-far (mix 1.0 (- 1.0 (* 0.62 (swizzle canopy-info :x)))
                              (* (- 1.0 shadow-trust) (swizzle world-gi :w))))
             (cast (* (mix 1.0 taps (clamp (* 2.5 (- 1.0 fog)) 0.0 1.0))
                      h-lit canopy-far))
             (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
             (sun-light (swizzle sun-diffuse :xyz))
             (bounce-albedo (default-bounce-albedo world-position relief))
             (sky-up (world-sky-indirect (swizzle ambient :xyz) sun-light l
                                         (swizzle sky-sun :xyz) overcast axis
                                         gi-sample (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         bounce-albedo cast 0.0))
             (sky-dn (world-sky-indirect (swizzle ambient :xyz) sun-light l
                                         (swizzle sky-sun :xyz) overcast
                                         (* -1.0 axis) gi-sample
                                         (swizzle canopy-info :y)
                                         (swizzle canopy-info :z)
                                         (swizzle world-gi :z)
                                         (swizzle world-gi :w) h-lit opp-h
                                         bounce-albedo cast 0.0))
             (sky-indirect (* 0.5 (+ sky-up sky-dn)))
             (sun-mean (mix 0.92 1.0 (mean-transmission
                                      (* extinction (sward-path axis l clump)))))
             (radiance (sward-radiance tint axis l view sun-light
                                       (swizzle sun-specular :xyz)
                                       sky-indirect cast cast sun-mean
                                       overcast
                                       (lamp-light lamp lamp-color world-position
                                                   (vec3 0.0 1.0 0.0))))
             ;; March from the envelope toward the ground plane, no further
             ;; than the medium's lateral correlation length.
             (n (normalize ground-normal))
             (column (max (dot (- world-position ground-position) n) 0.02))
             (path (min (/ column (max (* -1.0 (dot view n)) 0.025))
                        (mix 2.2 3.1 (clamp clump 0.0 1.0))))
             (total (* depth (mix 0.82 1.18 (value-noise (+ (* field-xz 0.57)
                                                             (vec2 19.7 3.1))))))
             (s0 (sward-sample world-position view (* path 0.125) ground-position
                               n column axis lift clump))
             (s1 (sward-sample world-position view (* path 0.375) ground-position
                               n column axis lift clump))
             (s2 (sward-sample world-position view (* path 0.625) ground-position
                               n column axis lift clump))
             (s3 (sward-sample world-position view (* path 0.875) ground-position
                               n column axis lift clump))
             (sum (+ (swizzle s0 :x) (swizzle s1 :x) (swizzle s2 :x)
                     (swizzle s3 :x)))
             (c0 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s0 :x)) sum)))))
             (c1 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s1 :x)) sum)))))
             (c2 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s2 :x)) sum)))))
             (c3 (- 1.0 (exp (* -1.0 (/ (* total (swizzle s3 :x)) sum)))))
             (r1 (- 1.0 c0))
             (r2 (* r1 (- 1.0 c1)))
             (r3 (* r2 (- 1.0 c2)))
             (accumulated (+ (* (sward-source radiance s0 axis l) c0)
                             (* (sward-source radiance s1 axis l) (* r1 c1))
                             (* (sward-source radiance s2 axis l) (* r2 c2))
                             (* (sward-source radiance s3 axis l) (* r3 c3))))
             (coverage (- 1.0 (* r3 (- 1.0 c3))))
             ;; The ground texture's own grain, near and far, as detail.
             (uv (* field-xz (swizzle habitat :z)))
             (detail (mix (swizzle (sample grass-texture linear-repeat uv) :rgb)
                          (swizzle (sample grass-texture linear-repeat
                                           (+ (* uv 0.19) (vec2 0.13 0.71)))
                                   :rgb)
                          (smoothstep 40.0 350.0 distance)))
             (texture-gain (clamp (/ (dot detail (vec3 0.299 0.587 0.114)) 0.0902)
                                  0.62 1.55))
             (shaded (* (/ accumulated (max coverage 0.001)) texture-gain
                        (sward-grain field-xz distance))))
        (set-output color (vec4 (hazed shaded world-position eye fog-color
                                       (swizzle sky-sun :xyz) relief)
                                coverage))
        (set-output motion (- (clip-uv then) (clip-uv here)))))))

(define-shader-program sward
  :vertex sward-vertex
  :fragment sward-fragment)

;;; -- boulders ---------------------------------------------------------------
;;;
;;; As boulders.metal: faceted, flat-shaded lumps of rock, each an
;;; icosahedron shaped from its seed -- turned, jittered, and cleaved by a
;;; few planes so broad flat faces break its roundness -- squashed broader
;;; than tall and settled into the ground.  BOULDER-CULL sorts the visible
;;; ones into the coarse (12 corners) and fine (every face split in four)
;;; classes; the shadow view takes them all coarse.  A record is three vec4
;;; rows: centre and radius; ground normal and moisture; the seed's bits.
;;; The icosahedron's corners and its faces' corner triples arrive as small
;;; storage buffers.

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
                 (hzb :storage-buffer :binding 6 :element :float)))
  (let* ((index (swizzle invocation :x)))
    (when (< index (uint (swizzle world :z)))
      (let* ((rock (buffer-element rocks (* index (uint 3))))
             (radius (swizzle rock :w))
             (centre-of (swizzle eye :xyz))
             (centre (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                centre-of))
             (bound (* 1.45 radius))
             (clip (* view (vec4 centre 1.0)))
             (w (swizzle clip :w))
             (inside (and (> w (* -1.0 bound))
                          (< (abs (swizzle clip :x))
                             (+ w (* bound (swizzle cull :x))))
                          (< (abs (swizzle clip :y))
                             (+ w (* bound (swizzle cull :y))))))
             (offset (- centre centre-of))
             (pixels (/ (* radius 0.5 (swizzle cull :y) (swizzle cull :w))
                        (max (sqrt (dot offset offset)) 0.6)))
             (shadow (> (swizzle mode :x) 0.5)))
        (when (and inside
                   (or shadow
                       (and (>= pixels 0.75)
                            (not (hzb-occluded centre (* 1.15 bound)
                                               hzb-view hzb-eye
                                               hzb-cull hzb)))))
          (let* ((class (if (and (not shadow) (> pixels 14.0)) (uint 1)
                            (uint 0)))
                 (slot (atomic-add arguments (+ (* class (uint 5)) (uint 1))
                                   (uint 1)))
                 (at (* (+ (* class (uint (swizzle world :w))) slot)
                        (uint 2))))
            (set-buffer-element candidates at index)
            (set-buffer-element candidates (+ at (uint 1))
                                (bit-cast :uint pixels))))))))

(define-shader-program boulder-cull
  :compute boulder-cull-compute)

(define-shader-struct boulder-shape
  (centre :vec3) (up :vec3) (right :vec3) (forward :vec3) (radius :float)
  (stretch :vec3) (turn-x :vec3) (turn-y :vec3) (turn-z :vec3)
  (cleave-0 :vec4) (cleave-1 :vec4) (cleave-2 :vec4) (cleave-3 :vec4)
  (seed :uint))

(define-shader-function rock-direction (seed lane)
  (let* ((z (- (* 2.0 (tree-hash seed lane)) 1.0))
         (a (* 6.2831853 (tree-hash seed (+ lane (uint 1)))))
         (s (sqrt (max (- 1.0 (* z z)) 0.0))))
    (vec3 (* s (cos a)) z (* s (sin a)))))

(define-shader-function cleave-plane (seed k)
  (let* ((n (rock-direction seed (+ (uint 10) (* (uint 2) k))))
         (flat (normalize (vec3 (swizzle n :x) (* (abs (swizzle n :y)) 0.6)
                                (swizzle n :z)))))
    (vec4 flat (+ 0.50 (* 0.22 (tree-hash seed (+ (uint 20) k)))))))

;;; The body: half-way between plumb and the ground normal, turned about its
;;; own axis, and split along a tilted crown and three flanks.
(define-shader-function shape-boulder (rock ground identity centre)
  (let* ((seed (bit-cast :uint (swizzle identity :x)))
         (up (normalize (+ (vec3 0.0 1.0 0.0) (swizzle ground :xyz))))
         (yaw (* 6.2831853 (tree-hash seed (uint 1))))
         (heading (vec3 (cos yaw) 0.0 (sin yaw)))
         (right (normalize (- heading (* up (dot heading up)))))
         (elongation (+ 0.85 (* 0.40 (tree-hash seed (uint 2)))))
         (axis (rock-direction seed (uint 4)))
         (angle (* 6.2831853 (tree-hash seed (uint 6))))
         (c (cos angle))
         (s (sin angle))
         (k (- 1.0 c))
         (x (swizzle axis :x))
         (y (swizzle axis :y))
         (z (swizzle axis :z))
         (crown (rock-direction seed (uint 8))))
    (make-boulder-shape
     :centre centre :up up :right right :forward (cross3 right up)
     :radius (swizzle rock :w)
     :stretch (vec3 elongation
                    (* 0.7 (+ 0.88 (* 0.24 (tree-hash seed (uint 3)))))
                    (/ 1.0 (sqrt elongation)))
     :turn-x (vec3 (+ (* k x x) c) (+ (* k x y) (* s z)) (- (* k x z) (* s y)))
     :turn-y (vec3 (- (* k x y) (* s z)) (+ (* k y y) c) (+ (* k y z) (* s x)))
     :turn-z (vec3 (+ (* k x z) (* s y)) (- (* k y z) (* s x)) (+ (* k z z) c))
     :cleave-0 (vec4 (normalize (+ (vec3 0.0 1.0 0.0) (* crown 0.45)))
                     (+ 0.55 (* 0.20 (tree-hash seed (uint 19)))))
     :cleave-1 (cleave-plane seed (uint 1))
     :cleave-2 (cleave-plane seed (uint 2))
     :cleave-3 (cleave-plane seed (uint 3))
     :seed seed)))

(define-shader-function cleave-by (p plane)
  (let* ((reach (- (dot p (swizzle plane :xyz)) (swizzle plane :w))))
    (if (> reach 0.0) (- p (* (swizzle plane :xyz) reach)) p)))

(define-shader-function boulder-cleave (b p)
  (cleave-by (cleave-by (cleave-by (cleave-by p (boulder-shape-cleave-0 b))
                                   (boulder-shape-cleave-1 b))
                        (boulder-shape-cleave-2 b))
             (boulder-shape-cleave-3 b)))

;;; A corner of the unit lump; below its girth it reaches deeper than it
;;; stands tall, so its underside stays buried on a slope.
(define-shader-function boulder-corner (b unit i)
  (let* ((turned (+ (* (boulder-shape-turn-x b) (swizzle unit :x))
                    (* (boulder-shape-turn-y b) (swizzle unit :y))
                    (* (boulder-shape-turn-z b) (swizzle unit :z))))
         (p (boulder-cleave b (* turned
                                 (+ 0.80 (* 0.36 (tree-hash
                                                  (boulder-shape-seed b)
                                                  (+ (uint 40) i))))))))
    (if (< (swizzle p :y) 0.0)
        (vec3 (swizzle p :x) (* (swizzle p :y) 1.6) (swizzle p :z))
        p)))

(define-shader-function boulder-world (b p)
  (let* ((local (* p (boulder-shape-stretch b) (boulder-shape-radius b))))
    (+ (boulder-shape-centre b) (* (boulder-shape-right b) (swizzle local :x))
       (* (boulder-shape-up b) (swizzle local :y))
       (* (boulder-shape-forward b) (swizzle local :z)))))

(define-shader-abstraction rock-corner (corners b i)
  `(boulder-corner ,b (swizzle (buffer-element ,corners ,i) :xyz) ,i))

(define-shader boulders-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (albedo :vec3 :location 1 :interpolation :flat)
               (moisture :float :location 2 :interpolation :flat)
               (rise :float :location 3)
               (here :vec4 :location 4)
               (then :vec4 :location 5)
               (crown :vec4 :location 6))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (rocks :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (corners :storage-buffer :binding 5 :element :vec4)
                 (faces :storage-buffer :binding 6 :element :uint)
                 (floor-sheet :texture-2d :binding 7)
                 (linear-repeat :sampler :binding 1)))
  (let* ((at (* (+ (uint (swizzle class :x)) instance-index) (uint 2)))
         (row (* (buffer-element candidates at) (uint 3)))
         (rock (buffer-element rocks row))
         (ground (buffer-element rocks (+ row (uint 1))))
         (b (shape-boulder rock ground (buffer-element rocks (+ row (uint 2)))
                           (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                      (swizzle camera-position :xyz))))
         ;; A coarse vertex is a corner; a fine face has its corners in
         ;; slots 0-2 and its edge midpoints, lifted a little and keyed by
         ;; their edge so neighbouring faces meet, in slots 3-5.
         (fine (> (swizzle class :y) 0.5))
         (face (/ vertex-index (uint 6)))
         (slot (mod vertex-index (uint 6)))
         (first (* face (uint 3)))
         (corner-a (buffer-element faces (+ first (mod slot (uint 3)))))
         (corner-b (buffer-element faces (+ first (mod (+ slot (uint 1))
                                                       (uint 3)))))
         (pa (rock-corner corners b corner-a))
         (pb (rock-corner corners b corner-b))
         (low (min corner-a corner-b))
         (high (max corner-a corner-b))
         (midpoint (* (+ pa pb) 0.5))
         (lift (- (* 0.12 (tree-hash (boulder-shape-seed b)
                                     (+ (uint 60) (* low (uint 12)) high)))
                  0.03))
         (fine-point (if (< slot (uint 3)) pa
                         (boulder-cleave b (+ midpoint
                                              (* (normalize midpoint) lift)))))
         (p (if fine fine-point (rock-corner corners b vertex-index)))
         (stone (boulder-world b p))
         (altitude (/ (- (swizzle rock :y) (swizzle relief :x))
                      (max (swizzle relief :y) 1.0)))
         (snow (only-where (> altitude 0.50) 0.0
                 (settled-powder altitude (swizzle ground :xyz)
                   (sample-level floor-sheet linear-repeat
                                 (/ (swizzle rock :xz) (swizzle world :xy)) 0.0))))
         (radial (normalize (- stone (boulder-shape-centre b))))
         (cap (* snow (smoothstep -0.05 0.64 (swizzle radial :y))
                 (min 0.15 (* 0.20 (swizzle rock :w)))))
         (point (+ stone (* cap (+ (vec3 0.0 0.8 0.0) (* 0.2 radial)))))
         (seed (boulder-shape-seed b))
         (hue (- (tree-hash seed (uint 30)) 0.5))
         (value (+ 0.86 (* 0.24 (tree-hash seed (uint 31)))))
         (here-clip (* view-proj (vec4 point 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position point)
    (set-output albedo (srgb (* (vec3 (+ 0.56 (* 0.07 hue)) 0.54
                                      (- 0.51 (* 0.07 hue)))
                                value)))
    (set-output moisture (swizzle ground :w))
    (set-output crown (vec4 radial snow))
    (set-output rise (+ (* (swizzle p :y) (swizzle (boulder-shape-stretch b) :y))
                        0.4))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 point 1.0)))))

(define-shader boulders-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (albedo :vec3 :location 1 :interpolation :flat)
              (moisture :float :location 2 :interpolation :flat)
              (rise :float :location 3)
              (here :vec4 :location 4)
              (then :vec4 :location 5)
              (crown :vec4 :location 6))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (to-eye (- eye world-position))
         (view (/ to-eye (max (sqrt (dot to-eye to-eye)) 0.001)))
         (light (swizzle sun-direction :xyz))
         ;; One normal per facet, from the surface's own derivatives.
         (facet-normal (normalize (cross3 (derivative-x world-position)
                                          (derivative-y world-position))))
         (n (if (< (dot facet-normal view) 0.0) (* -1.0 facet-normal)
                facet-normal))
         ;; Each facet is its own shade of the stone; lichen crusts the dry
         ;; tops and moss the damp ones, in patches on the upward faces.
         (facet (hash12 (+ (floor (* (swizzle n :xz) 7.0))
                           (vec2 (floor (* (swizzle n :y) 5.0))
                                 (floor (* (swizzle n :y) 5.0))))))
         (patches (value-noise (+ (* (swizzle world-position :xz) 1.7)
                                  (vec2 (* (swizzle world-position :y) 0.9)
                                        (* (swizzle world-position :y) 0.9)))))
         (growth (* (smoothstep 0.55 0.90 (swizzle n :y))
                    (smoothstep 0.45 0.75 (- (+ patches (* 0.35 moisture))
                                             0.10))))
         (crust (mix (srgb (vec3 0.64 0.63 0.52)) (srgb (vec3 0.30 0.38 0.16))
                     (smoothstep 0.30 0.65 moisture)))
         ;; The soil darkens and the light fails where stone meets ground.
         (contact (smoothstep -0.05 0.40 rise))
         (surface (* (mix (* albedo (+ 0.88 (* 0.22 facet))) crust
                          (* 0.55 growth))
                     (mix 0.55 1.0 contact)))
         ;; Snow softens the crown; leave the cleaved sides dark beneath
         ;; an irregular lip, not one flat white triangle per rock face.
         (round (normalize (swizzle crown :xyz)))
         (cap (* (swizzle crown :w) (smoothstep 0.15 0.38
                   (+ (* 0.76 (swizzle round :y)) (* 0.24 (swizzle n :y))
                      (* 0.15 (- patches 0.5))))))
         (surface (mix surface (vec3 0.86 0.91 0.96) cap))
         (n (normalize (mix n (normalize (+ round (vec3 0.0 0.45 0.0))) cap)))
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z) 0.0))
         (opp-h (horizon-at ha hb (* -1.0 light)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         (lit (* (sun-lit shadow-map shadow-compare world-position 0.5 0.5)
                 h-lit))
         (visibility (mix 0.05 1.0 lit))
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
         (shaded (* surface
                    (+ (* sun-light (* (clamp (dot n light) 0.0 1.0)
                                       visibility 0.95))
                       (* indirect (mix 0.55 0.95 contact))
                       (lamp-light lamp lamp-color world-position n)))))
    (set-output color (vec4 (hazed shaded world-position eye fog-color
                                   (swizzle sky-sun :xyz) relief)
                            1.0))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program boulders
  :vertex boulders-vertex
  :fragment boulders-fragment)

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
                 (corners :storage-buffer :binding 5 :element :vec4)))
  (let* ((at (* (+ (uint (swizzle class :x)) instance-index) (uint 2)))
         (row (* (buffer-element candidates at) (uint 3)))
         (rock (buffer-element rocks row))
         (b (shape-boulder rock (buffer-element rocks (+ row (uint 1)))
                           (buffer-element rocks (+ row (uint 2)))
                           (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                      (swizzle focus :xyz)))))
    (set-output clip-position
                (clip (* light-view
                         (vec4 (boulder-world b (rock-corner corners b
                                                             vertex-index))
                               1.0))
                      (vec2 0.0 0.0)))))

(define-shader-program boulders-shadow
  :vertex boulders-shadow-vertex)

;;; -- drizzle ----------------------------------------------------------------
;;;
;;; A fine rain: streaks in a 44-metre box around the camera, each anchored
;;; to the world (so walking through the rain does not drag it along) and
;;; falling at seven metres a second with a little wind.  The camera-side
;;; streaks are kept faint and thin; the rain reads as a whole.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *rain*
    '((rain :vec4))))              ; amount, drops, 0, 0

(define-shader-function drop-position (seed eye time)
  (let* ((reach 22.0)
         (span 18.0)
         (anchor (vec2 (* (tree-hash seed (uint 1)) 2.0 reach)
                       (* (tree-hash seed (uint 2)) 2.0 reach)))
         (wrapped (- (fract (/ (- anchor (swizzle eye :xz)) (* 2.0 reach)))
                     (vec2 0.5 0.5)))
         (fall (fract (+ (/ (* time 7.0) span) (tree-hash seed (uint 3)))))
         (drift (* fall span 0.17)))
    (vec3 (+ (swizzle eye :x) (* (swizzle wrapped :x) 2.0 reach) drift)
          (- (+ (swizzle eye :y) (* 0.45 span)) (* fall span))
          (+ (swizzle eye :z) (* (swizzle wrapped :y) 2.0 reach)
             (* drift 0.4)))))

(define-shader rain-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (shade :vec4 :location 0)
               (here :vec4 :location 1)
               (then :vec4 :location 2))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (weather :uniform-block :binding 1 :members #.*rain*)))
  (let* ((seed (+ (* instance-index (uint 2654435761)) (uint 977)))
         (eye (swizzle camera-position :xyz))
         (time (swizzle camera-position :w))
         (head (drop-position seed eye time))
         (velocity (vec3 1.19 -7.0 0.48))
         (tail (- head (* velocity 0.055)))
         (corner (mod vertex-index (uint 6)))
         (at-tail (or (= corner (uint 1)) (= corner (uint 2))
                      (= corner (uint 4))))
         (side (if (or (= corner (uint 2)) (= corner (uint 3))
                       (= corner (uint 4)))
                   1.0 -1.0))
         (to-eye (- eye head))
         (distance (sqrt (dot to-eye to-eye)))
         (across (normalize (cross3 velocity to-eye)))
         (width (max 0.004 (* distance 0.0011)))
         (point (+ (if at-tail tail head) (* across (* width side))))
         (previous (- point (* velocity (- time (swizzle relief :z)))))
         (here-clip (* view-proj (vec4 point 1.0)))
         (near-fade (smoothstep 0.6 3.0 distance))
         (far-fade (- 1.0 (smoothstep 14.0 22.0 distance)))
         (light (+ (* (swizzle ambient :xyz) 1.4)
                   (* (swizzle sun-diffuse :xyz) 0.25))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output shade (vec4 light (* (swizzle rain :x) 0.22 near-fade far-fade
                                     (if at-tail 0.15 1.0))))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 previous 1.0)))))

(define-shader rain-fragment
    (:stage :fragment
     :inputs ((shade :vec4 :location 0)
              (here :vec4 :location 1)
              (then :vec4 :location 2))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1)))
  (let* ((motion-uv (- (clip-uv then) (clip-uv here))))
    (set-output color shade)
    (set-output motion motion-uv)))

(define-shader-program rain
  :vertex rain-vertex
  :fragment rain-fragment)

;;; -- water ------------------------------------------------------------------
;;;
;;; Sea, lakes, and running rivers are one water sheet (RG32F on the terrain
;;; grid: the surface in the heights' units, and the swell's amplitude),
;;; drawn over the terrain's own chunks with each vertex lifted to the water
;;; instead of the ground, so they share the terrain's levels of detail.
;;; Beside it lies the current (RGBA16F: metres a second along x and z, and
;;; then up), which the rivers carry and still water lacks.  It is the
;;; water's own pace (terrain/watercourse.hh): quick over a sill, slow
;;; through a pool, quicker in the deep middle than along the banks.
;;;
;;; The surface's detail rides the current by flow mapping: two copies of
;;; the ripple field, each dragged downstream for one cycle and snapped back
;;; while the other is at its strongest, so the pattern streams without ever
;;; tearing apart.  How fast the water descends is the head it sheds, which
;;; is what breaks it: rapids roughen the water and churn up foam, which
;;; drifts on below them.  Still water has the wind's ripples, and both lap
;;; at the shore.  The open sea also heaves under waves that move the
;;; surface itself (SEA-OFFSET, from terrain/sea_waves.hh, which the boat
;;; and the wading walker read too), whose crests break white in the
;;; shallows.
;;;
;;; Before the water is drawn the opaque scene's colour and depth are copied
;;; out (SCENE-COPY), so the water can look through itself and into its own
;;; reflection.  The bed is seen through the ripples, bent a little, and
;;; dimmed channel by channel over the distance the view travels under
;;; water, which also scatters its own green.  The reflection marches the
;;; mirrored ray across the copied depth to find the banks, trees, and hills
;;; on screen, and falls back on the sky.  Foam is lit like the ground.  The
;;; water's motion is the current's, so the temporal resolve follows the
;;; streaming pattern.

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

;;; The water level's rise across a sample, x and z, in the heights' units.
(define-shader-abstraction sheet-rise (sheet cell size)
  `(vec2 (- (swizzle (sheet-at ,sheet (+ ,cell (vec2 1.0 0.0)) ,size) :x)
            (swizzle (sheet-at ,sheet (- ,cell (vec2 1.0 0.0)) ,size) :x))
         (- (swizzle (sheet-at ,sheet (+ ,cell (vec2 0.0 1.0)) ,size) :x)
            (swizzle (sheet-at ,sheet (- ,cell (vec2 0.0 1.0)) ,size) :x))))

;;; The sea's waves (terrain/sea_waves.hh, which owns them and hands this
;;; block over each frame, and from which what floats reads the same
;;; surface): a few long-crested Gerstner trains running before the wind.
;;; Each train is its wavenumber along x and z, its amplitude, and its phase
;;; now; and its pace in radians a second, how far it carries the water to
;;; and fro, its wavelength, and its wavenumber.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *sea*
    '((sea-train-0 :vec4) (sea-pace-0 :vec4)
      (sea-train-1 :vec4) (sea-pace-1 :vec4)
      (sea-train-2 :vec4) (sea-pace-2 :vec4)
      (sea-train-3 :vec4) (sea-pace-3 :vec4)
      (sea-train-4 :vec4) (sea-pace-4 :vec4)
      (sea-train-5 :vec4) (sea-pace-5 :vec4)))
  (defparameter *sea-lanes*
    '((sea-train-0 sea-pace-0) (sea-train-1 sea-pace-1)
      (sea-train-2 sea-pace-2) (sea-train-3 sea-pace-3)
      (sea-train-4 sea-pace-4) (sea-train-5 sea-pace-5))))

;;; How much of the full sea's waves a place carries: the sheet's wave lane
;;; (the sea one, a lake a tenth, a river none) squared, dying away over
;;; the last four metres of depth (sea_wave_scale).
(define-shader-function sea-share (lane depth)
  (* lane lane (smoothstep 0.0 4.0 depth)))

;;; One train's displacement of the water resting at XZ, LATER seconds on,
;;; faded out where the mesh's vertices, SPACING metres apart, would alias
;;; it.
(define-shader-function sea-train-offset (xz train pace later spacing)
  (let* ((theta (+ (dot (swizzle train :xy) xz) (swizzle train :w)
                   (* -1.0 (swizzle pace :x) later)))
         (along (/ (swizzle train :xy) (swizzle pace :w)))
         (resolved (smoothstep 4.5 9.0 (/ (swizzle pace :z) spacing)))
         (to-and-fro (* (swizzle pace :y) resolved (cos theta))))
    (vec3 (* to-and-fro (swizzle along :x))
          (* (swizzle train :z) resolved (sin theta))
          (* to-and-fro (swizzle along :y)))))

(define-shader-abstraction sea-offset (xz later spacing)
  `(+ ,@(loop for (train pace) in *sea-lanes*
              collect `(sea-train-offset ,xz ,train ,pace ,later ,spacing))))

;;; One train's part of the surface's shape at XZ, where it rests: its
;;; slope along x and z, the crests' sharpening, and its height, faded to
;;; nothing where a pixel of FOOTPRINT metres no longer resolves it.
(define-shader-function sea-train-shape (xz train pace footprint)
  (let* ((theta (+ (dot (swizzle train :xy) xz) (swizzle train :w)))
         (resolved (- 1.0 (smoothstep 0.25 0.6 (/ footprint
                                                   (swizzle pace :z)))))
         (c (* (cos theta) resolved))
         (s (* (sin theta) resolved)))
    (vec4 (* (swizzle train :z) (swizzle train :x) c)
          (* (swizzle train :z) (swizzle train :y) c)
          (* (swizzle pace :w) (swizzle pace :y) s)
          (* (swizzle train :z) s))))

(define-shader-abstraction sea-shape (xz footprint)
  `(+ ,@(loop for (train pace) in *sea-lanes*
              collect `(sea-train-shape ,xz ,train ,pace ,footprint))))

(define-shader-abstraction sea-height ()
  `(+ ,@(loop for (train pace) in *sea-lanes*
              collect `(swizzle ,train :z))))

;;; How far apart the water's vertices stand DISTANCE metres from the
;;; camera, on a grid of CELL metres: a quarter cell near it, a cell from
;;; some sixty cells out, and from there the step doubling with the
;;; distance as the terrain's levels of detail do (game/terrain.cc).
(define-shader-function sea-spacing (distance cell)
  (let* ((cells (/ distance cell)))
    (* cell (max (+ 0.25 (* 0.75 (smoothstep 40.0 64.0 cells)))
                 (/ cells 192.0)))))

;;; On coarse LODs (stride > 1) a dry vertex may lie several cells inland past
;;; the 1-cell signed shoreline ring, where WATER-LEVELS stores ground height.
;;; Clamping such a dry vertex down to the lowest wet neighbor on the same
;;; coarse step keeps shore triangles flat at water level instead of lifting
;;; them up adjacent cliffs and hillsides.
(define-shader-abstraction coarse-shore-level (heights sheet grid extent
                                               stride fallback)
  `(let* ((csl-best ,fallback)
          (csl-n0 (+ ,grid (vec2 (- 0.0 ,stride) 0.0)))
          (csl-w0 (swizzle (sheet-at ,sheet csl-n0 ,extent) :x))
          (csl-h0 (height-at ,heights csl-n0 ,extent))
          (csl-best (if (> csl-w0 csl-h0) (min csl-best csl-w0) csl-best))
          (csl-n1 (+ ,grid (vec2 ,stride 0.0)))
          (csl-w1 (swizzle (sheet-at ,sheet csl-n1 ,extent) :x))
          (csl-h1 (height-at ,heights csl-n1 ,extent))
          (csl-best (if (> csl-w1 csl-h1) (min csl-best csl-w1) csl-best))
          (csl-n2 (+ ,grid (vec2 0.0 (- 0.0 ,stride))))
          (csl-w2 (swizzle (sheet-at ,sheet csl-n2 ,extent) :x))
          (csl-h2 (height-at ,heights csl-n2 ,extent))
          (csl-best (if (> csl-w2 csl-h2) (min csl-best csl-w2) csl-best))
          (csl-n3 (+ ,grid (vec2 0.0 ,stride)))
          (csl-w3 (swizzle (sheet-at ,sheet csl-n3 ,extent) :x))
          (csl-h3 (height-at ,heights csl-n3 ,extent))
          (csl-best (if (> csl-w3 csl-h3) (min csl-best csl-w3) csl-best))
          (csl-n4 (+ ,grid (vec2 (- 0.0 ,stride) (- 0.0 ,stride))))
          (csl-w4 (swizzle (sheet-at ,sheet csl-n4 ,extent) :x))
          (csl-h4 (height-at ,heights csl-n4 ,extent))
          (csl-best (if (> csl-w4 csl-h4) (min csl-best csl-w4) csl-best))
          (csl-n5 (+ ,grid (vec2 ,stride (- 0.0 ,stride))))
          (csl-w5 (swizzle (sheet-at ,sheet csl-n5 ,extent) :x))
          (csl-h5 (height-at ,heights csl-n5 ,extent))
          (csl-best (if (> csl-w5 csl-h5) (min csl-best csl-w5) csl-best))
          (csl-n6 (+ ,grid (vec2 (- 0.0 ,stride) ,stride)))
          (csl-w6 (swizzle (sheet-at ,sheet csl-n6 ,extent) :x))
          (csl-h6 (height-at ,heights csl-n6 ,extent))
          (csl-best (if (> csl-w6 csl-h6) (min csl-best csl-w6) csl-best))
          (csl-n7 (+ ,grid (vec2 ,stride ,stride)))
          (csl-w7 (swizzle (sheet-at ,sheet csl-n7 ,extent) :x))
          (csl-h7 (height-at ,heights csl-n7 ,extent)))
     (if (> csl-w7 csl-h7) (min csl-best csl-w7) csl-best)))

(define-shader water-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world :vec3 :location 0)
               (still-y :float :location 1)
               (swell :float :location 2)
               (here :vec4 :location 3)
               (rest :vec2 :location 4)
               (waves :float :location 5)
               (lag :vec3 :location 6))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (chunk :uniform-block :binding 2 :members #.*chunk*)
                 (sea :uniform-block :binding 3 :members #.*sea*)
                 (patches :storage-buffer :binding 4 :element :vec4)
                 (heights :texture-2d :binding 0)
                 (water-levels :texture-2d :binding 11)))
  (let* ((row-length (uint (swizzle placement :w)))
         (stride (swizzle placement :z))
         (patch (buffer-element patches instance-index))
         (grid (+ (swizzle patch :xy)
                  (* (vec2 (float (mod vertex-index row-length))
                           (float (/ vertex-index row-length)))
                     stride)))
         (extent (swizzle size :xy))
         (ground (height-between heights grid extent))
         (sheet (sheet-between water-levels grid extent))
         (raw-water (swizzle sheet :x))
         (water (only-where (and (<= raw-water ground) (> stride 1.0))
                    raw-water
                  (coarse-shore-level heights water-levels grid extent
                                      stride raw-water)))
         (xz (+ (* grid (vec2 (swizzle scale :x) (swizzle scale :z)))
                (swizzle patch :zw)))
         (still (vec3 (swizzle xz :x) (* water (swizzle scale :y))
                      (swizzle xz :y)))
         (deep (* (- water ground) (swizzle scale :y)))
         ;; The waves carry the water resting here up and down and to and
         ;; fro, as far as the vertices can follow them; where the camera
         ;; was a frame ago the same water stood displaced by the waves of
         ;; then.
         (share (sea-share (swizzle sheet :y) deep))
         (from-camera (- xz (swizzle camera-position :xz)))
         (spacing (sea-spacing (sqrt (dot from-camera from-camera))
                               (swizzle scale :x)))
         (interval (clamp (- (swizzle camera-position :w) (swizzle relief :z))
                          0.0 0.1))
         (moved (only-where (> share 0.0) (vec3 0.0 0.0 0.0)
                  (* (sea-offset xz 0.0 spacing) share)))
         (moved-then (only-where (> share 0.0) (vec3 0.0 0.0 0.0)
                       (* (sea-offset xz (- 0.0 interval) spacing) share)))
         (level (+ still moved))
         ;; Dry ground carries the sheet at its own height.  Sunk below it,
         ;; there the sheet fails the depth test before any shading, rather
         ;; than tying with the terrain and discarding after; the sinking
         ;; grows with distance, where the terrain's levels of detail part
         ;; from the sheet's.
         (dry (<= water ground))
         (to-eye (- (swizzle camera-position :xyz) level))
         (sink (if dry (+ 0.05 (* 0.003 (sqrt (dot to-eye to-eye)))) 0.0))
         (position (- level (vec3 0.0 sink 0.0)))
         (current (* view-proj (vec4 position 1.0))))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output world level)
    (set-output still-y (swizzle still :y))
    (set-output swell (swizzle sheet :y))
    (set-output here current)
    (set-output rest xz)
    (set-output waves share)
    (set-output lag (- moved-then moved))))

;;; Value noise and its gradient over an integer hash, which stays exact
;;; kilometres from the origin, where a sine hash grows coarse.
(define-shader-function wave-noise (p lane)
  (let* ((i (floor p))
         (f (fract p))
         (u (* f f f (+ (* f (- (* f 6.0) (vec2 15.0 15.0)))
                        (vec2 10.0 10.0))))
         (du (* f f (+ (* f (- f (vec2 2.0 2.0))) (vec2 1.0 1.0)) 30.0))
         (a (plant-hash (cell-identity i) lane))
         (b (plant-hash (cell-identity (+ i (vec2 1.0 0.0))) lane))
         (c (plant-hash (cell-identity (+ i (vec2 0.0 1.0))) lane))
         (d (plant-hash (cell-identity (+ i (vec2 1.0 1.0))) lane))
         (k1 (- b a))
         (k2 (- c a))
         (k3 (+ (- a b c) d)))
    (vec3 (+ a (* k1 (swizzle u :x)) (* k2 (swizzle u :y))
             (* k3 (swizzle u :x) (swizzle u :y)))
          (* (swizzle du :x) (+ k1 (* k3 (swizzle u :y))))
          (* (swizzle du :y) (+ k2 (* k3 (swizzle u :x)))))))

;;; One octave of ripples: the slope of noise at FREQUENCY cycles a metre,
;;; its lattice turned by the angle whose cosine and sine are C and S so
;;; the octaves never line up.  Its height falls as its frequency rises, so
;;; every octave is equally steep.  XY is the resolved slope; Z keeps the
;;; slope variance retired by filtering, rather than making distant water
;;; optically flat.  Quintic value noise over independent uniform corners
;;; has E[|gradient|^2] = 1810/4851; scaling a slope by R keeps R^2 of it.
(define-shader-function ripple-octave (xz frequency c s lane footprint)
  (let* ((turned (vec2 (- (* c (swizzle xz :x)) (* s (swizzle xz :y)))
                       (+ (* s (swizzle xz :x)) (* c (swizzle xz :y)))))
         (g (swizzle (wave-noise (* turned frequency) lane) :yz))
         (resolved (- 1.0 (smoothstep 0.25 0.6 (* frequency footprint)))))
    (vec3 (* (+ (* c (swizzle g :x)) (* s (swizzle g :y))) resolved)
          (* (- (* c (swizzle g :y)) (* s (swizzle g :x))) resolved)
          (* 0.373119 (+ (* c c) (* s s))
             (- 1.0 (* resolved resolved))))))

;;; Independent slopes add; their variances take the square of the weight.
;;; The flow phases' contrast correction therefore keeps the same variance
;;; budget as one phase, even halfway through their crossfade.
(define-shader-function ripple-weight (ripple weight)
  (* ripple (vec3 weight weight (* weight weight))))

;;; A running surface: slow boils a few metres across under a finer chop
;;; that CHOP, the rapids, sharpens.
(define-shader-function river-ripples (xz chop footprint)
  (+ (ripple-weight
       (ripple-octave xz 0.32 0.80 0.60 (uint 11) footprint) 0.55)
     (ripple-weight
       (ripple-octave xz 0.85 0.28 0.96 (uint 12) footprint)
       (+ 0.40 (* 0.25 chop)))
     (ripple-weight
       (ripple-octave xz 2.10 -0.70 0.71 (uint 13) footprint)
       (+ 0.28 (* 0.45 chop)))
     (ripple-weight
       (ripple-octave xz 4.90 0.96 -0.28 (uint 14) footprint)
       (+ 0.16 (* 0.50 chop)))))

;;; The broken white of the foam: noise, 0 to 1, whose middle contours are
;;; the lace that foam first gathers along (X).  The broad noise also makes
;;; a low billow: Y its height, ZW its analytic gradient, filtered to flat
;;; before it becomes subpixel.  Coverage has its own mean-coverage fade.
(define-shader-function foam-pattern (xz footprint)
  (let* ((broad (wave-noise (* xz 1.5) (uint 21)))
         (fine (wave-noise (* xz 3.8) (uint 22)))
         (froth (wave-noise (* xz 7.8) (uint 23)))
         (resolved (- 1.0 (smoothstep 0.25 0.6 (* 1.3 footprint)))))
    (vec4 (+ (* 0.48 (swizzle broad :x))
             (* 0.32 (swizzle fine :x))
             (* 0.20 (swizzle froth :x)))
          (+ 0.5 (* resolved (- (swizzle broad :x) 0.5)))
          (* (swizzle broad :yz) (* 1.3 resolved)))))

;;; How much of a place foam covers, from how much the water there sheds
;;; (SOURCE) and the foam's noise: organic aerated froth along middle contours
;;; first, then blotches over its higher half that join into white water
;;; still holed and streaked with dark.  AGE is this flow copy's phase, not
;;; stored history: its holes open as it ages, and it resets at zero weight.
(define-shader-function foam-cover (source pattern age)
  (let* ((amount (* source (- 1.0 (* 0.3 age))))
         (lace (- 1.0 (abs (- (* 2.0 pattern) 1.0))))
         (laced (smoothstep (- 0.96 (* 0.42 amount)) (- 1.12 (* 0.40 amount))
                            lace))
         (threshold (- 0.80 (* 0.40 amount)))
         (blotched (* (smoothstep threshold (+ threshold 0.16) pattern)
                      (smoothstep 0.32 0.58 amount))))
    (* (max laced blotched) (mix 0.55 0.95 amount))))

;;; White water drawn out along the current, at a heading of ANGLE radians.
;;; Turning the world's coordinates by an angle that varies from place to
;;; place would shear the pattern apart kilometres from the origin, so it is
;;; laid down at eight fixed headings around the half turn and the two
;;; either side of the current's blended.
(define-shader-function streak-at (xz bin)
  (let* ((angle (* bin 0.3926991))
         (c (cos angle))
         (s (sin angle))
         (along (+ (* c (swizzle xz :x)) (* s (swizzle xz :y))))
         (across (- (* c (swizzle xz :y)) (* s (swizzle xz :x))))
         (lane (+ (uint 51) (mod (uint bin) (uint 8)))))
    (+ (* 0.5 (swizzle (wave-noise (vec2 (* along 0.22) (* across 2.2)) lane)
                       :x))
       (* 0.3 (swizzle (wave-noise (vec2 (* along 0.6) (* across 5.5))
                                   (+ lane (uint 8)))
                       :x))
       (* 0.2 (swizzle (wave-noise (vec2 (* along 1.7) (* across 13.0))
                                   (+ lane (uint 16)))
                       :x)))))

;;; The heading of a direction in the plane, in radians: a polynomial
;;; arctangent, good to a few thousandths of a radian.
(define-shader-function heading-of (d)
  (let* ((ax (abs (swizzle d :x)))
         (ay (abs (swizzle d :y)))
         (a (/ (min ax ay) (max (max ax ay) 1e-6)))
         (q (* a a))
         (r (+ a (* a q (+ -0.327622764
                           (* q (+ 0.15931422 (* q -0.0464964749)))))))
         (octant (if (> ay ax) (- 1.5707963 r) r))
         (half (if (< (swizzle d :x) 0.0) (- 3.1415927 octant) octant)))
    (if (< (swizzle d :y) 0.0) (- 0.0 half) half)))

(define-shader-function streaks (xz angle)
  (let* ((bins (/ (- angle (* 3.1415927 (floor (/ angle 3.1415927))))
                 0.3926991))
         (first (floor bins)))
    (mix (streak-at xz first) (streak-at xz (+ first 1.0))
         (- bins first))))

;;; How broken the water is that descends DESCENT metres a second: a riffle
;;; from six centimetres, a cascade at half a metre.
(define-shader-function rapid (descent)
  (smoothstep 0.06 0.5 descent))

;;; How hard it churns: its rapids, and the plunge below a fall.
(define-shader-function churn (descent)
  (+ (* 0.85 (rapid descent)) (smoothstep 0.9 2.6 descent)))

;;; The same attenuation looking into the water or out from within it:
;;; red goes first, leaving peaty green; silt and aeration shorten the view.
(define-shader-function water-extinction (running rapids)
  (* (vec3 0.42 0.17 0.24) (+ (mix 1.0 1.7 running) (* 3.0 rapids))))

(define-shader water-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (still-y :float :location 1)
              (swell :float :location 2)
              (here :vec4 :location 3)
              (rest :vec2 :location 4)
              (waves :float :location 5)
              (lag :vec3 :location 6)
              (front :bool :built-in :front-facing)
              (fragment :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (sea :uniform-block :binding 3 :members #.*sea*)
                 (heights :texture-2d :binding 0)
                 (horizon-a :texture-2d :binding 5)
                 (horizon-b :texture-2d :binding 6)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (water-levels :texture-2d :binding 11)
                 (flow :texture-2d :binding 12)
                 (beneath :texture-2d :binding 13)
                 (beneath-depth :texture-2d :binding 14)
                 (shore-surf :texture-2d :binding 15)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (nearest-clamp :sampler :binding 2)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (time (swizzle camera-position :w))
         (xz (swizzle world :xz))
         (to-eye (- eye world))
         (distance (sqrt (dot to-eye to-eye)))
         (view (/ to-eye (max distance 0.001)))
         (light (swizzle sun-direction :xyz))
         ;; How many metres of water one pixel spans here, longer when the
         ;; view grazes the surface.
         (pixel (/ (* 2.0 (sqrt (dot (swizzle view-up :xyz)
                                     (swizzle view-up :xyz))))
                   (swizzle temporal :y)))
         (footprint (/ (* distance pixel)
                       (sqrt (max (abs (swizzle view :y)) 0.02))))
         ;; True water depth and sheet height at full terrain resolution, so
         ;; coarse-LOD shore triangles never paint ghost water or lapping
         ;; foam over dry hillsides or above a lower body of water.
         (cell (vec2 (swizzle scale :x) (swizzle scale :z)))
         (extent (swizzle size :xy))
         (rest-grid (/ rest cell))
         (true-ground (height-between heights rest-grid extent))
         (true-sheet (sheet-between water-levels rest-grid extent))
         (true-water-y (* (swizzle true-sheet :x) (swizzle scale :y)))
         (depth (- true-water-y (* true-ground (swizzle scale :y))))
         (above-sheet (- still-y true-water-y))
         ;; The current, and where it came from a few metres upstream.
         (uv (/ (+ (/ xz cell) (vec2 0.5 0.5)) extent))
         (moving (swizzle (sample-level flow linear-repeat uv 0.0) :xyz))
         (stream (swizzle moving :xy))
         (speed (sqrt (dot stream stream)))
         (descent (max (- 0.0 (swizzle moving :z)) 0.0))
         (downstream (/ stream (max speed 0.001)))
         (upstream-near (- 0.0 (swizzle (sample-level flow linear-repeat
                                                      (- uv
                                                         (/ (* downstream 5.0)
                                                            (* cell extent)))
                                                      0.0)
                                        :z)))
         (upstream-far (- 0.0 (swizzle (sample-level flow linear-repeat
                                                     (- uv
                                                        (/ (* downstream 13.0)
                                                           (* cell extent)))
                                                     0.0)
                                       :z)))
         ;; Water with any current to speak of is the river's: its ripples
         ;; are the current's, not the wind's, which would send them one
         ;; way across every pool whichever way the river ran.
         (running (smoothstep 0.02 0.12 speed))
         (lively (smoothstep 0.15 0.9 speed))
         ;; Still alpine lakes above the freezing altitude lock into solid
         ;; glacial lake ice (blankis) with pressure cracks and wind-blown
         ;; snow patches.
         (water-rise (/ (- (swizzle world :y) (swizzle relief :x))
                        (max 1.0 (swizzle relief :y))))
         (frozen (* (smoothstep 0.58 0.70 water-rise) (- 1.0 running)))
         ;; The pace the eye is shown.  A pool creeps at centimetres a
         ;; second, which the ripples' short cycle would show as nothing at
         ;; all, so the pattern never drifts slower than a stroll; faster
         ;; water moves at its own pace.  The current already runs as the
         ;; root of the depth at each sample; between samples the last of
         ;; the shallows lags a little.
         (current (* downstream (max speed 0.3)
                     (mix 0.6 1.0 (smoothstep 0.02 0.25 depth))))
         (rapids (rapid descent))
         ;; Flow mapping.  Each copy's cycle starts at a place's own time,
         ;; so no two reaches pulse together, and jumps to fresh noise when
         ;; it snaps back unseen.
         (cycle 1.15)
         (stagger (swizzle (wave-noise (* xz 0.06) (uint 31)) :x))
         (age (+ (/ time cycle) stagger))
         (phase-a (fract age))
         (phase-b (fract (+ age 0.5)))
         (weight-a (- 1.0 (abs (- (* 2.0 phase-a) 1.0))))
         (weight-b (- 1.0 weight-a))
         (contrast (/ 1.0 (sqrt (+ (* weight-a weight-a)
                                   (* weight-b weight-b)))))
         (drift (* current cycle))
         (at-a (+ (- xz (* drift (- phase-a 0.5)))
                  (* (vec2 7.31 3.17) (floor age))))
         (at-b (+ (- xz (* drift (- phase-b 0.5)))
                  (* (vec2 4.13 8.29) (floor (+ age 0.5)))))
         (flowing (only-where (> running 0.0) (vec3 0.0 0.0 0.0)
                    (ripple-weight
                      (+ (ripple-weight (river-ripples at-a rapids footprint)
                                         weight-a)
                         (ripple-weight (river-ripples at-b rapids footprint)
                                         weight-b))
                      contrast)))
         ;; Still water: the wind's ripples, two trains crossing.
         (wind (vec2 0.43 0.21))
         ;; Gusts roughen the water in drifting patches, between slicks.
         (gusts (mix 0.12 1.6
                     (smoothstep 0.3 0.75
                                 (swizzle (wave-noise (- (* xz 0.011)
                                                         (* wind
                                                            (* 0.004 time)))
                                                      (uint 45))
                                          :x))))
         (still
           (only-where (< running 1.0) (vec3 0.0 0.0 0.0)
             (+ (ripple-octave (- xz (* wind time)) 1.10 0.80 0.60
                               (uint 41) footprint)
                (ripple-weight
                  (ripple-octave (+ xz (* (vec2 0.17 -0.36) time))
                                 2.70 -0.40 0.92 (uint 42) footprint) 0.7)
                (ripple-weight
                  (ripple-octave (- xz (* wind (* 1.6 time))) 6.0
                                 0.20 0.98 (uint 43) footprint) 0.4))))
         ;; The sea's waves under them: their slope where the water at this
         ;; fragment rests, steepened toward the sharpened crests, and how
         ;; near a crest it lies, -1 in a trough to 1 on one.
         (shape (only-where (> swell 0.0) (vec4 0.0 0.0 0.0 0.0)
                  (sea-shape rest footprint)))
         (crest (/ (swizzle shape :w) (sea-height)))
         (heave (/ (* (swizzle shape :xy) waves)
                   (max (- 1.0 (* (swizzle shape :z) waves)) 0.3)))
         ;; Down a cascade the sheet itself slopes: central differences at
         ;; the cell's corners, bilinear between them so the slope turns
         ;; smoothly from cell to cell.
         (grid (/ xz cell))
         (tilt
           (only-where (> descent 0.15) (vec2 0.0 0.0)
             (let* ((corner (floor grid))
                    (within (fract grid))
                    (rise (mix (mix (sheet-rise water-levels corner extent)
                                    (sheet-rise water-levels
                                                (+ corner (vec2 1.0 0.0))
                                                extent)
                                    (swizzle within :x))
                               (mix (sheet-rise water-levels
                                                (+ corner (vec2 0.0 1.0))
                                                extent)
                                    (sheet-rise water-levels
                                                (+ corner (vec2 1.0 1.0))
                                                extent)
                                    (swizzle within :x))
                               (swizzle within :y)))
                    (gradient (/ (* rise (swizzle scale :y)) (* 2.0 cell)))
                    (steepness (sqrt (dot gradient gradient))))
               (* gradient (/ (min steepness 1.5)
                              (max steepness 0.0001))))))
         ;; A slow reach is nearly glass; a quick one is lively before it
         ;; ever breaks.
         (wind-strength (+ (* 0.03 gusts) (* 0.10 swell)))
         (flow-strength (+ (mix 0.05 0.15 lively) (* 0.30 rapids)))
         (ripples (+ (ripple-weight still (* wind-strength (- 1.0 running)))
                     (ripple-weight flowing (* flow-strength running))))
         ;; Long fronts follow the depth-timed coast, not one wind bearing
         ;; through every bay. This is a small normal ripple and a foam
         ;; source, never a second displacement/buoyancy model.
         (coast (shore-field xz))
         (coast-mask (sqrt (dot (swizzle coast :zw) (swizzle coast :zw))))
         (coast-gate (* coast-mask (smoothstep 0.8 0.97 swell)
                        (- 1.0 running)))
         (coast-wave (shore-cycle (swizzle coast :x) time))
         (coast-slope (* (swizzle coast :zw)
                         (* 0.065 (smoothstep 0.8 0.97 swell)
                            (- 1.0 running)
                            (- 1.0 (smoothstep 1.5 8.0 depth))
                            (sin (* 1.208305 (+ time (swizzle coast :x)))))))
         (slope (* (+ (swizzle ripples :xy) coast-slope) (- 1.0 frozen)))
         (n (normalize (vec3 (* -1.0 (+ (swizzle slope :x) (swizzle tilt :x)
                                        (swizzle heave :x)))
                             1.0
                             (* -1.0 (+ (swizzle slope :y)
                                        (swizzle tilt :y)
                                        (swizzle heave :y))))))
         ;; A locally linear normal has this variance over a square pixel.
         ;; Take derivatives here, after the conditional ripple/tilt work
         ;; has rejoined, never inside a divergent flow or reflection loop.
         (normal-dx (derivative-x n))
         (normal-dy (derivative-y n))
         (normal-variance (* 0.0833333 (+ (dot normal-dx normal-dx)
                                         (dot normal-dy normal-dy))))
         ;; Convert isotropic XZ slope variance to angular normal variance;
         ;; a tilted cascade turns less for the same added ripple slope.
         (up2 (* (swizzle n :y) (swizzle n :y)))
         (ripple-variance (* (swizzle ripples :z) 0.5 up2 (+ 1.0 up2)))
         ;; The sun's shadow and mountain horizons fall across water alike.
         (gi-uv (* xz (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z) 0.0))
         (canopy-here (* (sample-level closure linear-repeat gi-uv 0.0)
                         (swizzle world-gi :w)))
         (closure-here (swizzle canopy-here :z))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (sky-open (world-sky-open gi-sample closure-here
                                   (swizzle world-gi :z)
                                   (swizzle world-gi :w) overcast 0.0))
         (lit (* (sun-lit-once shadow-map shadow-compare world 1.0) h-lit))
         (visibility (mix 0.08 1.0 lit))
         (sun-light (* (swizzle sun-diffuse :xyz) visibility))
         (sky-light (* (swizzle ambient :xyz) (mix 0.35 1.0 sky-open)))
         ;; Ripples too fine to resolve still roughen the water: at a
         ;; grazing angle their facets turn toward the eye, so gusts darken
         ;; a distant lake between its bright slicks.
         (roughness (mix wind-strength flow-strength running))
         (unresolved (* (smoothstep 0.1 0.9 footprint)
                        (clamp (* roughness 7.0) 0.0 1.0)))
         ;; This fragment's place on the copied scene, and its depth there
         ;; (reversed: the nearer, the larger).
         (screen (/ (swizzle fragment :xy) (swizzle temporal :xy)))
         (surface-z (/ (swizzle here :z) (swizzle here :w)))
         (facing (mix (max (dot n view) 0.0)
                      (max (dot n view) 0.28) unresolved))
         (fresnel (+ 0.02 (* 0.98 (expt (max (- 1.0 facing) 0.0) 5.0))))
         (reflected (- (* 2.0 (if front facing (dot n view)) n) view))
         ;; Under the sheet the reflected ray goes back into the water.
         ;; Reuse the guarded scene march for nearby submerged banks; the
         ;; skyward clamp belongs only to the surface seen from above.
         (mirrored (normalize
                     (if front
                         (vec3 (swizzle reflected :x)
                               (max (swizzle reflected :y) 0.002)
                               (swizzle reflected :z))
                         reflected)))
         ;; Off screen, the sky above the terrain horizon, and surrounding
         ;; mountains, shore tree lines, or stream banks below it.
         (sky (water-sky mirrored (swizzle sky-sun :xyz)
                         (swizzle fog-color :xyz)
                         (swizzle sun-direction :w) (swizzle relief :w)))
         (ref-horizon (* (horizon-at ha hb mirrored) (swizzle world-gi :z)))
         (ref-xz (vec2 (swizzle mirrored :x) (swizzle mirrored :z)))
         (ref-hl (max (sqrt (dot ref-xz ref-xz)) 0.0001))
         (ref-dir (/ ref-xz ref-hl))
         (tc-near (* (sample-level closure linear-repeat
                                   (+ gi-uv (* ref-dir 28.0
                                               (swizzle world-gi :xy)))
                                   0.0)
                     (swizzle world-gi :w)))
         (tc-far (* (sample-level closure linear-repeat
                                  (+ gi-uv (* ref-dir 85.0
                                              (swizzle world-gi :xy)))
                                  0.0)
                    (swizzle world-gi :w)))
         (th-near (* (swizzle tc-near :y) 48.0))
         (th-far (* (swizzle tc-far :y) 48.0))
         (ts-near (* (/ th-near (sqrt (+ (* th-near th-near) 784.0)))
                     (swizzle tc-near :z)))
         (ts-far (* (/ th-far (sqrt (+ (* th-far th-far) 7225.0)))
                    (swizzle tc-far :z)))
         (tree-sin (max ts-near ts-far))
         (tree-warmth (if (>= ts-near ts-far) (swizzle tc-near :w)
                          (swizzle tc-far :w)))
         (tree-horizon (min (+ ref-horizon tree-sin) 0.98))
         (hill-hit (* (- 1.0 (smoothstep (- ref-horizon 0.03)
                                         (+ ref-horizon 0.04)
                                         (swizzle mirrored :y)))
                      (smoothstep 0.015 0.06 ref-horizon)))
         (tree-hit (* (- 1.0 (smoothstep (- tree-horizon 0.04)
                                         (+ tree-horizon 0.05)
                                         (swizzle mirrored :y)))
                      (smoothstep 0.04 0.18 tree-sin)))
         (hill-facing (clamp (+ 0.35 (* -0.65 (dot ref-dir
                                                   (vec2 (swizzle light :x)
                                                         (swizzle light :z)))))
                             0.0 1.0))
         (hill-albedo (mix (srgb (vec3 0.14 0.19 0.11))
                           (srgb (vec3 0.26 0.29 0.22))
                           (smoothstep 0.08 0.35 ref-horizon)))
         (tree-albedo (mix (srgb (vec3 0.09 0.16 0.07))
                           (srgb (vec3 0.42 0.27 0.08))
                           tree-warmth))
         (hill-radiance (* hill-albedo
                           (+ sky-light
                              (* (swizzle sun-diffuse :xyz) hill-facing
                                 (max (swizzle light :y) 0.0) 0.55))))
         (tree-radiance (* tree-albedo
                           (+ sky-light
                              (* (swizzle sun-diffuse :xyz) hill-facing
                                 (smoothstep -0.02 0.25 (swizzle light :y))
                                 0.65))))
         (bank (* (srgb (vec3 0.13 0.17 0.09))
                  (+ sky-light (* sun-light
                                  (* 0.6 (max (swizzle light :y) 0.0))))))
         (banked (max (* (- 1.0 (smoothstep 0.0 (mix 0.06 0.25 running)
                                            (swizzle mirrored :y)))
                         (mix 0.22 0.60 running))
                      (* 0.70 closure-here
                         (- 1.0 (smoothstep 0.0 0.45 (swizzle mirrored :y))))))
         (beyond (mix (mix (mix sky hill-radiance hill-hit)
                           tree-radiance tree-hit)
                      bank banked))
         ;; On screen: march the mirrored ray out in strides that double,
         ;; from a stride as fine as the water's distance allows out past
         ;; three kilometres, until it passes behind the scene,
         ;; then halve the last stride down onto the surface it met.
         ;; Looking steeply down the water reflects too little to be worth
         ;; the march.
         (worth (smoothstep 0.035 0.06 fresnel))
         (dither (plant-hash (cell-identity (swizzle fragment :xy)) (uint 71)))
         (scene-uv-scale (swizzle scene-extent :xy))
         (scene-uv-max (- (vec2 1.0 1.0) (/ (vec2 0.5 0.5) (swizzle temporal :xy))))
         (march
           (counted-fold (i (if (> worth 0.0) (uint 14) (uint 0))
                          state (vec3 0.0 0.0 0.0)
                          :until (> (swizzle state :z) 0.5))
             (let* ((reach (* (max 0.4 (* 0.012 distance))
                              (expt 2.0 (+ (float i) dither))))
                    (c (* view-proj (vec4 (+ world (* mirrored reach)) 1.0)))
                    (w (max (swizzle c :w) 0.0001))
                    (at (scene-uv c (swizzle temporal :zw)))
                    (off (or (<= (swizzle c :w) 0.0)
                             (> (max (abs (- (swizzle at :x) 0.5))
                                     (abs (- (swizzle at :y) 0.5)))
                                0.5)))
                    (ray-z (/ (swizzle c :z) w))
                    (scene-z (swizzle (sample-level beneath-depth nearest-clamp
                                                    (* (clamp at (vec2 0.0 0.0)
                                                              scene-uv-max)
                                                       scene-uv-scale)
                                                    0.0)
                                      :x))
                    (gap (* w (- 1.0 (/ ray-z (max scene-z 1e-7)))))
                    (hit (and (> scene-z ray-z)
                              (< gap (max (* 0.6 reach) 0.3)))))
               (if off
                   (vec3 (swizzle state :x) reach 2.0)
                   (if hit
                       (vec3 (swizzle state :x) reach 1.0)
                       (vec3 reach reach 0.0))))))
         (found (if (and (> (swizzle march :z) 0.5)
                         (< (swizzle march :z) 1.5))
                    1.0 0.0))
         (bracket
           (counted-fold (j (uint 5) span (swizzle march :xy))
             (let* ((middle (* 0.5 (+ (swizzle span :x) (swizzle span :y))))
                    (c (* view-proj (vec4 (+ world (* mirrored middle)) 1.0)))
                    (at (scene-uv c (swizzle temporal :zw)))
                    (ray-z (/ (swizzle c :z) (max (swizzle c :w) 0.0001)))
                    (scene-z (swizzle (sample-level beneath-depth nearest-clamp
                                                    (* (clamp at (vec2 0.0 0.0)
                                                              scene-uv-max)
                                                       scene-uv-scale)
                                                    0.0)
                                      :x)))
               (if (> scene-z ray-z)
                   (vec2 (swizzle span :x) middle)
                   (vec2 middle (swizzle span :y))))))
         (met (scene-uv (* view-proj
                           (vec4 (+ world (* mirrored (swizzle bracket :y)))
                                 1.0))
                        (swizzle temporal :zw)))
         (border (min (min (swizzle met :x) (- 1.0 (swizzle met :x)))
                      (min (swizzle met :y) (- 1.0 (swizzle met :y)))))
         (trust (* found worth (smoothstep 0.0 0.07 border)))
         (seen (swizzle (sample-level beneath linear-clamp
                                      (* (clamp met (vec2 0.0 0.0) scene-uv-max)
                                         scene-uv-scale)
                                      0.0)
                        :xyz))
         (reflection (mix beyond seen trust))
         ;; Through the water: the bed a little displaced by the ripples
         ;; (unless that would show something standing in front of the
         ;; water), and the distance the view travels down to it, from the
         ;; ratio of the two depths along one ray.
         (bend (* slope (* 0.05 (min depth 1.5)) (/ 8.0 (+ distance 8.0))))
         (bent (+ screen bend))
         (bent-z (swizzle (sample-level beneath-depth nearest-clamp
                                        (* (clamp bent (vec2 0.0 0.0)
                                                  scene-uv-max)
                                           scene-uv-scale)
                                        0.0)
                          :x))
         (under (if (< bent-z surface-z) bent screen))
         (under-tex (* (clamp under (vec2 0.0 0.0) scene-uv-max)
                       scene-uv-scale))
         (bed-z (swizzle (sample-level beneath-depth nearest-clamp under-tex
                                       0.0)
                         :x))
         (ground (swizzle (sample-level beneath linear-clamp under-tex 0.0)
                          :xyz))
         (below (clamp (* distance (- (/ surface-z (max bed-z 1e-7)) 1.0))
                       0.0 80.0))
         ;; Whatever the ground above water grows, under it lies wet silt
         ;; and stones: darker, and nearly colourless but for a peaty brown.
         (grey (dot ground (vec3 0.2126 0.7152 0.0722)))
         (bed (* (mix (vec3 grey grey grey) ground 0.3)
                 (srgb (vec3 0.78 0.70 0.56))))
         ;; Light reaches the bed down through the water before it rises
         ;; back along the view.  Clear water takes red first and blue
         ;; after, leaving a peaty green; a river's silt and most of all
         ;; white water take more.
         (sunk (* below (abs (swizzle view :y))))
         (path (+ below (/ sunk (max (swizzle light :y) 0.3))))
         (extinction (water-extinction running rapids))
         (through (exp (* extinction (- 0.0 below))))
         (lit-through (exp (* extinction (- 0.0 path))))
         (tint (mix (srgb (vec3 0.05 0.10 0.075)) (srgb (vec3 0.09 0.12 0.08))
                    running))
         (body (* (mix tint (srgb (vec3 0.30 0.36 0.34)) (* 0.6 rapids))
                  (+ sky-light (* sun-light (max (swizzle light :y) 0.0)))))
         (scattered (* body (- (vec3 1.0 1.0 1.0) through)))
         ;; For the power lobe cos(theta)^P, small-angle total variance is
         ;; 2/P.  Add both the resolved pixel's normal spread and the slopes
         ;; retired by filtering, not the old distance-only width.  Keep
         ;; the same normalized power lobe below, with its new exponent in
         ;; the peak too; broadening must spread light, not add it.
         (half-way (normalize (+ light view)))
         (base-shine (mix 700.0 160.0 (max rapids (* 0.5 swell))))
         (shine (/ 2.0 (+ (/ 2.0 base-shine)
                          (min (+ normal-variance ripple-variance) 0.18))))
         (glint-fresnel (+ 0.02 (* 0.98 (expt (max (- 1.0 (max (dot half-way
                                                               view)
                                                          0.0))
                                                   0.0)
                                              5.0))))
         (glint (* sun-light glint-fresnel
                   (* (/ (+ shine 8.0) 25.0)
                      (expt (max (dot n half-way) 0.0) shine))
                   (smoothstep 0.0 0.1 (swizzle light :y))))
         (surface-light (+ (* fresnel reflection)
                           (* (- 1.0 fresnel) scattered)
                           glint))
         ;; Foam: the rapids' churn, and what it shed upstream drifting on;
         ;; a fringe where a current runs over the shallows; where still
         ;; water laps a shore, on the sea as each crest comes in; the
         ;; sea's crests breaking as they run into the shallows; and the odd
         ;; whitecap out on the open sea.
         ;; Weight upstream rapid foam by running current so foam fades
         ;; organically when a river enters a calm lake instead of snapping
         ;; off along a sharp flow-grid cell boundary.
         (trail (* running
                   (max (* 0.75 (churn upstream-near))
                        (* 0.45 (churn upstream-far)))))
         (fringe (* (- 1.0 (smoothstep 0.01 0.07 depth))
                    (smoothstep 0.25 0.7 speed) 0.3))
         (open-sea (* swell swell))
         (shore-crest (mix crest (swizzle coast-wave :x) coast-gate))
         (reach (+ 0.07 (* 0.06 (mix (sin (+ (* time 1.1) (* 9.0 stagger)))
                                     shore-crest open-sea))
                   (* 0.12 open-sea (max shore-crest 0.0))))
         (lap (* (- 1.0 (smoothstep 0.01 reach depth)) (- 1.0 running)
                 (+ 0.3 (* 0.4 swell))))
         (surf (* open-sea (- 1.0 running)
                  (- 1.0 (smoothstep 0.4 3.0 depth))
                  (smoothstep 0.1 0.7 shore-crest) 0.75))
         (whitecap (* open-sea (smoothstep 0.6 0.95 crest) 0.35))
         (source (* (clamp (max (max (max (churn descent) trail)
                                     (max fringe lap))
                                (max surf whitecap))
                           0.0 0.82)
                    (- 1.0 frozen)))
         ;; Fast water draws its foam out into streaks along the current.
         (heading (heading-of downstream))
         (drawn (smoothstep 0.8 2.4 speed))
         (crisp (- 1.0 (smoothstep 0.3 1.2 footprint)))
         ;; Erode each flow copy before blending coverage, so its lace
         ;; opens rather than merely dimming.  Keep the billow belonging to
         ;; the covered part; an uncovered copy must not shade its creases.
         (foam-detail
           (only-where (and (> source 0.002) (> crisp 0.0))
               (vec4 0.0 0.5 0.0 0.0)
             (let* ((a (foam-pattern at-a footprint))
                    (b (foam-pattern at-b footprint))
                    (pattern-a (mix (swizzle a :x) (streaks at-a heading)
                                    drawn))
                    (pattern-b (mix (swizzle b :x) (streaks at-b heading)
                                    drawn))
                    (cover-a (* weight-a
                                (foam-cover source pattern-a phase-a)))
                    (cover-b (* weight-b
                                (foam-cover source pattern-b phase-b)))
                    (covered (+ cover-a cover-b))
                    (form (/ (+ (* cover-a (swizzle a :yzw))
                                (* cover-b (swizzle b :yzw)))
                             (max covered 0.0001))))
               (vec4 covered form))))
         ;; Any current carries specks of foam and bubbles, gathered into
         ;; drifting rafts, which show which way it runs.  Specks keep a
         ;; longer cycle than the ripples, so each drifts metres before it
         ;; fades.
         (specks
           (only-where (and (> running 0.0) (> crisp 0.0)) 0.0
             (let* ((speck-age (+ (/ time 3.7) stagger))
                    (speck-phase-a (fract speck-age))
                    (speck-phase-b (fract (+ speck-age 0.5)))
                    (speck-weight-a (- 1.0 (abs (- (* 2.0 speck-phase-a)
                                                   1.0))))
                    (carried (* current 3.7))
                    (speck-at-a (+ (- xz (* carried (- speck-phase-a 0.5)))
                                   (* (vec2 5.17 2.93) (floor speck-age))))
                    (speck-at-b (+ (- xz (* carried (- speck-phase-b 0.5)))
                                   (* (vec2 3.71 6.43)
                                      (floor (+ speck-age 0.5)))))
                    (speck-a (* (smoothstep 0.62 0.80
                                            (swizzle (wave-noise
                                                      (* speck-at-a 0.09)
                                                      (uint 81))
                                                     :x))
                                (smoothstep 0.84 0.88
                                            (swizzle (wave-noise
                                                      (* speck-at-a 3.5)
                                                      (uint 82))
                                                     :x))))
                    (speck-b (* (smoothstep 0.62 0.80
                                            (swizzle (wave-noise
                                                      (* speck-at-b 0.09)
                                                      (uint 81))
                                                     :x))
                                (smoothstep 0.84 0.88
                                            (swizzle (wave-noise
                                                      (* speck-at-b 3.5)
                                                      (uint 82))
                                                     :x)))))
               (* (+ (* speck-weight-a speck-a)
                     (* (- 1.0 speck-weight-a) speck-b))
                  0.45 running crisp))))
         ;; Coverage says where the bubbles are; optical thickness says
         ;; how much water still shows through them.  The two phase ages
         ;; average to 1/2 under their weights, leaving 0.85 of the source.
         ;; Unresolved lace becomes its mean, never a solid white contour.
         (foam-coverage (max (mix (* 0.51 source)
                                  (swizzle foam-detail :x) crisp) specks))
         (foam-amount (max (* 0.85 source) (* 0.5 specks)))
         (foam-dense (smoothstep 0.18 0.60 foam-amount))
         (billow (mix 0.5 (swizzle foam-detail :y) crisp))
         (foam-thickness (* (+ 0.35 (* 7.0 foam-amount foam-amount))
                             (mix 0.85 1.15 billow)))
         (foam (* foam-coverage (- 1.0 (exp (- 0.0 foam-thickness)))))
         ;; A few centimetres of relief, only on thick foam, and a little
         ;; shade in the hollows.  Its analytic gradient remains legal
         ;; inside the flow branch and dies away with the footprint.
         (foam-slope (* (swizzle foam-detail :zw) 0.06 foam-dense crisp))
         (foam-normal (normalize (- n (vec3 (swizzle foam-slope :x) 0.0
                                            (swizzle foam-slope :y)))))
         (foam-crease (- 1.0 (* 0.14 foam-dense crisp
                                (- 1.0 (smoothstep 0.2 0.65 billow)))))
         ;; Thin lace takes the water's green/peat tint and transmits the
         ;; shaded water beneath; dense whitewater is diffuse, not emissive.
         (foam-albedo (* (srgb (vec3 0.86 0.89 0.88))
                         (mix (mix (vec3 0.62 0.82 0.75)
                                    (vec3 0.72 0.80 0.60) running)
                              (vec3 1.0 1.0 1.0) foam-dense)))
         (foam-color (* foam-albedo foam-crease
                        (+ (* sky-light 1.1)
                           (* sun-light (max (+ (* 0.6 (swizzle light :y))
                                                (* 0.4 (dot foam-normal light)))
                                             0.0)))))
         (whole (+ (* foam foam-color) (* (- 1.0 foam) surface-light)))
         ;; Haze over the surface as over any other; the bed seen through it
         ;; is already hazed for its own distance, and only dimmed here.
         (haze (hazed (vec3 0.0 0.0 0.0) world eye fog-color
                      (swizzle sky-sun :xyz) relief))
         (clear (- (hazed (vec3 1.0 1.0 1.0) world eye fog-color
                          (swizzle sky-sun :xyz) relief)
                   haze))
         (hazy (+ haze (* whole clear)
                  (* bed lit-through clear
                     (* (- 1.0 foam) (- 1.0 fresnel)))))
         ;; Frozen alpine lake ice (blankis): electric glacial turquoise clear
         ;; ice revealing submerged stones in the shallows, mirror-sharp sky
         ;; and peak reflections, 3D parallax pressure cracks (sprickor), and
         ;; crisp fractured white-rimmed shelf ice (isflak) hugging the shore.
         (ice-hazy
           (only-where (> frozen 0.005) hazy
             (let* ((wx (vec2 0.86 0.51))
                    (wz (vec2 -0.51 0.86))
                    (u-wind (dot xz wx))
                    (v-wind (dot xz wz))
                    ;; Internal cloudy turquoise ice strata & trapped air bubbles.
                    (cloud-a (swizzle (wave-noise (* xz 0.055) (uint 51)) :x))
                    (cloud-b (swizzle (wave-noise (* xz 0.19) (uint 52)) :x))
                    (ice-cloud (clamp (+ (* 0.62 cloud-a) (* 0.38 cloud-b))
                                      0.0 1.0))
                    ;; Domain-warped fine crystalline pressure cracks on the top
                    ;; surface and parallax-shifted deeper inside the ice sheet.
                    (warp (vec2 (swizzle (wave-noise (* xz 0.08) (uint 53)) :x)
                                (swizzle (wave-noise (* xz 0.08) (uint 54)) :x)))
                    (c-uv (+ (* xz 0.18) (* warp 0.52)))
                    (c-uv2 (+ (* (vec2 (+ (* 0.72 (swizzle xz :x))
                                          (* -0.69 (swizzle xz :y)))
                                       (+ (* 0.69 (swizzle xz :x))
                                          (* 0.72 (swizzle xz :y))))
                                 0.40)
                              (* warp 0.42)))
                    (crack-fade (- 1.0 (smoothstep 0.25 1.5 footprint)))
                    (crack-a (- 1.0 (smoothstep 0.002 0.011
                                                (abs (- (swizzle (wave-noise c-uv (uint 55)) :x)
                                                        0.5)))))
                    (crack-b (- 1.0 (smoothstep 0.002 0.009
                                                (abs (- (swizzle (wave-noise c-uv2 (uint 56)) :x)
                                                        0.5)))))
                    (surface-crack (* (max crack-a (* 0.72 crack-b)) crack-fade))
                    (inner-shift (* (swizzle view :xz)
                                    (/ 0.22 (max (abs (swizzle view :y)) 0.25))))
                    (inner-uv (+ (* (- xz inner-shift) 0.18) (* warp 0.52)))
                    (inner-crack (* (- 1.0 (smoothstep 0.003 0.022
                                                       (abs (- (swizzle (wave-noise inner-uv (uint 55)) :x)
                                                               0.5))))
                                    crack-fade 0.72))
                    ;; Narrow broken shore shelf-ice plates (isflak) hugging
                    ;; only the very shallowest edge (< 0.42 m), leaving clear
                    ;; luminous turquoise mirror ice reaching almost to shore.
                    (plate-a (swizzle (wave-noise
                                       (vec2 (* u-wind 0.045) (* v-wind 0.095))
                                       (uint 57)) :x))
                    (plate-b (swizzle (wave-noise
                                       (vec2 (* u-wind 0.16) (* v-wind 0.28))
                                       (uint 58)) :x))
                    (plate-noise (+ (* 0.62 plate-a) (* 0.38 plate-b)))
                    (shelf-zone (- 1.0 (smoothstep 0.03 0.42 depth)))
                    (shelf-field (+ (* 0.56 shelf-zone) (* 0.62 plate-noise)))
                    (shelf-plate (smoothstep 0.78 0.84 shelf-field))
                    (shelf-rim (* (smoothstep 0.72 0.80 shelf-field)
                                  (- 1.0 (smoothstep 0.82 0.89 shelf-field))))
                    ;; Crisp wind-blown frost streaks over the ice sheet, never
                    ;; blanketing the turquoise mirror core.
                    (wind-snow (* (smoothstep 0.80 0.90 plate-noise)
                                  (smoothstep 0.10 0.45 depth) 0.75))
                    (snow-on-ice (clamp (max shelf-plate wind-snow) 0.0 1.0))
                    ;; Glassy flat mirror normal on clear ice; wind-carved snow
                    ;; sastrugi relief on snow-crusted shelf plates so they
                    ;; blend seamlessly with the surrounding snowbank.
                    (ice-ripple (* (swizzle (wave-noise (* xz 0.55) (uint 59)) :yz)
                                   0.004
                                   (- 1.0 (smoothstep 0.3 1.4 footprint))))
                    (plate-slope (* (sastrugi-slope xz footprint) snow-on-ice 0.75))
                    (ice-slope (+ (* ice-ripple (- 1.0 snow-on-ice)) plate-slope))
                    (ice-n (normalize (vec3 (* -1.0 (swizzle ice-slope :x))
                                            1.0
                                            (* -1.0 (swizzle ice-slope :y)))))
                    (ice-fresnel (+ 0.06 (* 0.92 (expt (max (- 1.0 (max (dot ice-n view) 0.0)) 0.0) 4.0))))
                    ;; Crystal-clear glacial aquamarine/turquoise ice body:
                    ;; shallow cobbles glow emerald-turquoise right through the
                    ;; ice while deep centers turn rich Nordic sapphire-teal.
                    (glacial-through (exp (* (vec3 -0.45 -0.09 -0.08)
                                             (min below 14.0))))
                    (bed-glow (* ground glacial-through
                                 (srgb (vec3 0.52 0.98 1.0)) 1.35))
                    (deep-share (smoothstep 0.18 2.6 depth))
                    (shallow-ice (srgb (vec3 0.06 0.72 0.80)))
                    (deep-ice (mix (srgb (vec3 0.02 0.22 0.40))
                                   (srgb (vec3 0.06 0.52 0.72))
                                   ice-cloud))
                    (ice-base (mix shallow-ice deep-ice deep-share))
                    (ice-cracked (mix ice-base (srgb (vec3 0.34 0.90 1.0))
                                      inner-crack))
                    (ice-albedo (mix ice-cracked (srgb (vec3 0.96 0.99 1.0))
                                     (clamp (max surface-crack (* 0.95 shelf-rim))
                                            0.0 1.0)))
                    (ice-sun-dot (max (dot ice-n light) 0.0))
                    (ice-fill (+ (* sky-light (vec3 0.86 0.98 1.16))
                                 (* sun-light (+ 0.18 (* 1.18 ice-sun-dot)))))
                    ;; Crisp glassy sun highlight + mirror-bright peak/sky reflection.
                    (ice-half (normalize (+ light view)))
                    (ice-spec (* sun-light (+ 0.08 (* 0.92 ice-fresnel))
                                 (* 4.0 (expt (max (dot ice-n ice-half) 0.0) 160.0))
                                 (- 1.0 (* 0.92 snow-on-ice))
                                 (smoothstep 0.0 0.08 (swizzle light :y))))
                    (transmitted-ice (+ (* ice-albedo ice-fill
                                           (- 1.0 (* 0.48 (- 1.0 deep-share))))
                                        (* bed-glow (- 1.0 deep-share) 0.78)))
                    (bare-ice-lit (+ (* transmitted-ice (- 1.0 (* 0.65 ice-fresnel)))
                                     (* reflection (+ 0.12 (* 0.86 ice-fresnel)))
                                     ice-spec))
                    ;; Crisp HDR sunlit snow-crusted ice plates match alpine snow
                    ;; with cool sky-blue lee shadows and bright white crests.
                    (snow-wrap (clamp (/ (+ (dot ice-n light) 0.12) 1.12) 0.0 1.0))
                    (snow-patch-lit (* (srgb (vec3 0.95 0.98 1.0))
                                       (+ (* sky-light (vec3 0.72 0.90 1.24) 1.12)
                                          (* sun-light (* 1.72 snow-wrap)))))
                    (ice-surface (mix bare-ice-lit snow-patch-lit snow-on-ice)))
               (+ haze (* ice-surface clear)))))
         (top-hazy (mix hazy ice-hazy frozen))
         ;; From below, Snell's window admits the sky. Beyond its critical
         ;; angle the surface reflects the dark water, not the sky's
         ;; upside-down horizon. Nearby opaque objects retain the guarded
         ;; screen-space refraction; this is not a second scene render.
         ;; Use the drawn face, not altitude: looking uphill at a sloping
         ;; river can see its top even though that fragment is above the eye.
         (underside
           (only-where (not front) (vec3 0.0 0.0 0.0)
             (let* ((incidence (clamp (- 0.0 (dot n view)) 0.0 1.0))
                    (sine2 (* 1.777778 (- 1.0 (* incidence incidence))))
                    (window (- 1.0 (smoothstep 0.97 1.03 sine2)))
                    (outward (normalize
                               (+ (* 1.333333 (- (* -1.0 view)
                                                  (* n incidence)))
                                  (* n (sqrt (max (- 1.0 sine2) 0.0))))))
                    (sky (water-sky outward (swizzle sky-sun :xyz)
                                     (swizzle fog-color :xyz)
                                     (swizzle sun-direction :w)
                                     (swizzle relief :w)))
                    (above (mix sky ground (step 0.000001 bed-z)))
                    (transmitted (* above
                                    (- 1.0 (* 0.7 (expt (- 1.0 incidence)
                                                        5.0)))))
                    (water-body (* (mix (vec3 0.025 0.07 0.05)
                                        (vec3 0.04 0.065 0.035) running)
                                    (+ sky-light (* sun-light 0.4))))
                    (return-through
                      (exp (* extinction
                              (- 0.0 (min (swizzle bracket :y) 80.0)))))
                    (returned (+ (* seen return-through)
                                 (* water-body (- (vec3 1.0 1.0 1.0)
                                                  return-through))))
                    (inside (mix water-body returned trust)))
               (* (mix inside transmitted window)
                  (- 1.0 (* 0.65 foam))))))
         (hazy (if front top-hazy underside))
         ;; The waterline: feather the edge softly over a few centimetres so
         ;; frozen ice shelves meet sloped snowbanks without a hard grid edge.
         (alpha (mix (smoothstep 0.004 0.05 depth)
                     (smoothstep 0.005 0.09 depth) frozen))
         ;; The pattern last frame lay upstream by the current's drift.
         (interval (clamp (- time (swizzle relief :z)) 0.0 0.1))
         (before (+ (- world (* (vec3 (swizzle current :x) 0.0
                                      (swizzle current :y))
                                interval))
                    lag))
         (then (* previous-view-proj (vec4 before 1.0)))
         (sheet-limit (mix 0.35 2.5 running)))
    (when (or (< depth 0.004) (> above-sheet sheet-limit))
      (discard))
    (set-output color (vec4 (* hazy alpha) alpha))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program water
  :vertex water-vertex
  :fragment water-fragment)

;;; -- waterfalls -------------------------------------------------------------
;;;
;;; A nickpoint's curtain (game/waterfall_surface.cc): the water sheet cannot
;;; hold a vertical fall, so each is a draped mesh streamed like a draw list,
;;; whose uv runs across the fall (0 to 1) and down it in metres, its colour's
;;; green the water's depth and its alpha the curtain's edges.  The water
;;; leaves the lip at the river's pace and gravity speeds it, so the pattern
;;; is laid out not by distance but by the time the water has been falling:
;;; streaks lengthen as they drop, and break into spray at the foot.

;;; Seconds a drop has fallen to come DOWN metres from a lip it left at
;;; START metres a second.
(define-shader-function fall-time (down start)
  (/ (- (sqrt (+ (* start start) (* 19.62 (max down 0.0)))) start) 9.81))

(define-shader waterfall-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (uv :vec2 :location 2)
              (tint :vec4 :location 3)
              (shading :vec4 :location 4)
              (here :vec4 :location 5)
              (then :vec4 :location 6))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (time (swizzle camera-position :w))
         (light (swizzle sun-direction :xyz))
         (to-eye (- eye world))
         (distance (sqrt (dot to-eye to-eye)))
         (view (/ to-eye (max distance 0.001)))
         (n (normalize (+ surface-normal (vec3 0.0 0.00001 0.0))))
         (facing (if (< (dot n view) 0.0) (* -1.0 n) n))
         (across (swizzle uv :x))
         (down (swizzle uv :y))
         (falling (fall-time down 2.0))
         ;; Columns a few tens of centimetres wide, long in time.
         (column (* across 26.0))
         (streak (+ (* 0.6 (swizzle (wave-noise (vec2 column
                                                      (* (- falling time) 2.2))
                                                (uint 61))
                                    :x))
                    (* 0.4 (swizzle (wave-noise (vec2 (* column 2.7)
                                                      (* (- falling time) 5.0))
                                                (uint 62))
                                    :x))))
         ;; Lower down the sheet tears and thins into spray.
         (torn (smoothstep 0.6 2.4 falling))
         (body (mix (smoothstep 0.25 0.7 streak)
                    (* 0.7 (smoothstep 0.4 0.8 streak))
                    torn))
         (edge (swizzle tint :w))
         (cover (* edge (mix 0.45 0.92 body)))
         (lit (sun-lit-once shadow-map shadow-compare world 1.0))
         (visibility (mix 0.25 1.0 lit))
         ;; Aerated water scatters nearly white; light through the sheet
         ;; from behind glows where it thins.
         (front (max (dot facing light) 0.0))
         (behind (* (max (- 0.0 (dot facing light)) 0.0) (- 1.0 body)))
         (sun-light (* (swizzle sun-diffuse :xyz) visibility))
         (white (srgb (vec3 0.88 0.91 0.92)))
         (shaded (* white (+ (* (swizzle ambient :xyz) 1.15)
                             (* sun-light (+ (* 0.75 front) (* 0.35 behind)
                                             0.15)))
                    (+ 0.72 (* 0.36 streak))))
         (hazy (hazed shaded world eye fog-color (swizzle sky-sun :xyz)
                      relief)))
    (when (< cover 0.01)
      (discard))
    (set-output color (vec4 hazy cover))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program waterfall
  :vertex uber-vertex
  :fragment waterfall-fragment)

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
      (stand-field :vec4))))       ; have litter, 1/period x, z, reach metres

(define-shader-struct falling-leaf
  (centre :vec3) (across :vec3) (along :vec3))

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
         (size (* 0.09 (smoothstep 0.0 0.35 height))))
    (make-falling-leaf
     :centre (vec3 (swizzle xz :x) height (swizzle xz :y))
     :across (* side size)
     :along (* (cross3 axis side) (* 0.7 size)))))

(define-shader-function leaf-corner (leaf corner scale)
  (let* ((ax (if (= (logand corner (uint 1)) (uint 1)) 1.0 -1.0))
         (ay (if (= (logand corner (uint 2)) (uint 2)) 1.0 -1.0))
         ;; The tip narrows: a leaf, not a card.
         (taper (if (> ay 0.0) 0.45 1.0)))
    (+ (falling-leaf-centre leaf)
       (* scale (+ (* (* ax taper) (falling-leaf-across leaf))
                   (* ay (falling-leaf-along leaf)))))))

(define-shader leaves-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world-position :vec3 :location 0)
               (leaf-normal :vec3 :location 1)
               (albedo :vec3 :location 2 :interpolation :flat)
               (here :vec4 :location 3)
               (then :vec4 :location 4))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (leaves :uniform-block :binding 1 :members #.*leaves*)
                 (heights :texture-2d :binding 0)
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
                          (vec3 0.0 (sample-ground heights (swizzle now-over :xz)
                                                   lattice)
                                0.0))
               :across (falling-leaf-across now-flight)
               :along (falling-leaf-along now-flight)))
         (before (make-falling-leaf
                  :centre (+ before-over
                             (vec3 0.0 (sample-ground heights
                                                      (swizzle before-over :xz)
                                                      lattice)
                                   0.0))
                  :across (falling-leaf-across before-flight)
                  :along (falling-leaf-along before-flight)))
         ;; Two triangles: corners 0 1 2 and 1 3 2.
         (k (mod vertex-index (uint 6)))
         (corner (if (= k (uint 3)) (uint 1)
                     (if (= k (uint 4)) (uint 3)
                         (if (= k (uint 5)) (uint 2) k))))
         (point (leaf-corner now corner scale))
         (previous (leaf-corner before corner scale))
         (amber (plant-hash id (uint 9)))
         (here-clip (* view-proj (vec4 point 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output world-position point)
    (set-output leaf-normal (normalize (cross3 (falling-leaf-across now)
                                               (falling-leaf-along now))))
    (set-output albedo (srgb (mix (vec3 0.95 0.74 0.22) (vec3 0.90 0.46 0.13)
                                  (* amber amber))))
    (set-output here here-clip)
    (set-output then (* previous-view-proj (vec4 previous 1.0)))))

(define-shader leaves-fragment
    (:stage :fragment
     :inputs ((world-position :vec3 :location 0)
              (leaf-normal :vec3 :location 1)
              (albedo :vec3 :location 2 :interpolation :flat)
              (here :vec4 :location 3)
              (then :vec4 :location 4))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 11)
                 (horizon-a :texture-2d :binding 12)
                 (horizon-b :texture-2d :binding 13)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (to-eye (- eye world-position))
         (view (/ to-eye (max (sqrt (dot to-eye to-eye)) 0.001)))
         (light (swizzle sun-direction :xyz))
         (n (if (< (dot leaf-normal view) 0.0) (* -1.0 leaf-normal)
                leaf-normal))
         (gi-uv (* (swizzle world-position :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb light (swizzle world-gi :z) 0.02))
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
         (shaded (+ (* albedo (+ (* sun-light (* sun visibility 0.95))
                                 (* 0.9 indirect)))
                    (* albedo sun-light visibility 0.5
                       (expt (clamp (dot (* -1.0 view) light) 0.0 1.0) 3.0)))))
    (set-output color (vec4 (hazed shaded world-position eye fog-color
                                   (swizzle sky-sun :xyz) relief)
                            1.0))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program leaves
  :vertex leaves-vertex
  :fragment leaves-fragment)

;;; -- HUD text -------------------------------------------------------------
;;;
;;; Glyphs and vector shapes by Slug, from moppe's glyph quads
;;; (render::GlyphQuad, six vec4 rows) and its curve and band buffers
;;; (render/slug.hh).  The per-pixel band walk is Luv's: LUV.SLUG's band
;;; steps fold each sorted band's curves into a coverage, a weight, and
;;; whether the walk may stop.

(define-shader-function quad-corner (vertex-index)
  (let* ((i (float vertex-index)))
    (vec2 (if (= i 1.0) 1.0 (if (= i 4.0) 1.0 (if (= i 5.0) 1.0 0.0)))
          (if (= i 2.0) 1.0 (if (= i 3.0) 1.0 (if (= i 5.0) 1.0 0.0))))))

(define-shader slug-text-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (em :vec2 :location 0)
               (bounds :vec4 :location 1 :interpolation :flat)
               (ink :vec4 :location 2 :interpolation :flat)
               (glyph :vec4 :location 3 :interpolation :flat))
     :resources ((hud :uniform-block :binding 0 :members #.*hud*)
                 (quads :storage-buffer :binding 1 :element :vec4)))
  (let* ((row (* instance-index (uint 6.0)))
         (origin (buffer-element quads row))
         (axis-x (swizzle (buffer-element quads (+ row (uint 1.0))) :xy))
         (axis-y (swizzle (buffer-element quads (+ row (uint 2.0))) :xy))
         (glyph-bounds (buffer-element quads (+ row (uint 3.0))))
         (color (buffer-element quads (+ row (uint 4.0))))
         (words (buffer-element quads (+ row (uint 5.0))))
         (corner (quad-corner vertex-index))
         (filter-pixels (max (swizzle origin :w) 1.0))
         ;; Grow the quad past the outline by half the filter and a little
         ;; more, in em along each axis, so every pixel the filter can
         ;; touch is drawn.
         (pixels-per-point (max (swizzle output :y) 0.001))
         (pixels-per-em (max (* (vec2 (sqrt (dot axis-x axis-x))
                                      (sqrt (dot axis-y axis-y)))
                                pixels-per-point)
                             (vec2 0.001 0.001)))
         (dilation (/ (vec2 (+ (* 0.5 filter-pixels) 0.75)
                            (+ (* 0.5 filter-pixels) 0.75))
                      pixels-per-em))
         (low (- (swizzle glyph-bounds :xy) dilation))
         (at (+ low (* (- (+ (swizzle glyph-bounds :zw) dilation) low)
                       corner)))
         (point (+ (swizzle origin :xy) (* axis-x (swizzle at :x))
                   (* axis-y (swizzle at :y)))))
    (set-output clip-position
                (clip (* projection (vec4 point 0.0 1.0)) (vec2 0.0 0.0)))
    (set-output em at)
    (set-output bounds glyph-bounds)
    (set-output ink color)
    (set-output glyph (vec4 (float (bit-cast :uint (swizzle words :x)))
                            (float (bit-cast :uint (swizzle words :y)))
                            (float (bit-cast :uint (swizzle words :z)))
                            filter-pixels))))

(define-shader-function slug-band-of (value low high count)
  (let* ((span (- high low))
         (band (if (> span 0.0) (floor (* (/ (- value low) span) count)) 0.0)))
    (uint (clamp band 0.0 (- count 1.0)))))

;;; A glyph's coverage at EM: pick the sample's horizontal and vertical
;;; band, walk each band's sorted curves until one lies wholly behind it,
;;; and combine the two rays.  GLYPH is the band offset, the two band
;;; counts, and the filter's width in pixels.
(define-shader-abstraction slug-coverage (em bounds glyph curves bands)
  `(let* ((one (uint 1.0))
          (two (uint 2.0))
          (base (uint (swizzle ,glyph :x)))
          ;; An empty glyph (a space) has no bands to walk.
          (drawn (and (>= (swizzle ,glyph :y) 1.0)
                      (>= (swizzle ,glyph :z) 1.0)))
          (rows (max (swizzle ,glyph :y) 1.0))
          (columns (max (swizzle ,glyph :z) 1.0))
          (pixels-per-em (/ (luv.slug::slug-pixels-per-em ,em)
                            (swizzle ,glyph :w)))
          (row (slug-band-of (swizzle ,em :y) (swizzle ,bounds :y)
                             (swizzle ,bounds :w) rows))
          (column (+ (uint rows)
                     (slug-band-of (swizzle ,em :x) (swizzle ,bounds :x)
                                   (swizzle ,bounds :z) columns)))
          (row-count (if drawn
                         (min (buffer-element ,bands (+ base (* two row)))
                              (uint 1024))
                         (uint 0)))
          (row-list (buffer-element ,bands (+ base (* two row) one)))
          (column-count (if drawn
                            (min (buffer-element ,bands
                                                 (+ base (* two column)))
                                 (uint 1024))
                            (uint 0)))
          (column-list (buffer-element ,bands (+ base (* two column) one)))
          (horizontal
            (counted-fold
                (index row-count state (vec3 0.0 0.0 0.0)
                 :until (luv.slug::slug-band-done-p state))
              (let* ((texel (buffer-element ,bands (+ row-list index))))
                (luv.slug::slug-horizontal-band-step
                 state (buffer-element ,curves texel)
                 (buffer-element ,curves (+ texel one)) ,em pixels-per-em))))
          (vertical
            (counted-fold
                (index column-count state (vec3 0.0 0.0 0.0)
                 :until (luv.slug::slug-band-done-p state))
              (let* ((texel (buffer-element ,bands (+ column-list index))))
                (luv.slug::slug-vertical-band-step
                 state (buffer-element ,curves texel)
                 (buffer-element ,curves (+ texel one)) ,em pixels-per-em)))))
     (luv.slug::slug-combine-band-coverage
      (swizzle horizontal :x) (swizzle horizontal :y)
      (swizzle vertical :x) (swizzle vertical :y))))

(define-shader slug-text-fragment
    (:stage :fragment
     :inputs ((em :vec2 :location 0)
              (bounds :vec4 :location 1 :interpolation :flat)
              (ink :vec4 :location 2 :interpolation :flat)
              (glyph :vec4 :location 3 :interpolation :flat))
     :outputs ((color :vec4 :location 0))
     :resources ((hud :uniform-block :binding 0 :members #.*hud*)
                 (curves :storage-buffer :binding 2 :element :vec4)
                 (bands :storage-buffer :binding 3 :element :uint)))
  (let* ((coverage (slug-coverage em bounds glyph curves bands))
         (rgb (swizzle ink :xyz)))
    (set-output color (vec4 (mix rgb (srgb rgb) (swizzle output :x))
                            (* (swizzle ink :w) coverage)))))

(define-shader-program slug-text
  :vertex slug-text-vertex
  :fragment slug-text-fragment)

;;; -- text in the world ----------------------------------------------------
;;;
;;; Lettering on surfaces in the world (the fingerposts' boards), as Luv's
;;; world glyphs (luft/render/world-text-shaders.lisp): each glyph quad
;;; (render::GlyphQuad, its origin and axes in world metres) is one quad
;;; whose fragments resolve Slug's bands exactly, so the letters stay sharp
;;; at any distance and angle.  It is drawn into the scene after the
;;; surface it lies on, depth-tested but not written, and like static
;;; geometry carries the frame's jitter and writes its motion, so the
;;; temporal resolve does not smear it.  The ink is paint, lit and hazed as
;;; the uber program lights a matte surface.
;;;
;;; A quad whose fourth glyph word is 1 is a label standing at a point
;;; instead (TextList::stand): its origin is the point, its axes and
;;; offset (the axes' w) measure the screen in heights of it, y up, so it
;;; faces the camera and keeps its size at any distance; its ink is light,
;;; neither lit nor hazed.

;;; The on-screen length in pixels between two projected points.
(define-shader-function screen-pixels (from to size)
  (let* ((d (* (- (/ (swizzle to :xy) (swizzle to :w))
                  (/ (swizzle from :xy) (swizzle from :w)))
               (* 0.5 size))))
    (sqrt (dot d d))))

(define-shader-function cross-product (a b)
  (vec3 (- (* (swizzle a :y) (swizzle b :z)) (* (swizzle a :z) (swizzle b :y)))
        (- (* (swizzle a :z) (swizzle b :x)) (* (swizzle a :x) (swizzle b :z)))
        (- (* (swizzle a :x) (swizzle b :y))
           (* (swizzle a :y) (swizzle b :x)))))

;;; A clip position moved by NDC, as far on screen at any depth.
(define-shader-function clip-offset (clip ndc)
  (+ clip (vec4 (* ndc (swizzle clip :w)) 0.0 0.0)))

(define-shader world-text-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (world :vec3 :location 0)
               (em :vec2 :location 1)
               (bounds :vec4 :location 2 :interpolation :flat)
               (ink :vec4 :location 3 :interpolation :flat)
               (glyph :vec4 :location 4 :interpolation :flat)
               (facing :vec4 :location 5 :interpolation :flat)
               (here :vec4 :location 6)
               (then :vec4 :location 7))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (quads :storage-buffer :binding 1 :element :vec4)))
  (let* ((row (* instance-index (uint 6.0)))
         (origin-row (buffer-element quads row))
         (origin (swizzle origin-row :xyz))
         (axis-x-row (buffer-element quads (+ row (uint 1.0))))
         (axis-y-row (buffer-element quads (+ row (uint 2.0))))
         (axis-x (swizzle axis-x-row :xyz))
         (axis-y (swizzle axis-y-row :xyz))
         (glyph-bounds (buffer-element quads (+ row (uint 3.0))))
         (color (buffer-element quads (+ row (uint 4.0))))
         (words (buffer-element quads (+ row (uint 5.0))))
         (standing (step 0.5 (float (bit-cast :uint (swizzle words :w)))))
         (filter-pixels (max (swizzle origin-row :w) 1.0))
         (low (swizzle glyph-bounds :xy))
         (span (max (- (swizzle glyph-bounds :zw) low) (vec2 0.0001 0.0001)))
         (size (swizzle temporal :xy))
         ;; Dynamic dilation: the outline's edges as they land on screen
         ;; say how many pixels an em is along each axis, and the quad grows
         ;; past the outline by a fixed number of pixels at whatever size it
         ;; is drawn.  Never by more than an em, should an edge fall behind
         ;; the eye.
         (corner-low (+ origin (* axis-x (swizzle low :x))
                        (* axis-y (swizzle low :y))))
         (low-clip (* view-proj (vec4 corner-low 1.0)))
         (x-clip (* view-proj (vec4 (+ corner-low
                                       (* axis-x (swizzle span :x)))
                                    1.0)))
         (y-clip (* view-proj (vec4 (+ corner-low
                                       (* axis-y (swizzle span :y)))
                                    1.0)))
         (lying-per-em
           (/ (vec2 (screen-pixels low-clip x-clip size)
                    (screen-pixels low-clip y-clip size))
              span))
         ;; A label's axes are in screen heights already.
         (standing-per-em
           (* (vec2 (sqrt (dot (swizzle axis-x :xy) (swizzle axis-x :xy)))
                    (sqrt (dot (swizzle axis-y :xy) (swizzle axis-y :xy))))
              (swizzle size :y)))
         (pixels-per-em
           (max (if (> standing 0.5) standing-per-em lying-per-em)
                (vec2 0.001 0.001)))
         (reach (* luv.slug::slug-dilation-pixels filter-pixels))
         (dilation (min (/ (vec2 reach reach) pixels-per-em) (vec2 1.0 1.0)))
         (at (+ (- low dilation)
                (* (+ span (* 2.0 dilation)) (quad-corner vertex-index))))
         (lying (+ origin (* axis-x (swizzle at :x))
                   (* axis-y (swizzle at :y))))
         (position (if (> standing 0.5) origin lying))
         ;; Where a label's corner falls on screen from its point, in NDC.
         (screen (+ (vec2 (swizzle axis-x-row :w) (swizzle axis-y-row :w))
                    (* (swizzle axis-x :xy) (swizzle at :x))
                    (* (swizzle axis-y :xy) (swizzle at :y))))
         (ndc (* screen (* 2.0 (vec2 (/ (swizzle size :y)
                                        (max (swizzle size :x) 1.0))
                                     1.0))))
         (point-clip (* view-proj (vec4 position 1.0)))
         (point-then (* previous-view-proj (vec4 position 1.0)))
         (current (if (> standing 0.5) (clip-offset point-clip ndc) point-clip))
         (before (if (> standing 0.5) (clip-offset point-then ndc) point-then)))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output world position)
    (set-output em at)
    (set-output bounds glyph-bounds)
    (set-output ink color)
    (set-output glyph (vec4 (float (bit-cast :uint (swizzle words :x)))
                            (float (bit-cast :uint (swizzle words :y)))
                            (float (bit-cast :uint (swizzle words :z)))
                            filter-pixels))
    (set-output facing (vec4 (cross-product axis-x axis-y) standing))
    (set-output here current)
    (set-output then before)))

(define-shader world-text-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (em :vec2 :location 1)
              (bounds :vec4 :location 2 :interpolation :flat)
              (ink :vec4 :location 3 :interpolation :flat)
              (glyph :vec4 :location 4 :interpolation :flat)
              (facing :vec4 :location 5 :interpolation :flat)
              (here :vec4 :location 6)
              (then :vec4 :location 7))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (curves :storage-buffer :binding 2 :element :vec4)
                 (bands :storage-buffer :binding 3 :element :uint)
                 (shadow-map :depth-texture-2d :binding 8)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((coverage (slug-coverage em bounds glyph curves bands))
         (alpha (* (swizzle ink :w) coverage))
         (camera (swizzle camera-position :xyz))
         (eye (normalize (- camera world)))
         ;; Lettering is seen from the side it lies on, whichever way its
         ;; axes wind.
         (face (normalize (+ (swizzle facing :xyz) (vec3 0.0 0.00001 0.0))))
         (n (* face (- (* 2.0 (step 0.0 (dot face eye))) 1.0)))
         (sun (swizzle sun-direction :xyz))
         (gi-uv (* (swizzle world :xz) (swizzle world-gi :xy)))
         (gi-sample (sample-level sky-gi linear-repeat gi-uv 0.0))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb sun (swizzle world-gi :z) 0.015))
         (opp-h (horizon-at ha hb (* -1.0 sun)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         (direct (* (sun-lit shadow-map shadow-compare world 0.15 0.5) h-lit))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (indirect (world-sky-indirect (swizzle ambient :xyz)
                                       (swizzle sun-diffuse :xyz) sun
                                       (swizzle sky-sun :xyz) overcast n
                                       gi-sample (swizzle canopy-info :y)
                                       (swizzle canopy-info :z)
                                       (swizzle world-gi :z)
                                       (swizzle world-gi :w) h-lit opp-h
                                       (default-bounce-albedo world relief)
                                       direct 0.0))
         (light (+ indirect
                   (* (swizzle sun-diffuse :xyz) direct
                      (clamp (dot n sun) 0.0 1.0))
                   (lamp-light lamp lamp-color world n)))
         (paint (srgb (swizzle ink :xyz)))
         (lit (hazed (* paint light) world camera
                     fog-color (swizzle sky-sun :xyz) relief))
         ;; A label is light, a little over the scene's white so the tone
         ;; curve keeps its colour.
         (shaded (mix lit (* paint 1.8) (swizzle facing :w))))
    ;; Where a quad covers nothing it leaves the scene's motion alone.
    (when (< alpha 0.002)
      (discard))
    (set-output color (vec4 (* shaded alpha) alpha))
    (set-output motion (- (clip-uv then) (clip-uv here)))))

(define-shader-program world-text
  :vertex world-text-vertex
  :fragment world-text-fragment)

;;; -- temporal resolve and presentation ------------------------------------

;;; As in the NHAL demo: follow the nearest surface's motion back into the
;;; history, fetch it through a Catmull-Rom filter, clamp it to this frame's
;;; neighbourhood in YCoCg, and blend.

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

(define-shader-abstraction neighbourhood (extreme scene centre size)
  (let ((taps (loop for dy in '(-1.0 0.0 1.0)
                    append (loop for dx in '(-1.0 0.0 1.0)
                                 collect `(rgb-to-ycocg
                                           (swizzle
                                            (texel-load ,scene
                                                        (scene-texel ,centre
                                                                     ,dx ,dy
                                                                     ,size))
                                            :rgb))))))
    (reduce (lambda (a b) `(,extreme ,a ,b)) taps)))

(define-shader-function motion-tap (motion depth)
  (vec3 (swizzle motion :x) (swizzle motion :y) (swizzle depth :x)))

(define-shader-function nearer (a b)
  (mix a b (step (swizzle a :z) (swizzle b :z))))

(define-shader-abstraction nearest-motion (motion depth centre size)
  (let ((taps (loop for dy in '(-1.0 0.0 1.0)
                    append (loop for dx in '(-1.0 0.0 1.0)
                                 collect `(motion-tap
                                           (texel-load ,motion
                                                       (scene-texel ,centre
                                                                    ,dx ,dy
                                                                    ,size))
                                           (texel-load ,depth
                                                       (scene-texel ,centre
                                                                    ,dx ,dy
                                                                    ,size)))))))
    (reduce (lambda (a b) `(nearer ,a ,b)) taps)))

(define-shader-abstraction catmull-rom-taps (texture sampler w0 w12 w3 at0 at12 at3)
  (flet ((tap (x y wx wy)
           `(* (swizzle (sample ,texture ,sampler
                                (vec2 (swizzle ,x :x) (swizzle ,y :y)))
                        :rgb)
               (* (swizzle ,wx :x) (swizzle ,wy :y)))))
    `(/ (+ ,(tap at12 at0 w12 w0) ,(tap at0 at12 w0 w12)
           ,(tap at12 at12 w12 w12) ,(tap at3 at12 w3 w12)
           ,(tap at12 at3 w12 w3))
        (+ (* (swizzle ,w12 :x) (swizzle ,w0 :y))
           (* (swizzle ,w0 :x) (swizzle ,w12 :y))
           (* (swizzle ,w12 :x) (swizzle ,w12 :y))
           (* (swizzle ,w3 :x) (swizzle ,w12 :y))
           (* (swizzle ,w12 :x) (swizzle ,w3 :y))))))

;;; The history's clamp and the motion it follows belong to the scene texel
;;; an output pixel falls in, and the resolve draws four output pixels or
;;; more to each: gathered there, the nine taps of colour, motion, and depth
;;; were taken four times over.  So the neighbourhood is gathered once a
;;; scene texel, into two targets: the low and high YCoCg bounds, with the
;;; nearest surface's motion in their fourth lanes, x and y.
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
         (motion (nearest-motion scene-motion scene-depth centre size)))
    (set-output low (vec4 (neighbourhood min scene centre size)
                          (swizzle motion :x)))
    (set-output high (vec4 (neighbourhood max scene centre size)
                           (swizzle motion :y)))))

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

(define-shader resolve-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (scene :texture-2d :binding 0)
                 (bounds-low :texture-2d :binding 1)
                 (bounds-high :texture-2d :binding 2)
                 (history :texture-2d :binding 3)
                 (linear-clamp :sampler :binding 0)))
  (let* ((size (swizzle temporal :xy))
         (here (ndc-uv (+ ndc (swizzle temporal :zw))))
         (centre (scene-texel (floor (* here size)) 0.0 0.0 size))
         (half-tex (/ (vec2 0.5 0.5) size))
         (fresh-uv (* (clamp here half-tex (- (vec2 1.0 1.0) half-tex))
                      (swizzle scene-extent :xy)))
         (fresh (swizzle (sample scene linear-clamp fresh-uv) :rgb))
         (below (texel-load bounds-low centre))
         (above (texel-load bounds-high centre))
         (low (swizzle below :xyz))
         (high (swizzle above :xyz))
         ;; temporal-blend y set ignores motion: a renderer probe.
         (motion (* (vec2 (swizzle below :w) (swizzle above :w))
                    (- 1.0 (swizzle temporal-blend :y))))
         (then-uv (+ (ndc-uv ndc) motion))
         (inside (* (step 0.0 (swizzle then-uv :x))
                    (step (swizzle then-uv :x) 1.0)
                    (step 0.0 (swizzle then-uv :y))
                    (step (swizzle then-uv :y) 1.0)))
         (output-size (swizzle temporal-blend :zw))
         (position (* then-uv output-size))
         (middle (+ (floor (- position (vec2 0.5 0.5))) (vec2 0.5 0.5)))
         (f (- position middle))
         (w0 (* f (+ (vec2 -0.5 -0.5) (* f (- (vec2 1.0 1.0) (* f 0.5))))))
         (w1 (+ (vec2 1.0 1.0) (* f (* f (+ (vec2 -2.5 -2.5) (* f 1.5))))))
         (w2 (* f (+ (vec2 0.5 0.5) (* f (- (vec2 2.0 2.0) (* f 1.5))))))
         (w3 (* f (* f (- (* f 0.5) (vec2 0.5 0.5)))))
         (w12 (+ w1 w2))
         (at0 (/ (- middle (vec2 1.0 1.0)) output-size))
         (at3 (/ (+ middle (vec2 2.0 2.0)) output-size))
         (at12 (/ (+ middle (/ w2 w12)) output-size))
         (remembered (ycocg-to-rgb
                      (clamp (rgb-to-ycocg
                              (catmull-rom-taps history linear-clamp
                                                w0 w12 w3 at0 at12 at3))
                             low high)))
         (speed (clamp (* (sqrt (dot motion motion)) 48.0) 0.0 1.0))
         ;; Where nothing moves, a frame's sample at an edge differs from
         ;; the history by about half the edge's contrast, so the share it
         ;; is given is how far the picture there steps each frame.  Half
         ;; the share for a pixel still to within a quarter of one leaves
         ;; still edges calm; anything moving takes the whole of it.
         (moved (* motion output-size))
         (fresh-share (if (> (swizzle temporal-blend :x) 0.5)
                          1.0
                          (* (swizzle temporal-blend :x)
                             (mix 0.5 1.0
                                  (smoothstep 0.05 0.25
                                              (sqrt (dot moved moved)))))))
         (weight (max (- 1.0 (* (- 1.0 fresh-share)
                                (- 1.0 (* speed 0.35))))
                      (- 1.0 inside))))
    (set-output color (vec4 (mix remembered fresh weight) 1.0))))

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
      (sun-glare :vec4))))         ; the sun's uv, its visibility, aspect

;;; Auto-exposure, on the GPU alone: 256 wide taps of the resolved image,
;;; log-averaged, ease the stored exposure toward mid-grey -- clamped to
;;; about a stop either way so night stays night, and faster down than up,
;;; like eyes.  As MetalRenderer::update_exposure, without the readback.
(define-shader exposure-compute
    (:stage :compute
     :workgroup-size (256 1 1)
     :inputs ((local :uint :built-in :local-invocation-index))
     :shared ((brightness :float 256))
     :resources ((image :texture-2d :binding 0)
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
         (luminance (dot c (vec3 0.2126 0.7152 0.0722))))
    (set-shared-element brightness local (log (max luminance 0.0001)))
    (workgroup-barrier)
    (when (= local (uint 0))
      (let* ((sum (counted-fold (index (uint 256) total 0.0)
                    (+ total (shared-element brightness index))))
             (average (exp (/ sum 256.0)))
             (old (buffer-element exposure (uint 0)))
             ;; Keep sunlit snowfields genuinely HDR-bright white (floor 1.05
             ;; prevents snow metering down to mid-grey) while forests and
             ;; night adapt freely.
             (target (clamp (/ 0.25 average) 1.05 2.15))
             (rate (if (< target old) 0.10 0.04)))
        (when (> average 0.00015)
          (set-buffer-element exposure (uint 0)
                              (+ old (* (- target old) rate))))))))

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
    '((eye :vec4)                  ; camera position
      (ray-forward :vec4)
      (ray-right :vec4)            ; right * tan(fov / 2) * aspect
      (ray-up :vec4)               ; up * tan(fov / 2)
      (occlusion :vec4)            ; radius m, strength, near m, far m
      (shafts :vec4)               ; reach m, extinction / m, steps, 0
      (shaft-color :vec4)          ; linear sun colour times strength
      (blur :vec4)                 ; texel step x, y; active half size zw
      (scene-extent :vec4))))      ; active/cap UV scale xy, inv cap size zw

(define-shader-function view-ray (uv forward right up)
  (normalize (+ forward (* right (- (* 2.0 (swizzle uv :x)) 1.0))
                (* up (- 1.0 (* 2.0 (swizzle uv :y)))))))

;;; Reversed-Z perspective: near maps to 1, far to 0.
(define-shader-function view-depth (z near far)
  (/ (* near far) (+ (* z (- far near)) near)))

(define-shader-function depth-position (uv z eye forward right up near far)
  (let* ((ray (view-ray uv forward right up)))
    (+ eye (* ray (/ (view-depth z near far) (dot ray forward))))))

;;; -- inside local water ----------------------------------------------------
;;;
;;; The surface is transparent and does not write scene depth. Grade the
;;; opaque ray only as far as it travels under water, rather than fogging
;;; the sky behind the interface as if it lay kilometres below the sea.
;;; All of this precedes temporal resolve, including the near-plane split.

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *submersion*
    '((surface :vec4))))           ; local camera level, near, far, 0

;;; Level and depth at a world point. Invert the same six Gerstner trains
;;; as the CPU query; fresh water uses its own sheet, not the sea datum.
;;; The near-plane query is only needed while the lens crosses the surface.
(define-shader-abstraction local-water (xz)
  `(let* ((at ,xz)
          (grid (/ at (vec2 (swizzle scale :x) (swizzle scale :z))))
          (extent (swizzle size :xy))
          (sheet (sheet-between water-levels grid extent))
          (level (* (swizzle sheet :x) (swizzle scale :y)))
          (depth (- level (* (height-between bottom-heights grid extent)
                             (swizzle scale :y))))
          (share (sea-share (swizzle sheet :y) depth))
          (rest (counted-fold (i (if (> share 0.0) (uint 6) (uint 0))
                                rest at)
                  (- at (* (swizzle (sea-offset rest 0.0 0.01) :xz)
                            share))))
          (height (only-where (> share 0.0) 0.0
                    (* (swizzle (sea-offset rest 0.0 0.01) :y) share))))
     (vec2 (+ level height) (+ depth height))))

(define-shader underwater-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (submersion :uniform-block :binding 2
                             :members #.*submersion*)
                 (sea :uniform-block :binding 3 :members #.*sea*)
                 (image :texture-2d :binding 0)
                 (scene-depth :depth-texture-2d :binding 1)
                 (bottom-heights :texture-2d :binding 2)
                 (water-levels :texture-2d :binding 11)
                 (flow :texture-2d :binding 12)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)
                 (nearest-clamp :sampler :binding 2)))
  (let* ((eye (swizzle camera-position :xyz))
         (forward (swizzle view-forward :xyz))
         ;; Undo the scene's NDC jitter, as the sky's view ray does.
         (looking (- (vec2 (- (* 2.0 (swizzle uv :x)) 1.0)
                            (- 1.0 (* 2.0 (swizzle uv :y))))
                      (swizzle temporal :zw)))
         (ray (normalize (+ forward
                             (* (swizzle view-right :xyz)
                                (swizzle looking :x))
                             (* (swizzle view-up :xyz)
                                (swizzle looking :y)))))
         (along (max (dot ray forward) 0.01))
         (near (swizzle surface :y))
         (far (swizzle surface :z))
         (camera-depth (- (swizzle surface :x) (swizzle eye :y)))
         (lens (+ eye (* ray (/ near along))))
         (lens-water
           (only-where (< (abs camera-depth) 1.5)
               (vec2 (swizzle surface :x) 1.0)
             (local-water (swizzle lens :xz))))
         (lens-depth (- (swizzle lens-water :x) (swizzle lens :y)))
         (wet (* (smoothstep -0.025 0.025 lens-depth)
                  (smoothstep 0.0 0.025 (swizzle lens-water :y))))
         (tex-uv (* uv (swizzle scene-extent :xy)))
         (z (swizzle (sample-level scene-depth nearest-clamp tex-uv 0.0) :x))
         (distance (min 80.0 (/ (view-depth z near far) along)))
         ;; One refinement of the upward exit against the local, wavy
         ;; sheet. A downward ray ends at opaque geometry (or extinction),
         ;; not at the far-plane depth of an absent surface fragment.
         (exit-distance
           (only-where (> (swizzle ray :y) 0.02) 80.0
             (let* ((first (clamp (/ camera-depth (swizzle ray :y))
                                  0.0 80.0))
                    (at (+ eye (* ray first)))
                    (water (local-water (swizzle at :xz))))
               (clamp (/ (- (swizzle water :x) (swizzle eye :y))
                          (swizzle ray :y))
                       0.0 80.0))))
         (entry (max 0.0 (/ (- 0.0 camera-depth)
                            (max (- 0.0 (swizzle ray :y)) 0.001))))
         (path (max 0.0 (- (min distance exit-distance) entry)))
         (field-uv (/ (+ (/ (swizzle lens :xz)
                            (vec2 (swizzle scale :x) (swizzle scale :z)))
                         (vec2 0.5 0.5))
                      (swizzle size :xy)))
         (moving (swizzle (sample-level flow linear-repeat field-uv 0.0)
                           :xyz))
         (speed (sqrt (dot (swizzle moving :xy) (swizzle moving :xy))))
         (running (smoothstep 0.02 0.12 speed))
         (rapids (rapid (max (- 0.0 (swizzle moving :z)) 0.0)))
         (through (exp (* (water-extinction running rapids) (- 0.0 path))))
         (light (swizzle sun-direction :xyz))
         (down-light (exp (/ (* -0.12 (max camera-depth 0.0))
                             (max (swizzle light :y) 0.3))))
         ;; A restrained forward-scattering lobe (HG, g = 0.35) gives the
         ;; murk a direction toward the light rather than a flat green
         ;; screen. Ambient remains isotropic; this also follows the moon.
         (phase (+ 0.5 (* 0.5 (/ 0.8775
                                  (expt (max 0.4225
                                             (- 1.1225 (* 0.7 (dot ray light))))
                                         1.5)))))
         (scatter (* (mix (vec3 0.015 0.055 0.035)
                            (vec3 0.025 0.06 0.026) running)
                      (+ (* (swizzle ambient :xyz) 1.4)
                         (* (swizzle sun-diffuse :xyz) down-light phase
                            (max (swizzle light :y) 0.0)))))
         (seen (swizzle (sample-level image linear-clamp tex-uv 0.0) :xyz))
         (submerged (+ (* seen through)
                        (* scatter (- (vec3 1.0 1.0 1.0) through)))))
    (set-output color (vec4 (mix seen submerged wet) 1.0))))

(define-shader-program underwater
  :vertex present-vertex
  :fragment underwater-fragment)

(define-shader-function interleaved-noise (pixel)
  (fract (* 52.9829189 (fract (+ (* 0.06711056 (swizzle pixel :x))
                                 (* 0.00583715 (swizzle pixel :y)))))))

;;; Alchemy-style obscurance over a jittered spiral of depth taps: crevices,
;;; trunk bases, and the floor of the sward darken by how much nearby
;;; geometry leans over them.
(define-shader-abstraction depth-tangent (at-uv step)
  `(let* ((minus-uv (- ,at-uv ,step))
          (plus-uv (+ ,at-uv ,step))
          (zm (swizzle (sample scene-depth nearest-clamp
                               (* (clamp minus-uv (vec2 0.0 0.0) uv-max)
                                  uv-scale))
                       :x))
          (zp (swizzle (sample scene-depth nearest-clamp
                               (* (clamp plus-uv (vec2 0.0 0.0) uv-max)
                                  uv-scale))
                       :x))
          (dm (abs (- (view-depth zm near far) depth)))
          (dp (abs (- (view-depth zp near far) depth)))
          (ahead (<= dp dm))
          (at (if ahead plus-uv minus-uv))
          (sample-z (if (> (min dm dp) radius) z (if ahead zp zm)))
          (p (depth-position at sample-z camera forward right up near far)))
     (if ahead (- p position) (- position p))))

(define-shader gtao-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((color :vec4 :location 0))
     :resources ((post :uniform-block :binding 0 :members #.*post*)
                 (scene-depth :depth-texture-2d :binding 0)
                 (nearest-clamp :sampler :binding 2)))
  (let* ((forward (swizzle ray-forward :xyz))
         (right (swizzle ray-right :xyz))
         (up (swizzle ray-up :xyz))
         (camera (swizzle eye :xyz))
         (near (swizzle occlusion :z))
         (far (swizzle occlusion :w))
         (uv-scale (swizzle scene-extent :xy))
         (uv-max (- (vec2 1.0 1.0) (* (swizzle blur :xy) 0.5)))
         ;; Snap to the exact centre of full-res texel (2*hx, 2*hy): the half-res
         ;; texel centre falls directly on the boundary between two full-res
         ;; depth texels, which otherwise makes depth-tangent collapse to zero.
         (sample-uv (* (+ (* (floor (swizzle pixel :xy)) 2.0)
                          (vec2 0.5 0.5))
                       (swizzle blur :xy)))
         (z (swizzle (sample scene-depth nearest-clamp
                             (* (clamp sample-uv (vec2 0.0 0.0) uv-max)
                                uv-scale))
                     :x))
         (depth (view-depth z near far))
         ;; Skip the sky completely; every horizon pixel otherwise runs the
         ;; tangent reconstruction and all ten spiral taps for nothing.
         (ao
           (only-where (> z 0.000001) 1.0
             (let* ((position (depth-position sample-uv z camera forward right
                                              up near far))
                    ;; Close to the eye the radius would span most of the frame,
                    ;; its taps each a cache miss of their own; it shrinks there
                    ;; to a twelfth of the frame's height, and the obscurance
                    ;; with it.
                    (reach-up (/ (swizzle occlusion :x)
                                 (* 2.0 depth (sqrt (dot up up)))))
                    (radius (* (swizzle occlusion :x)
                               (min 1.0 (/ 0.083 reach-up))))
                    (dx (depth-tangent sample-uv (vec2 (swizzle blur :x) 0.0)))
                    (dy (depth-tangent sample-uv (vec2 0.0 (swizzle blur :y))))
                    (face (cross3 dx dy))
                    (normal (normalize (if (> (dot face forward) 0.0)
                                           (* -1.0 face) face)))
                    (uv-radius (* (/ radius (* 2.0 depth))
                                  (vec2 (/ 1.0 (sqrt (dot right right)))
                                        (/ 1.0 (sqrt (dot up up))))))
                    (jitter (interleaved-noise (swizzle pixel :xy)))
                    (bias (+ 0.02 (* 0.002 depth)))
                    (obscurance
                      (counted-fold (i (uint 10) total 0.0)
                        (let* ((angle (* 6.2831853
                                         (+ jitter (* (float i) 0.618034))))
                               (r-jitter (fract (+ jitter
                                                   (* (float i) 0.7548776))))
                               (reach (expt (/ (+ (float i) 0.25
                                                  (* 0.75 r-jitter))
                                               10.0)
                                            0.7))
                               (tap-uv (+ sample-uv
                                          (* (vec2 (cos angle) (sin angle))
                                             (* uv-radius reach))))
                               (tap-z (swizzle (sample scene-depth nearest-clamp
                                                       (* (clamp tap-uv
                                                                 (vec2 0.0 0.0)
                                                                 uv-max)
                                                          uv-scale))
                                               :x))
                               (tap (depth-position tap-uv tap-z camera forward
                                                    right up near far))
                               (to-tap (- tap position))
                               (lean (/ (* (max 0.0 (- (dot to-tap normal)
                                                       bias))
                                           radius)
                                        (max (dot to-tap to-tap) 0.01))))
                          (+ total (if (> tap-z 0.000001)
                                       (* lean (- 1.0 (smoothstep
                                                       (* 0.25 radius radius)
                                                       (* radius radius)
                                                       (dot to-tap to-tap))))
                                       0.0))))))
               (clamp (- 1.0 (/ (* (swizzle occlusion :y) obscurance) 10.0))
                      0.0 1.0)))))
    ;; Carry linear depth in the green channel so the full-res bilateral
    ;; upsample reads depth alongside occlusion in one tap.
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
                    (centre (view-depth z near far))
                    (inv-c (/ 1.0 (max centre 0.001)))
                    (inv-half (swizzle blur :xy))
                    (half-max (- (swizzle blur :zw) (vec2 0.5 0.5)))
                    ;; Each half-res texel (hx, hy) sits at full-res pixel
                    ;; (2*hx, 2*hy), so full-res pixel (fx, fy) maps to
                    ;; (fx / 2, fy / 2) in half-res index space.
                    (pos (* (- (swizzle pixel :xy) (vec2 0.5 0.5)) 0.5))
                    (cell (floor (+ pos (vec2 0.5 0.5))))
                    (off (- pos cell))
                    ;; Carry (weighted ao, weight sum, closest rel depth,
                    ;; closest ao) across the 3x3 half-res neighbourhood.
                    (acc
                      (counted-fold (k (uint 9) state
                                     (vec4 0.0 0.0 1.0e9 1.0))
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
                               (spatial (/ 1.0 (+ 1.0 (* 1.5
                                                         (dot delta delta)))))
                               (rel (* (abs (- (swizzle tap :y) centre)) inv-c))
                               (same (clamp (- 1.0 (* 8.0 rel)) 0.0 1.0))
                               (w (* spatial same))
                               (closer (< rel (swizzle state :z))))
                          (vec4 (+ (swizzle state :x) (* w (swizzle tap :x)))
                                (+ (swizzle state :y) w)
                                (if closer rel (swizzle state :z))
                                (if closer (swizzle tap :x)
                                    (swizzle state :w)))))))
               (if (> (swizzle acc :y) 0.001)
                   (/ (swizzle acc :x) (swizzle acc :y))
                   (swizzle acc :w))))))
    (set-output color (vec4 0.0 0.0 0.0 (- 1.0 ao)))))

(define-shader-program gtao-apply
  :vertex present-vertex
  :fragment gtao-apply-fragment)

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
         (depth (view-depth surface (swizzle occlusion :z)
                            (swizzle occlusion :w)))
         (jitter (interleaved-noise (swizzle pixel :xy)))
         (steps (swizzle shafts :z))
         (dt (/ (swizzle shafts :x) steps))
         (sigma (swizzle shafts :y))
         (clip-eye (* view-proj (vec4 camera 1.0)))
         (clip-ray (* view-proj (vec4 ray 0.0)))
         (near-eye (sun-map-coordinate sun-view camera))
         (near-ray (sun-map-direction sun-view ray))
         (far-eye (sun-map-coordinate sun-view-far camera))
         (far-ray (sun-map-direction sun-view-far ray))
         (fading (exp (* -1.0 sigma dt)))
         ;; The light gathered, whether the march has ended, and how much
         ;; of the light at this step reaches the eye.
         (march
           (counted-fold (i (uint steps) state
                          (vec3 0.0 0.0 (exp (* -1.0 sigma jitter dt)))
                          :until (> (swizzle state :y) 0.5))
             (let* ((distance (* (+ (float i) jitter) dt))
                    (c (+ clip-eye (* clip-ray distance)))
                    (beyond (or (<= (swizzle c :w) 0.0)
                                (< (/ (swizzle c :z) (swizzle c :w)) surface)))
                    (lit (sun-lit-once-at shadow-map shadow-compare
                                          (+ near-eye (* near-ray distance))
                                          (+ far-eye (* far-ray distance))
                                          (+ camera (* ray distance)) 1.86)))
               (if beyond (vec3 (swizzle state :x) 1.0 (swizzle state :z))
                   (vec3 (+ (swizzle state :x) (* lit (swizzle state :z)))
                         0.0 (* (swizzle state :z) fading))))))
         (scatter (* (swizzle march :x) sigma dt))
         (mu (dot ray (normalize (swizzle sun-direction :xyz))))
         (g 0.60)
         (phase (/ (- 1.0 (* g g))
                   (* 4.0 3.14159265
                      (expt (- (+ 1.0 (* g g)) (* 2.0 g mu)) 1.5)))))
    (set-output color (vec4 (* (swizzle shaft-color :xyz) (* phase scatter))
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
         (centre (view-depth z near far))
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
    '((streak :vec4))))            ; share of a frame's motion, longest
                                   ; streak in output pixels, most taps,
                                   ; output pixels a tap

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
         (share (swizzle streak :x))
         (longest (swizzle streak :y))
         ;; The jittered scene drew what lies at uv this far over.
         (jittered (* (swizzle temporal :zw) (vec2 0.5 -0.5)))
         (centre (scene-texel (floor (* (+ uv jittered) scene-size)) 0.0 0.0
                              scene-size))
         (depth (max (swizzle (texel-load scene-depth centre) :x) 1e-7))
         (motion (* (swizzle (texel-load scene-motion centre) :xy)
                    (* output-size share)))
         (extent (sqrt (dot motion motion)))
         (reach (min extent longest))
         (span (* motion (/ reach (max extent 0.0001))))
         (taps (uint (clamp (floor (/ reach (swizzle streak :w)))
                            0.0 (swizzle streak :z))))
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
         (outset (clamp (vec3 out-r out-g out-b)
                        (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0)))
         ;; Blender AgX Punchy Look (power 1.34 + clean chroma 1.24): turns
         ;; flat AgX base film into crisp cinematic contrast with deep shadows,
         ;; vivid sky/ice hues, and pure bright white highlights.
         (punchy (vec3 (expt (swizzle outset :x) 1.34)
                       (expt (swizzle outset :y) 1.34)
                       (expt (swizzle outset :z) 1.34)))
         (p-luma (dot punchy (vec3 0.2126 0.7152 0.0722)))
         (sat (clamp (mix (vec3 p-luma p-luma p-luma) punchy 1.24)
                     (vec3 0.0 0.0 0.0) (vec3 1.0 1.0 1.0))))
    ;; Decode from display-encoded AgX Punchy back to linear so present's
    ;; gamma-encode preserves exact contrast.
    (vec3 (expt (swizzle sat :x) 2.2)
          (expt (swizzle sat :y) 2.2)
          (expt (swizzle sat :z) 2.2))))

(define-shader-function gamma-encode (c)
  (vec3 (expt (swizzle c :x) 0.4545454) (expt (swizzle c :y) 0.4545454)
        (expt (swizzle c :z) 0.4545454)))

;;; Present: snow-aware adapted HDR exposure, soft HDR bloom, AgX filmic
;;; tonemapping, crisp Nordic cool-shadow / clean-white-highlight punch,
;;; vibrance, subtle animated grain, and light vignette.
(define-shader present-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((present :uniform-block :binding 0 :members #.*present*)
                 (exposure :storage-buffer :binding 1 :element :float)
                 (image :texture-2d :binding 0)
                 (bloom :texture-2d :binding 1)
                 (linear-clamp :sampler :binding 0)))
  (let* ((adapted (* (buffer-element exposure (uint 0)) (swizzle grade :x)))
         (lit (swizzle (sample image linear-clamp uv) :rgb))
         ;; A crisp solar halo when looking directly toward the sun.
         (from-sun (* (- uv (swizzle sun-glare :xy))
                      (vec2 (swizzle sun-glare :w) 1.0)))
         (veil (* (vec3 1.0 0.94 0.82)
                  (* (exp (* -3.2 (sqrt (dot from-sun from-sun)))) 0.16
                     (swizzle sun-glare :z))))
         (exposed (+ (* lit adapted) (* veil adapted)))
         ;; The bright pass saw the exposed scene, so HDR bloom adds cleanly
         ;; in the same linear units before AgX tonemapping.
         (glowing (if (> (swizzle grade :w) 0.0)
                      (+ exposed (* (swizzle (sample bloom linear-clamp uv)
                                             :rgb)
                                    (* 0.52 (swizzle grade :w))))
                      exposed))
         (display (gamma-encode (aces glowing)))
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
         (grained (+ vibrant (vec3 speck speck speck)))
         (centred (* (- uv (vec2 0.5 0.5)) (vec2 1.0 0.72)))
         (vignette (- 1.0 (* 0.08 (smoothstep 0.24 0.74
                                              (dot centred centred)))))
         (final (clamp (* grained vignette) (vec3 0.0 0.0 0.0)
                       (vec3 1.0 1.0 1.0))))
    (set-output color (vec4 (mix (srgb final) final (swizzle grade :y)) 1.0))))

(define-shader-program present
  :vertex present-vertex
  :fragment present-fragment)
