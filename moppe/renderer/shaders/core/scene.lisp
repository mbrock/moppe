;;; -- draw lists and meshes ------------------------------------------------

;;; A streamed vertex is eleven words: position, normal, uv as floats, then
;;; RGBA8 colour, four flag bytes (lit, fogged, wind, flutter), and four
;;; bytes of what the surface is made of (render::Surface: metallic,
;;; roughness, clear coat, and sheen above a flag that it is a material).
;;; The rows below are the layout's one statement: luv-shaderc emits
;;; the header whose static_asserts hold render::Vertex to them
;;; (renderer/core/resources.cc), so a field moved on one side stops the build.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *streamed-vertex*
    '((:stride 11)
      (:history 3)                      ; previous position only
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

(define-shader-abstraction history-first (index)
  `(* ,index (uint ,(vertex-offset :history))))

(define-shader-abstraction vertex-word (vertices first field)
  `(buffer-element ,vertices (+ ,first (uint ,(vertex-offset field)))))

(define-shader-abstraction vertex-float (vertices first field)
  `(bit-cast :float (vertex-word ,vertices ,first ,field)))

(define-shader-function byte-of (word shift)
  (/ (float (logand (shift-right word shift) (uint 255.0))) 255.0))

;;; A field about twelve metres across, moving three metres a second.
;;; A tree samples at its foot so the crown moves as a unit. The same
;;; pressure passes through the meadow and small placed plants.
(define-shader-function wind-pressure (xz time)
  (let* ((air (- (* xz 0.083) (* (vec2 0.83 0.56) (* time 0.249)))))
    (smoothstep 0.13 0.89 (value-noise air))))

;;; Branches ring after a gust. Drive their amplitude and phase with
;;; the local pressure rather than rocking every stem through vertical.
(define-shader-function wind-offset (root world bend flutter time)
  (let* ((pressure (wind-pressure (swizzle root :xz) time))
         (phase (dot (swizzle world :xz) (vec2 0.24 0.37)))
         (bough (sin (+ (* time 3.9) phase (* 2.6 pressure))))
         (flick (sin (+ (* time 8.4) (* phase 4.1)
                        (* (swizzle world :y) 1.9) bough)))
         (lean (* 0.26 bend (+ 0.06 (* pressure (+ 0.87 (* 0.18 bough))))))
         (shake (* 0.11 flutter (+ 0.13 (* 0.87 pressure)))))
    (vec3 (+ (* 0.83 lean) (* (+ (* 0.62 bough) (* 0.44 flick)) shake))
          (* -1.0 (+ (* 0.15 lean) (* 0.10 (abs bough) shake)))
          (+ (* 0.56 lean) (* (- (* 0.47 bough) (* 0.38 flick)) shake)))))

(define-shader-function in-wind (world bend flutter time)
  (+ world (wind-offset world world bend flutter time)))

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *mesh-varyings*
    '((relative :vec3 :location 0)
      (surface-normal :vec3 :location 1)
      (uv :vec2 :location 2)
      (tint :vec4 :location 3)
      (shading :vec4 :location 4)
      (here :vec4 :location 5)
      (then :vec4 :location 6)
      (made :vec4 :location 7)
      (finish-extra :vec3 :location 8)))
  (defparameter *draw*
    '((model :mat4)
      (previous-model :mat4)
      (normal-x :vec4)             ; the model's normal matrix, by columns;
                                   ; w 1 where last frame's vertices are
                                   ; bound beside these
      (normal-y :vec4)             ; w 1 for meshes with wind or streamed lists
      (normal-z :vec4)             ; w: optical coverage of the shell
      (vertex-tint :vec4))))

(define-shader uber-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (relative :vec3 :location 0)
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
         ;; bring only last frame's XYZ triples for their motion.
         (prior (history-first vertex-index))
         (local-before (if (> (swizzle normal-x :w) 0.5)
                           (vec4 (vertex-float vertices-before prior :px)
                                 (vertex-float vertices-before prior :py)
                                 (vertex-float vertices-before prior :pz)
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
    (set-output relative pos-rel)
    (set-output surface-normal
                (+ (* (swizzle normal-x :xyz) (swizzle normal :x))
                   (* (swizzle normal-y :xyz) (swizzle normal :y))
                   (* (swizzle normal-z :xyz) (swizzle normal :z))))
    (set-output uv (vec2 (vertex-float vertices first :u)
                         (vertex-float vertices first :v)))
    (set-output tint
                (vec4 (srgb (* (swizzle vertex-tint :xyz)
                               (vec3 (byte-of packed (uint 0.0))
                                     (byte-of packed (uint 8.0))
                                     (byte-of packed (uint 16.0)))))
                      (byte-of packed (uint 24.0))))
    (set-output finish-extra
                (vec3 (/ (float (logand (shift-right flags (uint 9))
                                        (uint 127))) 127.0)
                      ao (swizzle normal-z :w)))
    ;; Bit 8 carries fog. Lit values above 1 pack a film amount (water
    ;; on a swatch, wear otherwise). Use 1 + amount so dry or pristine
    ;; remains distinguishable from a surface with no film at all.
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
;;; A Principled finish with a physical-scale repeating detail map.
;;; The top half of one atlas holds linear colour and roughness offsets,
;;; the bottom half slopes, relief height and cavity visibility. The bind
;;; coordinates count repeats. Derive the footprint BEFORE wrapping, then
;;; sample within each tile's gutter. See render/surface_detail.cc.
(define-shader-function swatch-uv (uv index)
  ;; Both sheets hold 480 useful texels and 16 of border per side.
  (let* ((structure (>= index 8.0))
         (row (floor (* index 0.25)))
         (column (- index (* row 4.0)))
         (origin (vec2 column (if structure 0.0 row))))
    (* (if structure 0.5 0.25)
       (+ origin (vec2 0.03125 0.03125) (* 0.9375 (fract uv))))))

(define-shader-function swatch-lod (tx ty)
  (let* ((extent (max (dot tx tx) (dot ty ty))))
    (clamp (* 0.72134752 (log (max 1.0 (* 230400.0 extent)))) 0.0 5.0)))

;;; Sessile water. Give every drop a fixed position, radius and drying
;;; threshold in the material's chart. As the film evaporates the drops
;;; shrink individually, leaving a broad sheen below pixel resolution.
;;; XY are the slopes of a rounded cap, Z is its coverage.
(define-shader-function water-beads (coord cells water lod)
  (let* ((point (* coord cells))
         (cell (floor point))
         (seed (hash12 cell))
         (centre (+ (vec2 0.25 0.25)
                    (* 0.50 (vec2 (hash12 (+ cell (vec2 13.0 79.0)))
                                    (hash12 (+ cell (vec2 83.0 3.0)))))))
         (growth (smoothstep 0.0 0.28 (- water (* seed 0.91))))
         (radius (+ 0.045 (* 0.166 growth (fract (* seed 91.0)))))
         (d (/ (- (fract point) centre) radius))
         (rr (dot d d))
         (mask (* growth (- 1.0 (smoothstep 0.47 1.24 rr))
                  (- 1.0 (smoothstep 0.45 2.45 lod)))))
    (vec3 (* d (* -0.78 mask)) mask)))

;;; One bounded parallax step in metres. Project the eye-ray offset back
;;; onto the local patch using its screen-space Jacobian. The sign of
;;; det accounts for mirrored islands. Degenerate triangles get no step.
(define-shader-function relief-offset (n eye px py tx ty height)
  (let* ((dx (cross3 py n))
         (dy (cross3 n px))
         (det (dot px dx))
         (scale (/ height (max 0.32 (dot eye n))))
         (offset (* (/ (* scale (if (< det 0.0) -1.0 1.0))
                       (max (abs det) 0.00000000001))
                    (+ (* tx (dot dx eye)) (* ty (dot dy eye))))))
    (* offset (min 1.0 (/ 0.008 (max 0.00001 (sqrt (dot offset offset))))))))

;;; Test whether the sun reaches the far side of the measured layer of
;;; skin. A shadow cast by the hat or another finger stops transmission.
(define-shader-abstraction thin-light (map compare rel world)
  `(let* ((place (sun-cascade-at (sun-map-coordinate sun-view ,rel)
                                 (sun-map-coordinate sun-view-far ,rel)
                                 ,world 0.032 shadow sun-detail))
          (axis (vec2 0.5 0.1))
          (taps (only-where (> (sun-place-trust place) 0.0) 1.0
                  (shadow-disk ,map ,compare place axis))))
     (* (cloud-lit ,world) (mix 1.0 taps (sun-place-trust place)))))

