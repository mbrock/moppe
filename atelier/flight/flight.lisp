;;; One patch grid, one atlas of immutable height samples. The light, the
;;; reflected valley and the eye all see exactly the same morphed surface.
(load (merge-pathnames "../../moppe/renderer/shaders/core/quantities.lisp"
                       *load-truename*))

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *flight*
    '((eye :vec4
       :components ((:xyz :quantity :world-position :unit :metre)
                    (:w :quantity :duration :unit :second)))
      (view-x :vec4)              ; unit camera axes and half-field tangents
      (view-y :vec4)
      (view-z :vec4)
      (focus :vec4
       :components ((:xy :quantity :plan-position :unit :metre)
                    (:z :quantity :distance :unit :metre)))
      (grid :vec4)                ; vertices/edge, last spacing, shadow texel
      (sun :vec4)
      (light-x :vec4)
      (light-y :vec4)
      (light-z :vec4))))

(define-shader-function flight-project (p right up ahead)
  (vec4 (/ (dot p (swizzle right :xyz)) (swizzle right :w))
        (/ (- (dot p (swizzle up :xyz))) (swizzle up :w))
        0.45 (dot p (swizzle ahead :xyz))))

(define-shader-function sun-space (p x y z)
  (let* ((pt (vec4 p 1.0)))
    (vec3 (dot x pt) (dot y pt) (dot z pt))))

;;; The outer boundary is 3..5 tile widths from the eye. The hole of
;;; the next grid ends at 1.5..2.5. Meet on the shared parent triangles.
(define-shader-abstraction grid-vertex (form)
  `(let* ((tile (buffer-element tiles instance-index))
          (pitch (swizzle tile :z))
          (side (swizzle grid :x))
          (index (float vertex-index))
          (row (float (/ vertex-index (uint side))))
          (column (- index (* row side)))
          (xz (+ (swizzle tile :xy) (* (vec2 column row) pitch)))
          (delta (abs (- xz (representation (swizzle focus :xy)))))
          (radius (/ (max (swizzle delta :x) (swizzle delta :y))
                     (* pitch (- side 1.0))))
          (morph (if (< pitch (swizzle grid :y))
                     (smoothstep 2.50 3.0 radius) 0.0))
          (base (* 2.0 (+ (swizzle tile :w) index)))
          (fine (buffer-element atlas (uint base)))
          (coarse (buffer-element atlas (uint (+ base 1.0))))
          (ground (mix fine coarse morph))
          (p (vec3 (swizzle xz :x) (swizzle ground :x) (swizzle xz :y))))
     ,@form))

(define-shader alpine-sun-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip :vec4 :built-in :position))
     :resources ((flight :uniform-block :binding 0 :members #.*flight*)
                 (tiles :storage-buffer :binding 1 :element :vec4)
                 (atlas :storage-buffer :binding 2 :element :vec4)))
  (grid-vertex
   ((let* ((s (sun-space p light-x light-y light-z)))
      (set-output clip (vec4 (swizzle s :x) (- (swizzle s :y))
                             (swizzle s :z) 1.0))))))

(define-shader-program alpine-sun :vertex alpine-sun-vertex)

(define-shader alpine-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip :vec4 :built-in :position)
               (world :vec3 :location 0)
               (slope :vec3 :location 1))
     :resources ((flight :uniform-block :binding 0 :members #.*flight*)
                 (tiles :storage-buffer :binding 1 :element :vec4)
                 (atlas :storage-buffer :binding 2 :element :vec4)))
  (grid-vertex
   ((set-output clip (flight-project
                      (- p (representation (swizzle eye :xyz)))
                      view-x view-y view-z))
    (set-output world p)
    (set-output slope (swizzle ground :yzw)))))

(define-shader-function airlight (ray light)
  (let* ((angle (max 0.0 (dot ray light)))
         (gold (expt angle 5.0)))
    (mix (vec3 0.67 0.77 0.85) (vec3 1.0 0.82 0.62) gold)))

(define-shader-function aerial (rgb offset light)
  (let* ((d (max (sqrt (dot offset offset)) 1.0))
         (ray (/ offset d))
         (transmit (exp (* -0.000196 d)))
         (horizon (airlight ray light))
         (mist (* (smoothstep 0.0 3300.0 d)
                  (- 1.0 (smoothstep 4000.0 9600.0 d)))))
    (mix horizon (mix rgb (vec3 0.29 0.43 0.60) (* 0.44 mist)) transmit)))

(define-shader-abstraction visibility (world)
  (flet ((tap (x y)
           `(sample-compare depths shadow-compare
                            (+ uv (* (vec2 ,x ,y) (swizzle grid :z)))
                            (- (swizzle sc :z) 0.00011))))
    `(let* ((sc (sun-space ,world light-x light-y light-z))
            (uv (+ (vec2 0.5 0.5)
                   (* (swizzle sc :xy) (vec2 0.5 -0.5))))
            (edge (max (abs (swizzle sc :x)) (abs (swizzle sc :y))))
            (lit (* 0.25 (+ ,(tap -0.55 -0.55) ,(tap 0.55 -0.55)
                             ,(tap 0.55 0.55) ,(tap -0.55 0.55)))))
       (mix lit 1.0 (smoothstep 0.75 0.99 edge)))))

(define-shader-abstraction grain (at)
  `(swizzle (sample weather repeat-sampler ,at) :rgb))

