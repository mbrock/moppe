;;; Colonies around the waterline. The locations are independent of the
;;; meadow lattice: shoreline plants have longer silhouettes and need to
;;; survive well beyond the last individual flowers. Draw them with the
;;; same botanical meshes, indirect buffers, wind field and moving light.

;;; A pad lies flat on the four corners that actually support it.
;;; Centred differences here would look a cell too far inland and
;;; erase whole rectangular blocks beside a steep bank.
(define-shader-abstraction sheet-grade (grid extent)
  `(let* ((g (floor ,grid))
          (a (swizzle (sheet-at water-levels g ,extent) :x))
          (b (swizzle (sheet-at water-levels (+ g (vec2 1.0 0.0)) ,extent) :x))
          (c (swizzle (sheet-at water-levels (+ g (vec2 0.0 1.0)) ,extent) :x))
          (d (swizzle (sheet-at water-levels (+ g (vec2 1.0 1.0)) ,extent) :x))
          (du (max (abs (- b a)) (abs (- d c))))
          (dv (max (abs (- c a)) (abs (- d b)))))
     (* (swizzle scale :y) (max (/ du (swizzle scale :x))
                                (/ dv (swizzle scale :z))))))

;;; Both levels of detail share the same position, yaw, size and
;;; colour. Do not lose a flower or change its leaf pattern at the swap.
(define-shader-abstraction grow-water-plant (id pos reed rush size)
  `(let* ((bloom (< (plant-hash ,id (uint 36)) 0.27))
          (kind (if ,reed (uint 0) (if bloom (uint 2) (uint 1))))
          (slice (+ kind (if ,size (uint 10) (uint 13))))
          (slot (atomic-add arguments (+ (botanical-counters) slice) (uint 1))))
     (when (< slot (flower-limit))
       (let* ((dst (* (+ (* slice (flower-limit)) slot) (uint 2)))
              (yaw (* 6.2831853 (plant-hash ,id (uint 37))))
              (vigor (plant-hash ,id (uint 38)))
              (hue (plant-hash ,id (uint 39)))
              (scale-v (if ,reed
                           (+ 0.56 (* 0.44 vigor) (* 0.30 ,rush))
                           (+ 0.65 (* 0.53 vigor))))
              (point (swizzle ,pos :xz))
              (sway (shoot-wind point (swizzle camera-position :w) 0.0))
              (last (shoot-wind point (swizzle relief :z) 0.0)))
         (atomic-add arguments (+ (* slice (uint 5)) (uint 1)) (uint 1))
         (set-buffer-element instances dst (vec4 ,pos scale-v))
         (set-buffer-element instances (+ dst (uint 1))
                             (vec4 yaw sway last hue))))))