;;; Diffusion softens the transition into shadow more in red than blue.
;;; Integrate a clamped cosine over a short interval about the smooth
;;; surface normal, widening that interval where the surface bends
;;; sharply. Only diffuse light travels under the skin. Pores still
;;; reflect the sun and sky with their own normal and roughness.
(define-shader-function skin-cosine (n sun lambert nx ny px py)
  (let* ((curvature (sqrt (/ (+ (dot nx nx) (dot ny ny))
                             (max 0.000000001 (+ (dot px px) (dot py py))))))
         (width (* (clamp (+ 0.085 (* 0.0032 curvature)) 0.085 0.52)
                   (vec3 1.0 0.44 0.28)))
         (d (dot n sun))
         (residual (max (vec3 0.0 0.0 0.0) (- width (vec3 (abs d) (abs d) (abs d)))))
         (spread (+ (vec3 (max d 0.0) (max d 0.0) (max d 0.0))
                    (/ (* residual residual) (* width 4.0)))))
    (+ (* lambert (vec3 0.09 0.25 0.38)) (* spread (vec3 0.91 0.75 0.62)))))

;;; The long dimension of a lock runs along V. A longitudinal highlight
;;; therefore widens ACROSS the fibres. Use the same tangent for mirrored
;;; islands and let the lobe die away as a chart goes edge on.
(define-shader-function lock-glint (n eye sun px py tx ty rough)
  (let* ((strand (- (* py (swizzle tx :x)) (* px (swizzle ty :x))))
         (flat (- strand (* n (dot n strand))))
         (dir (/ flat (max 0.0000000001 (sqrt (dot flat flat)))))
         (h (normalize (+ eye sun)))
         (along (dot dir h))
         (width (+ 0.15 (* rough 0.37)))
         (lobe (exp (* -1.0 (/ (* along along) (* width width)))))
         (front (max 0.0 (dot n sun)))
         (facing (max 0.0 (dot n h))))
    (* (dot dir dir) front lobe facing facing)))

