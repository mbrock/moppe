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

;;; -- the sky under nearby crowns ------------------------------------------
;;;
;;; The upper 1024 rows copy the world's map. Below them 256 x 256 cells of
;;; two metres follow the eye. From the ground of each, 32 rays spread evenly
;;; over the cosine-weighted sky climb through four 7 m storeys of foliage.
;;; The land counts as level within a ray's 70 m. The world's horizons cut
;;; off the rays that end in a hill.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *near-bake*
    '((region :vec4))))            ; corner xz, metres; inverse period xz

(define-shader near-canopy-bake-fragment
    (:stage :fragment
     :inputs ((pixel :vec4 :built-in :frag-coord))
     :outputs ((sky :vec4 :location 0))
     :resources ((near-bake :uniform-block :binding 0 :members #.*near-bake*)
                 (sky-gi :texture-2d :binding 0)
                 (horizon-a :texture-2d :binding 1)
                 (horizon-b :texture-2d :binding 2)
                 (foliage :texture-2d :binding 3)
                 (linear-clamp :sampler :binding 0)
                 (linear-repeat :sampler :binding 1)))
  (let* ((px (swizzle pixel :xy))
         (cell (- px (vec2 0.0 1024.0))))
    (if (< (swizzle cell :y) 0.0)
        (set-output sky (sample-level sky-gi linear-repeat (/ px 1024.0) 0.0))
        (when (< (swizzle cell :x) 256.0)
          (let* ((xz (+ (swizzle region :xy) (* 2.0 cell)))
                 (uv (* xz (swizzle region :zw)))
                 (far (sample-level sky-gi linear-repeat uv 0.0))
                 (ha (sample-level horizon-a linear-repeat uv 0.0))
                 (hb (sample-level horizon-b linear-repeat uv 0.0))
                 (seen
                   (counted-fold (ray (uint 32) sum (vec4 0.0 0.0 0.0 0.0))
                     (let* ((k (float ray))
                            (tier (floor (/ k 8.0)))
                            (turn (* 0.7853982 (+ k (* 0.25 tier))))
                            (rise2 (* 0.25 (+ tier 0.5)))
                            (rise (sqrt rise2))
                            (run (sqrt (- 1.0 rise2)))
                            (dir (vec3 (* run (cos turn)) rise
                                       (* run (sin turn))))
                            (hill (horizon-at ha hb dir))
                            (clear (clamp (- (+ tier 1.0) (* 4.0 hill hill))
                                          0.0 1.0))
                            (stride (* (/ 1.0 rise)
                                       (vec2 (swizzle dir :x)
                                             (swizzle dir :z))))
                            (leaves
                              (counted-fold (step (uint 14) depth 0.0)
                                (let* ((h (* 2.0 (+ (float step) 0.5)))
                                       (tap (sample-level foliage linear-clamp
                                              (/ (+ cell (* 0.5 h stride))
                                                 256.0)
                                              0.0)))
                                  (+ depth
                                     (if (< h 7.0) (swizzle tap :x)
                                         (if (< h 14.0) (swizzle tap :y)
                                             (if (< h 21.0) (swizzle tap :z)
                                                 (swizzle tap :w))))))))
                            ;; Two metres of height a step, half a leaf
                            ;; area per metre at full scale.
                            (through (* clear
                                        (exp (/ (* -1.0 leaves) rise)))))
                       (+ sum (vec4 (* dir through) through)))))
                 (bent (normalize (+ (swizzle seen :xyz)
                                     (vec3 0.0 0.001 0.0)))))
            (set-output sky
              (vec4 (encode-signed-byte (swizzle bent :x))
                    (encode-signed-byte (swizzle bent :z))
                    (/ (swizzle seen :w) 32.0)
                    (swizzle far :w))))))))

(define-shader-program near-canopy-bake
  :vertex terrain-gi-bake-vertex
  :fragment near-canopy-bake-fragment)

;;; A local radiance field for secondary rays. Match the toroidal ground
;;; cache, including roads, snow and canopy. The grid moves in whole texels
;;; so a surface keeps its light as the eye moves. Use camera-relative
;;; height in the alpha channel to retain small height differences in FP16.
(define-shader bounce-ground-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0)
              (pixel :vec4 :built-in :frag-coord))
     :outputs ((outgoing :vec4 :location 0))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (terrain :uniform-block :binding 1 :members #.*terrain*)
                 (ground-light :uniform-block :binding 2
                   :members ((region :vec4
                     :components ((:xy :quantity :plan-position :unit :metre)
                                  (:z :quantity :inverse-length :unit ((:metre -1)))
                                  (:w :quantity :distance :unit :metre)))))
                 (cache :uniform-block :binding 5 :members #.*ground-cache*)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cache-albedo :texture-2d :binding 4)
                 (cache-slope :texture-2d :binding 5)
                 (cache-normal :texture-2d :binding 6)
                 (cache-grain :texture-2d :binding 9)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (linear-clamp :sampler :binding 0)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (cell (representation (swizzle region :w)))
         (xz (+ (representation (swizzle region :xy))
                (* (swizzle pixel :xy) cell)))
         (local (- xz (swizzle eye :xz)))
         (stride-xz (vec2 (swizzle scale :x) (swizzle scale :z)))
         (extent (swizzle size :xy))
         (height (* (ground-height-between heights fine-heights (/ xz stride-xz)
                                           extent)
                    (swizzle scale :y)))
         (world (vec3 (swizzle xz :x) height (swizzle xz :y)))
         (radius (max (abs (swizzle local :x)) (abs (swizzle local :y))))
         (tier (if (< (* radius (swizzle level2 :z)) 227.0) level2 level3))
         (cached (read-cache-tile tier local xz (* extent stride-xz) cell))
         (mat (cached-ground-albedo cached))
         (slope (cached-ground-normal cached))
         (normal (unpack-normal
                   (vec2 (decode-signed-byte (swizzle slope :x))
                         (decode-signed-byte (swizzle slope :y)))))
         (albedo (srgb (max (swizzle mat :xyz) (vec3 0.0 0.0 0.0))))
         (shelter (swizzle (cached-ground-grain cached) :z))
         (ambient-light (* (swizzle ambient :xyz) (- 1.0 (* 0.49 shelter))))
         (sunlight (* (swizzle sun-diffuse :xyz)
                      (max 0.0 (dot normal (swizzle sun-direction :xyz)))
                      (sun-lit-once shadow-map shadow-compare
                                    (+ world (* normal 0.18)) 1.8)))
         (local-light (lamp-light lamp lamp-color world normal)))
    (set-output outgoing
      (vec4 (* albedo (+ ambient-light sunlight local-light))
            (- height (swizzle eye :y))))))

(define-shader-program bounce-ground
  :vertex present-vertex
  :fragment bounce-ground-fragment)
