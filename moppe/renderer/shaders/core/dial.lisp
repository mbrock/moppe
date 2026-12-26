;;; A single translucent surface for all the action menus. Slug draws
;;; the icons and lettering after this pass at full drawable resolution.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *dial*
    '((projection :mat4)
      (placement :vec4)     ; centre in points, radius, drawable pixel in radii
      (relief :vec4)        ; vertical scale, perspective, boss, selection lift
      (bearing :vec4)       ; pointing direction, sector count, reserved
      (lighting :vec4)      ; key in the plane, daylight, reserved
      (finish :vec4))))     ; sky tint in display space, linear output

(define-shader dial-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (local :vec2 :location 0))
     :resources ((dial :uniform-block :binding 0 :members #.*dial*)))
  (let* ((half-height (if (< (swizzle relief :z) 0.001)
                         (+ (swizzle relief :x) 0.23) 1.23))
         (p (* (- (quad-corner vertex-index) (vec2 0.5 0.49))
               (vec2 2.46 (* 2.0 half-height))))
         (at (+ (swizzle placement :xy) (* (swizzle placement :z) p))))
    (set-output clip-position
                (clip (* projection (vec4 at 0.0 1.0)) (vec2 0.0 0.0)))
    (set-output local p)))

;;; Unsigned angle to the active sector in radians. A folded minimax
;;; polynomial keeps the divisions continuous through the negative axis.
(define-shader-function dial-angle (v axis)
  (let* ((x (dot v axis))
         (y (abs (dot v (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))))
         (z (/ (min (abs x) y) (max 0.00001 (max (abs x) y))))
         (q (* z z))
         (a (* z (+ 0.999866
                    (* q (+ -0.3302995
                            (* q (+ 0.180141
                                    (* q (+ -0.085133 (* q 0.0208351))))))))))
         (b (if (> y (abs x)) (- 1.57079633 a) a)))
    (if (< x 0.0) (- 3.14159265 b) b)))

(define-shader-function dial-ink (dist half-width aa)
  (- 1.0 (smoothstep (- half-width aa) (+ half-width aa) (abs dist))))

(define-shader-function dial-length (v)
  (sqrt (dot v v)))

;;; Zero span gives a circle. For a pair of options the two end caps
;;; are separated, keeping each caption and its icon together.
(define-shader-function dial-distance (p span)
  (+ span (dial-length (vec2 (max 0.0 (- (abs (swizzle p :x)) span))
                            (swizzle p :y)))))

(define-shader-function dial-unproject (uv ratio tilt)
  (let* ((d (max 0.3 (+ ratio (* (swizzle uv :y) tilt)))))
    (/ (vec2 (* (swizzle uv :x) ratio) (swizzle uv :y)) d)))

;;; One quiet field beneath the type. The short warm stroke is the only
;;; bright part of a sector. Distances are in the same space as the hit
;;; test, with a one-pixel transition on the native drawable.
(define-shader dial-fragment
    (:stage :fragment
     :inputs ((local :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((dial :uniform-block :binding 0 :members #.*dial*)))
  (let* ((boss (swizzle relief :z))
         (paired (< boss 0.001))
         (ratio (swizzle relief :x))
         (span (if paired (- 1.0 ratio) 0.0))
         (p (if paired local (dial-unproject local ratio (swizzle relief :y))))
         (r (dial-distance p span))
         (px (swizzle placement :w))
         (aa (* 0.7 px))
         (key (swizzle lighting :xy))
         (day (swizzle lighting :z))
         (lift (swizzle relief :w))
         (axis (swizzle bearing :xy))
         (a (if paired 0.0 (dial-angle p axis)))
         (step-angle (/ 6.28318531 (max 1.0 (swizzle bearing :z))))
         (seam (if paired (abs (swizzle p :x))
                  (* r step-angle (abs (- (fract (/ a step-angle)) 0.5)))))
         (edge (if paired (dot p axis) (* r (- (* step-angle 0.5) a))))
         (active (smoothstep (- 0.0 aa) aa edge))
         (ring (smoothstep (- boss aa) (+ boss aa) r))
         (chosen (* active ring))
         (sky (mix (vec3 1.0 1.0 1.0) (swizzle finish :xyz) 0.44))
         (ink (* sky (mix (vec3 0.045 0.059 0.112) (vec3 0.167 0.194 0.255)
                          (+ 0.32 (* 0.31 (dot p key))))))
         (ground (mix (* ink 0.7) ink ring))
         (light (mix ground (vec3 0.426 0.306 0.17)
                     (* chosen (+ 0.68 (* 0.19 lift)))))
         (rule (* (dial-ink seam (* 0.52 px) aa)
                  (smoothstep boss (+ boss 0.065) r)
                  (- 1.0 (smoothstep 0.925 0.98 r))))
         (rim (max (dial-ink (- r 0.994) (* 0.46 px) aa)
                   (dial-ink (- r boss) (* 0.44 px) aa)))
         (brass (mix (vec3 0.72 0.47 0.23) (vec3 1.0 0.885 0.592)
                     (+ 0.5 (* 0.48 (dot p key)))))
         (inlay (dial-ink (- r 0.96) (* 0.54 px) aa))
         (ticks (* (dial-ink (- r 0.954) 0.021 aa)
                   (dial-ink seam (* 1.4 px) aa)))
         (face (mix light brass (max (max (* 0.85 rim) ticks)
                                     (+ (* 0.18 rule) (* 0.56 inlay)))))
         (width (+ 0.006 (* 0.005 lift)))
         (stroke (if paired
                     (* (dial-ink (- edge 0.47) 0.157 aa)
                        (dial-ink (- (swizzle p :y) (- ratio 0.023)) width aa))
                     (* (smoothstep 0.015 0.052 edge)
                        (dial-ink (- r 0.979) width aa))))
         (paper (mix face (vec3 0.997 0.848 0.562) stroke))
         (cover (* (dial-ink r 1.0 aa)
                   (+ 0.84 (* 0.046 day) (* 0.07 (- 1.0 ring))
                      (* 0.09 chosen))))
         (shadow (* 0.35 (- 1.0 (smoothstep 0.858 1.16
                                 (dial-distance (- p (vec2 0.0 0.044)) span)))))
         (alpha (+ cover (* shadow (- 1.0 cover))))
         (rgb (* paper (/ cover (max 0.0001 alpha)))))
    (set-output color (vec4 (mix rgb (srgb rgb) (swizzle finish :w))
                            alpha))))

(define-shader-program dial
  :vertex dial-vertex
  :fragment dial-fragment)
