;;; A centimetre skin shared by steep land, exposed slabs and loose blocks.
;;; All lengths inside the lattice are in metres. Shift by whole repeats
;;; before interpolation loses the small differences on an 80 km map.
(define-shader-function stone-phase (relative eye)
  (+ relative (* 16.0 (fract (* eye 0.0625)))))

;;; Mineral inclusions live at the rock's surface. Carry the analytic
;;; derivative with the value so the light catches the same grains that
;;; show in the colour. Both ends of every edge wrap at the 16 m repeat.
(define-shader-function stone-grain (p mask)
  (let* ((a (logand (uint (int (floor (swizzle p :x)))) mask))
         (b (logand (uint (int (floor (swizzle p :y)))) mask))
         (c (logand (uint (int (floor (swizzle p :z)))) mask))
         (i (logand (+ a (uint 1)) mask))
         (j (logand (+ b (uint 1)) mask))
         (k (logand (+ c (uint 1)) mask))
         (f (fract p))
         (u (* f f (- (vec3 3.0 3.0 3.0) (* 2.0 f))))
         (du (* 6.0 f (- (vec3 1.0 1.0 1.0) f)))
         (x (swizzle u :x))
         (y (swizzle u :y))
         (z (swizzle u :z))
         (lo (vec4 (plant-hash (uvec2 a b) c) (plant-hash (uvec2 i b) c)
                   (plant-hash (uvec2 a j) c) (plant-hash (uvec2 i j) c)))
         (hi (vec4 (plant-hash (uvec2 a b) k) (plant-hash (uvec2 i b) k)
                   (plant-hash (uvec2 a j) k) (plant-hash (uvec2 i j) k)))
         (v (mix lo hi z))
         (dx (mix (- (swizzle v :y) (swizzle v :x))
                  (- (swizzle v :w) (swizzle v :z)) y))
         (dy (mix (- (swizzle v :z) (swizzle v :x))
                  (- (swizzle v :w) (swizzle v :y)) x))
         (dz (- hi lo))
         (w (mix (swizzle dz :xy) (swizzle dz :zw) y))
         (row (mix (swizzle v :xy) (swizzle v :zw) y)))
    (vec4 (* du (vec3 dx dy (mix (swizzle w :x) (swizzle w :y) x)))
          (mix (swizzle row :x) (swizzle row :y) x))))

;;; Signed inset of a body-centred cubic Voronoi cell. In the nearest
;;; sublattice frame its six square faces are at 1/2, and the eight
;;; diagonal bisectors have L1 radius 3/4. Negative inside the joint.
(define-shader-function block-inset (p)
  (let* ((a (- (fract p) (vec3 0.5 0.5 0.5)))
         (b (- (fract (+ p (vec3 0.5 0.5 0.5))) (vec3 0.5 0.5 0.5)))
         (q (abs (if (< (dot a a) (dot b b)) a b)))
         (square (- 0.5 (max (swizzle q :x)
                             (max (swizzle q :y) (swizzle q :z)))))
         (hex (* 0.57735027 (- 0.75 (dot q (vec3 1.0 1.0 1.0))))))
    (- (min square hex) 0.009)))

;;; Fold two scales of oblique planes into the bedding. All coefficients
;;; are integers per 16 m. A sheared, warped cell retains its sign but
;;; its inset is no longer a Euclidean distance. Never sphere-trace it.
(define-shader-function stone-depth (p)
  (let* ((t0 (abs (- (fract (dot p (vec3 0.375 0.25 -0.1875))) 0.5)))
         (t1 (abs (- (fract (dot p (vec3 -1.625 1.125 1.75))) 0.5)))
         (t2 (abs (- (fract (dot p (vec3 5.625 4.875 -3.25))) 0.5)))
         (t3 (abs (- (fract (dot p (vec3 -2.8125 6.375 4.875))) 0.5)))
         (fold (abs (- (fract (dot p (vec3 -0.75 0.1875 -0.5))) 0.5)))
         (warp (+ (* 0.31 t0) (* 0.067 t1) (* 0.021 t2)))
         (u (+ (dot p (vec3 0.6875 -0.625 0.375)) (* 0.36 fold)
               (* 0.027 t3) warp))
         (v (+ (dot p (vec3 -0.3125 1.8125 0.3125)) (* 1.36 warp)
               (* 0.014 t3)))
         (w (- (dot p (vec3 -0.4375 0.1875 0.75)) warp (* 0.19 t1)))
         (seam (block-inset (vec3 u v w)))
         ;; Only a fraction of the facets open. Adjacent beds run
         ;; through intact blocks where the cross joints have healed.
         (broken (smoothstep 0.33 0.67 (+ fold (* 0.37 t1) (* 0.15 t3))))
         (joint (* broken (clamp (- 1.0 (* 33.0 seam)) 0.0 1.0)))
         (bed (- (abs (- (fract (+ v (* 0.31 fold))) 0.5)) 0.007))
         (split (* (smoothstep 0.08 0.45 t0)
                   (clamp (- 1.0 (* 16.0 bed)) 0.0 1.0)))
         (flake (abs (- (fract (+ (* 3.0 v) (* 2.0 warp))) 0.5))))
    (+ (* 0.023 (max joint split)) (* 0.008 flake)
       (* 0.010 t1) (* 0.004 t2) (* 0.003 t3))))

(define-shader-struct stone-hit
  (tilt :vec3)
  (mineral :vec3)
  (shift :vec3)
  (recess :float)
  (light :float)
  (weight :float))

