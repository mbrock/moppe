;;; A plan view, from open ground on the left into shade on the right.
(define-shader thickets-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((grid (* uv (vec2 160.0 80.0)))
         (cell (floor grid))
         (canopy (* 0.9 (swizzle uv :x)))
         (wet (swizzle knobs :x))
         (beds (shrub-beds cell (vec3 0.0 1.0 0.0) wet canopy
                           (swizzle knobs :y) (swizzle knobs :z) 1.0))
         (scrub (* beds (vec3 0.13 0.065 0.095)))
         (pick (plant-hash (cell-identity cell) (uint 47)))
         (juniper (vec3 0.21 0.87 0.85))
         (hazel (vec3 1.0 0.76 0.23))
         (rose (vec3 1.0 0.34 0.51))
         (ink (if (< pick (swizzle scrub :x)) juniper
                  (if (< pick (+ (swizzle scrub :x) (swizzle scrub :y)))
                      hazel rose)))
         (field (mix (vec3 0.25 0.35 0.29) (vec3 0.05 0.10 0.14) canopy))
         (wash (+ (* juniper (swizzle beds :x)) (* hazel (swizzle beds :y))
                  (* rose (swizzle beds :z))))
         (paper (+ field (* wash (if (> (swizzle knobs :w) 0.5) 0.32 0.85))))
         (d (- (fract grid) (vec2 0.5 0.5)))
         (kept (and (< pick (dot scrub (vec3 1.0 1.0 1.0)))
                    (< (dot d d) 0.24) (> (swizzle knobs :w) 0.5))))
    (set-output color (vec4 (if kept ink paper) 1.0))))

(define-shader-program thickets :vertex present-vertex :fragment thickets-fragment)