(define-shader water-plants-compute
    (:stage :compute
     :workgroup-size (64 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((frame :uniform-block :binding 0 :members #.*frame*)
                 (grass :uniform-block :binding 1 :members #.*grass*)
                 (instances :storage-buffer :binding 2 :element :vec4
                            :access :read-write)
                 (arguments :storage-buffer :binding 3 :element :uint
                            :access :read-write)
                 (terrain :uniform-block :binding 4 :members #.*terrain*)
                 (road-segments :storage-buffer :binding 5 :element :vec4)
                 (road-index :storage-buffer :binding 6 :element :uint)
                 (heights :texture-2d :binding 0)
                 (fine-heights :texture-2d :binding 2)
                 (water-levels :texture-2d :binding 11)
                 (flow :texture-2d :binding 12)
                 (linear-repeat :sampler :binding 1)))
  (let* ((index (swizzle invocation :x))
         (side (uint (swizzle window :z)))
         (cell (+ (swizzle window :xy)
                  (vec2 (float (mod index side)) (float (/ index side)))))
         (tile (swizzle window :w))
         (eye (swizzle camera-position :xyz))
         (centre (* (+ cell (vec2 0.5 0.5)) tile))
         (across (- centre (swizzle eye :xz)))
         (reach (swizzle habitat :x))
         (extent (swizzle size :xy))
         (coarse (* centre (swizzle lattice :xy))))
    (when (and (< index (* side side)) (< (dot across across) (* reach reach)))
      ;; Dry sites carry the coarse bed height. Check for actual water
      ;; before consulting the finer ground to keep dry hollows dry.
      (let* ((h (* (height-at heights (floor coarse) extent) (swizzle scale :y)))
             (world (vec3 (swizzle centre :x) h (swizzle centre :y)))
             (clip (* view-proj (vec4 (- world eye) 1.0)))
             (w (swizzle clip :w))
             (pad (+ 3.0 (* 0.5 (swizzle scale :x)))))
        (when (and (> w (* -1.0 pad))
                   (< (abs (swizzle clip :x)) (+ w (* pad 2.0)))
                   (< (abs (swizzle clip :y)) (+ w (* pad 3.0))))
          (let* ((id (cell-identity cell))
                 (jitter (vec2 (plant-hash id (uint 31))
                               (plant-hash id (uint 32))))
                 (xz (+ centre (* (- jitter (vec2 0.5 0.5)) (* tile 0.82))))
                 (grid (* xz (swizzle lattice :xy))))
            (when (wet-cell heights water-levels grid extent)
              (let* ((sheet (sheet-between water-levels grid extent))
                     (water (* (swizzle sheet :x) (swizzle scale :y)))
                     (bed (* (ground-height-between heights fine-heights
                                                     grid extent)
                             (swizzle scale :y)))
                     (depth (- water bed))
                     (rise (/ (- water (swizzle relief :x))
                              (max 1.0 (swizzle relief :y))))
                     (pos (vec3 (swizzle xz :x) water (swizzle xz :y)))
                     (delta (- pos eye))
                     (distance (sqrt (dot delta delta))))
                (when (and (< distance reach) (< rise 0.596) (> rise 0.0005)
                           (< (swizzle sheet :y) 0.16)
                           (> depth -0.07) (< depth 1.55))
                  (let* ((uv (/ (+ grid (vec2 0.5 0.5)) extent))
                         (current (swizzle (sample-level flow linear-repeat
                                                         uv 0.0) :xy))
                         (speed (sqrt (dot current current)))
                         ;; Coherent arms and open channels within each bed.
                         (shelter (value-noise (* xz 0.039)))
                         (rush (+ (* 0.40 shelter)
                                  (* 0.60 (value-noise (* xz 0.31)))))
                         (raft (+ (* 0.27 shelter)
                                  (* 0.73 (value-noise
                                            (+ (* xz 0.36) (vec2 35.1 8.2))))))
                         (shallow (- 1.0 (smoothstep 0.018 0.195 depth)))
                         (stems (* shallow (mix 0.32 1.0
                                     (smoothstep 0.28 0.56 rush))
                                   (- 1.0 (smoothstep 0.13 0.85 speed))))
                         ;; Leaves stay on quiet, level water. A steep
                         ;; sheet is a rapid or the edge of a land cell.
                         (grade (sheet-grade grid extent))
                         (leaves (* (smoothstep 0.065 0.17 depth)
                                    (- 1.0 (smoothstep 0.78 1.55 depth))
                                    (- 1.0 (smoothstep 0.04 0.12 speed))
                                    (smoothstep 0.47 0.73 raft)
                                    (- 1.0 (smoothstep 0.0005 0.006 grade))))
                         (pick (plant-hash id (uint 33)))
                         (reed (< pick stems))
                         (lod (plant-hash id (uint 34)))
                         ;; Flat leaves merge into a strip much sooner from
                         ;; the bank than when seen from the air.
                         (down (clamp (/ (abs (swizzle delta :y))
                                         (max distance 0.10)) 0.0 1.0))
                         (flat (+ 0.44 (* 0.56 down)))
                         (end (* reach (if reed 1.0 flat)))
                         (fade (- 1.0 (smoothstep (* end 0.60) end distance)))
                         (survive (* (smoothstep 0.40 0.56 (- 1.0 rise))
                                     (step 0.001 (swizzle habitat :y)))))
                    (when (and (or reed (< (plant-hash id (uint 40)) leaves))
                               (< (plant-hash id (uint 35)) (* fade survive)))
                      (let* ((pixel (* (swizzle habitat :w)
                                       (if reed 1.0 (max 0.68 flat))))
                             (fine (< distance (* pixel
                                                  (+ 0.005 (* 0.010 lod))))))
                        ;; The bed predates the road. Keep whole clumps
                        ;; clear of fill and decks at flooded crossings.
                        (let* ((nearest
                                 (road-nearest road-segments road-index xz
                                               (< distance 300.0)))
                               (road (road-point road-segments road-index
                                                 xz nearest))
                               (span (+ (road-point-half-width road)
                                        (road-point-shoulder road) 0.26)))
                          (when (or (< (swizzle nearest :w) 0.0)
                                    (> (road-point-footpath road) 0.5)
                                    (> (abs (road-point-across road)) span))
                            (grow-water-plant id pos reed rush fine)))))))))))))))

(define-shader-program water-plants
  :compute water-plants-compute)