;;; First crossing of the receding skin. Retain the previous clearance
;;; and interpolate the bracket so the lips don't step as the eye moves.
(define-shader-function stone-intersection (p ray)
  (let* ((bracket
           (counted-fold (i (uint 8) state (vec2 0.0 (stone-depth p)))
             (only-where (> (swizzle state :y) 0.0) state
               (let* ((d (* 0.005 (float (+ i (uint 1)))))
                      (gap (- (stone-depth (- p (* ray d))) d))
                      (last (swizzle state :y))
                      (hit (- d (* 0.005 (/ (- 0.0 gap)
                                             (max 0.000001 (- last gap)))))))
                 (vec2 (if (> gap 0.0) d hit) gap))))))
    (swizzle bracket :x)))

(define-shader-function stone-blocker (p sun depth step-m)
  (let* ((over (- depth (stone-depth (+ p (* sun step-m))))))
    (smoothstep 0.001 0.007 over)))

(define-shader-function stone-skin (surface n view sun pixel weight mode)
  (let* ((fleck (stone-grain (* surface 4.0) (uint 63)))
         (p (+ surface (* (- (swizzle fleck :w) 0.5)
                          (vec3 0.047 0.038 -0.015))))
         (nv (max 0.0 (dot n view)))
         (ray (/ view (max nv 0.28)))
         (depth (if (> mode 3.5) (stone-depth p)
                    (stone-intersection p ray)))
         (at (if (> mode 3.5) p (- p (* ray depth))))
         (e (clamp (* pixel 0.65) 0.001 0.015))
         ;; Only the derivatives in the tangent plane tilt the surface.
         (ref (if (< (abs (swizzle n :y)) 0.90)
                  (vec3 0.0 1.0 0.0) (vec3 1.0 0.0 0.0)))
         (u (normalize (cross3 ref n)))
         (v (cross3 n u))
         (x (* e u))
         (y (* e v))
         (gx (- (stone-depth (+ at x)) (stone-depth (- at x))))
         (gy (- (stone-depth (+ at y)) (stone-depth (- at y))))
         (fine (- 1.0 (smoothstep 0.005 0.016 pixel)))
         (grain (only-where (> fine 0.001) (vec4 0.0 0.0 0.0 0.5)
                  (stone-grain (* at 64.0) (uint 1023))))
         (g (+ (/ (+ (* u gx) (* v gy)) (* 2.0 e))
               (* 0.19 (swizzle fleck :xyz))
               (* fine 0.32 (swizzle grain :xyz))))
         (slope (- g (* n (dot g n))))
         (tilt (/ slope (sqrt (+ 1.0 (* 0.55 (dot slope slope))))))
         (nl (max 0.0 (dot n sun)))
         (shadow
           (only-where (and (< mode 3.5) (> nl 0.01)) 0.0
             (max (stone-blocker at sun (- depth (* 0.012 nl)) 0.012)
                  (max (stone-blocker at sun (- depth (* 0.032 nl)) 0.032)
                       (stone-blocker at sun (- depth (* 0.072 nl)) 0.072)))))
         (w (* weight (smoothstep 0.03 0.24 nv)))
         (quartz (smoothstep 0.55 0.78 (+ (swizzle fleck :w)
                                          (* 0.53 fine
                                             (- (swizzle grain :w) 0.5)))))
         (mineral (* (mix (vec3 0.85 0.87 0.92) (vec3 1.51 1.40 1.23)
                          quartz)
                     (+ 1.0 (* 0.94 fine (- (swizzle grain :w) 0.5))))))
    (make-stone-hit :tilt (* w tilt)
                    :mineral (mix (vec3 1.0 1.0 1.0) mineral w)
                    :shift (* w (- at p))
                    :recess (* w (smoothstep 0.008 0.034 depth))
                    :light (- 1.0 (* w 0.83 shadow)) :weight w)))

(define-shader-abstraction read-stone (p n view sun pixel distance mask mode)
  `(let* ((range-m (assume-quantity ,distance :quantity :distance :unit :metre))
          (fade (representation
                  (smoothstep (quantity 15.0 :quantity :distance :unit :metre)
                              (quantity 36.0 :quantity :distance :unit :metre)
                              range-m)))
          (amount (* ,mask (- 1.0 fade)
                     (- 1.0 (smoothstep 0.012 0.055 ,pixel)))))
     (counted-fold (once (if (and (> ,mode 1.5) (> amount 0.002))
                             (uint 1) (uint 0)) unused
        (make-stone-hit :tilt (vec3 0.0 0.0 0.0)
                        :shift (vec3 0.0 0.0 0.0)
                        :mineral (vec3 1.0 1.0 1.0) :recess 0.0
                        :light 1.0 :weight 0.0))
       (stone-skin ,p ,n ,view ,sun ,pixel amount ,mode))))

;;; The hit lies on this pixel's eye ray: its current UV is unchanged.
;;; In the previous camera a fracture moves differently from its lip.
;;; Project the displacement as a vector to keep millimetre precision.
(define-shader-function stone-motion (here then hit previous)
  (let* ((past (only-where (> (stone-hit-weight hit) 0.0) then
                 (+ then (* previous (vec4 (stone-hit-shift hit) 0.0))))))
    (- (clip-uv past) (clip-uv here))))

(define-shader-function stone-view (color hit mode)
  (if (and (> mode 2.5) (< mode 3.5))
      (vec3 (stone-hit-recess hit) (* 0.42 (stone-hit-weight hit))
            (- 1.0 (stone-hit-light hit)))
      color))
