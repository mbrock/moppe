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
               (relative :vec3 :location 0)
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
         ;; Standing labels and emissive surfaces both supply their own
         ;; light. Only standing labels use camera-facing screen offsets.
         (placement (float (bit-cast :uint (swizzle words :w))))
         (emissive (step 0.5 placement))
         (standing (- emissive (step 1.5 placement)))
         (filter-pixels (max (swizzle origin-row :w) 1.0))
         (low (swizzle glyph-bounds :xy))
         (span (max (- (swizzle glyph-bounds :zw) low) (vec2 0.0001 0.0001)))
         (size (swizzle temporal :xy))
         ;; Dynamic dilation: the outline's edges as they land on screen
         ;; say how many pixels an em is along each axis, and the quad grows
         ;; past the outline by a fixed number of pixels at whatever size it
         ;; is drawn.  Never by more than an em, should an edge fall behind
         ;; the eye.
         (eye (swizzle camera-position :xyz))
         ;; A placed line's two spare axis words hold its horizontal
         ;; rounding remainder. Keep both that and the glyph extents
         ;; small until the eye has come out, including for motion.
         (remainder (if (> standing 0.5) (vec3 0.0 0.0 0.0)
                        (vec3 (swizzle axis-x-row :w) 0.0
                              (swizzle axis-y-row :w))))
         ;; A backlit sign rides with the nearest copy of its structure.
         ;; Use the same image for both clips so the map seam imparts no
         ;; motion. Screen labels and unlit paint keep their own anchors.
         (inv-period (swizzle world-gi :xy))
         (laps (floor (+ (* (swizzle (- origin eye) :xz) inv-period)
                         (vec2 0.5 0.5))))
         (shift (if (> placement 1.5)
                    (/ laps (max inv-period (vec2 1.0e-8 1.0e-8)))
                    (vec2 0.0 0.0)))
         (anchor (- origin (vec3 (swizzle shift :x) 0.0 (swizzle shift :y))))
         (base (- anchor eye))
         (corner-rel (+ base remainder (* axis-x (swizzle low :x))
                        (* axis-y (swizzle low :y))))
         (low-clip (* view-proj (vec4 corner-rel 1.0)))
         (x-clip (* view-proj (vec4 (+ corner-rel
                                       (* axis-x (swizzle span :x)))
                                    1.0)))
         (y-clip (* view-proj (vec4 (+ corner-rel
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
         (offset (if (> standing 0.5) (vec3 0.0 0.0 0.0)
                     (+ remainder (* axis-x (swizzle at :x))
                        (* axis-y (swizzle at :y)))))
         (rel (+ base offset))
         ;; Where a label's corner falls on screen from its point, in NDC.
         (screen (+ (vec2 (swizzle axis-x-row :w) (swizzle axis-y-row :w))
                    (* (swizzle axis-x :xy) (swizzle at :x))
                    (* (swizzle axis-y :xy) (swizzle at :y))))
         (ndc (* screen (* 2.0 (vec2 (/ (swizzle size :y)
                                        (max (swizzle size :x) 1.0))
                                     1.0))))
         (point-clip (* view-proj (vec4 rel 1.0)))
         (point-then (* previous-view-proj
                        (vec4 (+ (- anchor
                                    (swizzle previous-camera-position :xyz))
                                 offset)
                              1.0)))
         (current (if (> standing 0.5) (clip-offset point-clip ndc) point-clip))
         (before (if (> standing 0.5) (clip-offset point-then ndc) point-then)))
    (set-output clip-position (clip current (swizzle temporal :zw)))
    (set-output relative rel)
    (set-output em at)
    (set-output bounds glyph-bounds)
    (set-output ink color)
    (set-output glyph (vec4 (float (bit-cast :uint (swizzle words :x)))
                            (float (bit-cast :uint (swizzle words :y)))
                            (float (bit-cast :uint (swizzle words :z)))
                            filter-pixels))
    (set-output facing (vec4 (cross-product axis-x axis-y) emissive))
    (set-output here current)
    (set-output then before)))

(define-overlay-fragment world-text-fragment
    (:stage :fragment
     :inputs ((relative :vec3 :location 0)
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
                 (cloud-shade :storage-buffer :binding 10 :element :float)
                 (light-data :storage-buffer :binding 11 :element :vec4)
                 (closure :texture-2d :binding 9)
                 (sky-gi :texture-2d :binding 10)
                 (horizon-a :texture-2d :binding 11)
                 (horizon-b :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)
                 (shadow-compare :sampler :binding 3)))
  (let* ((coverage (slug-coverage em bounds glyph curves bands))
         (alpha (* (swizzle ink :w) coverage))
         (camera (swizzle camera-position :xyz))
         (world (+ relative camera))
         (eye (normalize (* -1.0 relative)))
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
         (direct (* (sun-lit-relative shadow-map shadow-compare relative world
                                      0.15 0.5)
                    h-lit))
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
(define-shader-program world-text-overlay
  :vertex world-text-vertex
  :fragment world-text-fragment-overlay)

;;; -- analytic quadratic Bézier HUD curves ---------------------------------
;;;
;;; Exact per-pixel quadratic Bézier distance evaluation (closed-form depressed
;;; cubic) for cartographic rivers, roads, trails, contours, and vector line
;;; work.  Each curve instance is six vec4 rows (render::BezierCurve) drawn as
;;; a tight dilated bounding quad with exact rect or disc clipping and analytic
;;; rounded-cap dashing.

(define-shader-function cbrt-signed (v)
  (let* ((a (abs v)))
    (if (< a 0.000000000001)
        0.0
        (* (if (< v 0.0) -1.0 1.0) (expt a 0.33333334)))))

;;; Abramowitz & Stegun 4.4.45 arccos approximation (< 6e-5 rad error on [-1,1]).
(define-shader-function approx-acos (x)
  (let* ((ax (clamp (abs x) 0.0 1.0))
         (poly (+ 1.5707288
                  (* ax (+ -0.2121144
                           (* ax (+ 0.0742610 (* ax -0.0187293)))))))
         (res (* (sqrt (max (- 1.0 ax) 0.0)) poly)))
    (if (< x 0.0) (- 3.1415927 res) res)))

;;; Exact closest distance and curve parameter t in [0, 1] from POS to the
;;; quadratic Bézier (P0, P1, P2).  Returns vec2(distance, t).
(define-shader-function quad-bezier-dist (pos p0 p1 p2)
  (let* ((a (- p1 p0))
         (b (+ (- p0 (* 2.0 p1)) p2))
         (c (* 2.0 a))
         (d (- p0 pos))
         (bb (dot b b)))
    (if (< bb (max 0.000001 (* 0.0005 (dot a a))))
        ;; Straight or near-straight segment (sag < 0.3% of chord): exact
        ;; segment projection avoids float32 cubic cancellation when bb -> 0.
        (let* ((seg (- p2 p0))
               (len2 (max (dot seg seg) 0.00000001))
               (tt (clamp (/ (dot (- pos p0) seg) len2) 0.0 1.0))
               (q (- (+ p0 (* seg tt)) pos)))
          (vec2 (sqrt (dot q q)) tt))
        (let* ((kk (/ 1.0 bb))
               (kx (* kk (dot a b)))
               (ky (* kk (/ (+ (* 2.0 (dot a a)) (dot d b)) 3.0)))
               (kz (* kk (dot d a)))
               (p (- ky (* kx kx)))
               (p3 (* p p p))
               (q (+ (* kx (- (* 2.0 kx kx) (* 3.0 ky))) kz))
               (h (+ (* q q) (* 4.0 p3))))
          (if (>= h 0.0)
              (let* ((s (sqrt h))
                     (u (+ (cbrt-signed (* 0.5 (- s q)))
                           (cbrt-signed (* 0.5 (- (* -1.0 s) q)))))
                     (tt (clamp (- u kx) 0.0 1.0))
                     (v (+ d (* (+ c (* b tt)) tt))))
                (vec2 (sqrt (dot v v)) tt))
              (let* ((z (sqrt (max (* -1.0 p) 0.00000001)))
                     (arg (clamp (/ q (* 2.0 p z)) -1.0 1.0))
                     (ang (* 0.33333334 (approx-acos arg)))
                     (m (cos ang))
                     (n (* (sin ang) 1.7320508))
                     (t1 (clamp (- (* (+ m m) z) kx) 0.0 1.0))
                     (t2 (clamp (- (* (- (* -1.0 n) m) z) kx) 0.0 1.0))
                     (v1 (+ d (* (+ c (* b t1)) t1)))
                     (v2 (+ d (* (+ c (* b t2)) t2)))
                     (d1 (dot v1 v1))
                     (d2 (dot v2 v2)))
                (if (<= d1 d2)
                    (vec2 (sqrt d1) t1)
                    (vec2 (sqrt d2) t2))))))))

;;; A first-order distance from the equation of the ellipse leaves
;;; rectangular streaks beyond the ends of nearly edge-on rings.
;;; Instead find a closest point. For radii a >= b and p in the first
;;; quadrant, the condition that p - nearest is normal to the rim gives
;;; q = (a*x/(s + a*a - b*b), b*y/s), with nearest = radii * q.
;;; Start at the lower bound on s from each component <= 1. Newton on
;;; 1/length(q) - 1 converges towards the unit circle from below.
(define-shader-function ellipse-step (s diff p)
  (let* ((den (vec2 (+ diff s) s))
         (q (/ p den))
         (r2 (dot q q))
         (slope (dot q (/ q den)))
         (step (/ (* (- (sqrt r2) 1.0) r2) (max 0.0000000001 slope))))
    (+ s (max 0.0 step))))

(define-shader-function ellipse-distance (pos center axis radii sun)
  (let* ((other (vec2 (- 0.0 (swizzle axis :y)) (swizzle axis :x)))
         (p (- pos center))
         (x (dot p axis))
         (y (dot p other))
         (local (vec2 (abs x) (abs y)))
         (rp (* radii local))
         (r2 (* radii radii))
         (diff (max 0.0 (- (swizzle r2 :x) (swizzle r2 :y))))
         (s (max 0.000001 (max (- (swizzle rp :x) diff) (swizzle rp :y))))
         (s1 (ellipse-step s diff rp))
         (s2 (ellipse-step s1 diff rp))
         (s3 (ellipse-step s2 diff rp))
         (s4 (ellipse-step s3 diff rp))
         (s5 (ellipse-step s4 diff rp))
         ;; Reconstruct the second component on the unit circle, even on
         ;; the symmetry axis where s and y both tend to zero.
         (u (min 1.0 (/ (swizzle rp :x) (+ s5 diff))))
         (v (sqrt (max 0.0 (- 1.0 (* u u)))))
         (delta (- local (* radii (vec2 u v))))
         (d (sqrt (dot delta delta)))
         ;; Keep the glint in screen space as the major axis turns.
         (radial (+ (* axis (if (< x 0.0) (- 0.0 u) u))
                    (* other (if (< y 0.0) (- 0.0 v) v))))
         (shine (clamp (dot radial sun) 0.0 1.0))
         (peak (* shine shine shine shine)))
    (vec2 d (* peak peak peak))))

(define-shader hud-bezier-vertex
    (:stage :vertex
     :inputs ((vertex-index :uint :built-in :vertex-index)
              (instance-index :uint :built-in :instance-index))
     :outputs ((clip-position :vec4 :built-in :position)
               (pos :vec2 :location 0)
               (v-p01 :vec4 :location 1 :interpolation :flat)
               (v-p2w :vec4 :location 2 :interpolation :flat)
               (v-fill :vec4 :location 3 :interpolation :flat)
               (v-casing :vec4 :location 4 :interpolation :flat)
               (v-style :vec4 :location 5 :interpolation :flat)
               (v-clip :vec4 :location 6 :interpolation :flat))
     :resources ((hud :uniform-block :binding 0 :members #.*hud*)
                 (curves :storage-buffer :binding 1 :element :vec4)))
  (let* ((row (* instance-index (uint 6.0)))
         (p01 (buffer-element curves row))
         (p2w (buffer-element curves (+ row (uint 1.0))))
         (fill (buffer-element curves (+ row (uint 2.0))))
         (casing (buffer-element curves (+ row (uint 3.0))))
         (style (buffer-element curves (+ row (uint 4.0))))
         (clip-box (buffer-element curves (+ row (uint 5.0))))
         (p0 (swizzle p01 :xy))
         (p1 (swizzle p01 :zw))
         (p2 (swizzle p2w :xy))
         (pixels-per-point (max (swizzle output :y) 0.5))
         (ellipse (= (swizzle style :y) -5.0))
         (max-hw (+ (if ellipse (swizzle style :z)
                        (max (swizzle p2w :z) (swizzle p2w :w)))
                    (max (swizzle style :x) 0.0)))
         (pad (+ max-hw (if ellipse 0.52 0.0) (/ 2.0 pixels-per-point)))
         (bounds (if ellipse
                     (let* ((u (* p2 (swizzle p2w :z)))
                            (v (* (swizzle p2 :yx) (swizzle p2w :w))))
                       (sqrt (+ (* u u) (* v v))))
                     (vec2 0.0 0.0)))
         (raw-lo (- (if ellipse (- p0 bounds) (min (min p0 p1) p2))
                    (vec2 pad pad)))
         (raw-hi (+ (if ellipse (+ p0 bounds) (max (max p0 p1) p2))
                    (vec2 pad pad)))
         (c-pad (/ 1.5 pixels-per-point))
         (rect-clip (>= (swizzle clip-box :w) 0.0))
         (clip-lo (if rect-clip
                      (- (swizzle clip-box :xy) (vec2 c-pad c-pad))
                      (- (swizzle clip-box :xy)
                         (vec2 (+ (swizzle clip-box :z) c-pad)
                               (+ (swizzle clip-box :z) c-pad)))))
         (clip-hi (if rect-clip
                      (+ (swizzle clip-box :zw) (vec2 c-pad c-pad))
                      (+ (swizzle clip-box :xy)
                         (vec2 (+ (swizzle clip-box :z) c-pad)
                               (+ (swizzle clip-box :z) c-pad)))))
         (lo (max raw-lo clip-lo))
         (hi (min raw-hi clip-hi))
         (valid (and (< (swizzle lo :x) (swizzle hi :x))
                     (< (swizzle lo :y) (swizzle hi :y))))
         (pt (if valid
                 (+ lo (* (- hi lo) (quad-corner vertex-index)))
                 (vec2 -10000.0 -10000.0))))
    (set-output clip-position
                (clip (* projection (vec4 pt 0.0 1.0)) (vec2 0.0 0.0)))
    (set-output pos pt)
    (set-output v-p01 p01)
    (set-output v-p2w p2w)
    (set-output v-fill fill)
    (set-output v-casing casing)
    (set-output v-style style)
    (set-output v-clip clip-box)))

(define-shader hud-bezier-fragment
    (:stage :fragment
     :inputs ((pos :vec2 :location 0)
              (v-p01 :vec4 :location 1 :interpolation :flat)
              (v-p2w :vec4 :location 2 :interpolation :flat)
              (v-fill :vec4 :location 3 :interpolation :flat)
              (v-casing :vec4 :location 4 :interpolation :flat)
              (v-style :vec4 :location 5 :interpolation :flat)
              (v-clip :vec4 :location 6 :interpolation :flat))
     :outputs ((color :vec4 :location 0))
     :resources ((hud :uniform-block :binding 0 :members #.*hud*)))
  (let* ((aa (/ 1.0 (max (swizzle output :y) 0.5)))
         (edge (if (>= (swizzle v-clip :w) 0.0)
                   (max (max (- (swizzle v-clip :x) (swizzle pos :x))
                             (- (swizzle pos :x) (swizzle v-clip :z)))
                        (max (- (swizzle v-clip :y) (swizzle pos :y))
                             (- (swizzle pos :y) (swizzle v-clip :w))))
                   (let* ((dc (- pos (swizzle v-clip :xy))))
                     (- (sqrt (dot dc dc)) (swizzle v-clip :z)))))
         (clip-cov (- 1.0 (smoothstep (* -0.5 aa) (* 0.5 aa) edge))))
    (when (<= clip-cov 0.001)
      (discard))
    (let* ((p0 (swizzle v-p01 :xy))
           (p1 (swizzle v-p01 :zw))
           (p2 (swizzle v-p2w :xy))
           (dash-period (swizzle v-style :y))
           (ellipse (= dash-period -5.0))
           (dt (if ellipse
                   (ellipse-distance pos p0 p2 (swizzle v-p2w :zw) p1)
                   (quad-bezier-dist pos p0 p1 p2)))
           (dist (swizzle dt :x))
           (tt (swizzle dt :y))
           (shine (if ellipse (* tt (swizzle v-style :w)) 0.0))
           (hw (if ellipse
                   (+ (swizzle v-style :z) (* 0.52 shine))
                   (mix (swizzle v-p2w :z) (swizzle v-p2w :w) tt)))
           (eff-dist
             (if (> dash-period 0.001)
                 (let* ((q0 (mix p0 p1 tt))
                        (a (- p1 p0))
                        (b (+ (- p0 (* 2.0 p1)) p2))
                        (bt (+ p0 (* (+ (* 2.0 a) (* b tt)) tt)))
                        (v0 (- bt p0))
                        (v1 (- q0 p0))
                        (v2 (- bt q0))
                        (s (* (+ (sqrt (dot v0 v0))
                                 (* 2.0 (+ (sqrt (dot v1 v1))
                                           (sqrt (dot v2 v2)))))
                              0.33333334))
                        (u (* (fract (/ (+ (swizzle v-style :w) s)
                                        dash-period))
                              dash-period))
                        (dash-on (swizzle v-style :z))
                        (d-out (if (<= u dash-on)
                                   0.0
                                   (min (- u dash-on) (- dash-period u)))))
                   (sqrt (+ (* dist dist) (* d-out d-out))))
                 dist))
           (core-cov (- 1.0 (smoothstep (- hw (* 0.5 aa)) (+ hw (* 0.5 aa))
                                        eff-dist)))
           (case-extra (max (swizzle v-style :x) 0.0))
           (has-case (and (> case-extra 0.001)
                          (> (swizzle v-casing :w) 0.001)))
           (case-hw (+ hw case-extra))
           ;; Negative dash periods select the luminous pen. Evaluate
           ;; the core and its soft shoulder at the same closest point.
           ;; The compact quartic has zero slope at both boundaries.
           (glow (< dash-period -0.5))
           (case-cov (if has-case
                         (if glow
                             (let* ((d (clamp (/ (- eff-dist hw) case-extra)
                                             0.0 1.0))
                                    (k (- 1.0 d)))
                               (* k k k (+ 1.0 (* 3.0 d))))
                             (- 1.0 (smoothstep (- case-hw (* 0.5 aa))
                                                (+ case-hw (* 0.5 aa))
                                                eff-dist)))
                         0.0))
           (power (if (and glow (not ellipse))
                      (mix (swizzle v-style :z) (swizzle v-style :w) tt)
                      1.0))
           (a-core (* power (swizzle v-fill :w) core-cov))
           (a-case (* power (min 1.0 (+ (swizzle v-casing :w) (* 0.35 shine)))
                      case-cov))
           (out-a (+ a-core (* a-case (- 1.0 a-core))))
           (final-a (* out-a clip-cov)))
      (when (<= final-a 0.001)
        (discard))
      ;; Adjacent spans own opposite halves of one end plane. In
      ;; particular, the soft light must not make beads at each knot.
      ;; Trim only the cap. A tight bend can cross its own end plane.
      (when (and (< dash-period -1.5) (not ellipse))
        (when (and (<= tt 0.0001)
                   (or (= dash-period -2.0) (= dash-period -4.0))
                   (< (dot (- pos p0) (- p1 p0)) 0.0))
          (discard))
        (when (and (>= tt 0.9999) (<= dash-period -3.0)
                   (>= (dot (- pos p2) (- p2 p1)) 0.0))
          (discard)))
      (let* ((core (mix (swizzle v-fill :xyz) (vec3 1.0 1.0 0.976) shine))
             (out-rgb (/ (+ (* core a-core)
                            (* (swizzle v-casing :xyz)
                               (* a-case (- 1.0 a-core))))
                         (max out-a 0.0001))))
        (set-output color (vec4 (mix out-rgb (srgb out-rgb)
                                     (swizzle output :x))
                                final-a))))))

(define-shader-program hud-bezier
  :vertex hud-bezier-vertex
  :fragment hud-bezier-fragment)
