;;; A common datum for the whole street, with the boundary taken from
;;; the separate pairs of bents. A street may turn or arrive over a map
;;; seam. The joint through the middle of a bay must not move when the
;;; camera changes which pair of posts is closest.

(define-shader-struct flag-bed (margin :float) (bond :vec4))

(define-shader-function street-axes (p across)
  (vec2 (dot p across) (- (* (swizzle p :y) (swizzle across :x))
                          (* (swizzle p :x) (swizzle across :y)))))

(define-shader-function flag-bay (p frame span course)
  (let* ((d (- (swizzle p :xz) (swizzle frame :xy)))
         (uv (abs (street-axes d (swizzle frame :zw))))
         (axis (swizzle (representation course) :zw))
         (across (- (representation (swizzle span :x)) (swizzle uv :x) 0.26))
         (along (- (representation (swizzle span :y)) (swizzle uv :y)))
         (here (- (swizzle p :xz) (representation (swizzle course :xy)))))
    (make-flag-bed :margin (if (> (dot axis axis) 0.5) (min across along) -1.0)
                   :bond (vec4 (street-axes here axis) axis))))

(define-shader-function join-bays (a b)
  (let* ((inside (> (flag-bed-margin a) (flag-bed-margin b))))
    (make-flag-bed :margin (max (flag-bed-margin a) (flag-bed-margin b))
                   :bond (if inside (flag-bed-bond a) (flag-bed-bond b)))))

(define-shader-abstraction flag-street (p)
  `(join-bays
     (join-bays
       (join-bays (flag-bay ,p roof-a span-a course-a)
                  (flag-bay ,p roof-b span-b course-b))
       (join-bays (flag-bay ,p roof-c span-c course-c)
                  (flag-bay ,p roof-d span-d course-d)))
     (join-bays
       (join-bays (flag-bay ,p roof-e span-e course-e)
                  (flag-bay ,p roof-f span-f course-f))
       (join-bays (flag-bay ,p roof-g span-g course-g)
                  (flag-bay ,p roof-h span-h course-h)))))

(define-shader-abstraction flag-cover (p)
  `(only-where (> (swizzle (representation rain) :y) 0.5) 1.0
     (let* ((point ,p)
            (margin (flag-bed-margin (flag-street point)))
            (distance (sqrt (dot point point))))
       (max (smoothstep 16.0 22.0 distance)
            (- 1.0 (smoothstep -0.22 0.02 margin))))))

;;; Move each boundary once for *both* of its neighbours. The first
;;; possible joint is to the right of q - swing. Find which side of
;;; this joint contains q before fetching the other edge of the stone.
(define-shader-function flag-split (i lane swing)
  (+ i (* swing (- (* 2.0 (plant-hash (uvec2 (uint (int i)) lane)
                                       (uint 167))) 1.0))))

(define-shader-function flag-run (p step-m sway lane)
  (let* ((q (/ p step-m))
         (i (+ 1.0 (floor (- q sway))))
         (split (flag-split i lane sway))
         (side (if (< q split) -1.0 1.0))
         (end (flag-split (+ i side) lane sway)))
    (vec3 (- p (* 0.5 step-m (+ end split)))
          (* 0.5 step-m (abs (- end split)))
          (if (< q split) (- i 1.0) i))))

;;; The rounded distance in the bed plane gives the rolled face of
;;; the bevel. At every joint both stones meet the same 21 mm bedding
;;; plane. Continue the quadratic past this plane for the eye ray.
;;; Return the two slopes of depth, the dye, depth and the distance
;;; along the ray to the far side of the joint.
(define-shader-struct flag-cut (face :vec4) (until :float))

