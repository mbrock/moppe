;;; -- draw lists and meshes ------------------------------------------------

;;; A streamed vertex is eleven words: position, normal, uv as floats, then
;;; RGBA8 colour, four flag bytes (lit, fogged, wind, flutter), and four
;;; bytes of what the surface is made of (render::Surface: metallic,
;;; roughness, clear coat, and sheen above a flag that it is a material).
;;; The rows below are the layout's one statement: CMake reads them into
;;; the header whose static_asserts hold render::Vertex to them
;;; (renderer/core/resources.cc), so a field moved on one side stops the build.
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
      (normal-z :vec4))))           ; w: optical coverage of the shell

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
               (finish-extra :vec3 :location 8)) ; coat roughness, AO, coverage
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
         (eye (swizzle camera-position :xyz))
         (prev-eye (swizzle previous-camera-position :xyz))
         (placed-rel (swizzle (* model local) :xyz))
         (placed (+ placed-rel eye))
         (windy (> (swizzle normal-y :w) 0.5))
         (position (if windy (in-wind placed bend flutter time) placed))
         (pos-rel (if windy (+ placed-rel (- position placed)) placed-rel))
         (prev-rel (swizzle (* previous-model local-before) :xyz))
         (previous (+ prev-rel prev-eye))
         (before (if windy (in-wind previous bend flutter (swizzle relief :z))
                     previous))
         (before-rel (if windy (+ prev-rel (- before previous)) prev-rel))
         (current (* view-proj (vec4 pos-rel 1.0))))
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
                (vec3 (/ (float (logand (shift-right flags (uint 9))
                                        (uint 127))) 127.0)
                      ao (swizzle normal-z :w)))
    ;; Bit 8 carries fog. Lit values above 1 carry wear;
    ;; lit above 1 is a weathered film, worn (lit - 2) / 253, which the
    ;; fourth lane carries as one more than its wear.
    (set-output shading (vec4 (min (* 255.0 (byte-of flags (uint 0.0))) 1.0)
                              (float (logand (shift-right flags (uint 8)) (uint 1)))
                              (- flutter (* is-material (byte-of flags (uint 24.0))))
                              (* (step 1.5 (* 255.0 (byte-of flags
                                                             (uint 0.0))))
                                 (+ 1.0 (/ (- (* 255.0 (byte-of flags
                                                                (uint 0.0)))
                                              2.0)
                                           253.0)))))
    (set-output here current)
    (set-output then (* previous-view-proj (vec4 before-rel 1.0)))
    (set-output made (vec4 (byte-of stuff (uint 0.0))
                           (byte-of stuff (uint 8.0))
                           (byte-of stuff (uint 16.0))
                           (byte-of stuff (uint 24.0))))))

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
  (let* ((ix (uint (int (floor (swizzle point :x)))))
         (iy (uint (int (floor (swizzle point :y)))))
         (iz (uint (int (floor (swizzle point :z)))))
         (h (tree-mix (logxor (* ix (uint #x9e3779b9))
                              (* iy (uint #x85ebca6b))
                              (* iz (uint #xc2b2ae35))))))
    (/ (float (logand h (uint #x00ffffff))) 16777216.0)))

;;; Resolve the two mip-filtered slopes in the plane of this surface.
;;; The normalized UV tangents keep the response independent of texel size
;;; and work on mirrored faces as well as rotated building instances.
(define-shader-function relief-normal (n slopes px py tx ty)
  (let* ((hand (if (< (* (swizzle tx :x) (swizzle ty :y))
                        (* (swizzle tx :y) (swizzle ty :x))) -1.0 1.0))
         (tu (* hand (- (* px (swizzle ty :y)) (* py (swizzle tx :y)))))
         (tv (* hand (- (* py (swizzle tx :x)) (* px (swizzle ty :x)))))
         (du (/ tu (max (sqrt (dot tu tu)) 0.00000001)))
         (dv (/ tv (max (sqrt (dot tv tv)) 0.00000001))))
    (normalize (- (- n (* du (swizzle slopes :x))) (* dv (swizzle slopes :y))))))

;;; A single finite warm source projects onto the film over a wet board,
;;; a varnished seat or window glass. Broaden the lobe with the apparent
;;; size of the emitter. Filter the grain's normals in the same footprint
;;; as the solar highlight. The glint is the colour of the light itself.
(define-shader-function lamp-glint (source tint p normal eye coat width)
  (let* ((toward (- (swizzle source :xyz) p))
         (r (swizzle source :w))
         (d2 (dot toward toward)))
    (only-where (and (> coat 0.035) (< d2 (* r r))) (vec3 0.0 0.0 0.0)
      (let* ((light (/ toward (sqrt (max d2 0.0001))))
             (facing (max (dot normal light) 0.0))
             (outward (- (* normal (* 2.0 facing)) light))
             (miss (- 1.0 (min 1.0 (dot eye outward))))
             (a2 (+ 0.009 (* width width 0.36) (/ 0.012 (+ d2 0.05))))
             (tail (+ 1.0 (/ miss a2)))
             (radial (max 0.0 (- 1.0 (/ d2 (max 0.0001 (* r r))))))
             (spec (/ (* 0.17 coat facing radial radial)
                      (* (+ 1.0 d2) a2 tail tail))))
        (* spec (swizzle tint :xyz))))))

(define-shader-abstraction surface-motion (motion base normal roughness
                                          &optional (metal 0.0))
  (if *writing-guides*
      `(progn
         (set-output base-metal (vec4 ,base ,metal))
         (set-output normal-rough (vec4 ,normal ,roughness))
         (set-output motion ,motion))
      `(set-output motion ,motion)))

(define-scene-fragment uber-fragment (:surface :overlay)
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (surface-normal :vec3 :location 1)
              (uv :vec2 :location 2)
              (tint :vec4 :location 3)
              (shading :vec4 :location 4)
              (here :vec4 :location 5)
              (then :vec4 :location 6)
              (made :vec4 :location 7)
              (finish-extra :vec3 :location 8))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (picture :texture-2d :binding 0)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((texel (sample picture linear-repeat uv))
         (relief-tile (< (swizzle shading :z) -0.5))
         (base (* tint (if relief-tile (vec4 (swizzle texel :xxx) 1.0) texel)))
         (foliage (max (swizzle shading :z) 0.0))
         ;; Translucent foliage becomes a stipple of opaque fragments, so
         ;; it needs no sorting and keeps its depth.
         (stippled (* (step 0.001 foliage) (step 0.999 (- 1.0 (swizzle base :w)))))
         (threshold (dither (floor (* world 24.0))))
         ;; Unlit geometry may carry no normal at all, and normalizing
         ;; zero is NaN, which survives even the unlit mix below.
         (face-normal (normalize (+ surface-normal (vec3 0.0 0.00001 0.0))))
         (px (derivative-x world))
         (py (derivative-y world))
         (tx (derivative-x uv))
         (ty (derivative-y uv))
         (n (if relief-tile
                (relief-normal face-normal (* 3.0 (- (swizzle texel :yz) (vec2 0.5 0.5)))
                               px py tx ty)
                face-normal))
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
         (coat-width (min 1.0 (sqrt (+ (* coat-roughness coat-roughness)
                                        variance))))
         (varnish (* (swizzle finish :z) (step 0.5 (swizzle made :w))))
         (film (max (swizzle light-grid :w)
                    (* varnish (- 1.0 (smoothstep 0.16 0.54 coat-width)))))
         (diffuse-light (+ (* indirect (mix 0.18 1.0 ao))
                           (* sun-light lambert)
                           (lamp-light-on lamp lamp-color world n film)))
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
                                     coat-width))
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
         (made-lit (+ (swizzle made-light :xyz)
                      (lamp-glint lamp lamp-color world n eye
                                  varnish coat-width)))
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
    (set-output color
                (vec4 fogged (* (swizzle finish-extra :z)
                                (max (mix (swizzle base :w) opacity
                                          is-material) stippled))))
    (surface-motion (- (clip-uv then) (clip-uv here))
                    albedo n (mix 0.71 (swizzle finish :y) is-material)
                    (* is-material (swizzle finish :x)))))

(define-shader-program uber
  :vertex uber-vertex
  :fragment uber-fragment)
(define-shader-program uber-guided
  :vertex uber-vertex
  :fragment uber-fragment-guided)
(define-shader-program uber-overlay
  :vertex uber-vertex
  :fragment uber-fragment-overlay)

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