;;; The soft grazing response of yarn. Bound visibility as both the eye
;;; and the sun approach the horizon. A wet weave loses most of its fuzz.
(define-shader-function fabric-fuzz (n eye sun rough)
  (let* ((nh (max 0.0 (dot n (normalize (+ eye sun)))))
         (nl (max 0.0 (dot n sun)))
         (nv (max 0.0 (dot n eye)))
         (inv (/ 1.0 (max 0.22 rough)))
         (lobe (* 0.5 (+ 2.0 inv)
                  (expt (max 0.0 (- 1.0 (* nh nh))) (* 0.5 inv)))))
    (/ (* lobe nl) (max 0.05 (* 4.0 (- (+ nl nv) (* nl nv)))))))

(define-shader-abstraction surface-motion (motion base normal roughness
                                          &optional (metal 0.0))
  (if *writing-guides*
      `(progn
         (set-output base-metal (vec4 ,base ,metal))
         (set-output normal-rough (vec4 ,normal ,roughness))
         (set-output motion ,motion))
      `(set-output motion ,motion)))

(defmacro define-mesh-fragment (name roles cutout-p)
  `(define-scene-fragment ,name ,roles
    (:stage :fragment
     :inputs #.*mesh-varyings*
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
  (let* ((camera (swizzle camera-position :xyz))
         (world (+ relative camera))
         (eye (normalize (* -1.0 relative)))
         ;; Plain unlit geometry may carry no surface normal.
         (face-normal (normalize (+ surface-normal (vec3 0.0 0.00001 0.0))))
         ;; At 70 km a float in map space can cover an entire eyelid.
         ;; Compute all gradients before adding the camera's position.
         (px (derivative-x relative))
         (py (derivative-y relative))
         (tx (derivative-x uv))
         (ty (derivative-y uv))
         (nx (derivative-x face-normal))
         (ny (derivative-y face-normal))
         (code (floor (+ 0.5 (* -255.0 (swizzle shading :z)))))
         (relief-tile (> code 254.5))
         (mapped (and (>= code 16.0) (< code 26.0)))
         (solid (and (> code 0.5) (< code 1.5)))
         (skin (and mapped (< code 16.5)))
         (hair (and mapped (> code 16.5) (< code 17.5)))
         (cloth (and mapped (or (and (> code 17.5) (< code 19.5))
                                (and (> code 20.5) (< code 21.5)))))
         (tile (- code 16.0))
         (lod (if mapped (swatch-lod tx ty) 0.0))
         (water (if mapped (clamp (- (swizzle shading :w) 1.0) 0.0 1.0)
                    0.0))
         ;; Wicking concentrates strands into small groups. Warp across
         ;; the flow and keep the longitudinal coordinate unchanged.
         (wet-uv (only-where (and hair (> water 0.01)) uv
                   (+ uv (vec2 (* 0.0039 water
                                  (sin (* 106.81415 (swizzle uv :x)))) 0.0))))
         (below (vec2 0.0 0.5))
         (offset
           (only-where (and mapped (< lod 1.8)) (vec2 0.0 0.0)
             (let* ((map-uv (+ below (swatch-uv wet-uv tile)))
                    (sampled (sample-level picture linear-repeat map-uv lod))
                    (depth (if (= code 24.0) 0.006 0.0008333333))
                    (height (* depth (- (swizzle sampled :z) 0.5)
                               (- 1.0 (smoothstep 0.5 1.8 lod)))))
               (relief-offset face-normal eye px py tx ty height))))
         (coord (swatch-uv (+ wet-uv offset) tile))
         (beads (only-where (and (> water 0.01) (< lod 2.45))
                  (vec3 0.0 0.0 0.0)
                  (water-beads uv (if skin 39.0 (if hair 16.0 26.0))
                               water lod)))
         (drop (swizzle beads :z))
         (glaze (mix (* water (if skin 0.38 0.19)) 0.93 drop))
         (field (only-where mapped (vec4 0.5 0.5 0.5 1.0)
                  (sample-level picture linear-repeat (+ coord below) lod)))
         (paint (only-where mapped (vec4 1.0 1.0 1.0 0.5)
                  (sample-level picture linear-repeat coord lod)))
         (texel (sample picture linear-repeat uv))
         (legacy (if relief-tile (vec4 (swizzle texel :xxx) 1.0) texel))
         (pattern (if mapped (vec4 (* 1.5 (swizzle paint :xyz)) 1.0)
                      (if solid (vec4 1.0 1.0 1.0 1.0) legacy)))
         (base (* tint pattern))
         (foliage (max (swizzle shading :z) 0.0))
         (stippled (step 0.001 foliage))
         (threshold (dither (floor (* world 24.0))))
         (slopes (if mapped (* 2.0 (- (swizzle field :xy)
                                     (vec2 0.5019608 0.5019608)))
                     (* 3.0 (- (swizzle texel :yz) (vec2 0.5 0.5)))))
         ;; A vanishing UV determinant no longer describes two tangent
         ;; directions. Fade their perturbation before the frame flips.
         (det (- (* (swizzle tx :x) (swizzle ty :y))
                 (* (swizzle tx :y) (swizzle ty :x))))
         (chart (if mapped
                    (smoothstep 0.003 0.04
                                (/ (abs det) (max 0.00000000001
                                              (+ (dot tx tx) (dot ty ty)))))
                    1.0))
         (n (if (or mapped relief-tile)
                (relief-normal face-normal
                               (* chart (+ (* slopes (- 1.0 (* 0.68 glaze)))
                                           (swizzle beads :xy)))
                               px py tx ty) face-normal))
         (sun (swizzle sun-direction :xyz))
         (lambert (clamp (dot n sun) 0.0 1.0))
         (half-way (normalize (+ sun eye)))
         (shine (* (smoothstep 0.82 0.98 (swizzle base :w)) (- 1.0 foliage)))
         (rim (* (expt (max (- 1.0 (max (dot n eye) 0.0)) 0.0) 3.0)
                 (+ 0.35 (* 0.65 (max (swizzle n :y) 0.0)))))
         ;; A weathered film (the boat's plywood) shows the glass cloth
         ;; where it is worn through, rougher and with no coat left.
         (worn (if (and (not mapped) (> (swizzle shading :w) 0.5))
                   (worn-film uv (- (swizzle shading :w) 1.0))
                   (vec2 0.0 0.0)))
         (albedo (* (- 1.0 (* 0.13 glaze))
                    (mix (swizzle base :xyz) (vec3 0.27 0.235 0.20)
                         (swizzle worn :x))))
         (dx (derivative-x n))
         (dy (derivative-y n))
         (variance (min 0.18 (* 0.25 (+ (dot dx dx) (dot dy dy)))))
         (base-rough (mix (clamp (+ (swizzle made :y) (swizzle worn :y)
                                      (* 0.8 (- (swizzle paint :w) 0.5)))
                                 0.0 1.0) 0.85 (swizzle worn :x)))
         ;; Skin is dielectric. It carries normal-incidence transmission
         ;; in the byte otherwise reserved for metalness.
         (finish (vec4 (if skin 0.0 (swizzle made :x))
                       (min 1.0 (sqrt (+ (* base-rough base-rough) variance)))
                       (mix (mix (swizzle made :z) 0.05 (swizzle worn :x))
                            1.0 glaze)
                       (swizzle made :w)))
         ;; The rider, the bike, and the props stand in the same sun, mountain
         ;; horizon, valley bounce, and forest canopy as the ground.
         (gi-uv (* (swizzle world :xz) (swizzle world-gi :xy)))
         (gi-sample (read-sky-gi sky-gi linear-repeat gi-uv))
         (ha (sample-level horizon-a linear-repeat gi-uv 0.0))
         (hb (sample-level horizon-b linear-repeat gi-uv 0.0))
         (h-lit (horizon-sun-visibility ha hb sun (swizzle world-gi :z) 0.015))
         (opp-h (horizon-at ha hb (* -1.0 sun)))
         (canopy-info (read-canopy-wall closure linear-repeat gi-uv gi-sample
                                        world-gi))
         ;; A filtered receiver follows the geometric normal. Texture
         ;; relief is sub-millimetre and must not move this shadow query.
         (incidence (clamp (dot face-normal sun) 0.0 1.0))
         ;; One light texel at grazing incidence. Cap the lift on the
         ;; ordinary 26 mm inset so the soles still meet their shadows.
         (lift (min 0.020 (/ (* 0.152 (- 1.0 (* incidence incidence)))
                             (max 1.0 (swizzle sun-detail :w)))))
         (receiver (+ relative (* face-normal lift)))
         (direct (* (sun-lit-relative shadow-map shadow-compare receiver world
                                      (mix 0.18 0.045 incidence) 0.5)
                    h-lit))
         (overcast (smoothstep 0.6 0.95 (swizzle sun-direction :w)))
         (sun-light (* (swizzle sun-diffuse :xyz) direct))
         (thin (if skin (swizzle made :x) 0.0))
         (back (max 0.0 (- 0.0 (dot face-normal sun))))
         (scatter
           (only-where (and (> thin 0.025) (> back 0.015))
             (vec3 0.0 0.0 0.0)
             (let* ((path (* -0.0053 (log (max 0.004 thin))))
                    (ray (min 0.030 (/ path (max 0.48 back))))
                    (exit-point (+ relative (* sun (+ 0.002 ray))))
                    (lit-back (thin-light shadow-map shadow-compare
                                          exit-point world)))
               (* (swizzle sun-diffuse :xyz) (vec3 1.05 0.38 0.16)
                  (* back thin h-lit lit-back)))))
         (coat-roughness (mix (swizzle finish-extra :x)
                              (mix 0.21 0.105 drop)
                              (max glaze (* 0.61 water))))
         (ao (* (swizzle finish-extra :y) (swizzle field :w)))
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
         (cosine (if skin (skin-cosine face-normal sun lambert nx ny px py)
                     (vec3 lambert lambert lambert)))
         ;; Short scatter retains more red light at the transition
         ;; between the sun and the sky under the bill or cheekbone.
         (flesh (if skin
                    (mix (+ (vec3 1.20 1.015 0.925)
                            (* thin (vec3 0.20 0.035 0.006)))
                         (vec3 1.0 1.0 1.0) (* direct lambert))
                    (vec3 1.0 1.0 1.0)))
         (diffuse-light (+ (* indirect (mix 0.18 1.0 ao) flesh)
                           (* sun-light cosine) scatter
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
         ;; The analytic sky reflection assumes an open horizon. Fibres
         ;; on the underside of a beard and the bill of a cap see the
         ;; body and ground. Mask that lobe by the geometric horizon,
         ;; before short-wavelength perturbations and droplet slopes.
         (view-cos (dot face-normal eye))
         (sky-mask
           (if mapped
               (* (mix 0.17 1.0 (smoothstep -0.46 0.33
                                            (swizzle face-normal :y)))
                  (mix 0.16 1.0 (smoothstep 0.0 0.29 view-cos))
                  (if hair 0.65 1.0))
               1.0))
         (made-light (material-light albedo finish n eye sun diffuse-light
                                     (* (swizzle sun-specular :xyz) direct)
                                     (swizzle ambient :xyz)
                                     (swizzle sky-sun :xyz)
                                     (swizzle fog-color :xyz)
                                     (swizzle sun-direction :w)
                                     (swizzle relief :w)
                                     (* sky-mask (mix 0.55 1.0 direct)
                                        (mix 0.30 1.0 sky-open)
                                        (mix 0.15 1.0 ao))
                                     (swizzle base :w)
                                     coat-width))
         ;; See-through, it lets through what its tint and its mirror do
         ;; not stop: drawn blended, the more opaque the more it reflects.
         ;; Unlit colour has no reflection. Its mask alone sets coverage.
         (clear (* is-material (swizzle shading :x)
                   (step (swizzle base :w) 0.99)))
         (opacity (mix (swizzle base :w)
                       (+ (swizzle base :w)
                          (* (swizzle made-light :w)
                             (- 1.0 (swizzle base :w))))
                       clear))
         ;; Blended as src-alpha over what lies behind, the reflection
         ;; must come out undimmed by its own opacity.
         (fibres (only-where hair (vec3 0.0 0.0 0.0)
                   (* (mix albedo (vec3 1.0 0.88 0.72) 0.48)
                      (* 0.21 (lock-glint face-normal eye sun px py tx ty
                                         (swizzle finish :y))))))
         (fuzz (only-where cloth (vec3 0.0 0.0 0.0)
                 (* (mix albedo (vec3 1.0 1.0 1.0) 0.22)
                    (* 0.52 (max 0.0 (- (swizzle made :w) 0.502))
                       (fabric-fuzz n eye sun (swizzle finish :y))))))
         (made-lit (+ (swizzle made-light :xyz) (* sun-light (+ fibres fuzz))
                      (lamp-glint lamp lamp-color world n eye
                                  varnish coat-width)))
         (through (/ made-lit (max opacity 0.05)))
         (lit (mix plain through is-material))
         (shaded (mix albedo lit (swizzle shading :x)))
         (fogged (mix shaded
                      (hazed shaded world camera fog-color
                             (swizzle sky-sun :xyz) relief)
                      (swizzle shading :y))))
    ,@(when cutout-p
        '(
          ;; Section the roof and camera-facing walls in the colour pass only.
          ;; The roof can overhang a balcony. Keep a low sill on the near side.
          (when (> (swizzle view-up :w) 0.0)
            (let* ((centre (representation room-centre))
                   (basis (representation room-plan))
                   (f (swizzle basis :xy))
                   (bounds (swizzle basis :zw))
                   (at (- relative (swizzle centre :xyz)))
                   (height (swizzle at :y))
                   (p (room-local (swizzle at :xz) f))
                   (eye-at (room-local (* -1.0 (swizzle centre :xz)) f))
                   (edge (- (abs p) bounds))
                   (outside (max (swizzle edge :x) (swizzle edge :y)))
                   (near-side (- (max (min eye-at p) (* -1.0 (max eye-at p))) bounds)))
              (when (and (< outside 1.8) (> height 0.48)
                         (or (> height (swizzle centre :w))
                             (and (< outside 0.28)
                                  (> (max (swizzle near-side :x)
                                          (swizzle near-side :y)) -0.24))))
                (discard))))
          (when (> stippled 0.5)
            ;; The botanical atlas preserves leaf area across mip levels at
            ;; alpha 0.42. Stipple only the independent per-vertex fade.
            (when (or (< (swizzle texel :w) 0.42)
                      (< (swizzle tint :w) threshold))
              (discard)))))
    (set-output color
                (vec4 fogged (* (swizzle finish-extra :z)
                                (max (mix (swizzle base :w) opacity
                                          is-material) stippled))))
    (surface-motion (- (clip-uv then) (clip-uv here))
                    albedo n (mix 0.71 (swizzle finish :y) is-material)
                    (* is-material (swizzle finish :x))))))

(define-mesh-fragment uber-fragment (:surface :overlay) t)
;; A discarded pixel needs the surface behind it. Keep retained solid
;; meshes eligible for hidden surface removal on tile renderers.
(define-mesh-fragment opaque-mesh-fragment (:surface) nil)
(define-shader-program opaque-mesh
  :vertex uber-vertex
  :fragment opaque-mesh-fragment)
(define-shader-program opaque-mesh-guided
  :vertex uber-vertex
  :fragment opaque-mesh-fragment-guided)

(define-shader-program uber
  :vertex uber-vertex
  :fragment uber-fragment)
(define-shader-program uber-guided
  :vertex uber-vertex
  :fragment uber-fragment-guided)
(define-shader-program uber-overlay
  :vertex uber-vertex
  :fragment uber-fragment-overlay)

;;; A plume can stack dozens of transparent discs on one pixel. Their
;;; colour is already lit. Keep the same vertex tint, mask, haze and
;;; coverage as the plain unlit case of the mesh shader.
(define-overlay-fragment sprite-fragment
    (:stage :fragment
     :inputs #.*mesh-varyings*
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (picture :texture-2d :binding 0)
                 (linear-repeat :sampler :binding 1)))
  (let* ((pixel (* tint (sample picture linear-repeat uv)))
         (rgb (swizzle pixel :xyz))
         (camera (swizzle camera-position :xyz))
         (fogged (mix rgb (hazed rgb (+ relative camera) camera fog-color
                                 (swizzle sky-sun :xyz) relief)
                      (swizzle shading :y))))
    (set-output color
                (vec4 fogged (* (swizzle finish-extra :z) (swizzle pixel :w))))
    (set-output motion (vec2 0.0 0.0))))

(define-shader-program sprite
  :vertex uber-vertex :fragment sprite-fragment)
(define-shader-program sprite-overlay
  :vertex uber-vertex :fragment sprite-fragment-overlay)

;;; A categorical chart has no intermediate values. The empty cells must
;;; also leave the underlying surface's depth and motion intact. Keep this
;;; out of the lit material shader, which has no need of a second sampler.
(define-scene-fragment raster-fragment (:surface :overlay)
    (:stage :fragment
     :inputs #.*mesh-varyings*
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((picture :texture-2d :binding 0)
                 (nearest-clamp :sampler :binding 2)))
  (let* ((pixel (sample-level picture nearest-clamp uv 0.0))
         (albedo (* (swizzle pixel :xyz) (swizzle tint :xyz)))
         (alpha (* (swizzle pixel :w) (swizzle tint :w))))
    (when (< alpha 0.5) (discard))
    (set-output color (vec4 albedo (swizzle finish-extra :z)))
    (surface-motion (- (clip-uv then) (clip-uv here))
                    albedo (vec3 0.0 1.0 0.0) 1.0)))

(define-shader-program raster
  :vertex uber-vertex
  :fragment raster-fragment)
(define-shader-program raster-guided
  :vertex uber-vertex
  :fragment raster-fragment-guided)
(define-shader-program raster-overlay
  :vertex uber-vertex
  :fragment raster-fragment-overlay)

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
  ;; A skin streams xyz only. Baked casters keep the full vertex stride.
  (let* ((first (if (> (swizzle normal-x :w) 0.5)
                    (* vertex-index (uint 3.0))
                    (vertex-first vertex-index)))
         (local (vec4 (vertex-float vertices first :px)
                      (vertex-float vertices first :py)
                      (vertex-float vertices first :pz)
                      1.0)))
    (set-output clip-position
                (clip (* light-view (* model local)) (vec2 0.0 0.0)))))

(define-shader-program mesh-shadow
  :vertex mesh-shadow-vertex)