(define-shader-function flag-bevel (p wear ray)
  (let* ((course (flag-run (swizzle p :y) 0.458 0.144 (uint 341)))
         (lane (uint (int (swizzle course :z))))
         (offset (* 0.67 (plant-hash (uvec2 lane (uint 61)) (uint 73))))
         (pitch (+ 0.515 (* 0.199 (fract (* 17.0 offset)))))
         (stone (flag-run (+ (swizzle p :x) offset) pitch 0.24 lane))
         (dye (plant-hash (uvec2 (uint (int (swizzle stone :z))) lane)
                          (uint 419)))
         (r (+ 0.028 (* 0.065 (fract (* dye 13.1)))))
         (d (vec2 (swizzle stone :x) (swizzle course :x)))
         (half (vec2 (swizzle stone :y) (swizzle course :y)))
         (edge (+ (- (abs d) half) (vec2 r r)))
         (corner (max (vec2 0.0 0.0) edge))
         (l (sqrt (dot corner corner)))
         (major (> (swizzle edge :x) (swizzle edge :y)))
         (normal (if (> l 0.00001) (/ corner (max 0.00001 l))
                     (if major (vec2 1.0 0.0) (vec2 0.0 1.0))))
         (signs (vec2 (if (< (swizzle d :x) 0.0) -1.0 1.0)
                      (if (< (swizzle d :y) 0.0) -1.0 1.0)))
         (distance (- r l (min 0.0 (max (swizzle edge :x)
                                          (swizzle edge :y)))))
         (joint (+ 0.006 wear))
         (lip (max 0.0 (/ (- (+ joint 0.024) distance) 0.024)))
         (rise (+ 0.0155 (* 0.0044 (fract (* dye 7.3)))))
         (slope (* (/ 2.0 0.024) lip rise))
         (outward (vec2 (if (< (swizzle ray :x) 0.0) -1.0 1.0)
                        (if (< (swizzle ray :y) 0.0) -1.0 1.0)))
         (end (/ (+ (- half (* d outward)) (vec2 joint joint))
                 (max (abs ray) (vec2 0.001 0.001)))))
    (make-flag-cut :face (vec4 (* normal signs slope) dye
                               (- 0.021 (* rise (- 1.0 (* lip lip)))))
                   :until (min (swizzle end :x) (swizzle end :y)))))

(define-shader-function flag-section (p wear)
  (let* ((f (flag-cut-face (flag-bevel p wear (vec2 0.0 0.0)))))
    (if (< (swizzle f :w) 0.021) f (vec4 0.0 0.0 (swizzle f :z) 0.021))))

;;; Squared distance to a rounded rectangle is convex. Start above the
;;; highest face. A tangent step stays above this stone. Limit it to
;;; the first possible bevel of a neighbour, even around a corner.
(define-shader-function flag-crossing (p ray wear)
  (let* ((trace
           (counted-fold (i (uint 9) state (vec2 0.0011 1.0))
             (only-where (> (swizzle state :y) 0.0) state
               (let* ((t0 (swizzle state :x))
                      (cut (flag-bevel (+ p (* ray t0)) wear ray))
                      (face (flag-cut-face cut))
                      (gap (- (swizzle face :w) t0))
                      (speed (- 1.0 (dot (swizzle face :xy) ray)))
                      (advance (min (/ (max 0.0 gap) (max 0.000001 speed))
                                    (flag-cut-until cut)))
                      (t1 (min 0.021 (+ t0 advance))))
                 (vec2 t1 (if (and (< t1 0.021) (> gap 0.00000012))
                              1.0 0.0)))))))
    (swizzle trace :x)))

