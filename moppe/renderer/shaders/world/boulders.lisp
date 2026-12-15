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
                 (hzb :storage-buffer :binding 6 :element :float)
                 (blocks :storage-buffer :binding 7 :element :uint)))
  (let* ((lane (swizzle invocation :x))
         (pooled (> (swizzle mode :y) 0.5))
         (block (* (/ lane (uint 64)) (uint 2)))
         (item (mod lane (uint 64)))
         (active (if pooled
                     (< item (buffer-element blocks (+ block (uint 1))))
                     (< lane (uint (swizzle (representation world) :z)))))
         (index (if pooled (+ (buffer-element blocks block) item) lane)))
    (when active
      (let* ((rock (buffer-element rocks (* index (uint 3))))
             (radius (swizzle rock :w))
             (centre-of-p (swizzle eye :xyz))
             (centre-of (representation centre-of-p))
             (centre (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                centre-of-p))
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
                 (at (* (+ (* class (uint (swizzle (representation world) :w))) slot)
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

;;; Continuous 3D craggy granite sculpting on the unit sphere so 320-triangle
;;; subdivided boulders share watertight sculpted silhouettes with natural
;;; angular cleavage ledges and weathered asymmetric lobes (zero low-poly
;;; faceted spikes).
(define-shader-function boulder-sculpt (b unit)
  (let* ((turned (+ (* (boulder-shape-turn-x b) (swizzle unit :x))
                    (* (boulder-shape-turn-y b) (swizzle unit :y))
                    (* (boulder-shape-turn-z b) (swizzle unit :z))))
         (seed (boulder-shape-seed b))
         (p0 (+ (* (swizzle turned :x) 2.3) (* 6.28 (tree-hash seed (uint 41)))))
         (p1 (+ (* (swizzle turned :y) 2.7) (* 6.28 (tree-hash seed (uint 42)))))
         (p2 (+ (* (swizzle turned :z) 2.1) (* 6.28 (tree-hash seed (uint 43)))))
         ;; Broad asymmetric granite lobes + mid-frequency angular ribs.
         (lobe (+ (* 0.11 (sin p0) (cos p1))
                  (* 0.09 (cos p2) (sin (+ p0 p1)))))
         (crag (* 0.055 (- 1.0 (abs (sin (+ (* p0 2.1) (* p2 1.7)))))
                  (cos (+ (* p1 2.4) (* p0 1.3)))))
         (rad (+ 0.96 lobe crag))
         (p (boulder-cleave b (* turned rad))))
    (if (< (swizzle p :y) 0.0)
        (vec3 (swizzle p :x) (* (swizzle p :y) 1.65) (swizzle p :z))
        p)))

;;; Compatibility alias for coarse shadow caster.
(define-shader-function boulder-corner (b unit i)
  (boulder-sculpt b unit))

;;; Differentiate in the stone's own frame. Near the outer edge of
;;; an 80 km map, adding a radius to the centre first can make two
;;; samples identical. A zero normal then poisons the temporal history.
(define-shader-function boulder-offset (b p)
  (let* ((local (* p (boulder-shape-stretch b) (boulder-shape-radius b))))
    (+ (* (boulder-shape-right b) (swizzle local :x))
       (* (boulder-shape-up b) (swizzle local :y))
       (* (boulder-shape-forward b) (swizzle local :z)))))

(define-shader-function boulder-world (b p)
  (+ (boulder-shape-centre b) (boulder-offset b p)))

(define-shader-function boulder-normal (v fallback)
  (if (> (dot v v) 1.0e-20) (normalize v) fallback))

(define-shader-abstraction rock-corner (corners b i)
  `(boulder-corner ,b (swizzle (buffer-element ,corners ,i) :xyz) ,i))

(define-shader boulders-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (relative :vec3 :location 0)
               (albedo :vec3 :location 1 :interpolation :flat)
               (moisture :float :location 2 :interpolation :flat)
               (rise :float :location 3)
               (here :vec4 :location 4)
               (then :vec4 :location 5)
               (crown :vec4 :location 6)
               (smooth-normal :vec3 :location 7))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (forest :uniform-block :binding 1 :members #.*forest*)
                 (draw :uniform-block :binding 2 :members #.*forest-class*)
                 (rocks :storage-buffer :binding 3 :element :vec4)
                 (candidates :storage-buffer :binding 4 :element :uint)
                 (corners :storage-buffer :binding 5 :element :vec4)
                 (floor-sheet :texture-2d :binding 7)
                 (linear-repeat :sampler :binding 1)))
  (let* ((at (* (+ (uint (swizzle class :x)) instance-index) (uint 2)))
         (row (* (buffer-element candidates at) (uint 3)))
         (rock (buffer-element rocks row))
         (ground (buffer-element rocks (+ row (uint 1))))
         (b (shape-boulder rock ground (buffer-element rocks (+ row (uint 2)))
                           (tree-root (swizzle rock :xyz) (swizzle world :xy)
                                      (assume-quantity
                                       (swizzle camera-position :xyz)
                                       :quantity :world-position :unit :metre))))
         ;; Shared 2-level icosphere (162 vertices, 320 triangles) for fine
         ;; boulders; vertices 0..11 are the coarse icosahedron corners.
         (unit (normalize (swizzle (buffer-element corners vertex-index) :xyz)))
         (p (boulder-sculpt b unit))
         (offset (boulder-offset b p))
         (stone (+ (boulder-shape-centre b) offset))
         ;; Analytic tangent finite-difference normal on the sculpted rock.
         (ref (if (< (abs (swizzle unit :y)) 0.90)
                  (vec3 0.0 1.0 0.0) (vec3 1.0 0.0 0.0)))
         (t1 (normalize (cross3 ref unit)))
         (t2 (normalize (cross3 unit t1)))
         (eps 0.045)
         (s1 (boulder-offset b (boulder-sculpt b (normalize (+ unit (* t1 eps))))))
         (s2 (boulder-offset b (boulder-sculpt b (normalize (+ unit (* t2 eps))))))
         (radial (normalize offset))
         (raw-n (boulder-normal (cross3 (- s1 offset) (- s2 offset)) radial))
         (sculpt-n (if (< (dot raw-n radial) 0.0) (* -1.0 raw-n) raw-n))
         (altitude (/ (- (swizzle rock :y) (swizzle relief :x))
                      (max (swizzle relief :y) 1.0)))
         (snow (only-where (> altitude 0.50) 0.0
                 (settled-powder altitude (swizzle ground :xyz)
                   (sample-level floor-sheet linear-repeat
                                 (/ (swizzle rock :xz)
                                    (representation (swizzle world :xy))) 0.0))))
         ;; Physical 3D velvety moss pillow lift on damp upward-facing caps!
         (moist (swizzle ground :w))
         (moss-patch (value-noise (+ (* (swizzle stone :xz) 1.45)
                                     (vec2 (* (swizzle stone :y) 0.9)
                                           (* (swizzle stone :y) 0.7)))))
         (moss-lift (* (smoothstep 0.28 0.82 (swizzle sculpt-n :y))
                       (smoothstep 0.25 0.72 (+ (* 0.65 moss-patch)
                                                (* 0.45 (smoothstep 0.15 0.60 moist))))
                       (- 1.0 (* 0.85 snow))
                       (min 0.065 (* 0.055 (swizzle rock :w)))))
         (cap (* snow (smoothstep -0.05 0.64 (swizzle radial :y))
                 (min 0.15 (* 0.20 (swizzle rock :w)))))
         (raised (+ offset
                    (* (+ cap moss-lift)
                       (+ (vec3 0.0 0.82 0.0) (* 0.18 radial)))))
         (rel (+ (- (boulder-shape-centre b) (swizzle camera-position :xyz))
                 raised))
         (seed (boulder-shape-seed b))
         (hue (- (tree-hash seed (uint 30)) 0.5))
         (value (+ 0.84 (* 0.26 (tree-hash seed (uint 31)))))
         (here-clip (* view-proj
                       (vec4 rel 1.0))))
    (set-output clip-position (clip here-clip (swizzle temporal :zw)))
    (set-output relative rel)
    (set-output albedo (srgb (* (vec3 (+ 0.54 (* 0.08 hue)) 0.52
                                      (- 0.49 (* 0.08 hue)))
                                value)))
    (set-output moisture moist)
    (set-output crown (vec4 radial snow))
    (set-output rise (+ (* (swizzle p :y) (swizzle (boulder-shape-stretch b) :y))
                        0.4))
    (set-output smooth-normal sculpt-n)
    (set-output here here-clip)
    (set-output then
                (* previous-view-proj
                   (vec4 (+ (- (boulder-shape-centre b)
                               (swizzle previous-camera-position :xyz))
                            raised) 1.0)))))

(define-shader boulders-fragment
    (:stage :fragment
     :inputs ((relative :vec3 :location 0)
              (albedo :vec3 :location 1 :interpolation :flat)
              (moisture :float :location 2 :interpolation :flat)
              (rise :float :location 3)
              (here :vec4 :location 4)
              (then :vec4 :location 5)
              (crown :vec4 :location 6)
              (smooth-normal :vec3 :location 7))
     :outputs ((color :vec4 :location 0)
               (motion :vec2 :location 1))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (shadow-map :depth-texture-2d :binding 8)
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((eye (swizzle camera-position :xyz))
         (world-position (+ eye relative))
         (to-eye (* -1.0 relative))
         (dist (max (sqrt (dot to-eye to-eye)) 0.001))
         (view (/ to-eye dist))
         (light (swizzle sun-direction :xyz))
         ;; Blend sculpted vertex normal (76%) with crisp geometric cleavage
         ;; normal (24%) so boulders look genuinely sculpted, never PS1-faceted.
         (facet-raw (boulder-normal (cross3 (derivative-x relative)
                                            (derivative-y relative))
                                    smooth-normal))
         (facet-n (if (< (dot facet-raw view) 0.0) (* -1.0 facet-raw) facet-raw))
         (sn0 (normalize smooth-normal))
         (sn (if (< (dot sn0 view) 0.0) (* -1.0 sn0) sn0))
         (n-base (normalize (mix sn facet-n 0.22)))
         ;; Multi-scale 3D granite strata, fracture crevices, mineral grain,
         ;; crustose lichen rosettes, and thick velvety cushion moss!
         (wp world-position)
         (p-a (+ (* (swizzle wp :xz) 1.55)
                 (vec2 (* (swizzle wp :y) 0.85) (* (swizzle wp :y) -0.75))))
         (p-b (+ (* (swizzle wp :xz) 4.8)
                 (vec2 (* (swizzle wp :y) 3.4) (* (swizzle wp :y) -2.7))))
         (p-c (+ (* (swizzle wp :xz) 13.5)
                 (vec2 (* (swizzle wp :y) 10.5) (* (swizzle wp :y) 8.2))))
         (p-d (+ (* (swizzle wp :xz) 32.0)
                 (vec2 (* (swizzle wp :y) 26.0) (* (swizzle wp :y) -22.0))))
         (patches (value-noise p-a))
         (moss-tuft (value-noise p-b))
         (grain (value-noise p-c))
         (speck (value-noise p-d))
         ;; Granite frost fractures & dark mineral veins.
         (crack-v (abs (- (value-noise
                            (vec2 (+ (* (swizzle wp :x) 2.4) (* (swizzle wp :y) 1.8)
                                     (* 1.6 patches))
                                  (+ (* (swizzle wp :z) 2.4) (* (swizzle wp :y) -1.5)
                                     (* 1.4 moss-tuft))))
                          0.5)))
         (crack (- 1.0 (smoothstep 0.018 0.085 crack-v)))
         (damp (smoothstep 0.14 0.58 moisture))
         ;; Lush Nordic cushion moss blanketing upward-facing tops & damp ledges.
         (moss-h (+ (* 0.56 patches) (* 0.34 moss-tuft) (* 0.10 grain)
                    (* 0.44 damp) -0.06))
         (moss-mask (* (smoothstep 0.24 0.72 (swizzle n-base :y))
                       (smoothstep 0.30 0.62 moss-h)))
         ;; Two crustose lichen species on dry exposed granite: silver-sage
         ;; rosettes and golden-ochre map lichen flecks.
         (sage-lichen (* (smoothstep 0.28 0.84 (swizzle n-base :y))
                         (- 1.0 (* 0.85 moss-mask))
                         (smoothstep 0.52 0.76 (+ (* 0.65 patches)
                                                  (* 0.35 moss-tuft)))))
         (gold-lichen (* (smoothstep 0.36 0.88 (swizzle n-base :y))
                         (- 1.0 (* 0.90 moss-mask))
                         (smoothstep 0.74 0.88 (+ (* 0.55 moss-tuft)
                                                  (* 0.45 grain)))))
         ;; Luminous multi-tone velvety cushion moss: cool emerald hollows
         ;; rising to warm sunlit golden-olive tufted crowns.
         (moss-dome (smoothstep 0.22 0.86
                                (+ (* 0.55 moss-tuft) (* 0.20 speck)
                                   (* 0.35 (swizzle n-base :y)))))
         (moss-col (* (mix (srgb (vec3 0.17 0.29 0.09))
                           (srgb (vec3 0.42 0.56 0.16))
                           moss-dome)
                      (+ 0.86 (* 0.28 speck))))
         ;; Tactile speckled granite (feldspar warmth + dark biotite flecks).
         (feldspar (mix (vec3 0.88 0.90 0.94) (vec3 1.12 1.06 0.96)
                        (smoothstep 0.35 0.72 grain)))
         (biotite (mix 0.74 1.12 (smoothstep 0.22 0.78 speck)))
         (stone-base (* albedo feldspar biotite
                        (+ 0.88 (* 0.22 (- patches 0.5)))
                        (- 1.0 (* 0.54 crack))))
         (wet-collar (* (smoothstep 0.34 0.74 moisture)
                        (- 1.0 (smoothstep 0.05 0.44 rise))))
         ;; Grounded earthy contact AO where boulder nests into moss & soil.
         (contact (smoothstep -0.05 0.36 rise))
         (rock-lichen (mix (mix stone-base (srgb (vec3 0.66 0.68 0.60))
                                (* 0.56 sage-lichen))
                           (srgb (vec3 0.64 0.60 0.26))
                           (* 0.48 gold-lichen)))
         (rock-moss (mix rock-lichen moss-col (* 0.92 moss-mask)))
         ;; Subtle painterly warm/cool rock & moss variation.
         (paint-v (- patches 0.5))
         (painterly (vec3 (+ 1.0 (* 0.12 paint-v))
                          (+ 1.0 (* 0.04 paint-v))
                          (- 1.0 (* 0.12 paint-v))))
         (surface (* rock-moss painterly
                     (mix 1.0 0.52 (* wet-collar (- 1.0 (* 0.78 moss-mask))))
                     (mix 0.58 1.0 contact)))
         ;; True 3D micro-relief normal perturbation: crisp granite fractures
         ;; & grit on stone, cushioned tufted domes on velvety moss!
         (eps-b 0.18)
         (gx (- (value-noise (+ p-c (vec2 eps-b 0.0))) grain))
         (gz (- (value-noise (+ p-c (vec2 0.0 eps-b))) grain))
         (mx (- (value-noise (+ p-b (vec2 0.22 0.0))) moss-tuft))
         (mz (- (value-noise (+ p-b (vec2 0.0 0.22))) moss-tuft))
         (bump-v (mix (* (vec3 gx (* 0.45 (+ gx gz)) gz) 0.58)
                      (* (vec3 mx (* 0.30 (+ mx mz)) mz) 0.82)
                      moss-mask))
         (bump-fade (- 1.0 (smoothstep 18.0 52.0 dist)))
         (n (normalize (+ n-base (* bump-v bump-fade))))
         ;; Snow hangs over the rock with a thin, cool lip. Leave a
         ;; sliver of shade below it where granite shows through. The
         ;; fractures and lichen underneath cannot darken the crown.
         (round (boulder-normal (swizzle crown :xyz) sn))
         (level (+ (* 0.69 (swizzle round :y)) (* 0.31 (swizzle n :y))
                   (* 0.18 (- patches 0.5))
                   (* bump-fade (+ (* 0.091 (- moss-tuft 0.5))
                                   (* 0.061 (- grain 0.5))))))
         (settled (swizzle crown :w))
         (cap (* settled (smoothstep 0.178 0.32 level)))
         (lip (* settled (smoothstep 0.07 0.185 level)
                 (- 1.0 (smoothstep 0.21 0.40 level))))
         (cold (smoothstep 0.25 0.66 level))
         (drift (+ (mix (vec3 0.57 0.71 0.83) (vec3 0.88 0.929 0.96) cold)
                   (* (vec3 0.09 0.065 0.035) (- patches 0.5))))
         (surface (mix (* surface (- 1.0 (* 0.42 lip))) drift cap))
         (powder-n (normalize (+ round (vec3 0.0 0.48 0.0)
                                 (* (vec3 mx 0.0 mz) 0.47 bump-fade)
                                 (* (vec3 gx 0.0 gz) 0.26 bump-fade))))
         (n (boulder-normal (mix n powder-n cap) sn))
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
         ;; Glossy wet riverside sheen, subtle granite quartz/mica sparkle on
         ;; dry sunlit facets, and soft velvety rim glow on sunlit moss cushions.
         (half-v (normalize (+ light view)))
         (ndoth (max (dot n half-v) 0.0))
         (wet-spec (* (swizzle sun-specular :xyz)
                      (expt ndoth 54.0)
                      wet-collar (- 1.0 moss-mask) (- 1.0 cap)
                      visibility 0.52))
         (mica-glint (* (swizzle sun-specular :xyz)
                        (expt ndoth 96.0)
                        (smoothstep 0.72 0.94 speck)
                        (- 1.0 moss-mask) (- 1.0 cap)
                        (- 1.0 overcast) visibility 0.24))
         (moss-sheen (* sun-light moss-col
                        (expt (clamp (- 1.0 (max (dot n view) 0.0)) 0.0 1.0)
                              2.2)
                        moss-mask (- 1.0 cap) visibility 0.34))
         (crevice-ao (- 1.0 (* 0.48 crack (- 1.0 moss-mask) (- 1.0 cap))))
         (lambert (clamp (dot n light) 0.0 1.0))
         (response (snow-light cap 0.0 0.0 n light view
                               lambert visibility overcast))
         (shaded (+ (* surface
                       (+ (* sun-light (swizzle response :w) crevice-ao)
                          (* indirect (mix 0.58 0.96 contact) crevice-ao
                             (swizzle response :xyz))
                          (lamp-light lamp lamp-color world-position n)))
                    wet-spec mica-glint moss-sheen)))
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
                                      (assume-quantity
                                       (swizzle focus :xyz)
                                       :quantity :world-position :unit :metre)))))
    (set-output clip-position
                (clip (* light-view
                         (vec4 (- (boulder-world b (rock-corner corners b
                                                                vertex-index))
                                  (swizzle focus :xyz))
                               1.0))
                      (vec2 0.0 0.0)))))

(define-shader-program boulders-shadow
  :vertex boulders-shadow-vertex)