(define-shader alpine-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0) (slope :vec3 :location 1))
     :outputs ((color :vec4 :location 0))
     :resources ((flight :uniform-block :binding 0 :members #.*flight*)
                 (depths :depth-texture-2d :binding 0)
                 (weather :texture-2d :binding 1)
                 (repeat-sampler :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((offset (- world (representation (swizzle eye :xyz))))
         (xz (swizzle world :xz))
         (height (- (swizzle world :y) (representation (swizzle focus :z))))
         (light (swizzle sun :xyz))
         (broad (grain (* xz 0.00082)))
         (veins (grain (* (+ xz (* (swizzle broad :xy) 28.0)) 0.0056)))
         (fine (grain (* (+ xz (* (swizzle world :y) (vec2 0.3 0.74)))
                         0.030)))
         (rough (- (+ (* 0.52 (swizzle broad :y))
                      (* 0.3 (swizzle veins :x))
                      (* 0.18 (swizzle fine :z))) 0.5))
         (dxz (+ (swizzle slope :xy)
                 (* (- (swizzle fine :xy) (vec2 0.5 0.5)) 0.24)))
         (normal (normalize (vec3 (- (swizzle dxz :x)) 1.0
                                  (- (swizzle dxz :y)))))
         (ny (swizzle normal :y))
         (alt (+ (* height (swizzle grid :w)) (* rough 360.0)))
         (cliff (- 1.0 (smoothstep 0.67 0.915 (+ ny (* rough 0.38)))))
         (snow (* (smoothstep 695.0 900.0 (+ alt (* 130.0 ny)))
                  (smoothstep 0.45 0.84 (+ ny (* 0.51 rough)))))
         (scrub (smoothstep 0.32 0.67 (+ (swizzle broad :x)
                                           (* 0.46 rough))))
         (heath (mix (vec3 0.4 0.43 0.22) (vec3 0.66 0.49 0.255)
                     (smoothstep 140.0 470.0 alt)))
         (leaf (mix heath (vec3 0.133 0.261 0.196)
                    (* scrub (- 1.0 (smoothstep 240.0 395.0 alt)))))
         (gravel (mix (vec3 0.54 0.48 0.38) leaf
                      (smoothstep 0.0 7.0 (+ height (* rough 9.0)))))
         (slate (mix (vec3 0.25 0.272 0.31) (vec3 0.57 0.535 0.48)
                     (swizzle veins :y)))
         (stone (* (mix gravel slate cliff) (+ 0.99 (* 0.82 rough))))
         (albedo (mix stone (vec3 0.96 0.97 1.0) snow))
         (ao (clamp (- 0.99 (* (swizzle slope :z) 0.43)) 0.6 1.09))
         (cloud (grain (+ (* xz 0.00016)
                          (* (vec2 0.0009 0.00026)
                             (representation (swizzle eye :w))))))
         (sunlight (* (visibility world)
                      (+ 0.55 (* 0.45 (smoothstep 0.29 0.65
                                                  (swizzle cloud :x))))
                      (sqrt (max 0.0 (dot normal light)))))
         (ambient (* (vec3 0.38 0.49 0.66) (+ 0.40 (* 0.56 ny))))
         (rgb (* albedo ao (+ ambient (* (vec3 1.07 0.91 0.68) sunlight)))))
    (when (< height -0.1) (discard))
    (set-output color (vec4 (aerial rgb offset light) 1.0))))

(define-shader-program alpine :vertex alpine-vertex :fragment alpine-fragment)

(define-shader vault-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip :vec4 :built-in :position) (ndc :vec2 :location 0)))
  (let* ((x (if (= (float vertex-index) 1.0) 3.0 -1.0))
         (y (if (= (float vertex-index) 2.0) 3.0 -1.0)))
    (set-output clip (vec4 x (- y) 0.0 1.0))
    (set-output ndc (vec2 x y))))