(define-shader-abstraction lay-flags (bed n view sun pixel grain wet weight mode)
  `(let* ((bond (flag-bed-bond ,bed))
          (uv (swizzle bond :xy))
          (axis (swizzle bond :zw))
          (lod (* 1.442695 (log (max 1.0 (* 718.0 ,pixel)))))
          (warp (read-grain detail linear-repeat (turn-uv uv 0.183 0.106)
                            (max 0.0 (- lod 2.6))))
          (bow (shingle-wash (* uv 2.23) (uint 511) (uint 317)))
          (dent (shingle-wash (* uv 9.18) (uint 511) (uint 318)))
          (p (+ uv (* 0.014 (swizzle bow :xy))
                (* 0.004 (swizzle dent :xy))
                (* 0.005 (- (swizzle warp :xw) (vec2 0.5 0.5)))))
          (wear (+ (* 0.007 (- (swizzle dent :z) 0.38))
                   (* 0.004 (- (swizzle ,grain :w) 0.46))))
          (up (max 0.5 (swizzle ,n :y)))
          (nv (max 0.0 (dot ,view ,n)))
          (close (* (- 1.0 (smoothstep 0.008 0.022 ,pixel))
                    (smoothstep 0.08 0.20 nv)))
          (live (and (> ,mode 1.5) (< ,mode 3.5) (> close 0.005)))
          (slip (* ,view (/ (- 0.0 (* close up)) (max nv 0.20))))
          (ray (street-axes (swizzle slip :xz) axis))
          (t0 (only-where live 0.0 (flag-crossing p ray wear)))
          (point (+ p (* ray t0)))
          (face (flag-section point wear))
          (depth (swizzle face :w))
          (dye (swizzle face :z))
          (rise (/ (dot ,sun ,n) up))
          (shade (only-where (and live (> rise 0.0) (> depth 0.007)) 0.0
                   (let* ((toward (street-axes (swizzle ,sun :xz) axis))
                          (q (+ point (* 0.018 toward)))
                          (h (swizzle (flag-section q wear) :w)))
                     (smoothstep 0.0 0.004 (- depth h (* 0.018 rise))))))
          (silt (smoothstep 0.0105 0.0205 depth))
          (seam (smoothstep 0.006 0.0195 depth))
          (at (+ point (vec2 (* 3.8 dye) (* 7.4 dye))))
          (sand (read-grain detail linear-repeat (turn-uv at 1.125 0.875) lod))
          (chips (read-grain detail linear-repeat (turn-uv at 0.43 0.13)
                             (max 0.0 (- lod 1.5))))
          (fine (- 1.0 (smoothstep 0.002 0.010 ,pixel)))
          (fleck (only-where (> fine 0.0) (vec3 0.0 0.0 0.5)
                   (shingle-wash (* 212.0 at) (uint 2047) (uint 44))))
          (tone (+ 0.065 (* 0.083 dye)))
          (warm (smoothstep 0.16 0.80 (fract (* dye 15.9))))
          (rock (* tone (mix (vec3 0.78 0.90 1.03) (vec3 1.14 1.05 0.87)
                             warm)))
          (moss (smoothstep 0.35 0.66 (+ (swizzle warp :w)
                                         (* 0.27 (- (swizzle sand :x) 0.5)))))
          (humus (mix (vec3 0.042 0.030 0.021) (vec3 0.046 0.075 0.021)
                      moss))
          (grit (+ 1.0 (* 0.53 (- (swizzle sand :x) 0.5))
                         (* 0.48 (- (swizzle chips :w) 0.5))
                         (* 0.89 fine (- (swizzle fleck :z) 0.5))))
          (stone (* grit (mix rock humus silt) (- 1.0 (* 0.43 ,wet))))
          (facets (- 1.0 (* 0.43 ,wet)))
          (slope (+ (* (swizzle face :xy)
                       (- 1.0 (smoothstep 0.012 0.049 ,pixel)))
                    (* facets 0.087 (material-slope sand (vec2 0.789 0.614)))
                    (* facets 0.113 (material-slope chips (vec2 0.957 0.289)))
                    (* facets 0.087 fine (swizzle fleck :xy))))
          (world-slope (street-axes slope (* axis (vec2 1.0 -1.0))))
          (w ,weight))
     (make-stone-hit
       :tilt (* w (vec3 (swizzle world-slope :x) 0.0
                       (swizzle world-slope :y)))
       :mineral stone :shift (* w slip t0)
       :recess (* w 0.68 seam) :polish (* w 0.80 (- 1.0 seam))
       :light (- 1.0 (* w 0.92 shade)) :weight w)))

;;; A mirror ray back up to a parabolic soffit. In a span's local
;;; coordinates the signed height of the ray above the wood is
;;; a*t*t + b*t + c. The larger root is the crossing from below.
;;; Rationalise it for positive b, including the straight axial ray.
(define-shader-function soffit-ray (p ray frame span)
  (let* ((away (vec4 0.0 0.0 24.0 0.0))
         (half (representation (swizzle span :x))))
    (only-where (> half 0.0) away
      (let* ((axis (swizzle frame :zw))
             (local (- (swizzle p :xz) (swizzle frame :xy)))
             (x (dot local axis))
             (v (dot (swizzle ray :xz) axis))
             (q (/ (representation (swizzle span :w)) (* half half)))
             (a (* q v v))
             (b (+ (swizzle ray :y) (* 2.0 q x v)))
             (c (- (+ (swizzle p :y) (* q x x))
                   (representation (swizzle span :z))))
             (disc (- (* b b) (* 4.0 a c)))
             (root (sqrt (max 0.0 disc)))
             (t0 (if (> b 0.0)
                     (/ (* -2.0 c) (max 0.000001 (+ b root)))
                     (/ (- root b) (max 0.000001 (* 2.0 a)))))
             (at (+ local (* t0 (swizzle ray :xz))))
             (across (dot at axis))
             (along (- (* (swizzle at :x) (swizzle axis :y))
                       (* (swizzle at :y) (swizzle axis :x))))
             (margin (min (- half (abs across))
                          (- (representation (swizzle span :y)) (abs along))))
             (soft (clamp (+ 0.025 (* t0 0.026)) 0.025 0.18))
             (w (* (smoothstep (- 0.0 soft) soft margin)
                   (- 1.0 (smoothstep 10.0 16.0 t0)))))
        (if (and (> disc 0.0) (> t0 0.04) (> w 0.001))
            (vec4 (* -2.0 axis q across) t0 w) away)))))

(define-shader-function nearer-soffit (a b)
  (let* ((wa (swizzle a :w))
         (wb (swizzle b :w)))
    (if (or (> wa wb) (and (= wa wb) (< (swizzle a :z) (swizzle b :z))))
        a b)))

(define-shader-abstraction trace-soffits (p ray)
  `(nearer-soffit
     (nearer-soffit
       (nearer-soffit (soffit-ray ,p ,ray roof-a span-a)
                      (soffit-ray ,p ,ray roof-b span-b))
       (nearer-soffit (soffit-ray ,p ,ray roof-c span-c)
                      (soffit-ray ,p ,ray roof-d span-d)))
     (nearer-soffit
       (nearer-soffit (soffit-ray ,p ,ray roof-e span-e)
                      (soffit-ray ,p ,ray roof-f span-f))
       (nearer-soffit (soffit-ray ,p ,ray roof-g span-g)
                      (soffit-ray ,p ,ray roof-h span-h)))))

