;;; An enamel compass carried in the hand. Its entire relief fits on
;;; one small quad. Work in radii on the tilted face so the divisions,
;;; the Slug inlays and the pointer all agree, even as the dial rises.
(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *dial*
    '((projection :mat4)
      (placement :vec4)     ; centre in points, radius, drawable pixel in radii
      (relief :vec4)        ; vertical scale, perspective, boss, selection lift
      (bearing :vec4)       ; pointing direction, sector count, time
      (lighting :vec4)      ; key in the plane, daylight, direct sun
      (finish :vec4))))     ; sky tint in display space, linear output

(define-shader dial-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (local :vec2 :location 0))
     :resources ((dial :uniform-block :binding 0 :members #.*dial*)))
  (let* ((p (* (- (quad-corner vertex-index) (vec2 0.5 0.47)) 2.92))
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

(define-shader-function dial-metal (light glint)
  (let* ((polish (+ 0.42 (* 0.58 light)))
         (gold (mix (vec3 0.22 0.109 0.041) (vec3 1.0 0.758 0.37) polish)))
    (+ gold (* (vec3 1.0 0.93 0.67) glint))))

;;; A jeweller's rolled edge. Reverse the reflection on the return lip.
(define-shader-function dial-bevel (dist width aa light gleam)
  (let* ((s (/ dist width))
         (normal (- (* 2.0 (smoothstep -0.4 0.4 s)) 1.0))
         (rim (dial-metal (* normal light) (* gleam 0.61)))
         (cut (dial-ink (+ s 0.42) 0.14 (/ aa width)))
         (col (+ rim (* (vec3 0.58 0.43 0.21) cut))))
    (* col (+ 0.58 (* 0.42 (dial-ink s 0.78 (/ aa width)))))))

(define-shader-function dial-face (p r axis count boss lift key aa)
  (let* ((a (dial-angle p axis))
         (radial (/ p (max r 0.0001)))
         (light (dot radial key))
         (shimmer (expt (max 0.0 light) 54.0))
         (gleam (+ shimmer (* 0.53 (expt (max 0.0 (- 0.0 light)) 26.0))))
         (step-angle (/ 6.28318531 count))
         (seam (* step-angle r
                  (abs (- (fract (/ a step-angle)) 0.5))))
         (edge (* r (- (* step-angle 0.5) a)))
         (active (smoothstep (- 0.0 aa) aa edge))
         (grain (mist-hash2 (floor (* p 195.0))))
         (fleck (smoothstep 0.943 1.0 grain))
         (mottle (mist-noise2 (* p 14.0)))
         (patina (+ (* 0.048 (- mottle 0.5)) (* 0.038 (- grain 0.5))))
         (enamel (mix (vec3 0.036 0.084 0.108) (vec3 0.135 0.228 0.253)
                      (+ 0.43 (* 0.38 (dot p key)) patina)))
         (honey (mix (vec3 0.50 0.21 0.03) (vec3 0.99 0.58 0.078)
                     (+ 0.37 (* 0.25 lift) (* 0.16 light) (* 0.12 mottle))))
         (lacquer (+ (mix enamel honey active)
                     (* (vec3 1.0 0.84 0.51)
                        (+ patina (* fleck 0.097)
                           (* shimmer (smoothstep 0.22 0.87 r) 0.14)))))
         (depth (min seam (min (- 0.866 r) (- r boss))))
         (shade (+ 0.52 (* 0.48 (smoothstep 0.0 0.055 depth))))
         (lip (* (smoothstep 0.007 0.014 depth)
                 (- 1.0 (smoothstep 0.014 0.039 depth))))
         (pool (+ (* lacquer shade)
                  (* (vec3 0.58 0.34 0.12) lip (+ 0.044 (* 0.87 active)))))
         (part (dial-ink seam 0.008 aa))
         (wire (mix (dial-metal light (* 0.2 gleam))
                    (vec3 1.04 0.865 0.494) (dial-ink edge 0.008 aa)))
         (field (mix pool wire part))
         (hub (mix (vec3 0.13 0.077 0.045) (vec3 0.333 0.216 0.115)
                   (+ 0.43 (* 0.44 light) (* 0.3 mottle))))
         (boss-col (* (+ hub (* (vec3 1.0 0.79 0.52) patina))
                      (+ 0.74 (* 0.26 (smoothstep 0.0 0.055 (- boss r))))))
         (centre (mix boss-col field (smoothstep (- boss aa) (+ boss aa) r)))
         (inner (mix centre (dial-bevel (- r boss) 0.019 aa light gleam)
                     (dial-ink (- r boss) 0.019 aa)))
         (scale (dial-angle p (vec2 1.0 0.0)))
         (minor (abs (- (fract (+ (* scale 20.371833) 0.5)) 0.5)))
         (major (abs (- (fract (+ (* scale 2.546479) 0.5)) 0.5)))
         (long-tick (dial-ink major 0.05 aa))
         (tick-end (+ 0.915 (* long-tick 0.037)))
         (line (* (dial-ink (* 0.044 minor) (+ 0.002 (* long-tick 0.001)) aa)
                  (smoothstep 0.882 0.89 r)
                  (- 1.0 (smoothstep (- tick-end aa) (+ tick-end aa) r))))
         (brass (dial-metal light (* 0.7 gleam)))
         (etched (mix (+ (* brass 0.28) (* (vec3 1.0 0.8 0.6) patina))
                      (+ brass (vec3 0.21 0.18 0.094)) line))
         (ring (mix inner etched (smoothstep 0.859 0.865 r)))
         (border (mix ring (dial-bevel (- r 0.862) 0.009 aa light gleam)
                      (dial-ink (- r 0.862) 0.009 aa)))
         (lip-outer (dial-bevel (- r 0.98) 0.02 aa light gleam))
         (case-col (mix border lip-outer (smoothstep (- 0.96 aa) (+ 0.96 aa) r))))
    (+ case-col (* (vec3 0.36 0.22 0.064)
                   (dial-ink (- r 0.994) 0.003 aa)))))

(define-shader-function dial-length (v)
  (sqrt (dot v v)))

(define-shader-function dial-unproject (uv ratio tilt)
  (let* ((d (max 0.3 (+ ratio (* (swizzle uv :y) tilt)))))
    (/ (vec2 (* (swizzle uv :x) ratio) (swizzle uv :y)) d)))

(define-shader dial-fragment
    (:stage :fragment
     :inputs ((local :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((dial :uniform-block :binding 0 :members #.*dial*)))
  (let* ((ratio (swizzle relief :x))
         (tilt (swizzle relief :y))
         (p (dial-unproject local ratio tilt))
         (r (dial-length p))
         (aa (* 0.66 (swizzle placement :w)))
         (key (swizzle lighting :xy))
         (day (swizzle lighting :z))
         (beam (swizzle lighting :w))
         (height (+ 0.048 (* 0.27 (- 1.0 ratio))))
         (base (dial-unproject (- local (vec2 0.0 height)) ratio tilt))
         (s (dial-length base))
         (side (dial-ink s 1.0 aa))
         (shadow-p (* (+ local (* key 0.093)) (vec2 0.89 0.93)))
         (shadow (* 0.67 (- 1.0 (smoothstep 0.69 1.19
                              (dial-length (- shadow-p (vec2 0.0 0.124)))))))
         (ground-dist (dial-length (* (- local (vec2 -0.07 1.027))
                                 (vec2 1.52 6.9))))
         (contact (* 0.48 (- 1.0 (smoothstep 0.08 1.0 ground-dist))))
         (wood (* (vec3 0.315 0.17 0.071)
                  (+ 0.66 (* 0.46 (dot p key))
                     (* 0.28 (dial-ink s 0.986 aa))
                     (* 0.52 (dial-ink (- s 0.993) 0.003 aa)))))
         (under (mix (vec3 0.044 0.03 0.023) wood side))
         (face (only-where (< r 1.025) (vec3 0.0 0.0 0.0)
                 (dial-face p r (swizzle bearing :xy) (swizzle bearing :z)
                            (swizzle relief :z) (swizzle relief :w) key aa)))
         (cover (dial-ink r 1.0 aa))
         (metal (mix under face cover))
         ;; Four square nails, cut on the diagonal.
         (sx (abs (swizzle p :x)))
         (sy (abs (swizzle p :y)))
         (diamond (+ (abs (- (max sx sy) 0.953)) (min sx sy)))
         (stud (dial-ink diamond 0.053 aa))
         (insert (mix (vec3 0.18 0.087 0.028) (vec3 1.0 0.82 0.41)
                      (+ (dial-ink (- diamond 0.043) 0.006 aa)
                         (dial-ink diamond 0.019 aa))))
         (varnish (mix metal insert stud))
         (body (* varnish (swizzle finish :xyz)))
         (opacity (max (max (max shadow contact) side) (max cover stud)))
         ;; A brief glint rides the rim as a sector is lifted. The softer
         ;; sky reflection stays at night, without dimming the lettering.
         (spark (- p (* key 0.986)))
         (d (dial-length spark))
         (spikes (min (abs (swizzle spark :x)) (abs (swizzle spark :y))))
         (ray (* (- 1.0 (smoothstep 0.0 0.012 spikes))
                 (- 1.0 (smoothstep 0.0 0.155 d))))
         (bloom (* (+ 0.12 (* 0.2 day) (* 0.49 beam))
                   (+ 1.0 (* 0.75 (- 1.0 (swizzle relief :w))))
                   (+ (* 0.31 (exp (* -8.0 d))) (* 1.84 (exp (* -49.0 d)))
                      (* 0.98 ray))))
         (alpha (min 1.0 (+ opacity bloom)))
         (lit (+ (* body opacity)
                 (* (vec3 1.0 0.752 0.34) bloom)))
         (rgb (max (vec3 0.0 0.0 0.0) (/ lit (max 0.0001 alpha)))))
    (set-output color (vec4 (mix rgb (srgb rgb) (swizzle finish :w))
                            alpha))))

(define-shader-program dial
  :vertex dial-vertex
  :fragment dial-fragment)