(define-shader vault-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((flight :uniform-block :binding 0 :members #.*flight*)
                 (weather :texture-2d :binding 1)
                 (repeat-sampler :sampler :binding 1)))
  (let* ((ray (normalize
               (+ (swizzle view-z :xyz)
                  (* (swizzle view-x :xyz) (swizzle view-x :w)
                     (swizzle ndc :x))
                  (* (swizzle view-y :xyz) (swizzle view-y :w)
                     (swizzle ndc :y)))))
         (light (swizzle sun :xyz))
         (sunward (max (dot ray light) 0.0))
         (horizon (airlight ray light))
         (y (max 0.0 (swizzle ray :y)))
         (blue (mix horizon (vec3 0.145 0.359 0.61)
                    (- 1.0 (exp (* -3.1 y)))))
         (sky (+ blue (* (vec3 1.0 0.77 0.42)
                         (+ (* 0.26 (expt sunward 20.0))
                            (* 0.68 (expt sunward 375.0))
                            (smoothstep 0.99986 0.99998 sunward)))))
         (time (representation (swizzle eye :w)))
         (uv (+ (* (swizzle ray :xz) (/ 0.16 (+ y 0.08)))
                (* (swizzle (representation (swizzle eye :xyz)) :xz) 0.000082)
                (* (vec2 0.0009 0.00026) time)))
         (billow (grain uv))
         (detail (grain (* uv 2.16)))
         (density (+ (* 0.77 (swizzle billow :x))
                     (* 0.23 (swizzle detail :y))))
         (clouds (* (smoothstep 0.49 0.66 density)
                    (smoothstep 0.015 0.17 y)))
         (edge (smoothstep 0.58 0.775 density))
         (silver (mix (vec3 1.0 0.959 0.857) (vec3 0.625 0.704 0.774)
                      edge)))
    (set-output color (vec4 (mix sky silver (* 0.86 clouds)) 1.0))))

(define-shader-program vault :vertex vault-vertex :fragment vault-fragment)

(define-shader inlet-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip :vec4 :built-in :position)
               (world :vec3 :location 0)
               (bed :float :location 1)
               (projected :vec3 :location 2))
     :resources ((flight :uniform-block :binding 0 :members #.*flight*)
                 (tiles :storage-buffer :binding 1 :element :vec4)
                 (atlas :storage-buffer :binding 2 :element :vec4)))
  (grid-vertex
   ((let* ((sea (representation (swizzle focus :z)))
           (water (vec3 (swizzle p :x) sea (swizzle p :z)))
           (q (flight-project (- water (representation (swizzle eye :xyz)))
                              view-x view-y view-z)))
      (set-output clip q)
      (set-output world water)
      (set-output bed (- sea (swizzle p :y)))
      (set-output projected (swizzle q :xyw))))))

(define-shader inlet-fragment
    (:stage :fragment
     :inputs ((world :vec3 :location 0)
              (bed :float :location 1)
              (projected :vec3 :location 2))
     :outputs ((color :vec4 :location 0))
     :resources ((flight :uniform-block :binding 0 :members #.*flight*)
                 (depths :depth-texture-2d :binding 0)
                 (weather :texture-2d :binding 1)
                 (reflection :texture-2d :binding 2)
                 (linear-clamp :sampler :binding 0)
                 (repeat-sampler :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((offset (- world (representation (swizzle eye :xyz))))
         (xz (swizzle world :xz))
         (v (normalize (- offset)))
         (light (swizzle sun :xyz))
         (clock (representation (swizzle eye :w)))
         (a (grain (+ (* xz (vec2 0.012 0.045)) (* clock (vec2 0.014 -0.03)))))
         (b (grain (+ (* xz (vec2 0.006 0.014)) (* clock (vec2 -0.01 0.02)))))
         (waves (- (+ (swizzle a :xy) (swizzle b :yz)) (vec2 1.0 1.0)))
         (uv (+ (vec2 0.5 0.5)
                (* (swizzle projected :xy) (/ 0.5 (swizzle projected :z)))
                (* waves (vec2 0.018 0.052))))
         (mirror (swizzle (sample reflection linear-clamp uv) :rgb))
         (lit (visibility world))
         (normal (normalize (vec3 (* 0.16 (swizzle waves :x)) 1.0
                                  (* 0.22 (swizzle waves :y)))))
         (f (+ 0.16 (* 0.78 (expt (- 1.0 (max 0.0 (dot v normal))) 3.7))))
         (shine (expt (max 0.0 (dot (normalize (+ v light)) normal)) 340.0))
         (deep (mix (vec3 0.18 0.51 0.445) (vec3 0.043 0.197 0.244)
                    (smoothstep 0.0 5.0 bed)))
         (body (* deep (+ 0.53 (* 0.47 lit))))
         (rgb (+ (mix body mirror f) (* lit shine (vec3 1.4 1.17 0.83)))))
    (set-output color (vec4 (aerial rgb offset light) 1.0))))

(define-shader-program inlet :vertex inlet-vertex :fragment inlet-fragment)

;;; At the end of the survey both projections have reached the same lens
;;; and pose. Let the full resolution material and shadows come through.
(define-shader reveal-fragment
    (:stage :fragment
     :inputs ((ndc :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((reveal :uniform-block :binding 0
                  :members ((opacity :vec4 :components
                             ((:x :quantity :proportion :unit :one)))))
                 (chart :texture-2d :binding 0)
                 (linear-clamp :sampler :binding 0)))
  (let* ((uv (+ (vec2 0.5 0.5) (* ndc (vec2 0.5 -0.5))))
         (ink (sample chart linear-clamp uv)))
    (set-output color (vec4 (swizzle ink :rgb)
                             (representation (swizzle opacity :x))))))

(define-shader-program reveal :vertex vault-vertex :fragment reveal-fragment)