;;; Replace the occluded part of the sky reflection with the underside
;;; of the canopy. Shade it from the actual bulbs, even when the light
;;; and the birch itself are out of frame.
(define-shader-abstraction reflect-soffit (p n v rough shelter)
  `(only-where
       (and (> (representation (swizzle span-a :x)) 0.0)
            (> ,shelter 0.0) (< ,rough 0.79))
       (vec4 0.0 0.0 0.0 0.0)
     (let* ((dir (- (* 2.0 (max 0.0 (dot ,n ,v)) ,n) ,v))
            (hit (only-where (> (swizzle dir :y) 0.04)
                     (vec4 0.0 0.0 0.0 0.0)
                   (trace-soffits ,p dir)))
            (w (* (swizzle hit :w) ,shelter
                  (smoothstep 0.04 0.18 (swizzle dir :y))
                  (- 1.0 (smoothstep 0.46 0.79 ,rough))))
            (lit (only-where (> w 0.0) (vec3 0.0 0.0 0.0)
                   (let* ((at (+ ,p (* dir (swizzle hit :z))))
                          (face (normalize (vec3 (swizzle hit :x) -1.0
                                                (swizzle hit :y))))
                          (lamps (lamp-grid (* -1.0 at) face 0.0 nil)))
                     (* (vec3 0.67 0.45 0.23)
                        (+ lamps (* 0.23 (swizzle ambient :xyz))))))))
       (vec4 (* w lit) w))))
