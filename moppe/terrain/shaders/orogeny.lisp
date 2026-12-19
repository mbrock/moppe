;;; Portable GPU terrain orogeny (FastFlow stream-power & hillslope evolution).
;;;
;;; Lowered by luv-shaderc to MSL, HLSL, SPIR-V, and WGSL with :MATH-MODE
;;; :PRECISE so every IEEE-754 backend evaluates the same terrain bits.
;;; Every kernel stays within 8 storage buffers, uses zero non-zero buffer
;;; offsets, keeps dispatch_args separate from atomic meta counters, and
;;; compacts lists in workgroup shared memory (no wave/subgroup intrinsics).

;;; Geological semantic quantities mirroring moppe/quantities.hh and
;;; moppe/terrain/domain.hh. Checked at shader compile time with zero runtime
;;; cost so every IEEE-754 backend emits bit-identical terrain math.
(define-quantity-kind :area :dimension ((:length 2)))
(define-quantity-kind :elevation-rate
  :dimension ((:length 1) (:duration -1)))
(define-quantity-kind :diffusivity
  :dimension ((:length 2) (:duration -1)))

(define-unit :julian-year :reference :second :magnitude 31557600
  :quantity-kind :duration)

(define-quantity :surface-elevation :kind :length :character :point)
(define-quantity :grid-spacing :kind :length)
(define-quantity :sediment-depth :kind :length)
(define-quantity :ice-thickness :kind :length)
(define-quantity :drainage-area :kind :area)
(define-quantity :elevation-rate :kind :elevation-rate)
(define-quantity :mass-balance-gradient :kind :frequency)
(define-quantity :ice-diffusivity :kind :diffusivity)
(define-quantity :terrain-grade :kind :dimensionless)
(define-quantity :scaling-exponent :kind :dimensionless)
(define-quantity :creep-multiplier :kind :dimensionless)

(eval-when (:compile-toplevel :load-toplevel :execute)
  (defparameter *orogeny-params*
    '((grid :vec4)      ; bit-cast uints: width, height, count, step
      (slots :vec4)     ; bit-cast uints: level, from_slot, to_slot, levels
      (spacing :vec4
       :components ((:x :quantity :grid-spacing :unit :metre)
                    (:y :quantity :grid-spacing :unit :metre)
                    (:z :quantity :duration :unit :julian-year)
                    (:w :quantity :duration :unit :julian-year)))
      (model-a :vec4
       :components ((:x :quantity :duration :unit :julian-year)
                    (:y :quantity :surface-elevation :unit :metre)
                    (:z :quantity :elevation-rate
                        :unit ((:metre 1) (:julian-year -1)))
                    (:w :quantity :drainage-area :unit ((:metre 2)))))
      (model-b :vec4
       :components ((:x :quantity :scaling-exponent :unit :one)
                    (:y :quantity :drainage-area :unit ((:metre 2)))
                    (:z :quantity :elevation-rate
                        :unit ((:metre 1) (:julian-year -1)))
                    (:w :quantity :sediment-depth :unit :metre)))
      (creep-p :vec4
       :components ((:x :quantity :drainage-area :unit ((:metre 2)))
                    (:y :quantity :terrain-grade :unit :one)
                    (:z :quantity :creep-multiplier :unit :one))))) ; w = lith_mobility_on / melt flag

  (defparameter *orogeny-lith*
    `((lith-a :vec4    ; bit-cast uint enabled, unconformity_base, shale_thick, trans
       :components ((:y :quantity :surface-elevation :unit :metre)
                    (:z :quantity :sediment-depth :unit :metre)
                    (:w :quantity :grid-spacing :unit :metre)))
      (lith-b :vec4    ; bedding_wl, bedding_contrast, limestone_k, shale_k
       :components ((:x :quantity :grid-spacing :unit :metre)
                    (:y :quantity :proportion :unit :one)
                    (:z :quantity :proportion :unit :one)
                    (:w :quantity :proportion :unit :one)))
      (lith-c :vec4    ; gneiss_k, granite_k, cover_scale, limestone_thick
       :components ((:x :quantity :proportion :unit :one)
                    (:y :quantity :proportion :unit :one)
                    (:z :quantity :sediment-depth :unit :metre)
                    (:w :quantity :sediment-depth :unit :metre)))
      ,@(loop for k from 0 below 6
              for fold = (intern (format nil "FOLD-~D" k))
              collect `(,fold :vec4
                        :components ((:z :quantity :sediment-depth :unit :metre)
                                     (:w :quantity :angle :unit :radian))))
      ,@(loop for k from 0 below 3
              for line = (intern (format nil "F~D-LINE" k))
              for shape = (intern (format nil "F~D-SHAPE" k))
              for warp-a = (intern (format nil "F~D-WARP-A" k))
              for warp-b = (intern (format nil "F~D-WARP-B" k))
              for modv = (intern (format nil "F~D-MOD" k))
              append
              `((,line :vec4
                 :components ((:z :quantity :angle :unit :radian)
                              (:w :quantity :grid-spacing :unit :metre)))
                (,shape :vec4
                 :components ((:x :quantity :grid-spacing :unit :metre)
                              (:y :quantity :proportion :unit :one)
                              (:z :quantity :angle :unit :radian)
                              (:w :quantity :angle :unit :radian)))
                (,warp-a :vec4
                 :components ((:z :quantity :angle :unit :radian)
                              (:w :quantity :proportion :unit :one)))
                (,warp-b :vec4
                 :components ((:z :quantity :angle :unit :radian)
                              (:w :quantity :angle :unit :radian)))
                (,modv :vec4
                 :components ((:z :quantity :proportion :unit :one)))))))

  (defparameter *orogeny-ice*
    '((ice-dims :vec4)    ; bit-cast uints: fine_w, fine_h, coarse_w, coarse_h
      (ice-grid :vec4     ; dx_fine, dz_fine, dx_coarse, dz_coarse
       :components ((:x :quantity :grid-spacing :unit :metre)
                    (:y :quantity :grid-spacing :unit :metre)
                    (:z :quantity :grid-spacing :unit :metre)
                    (:w :quantity :grid-spacing :unit :metre)))
      (ice-clim :vec4     ; sea, ela_base, aspect_shift, gamma_mb
       :components ((:x :quantity :surface-elevation :unit :metre)
                    (:y :quantity :surface-elevation :unit :metre)
                    (:z :quantity :grid-spacing :unit :metre)
                    (:w :quantity :mass-balance-gradient
                        :unit ((:julian-year -1)))))
      (ice-flow :vec4     ; dt_ice, d_cap, a_def, a_slide
       :components ((:x :quantity :duration :unit :julian-year)
                    (:y :quantity :ice-diffusivity
                        :unit ((:metre 2) (:julian-year -1)))))
      (ice-erode :vec4    ; k_g, dt_geol, till_share, rem_uplift_dt
       :components ((:x :quantity :elevation-rate
                        :unit ((:metre 1) (:julian-year -1)))
                    (:y :quantity :duration :unit :julian-year)
                    (:z :quantity :proportion :unit :one)
                    (:w :quantity :duration :unit :julian-year)))
      (ice-misc :vec4     ; max_till, b_acc_max, b_abl_max, pass_mode
       :components ((:x :quantity :sediment-depth :unit :metre)
                    (:y :quantity :elevation-rate
                        :unit ((:metre 1) (:julian-year -1)))
                    (:z :quantity :elevation-rate
                        :unit ((:metre 1) (:julian-year -1))))))))

(define-shader-struct orogeny-budget
  (exported :float :quantity :sediment-depth :unit :metre)
  (drained :uint))

;;; -- grid, bitset, and deterministic IEEE-754 math helpers ----------------

(define-shader-abstraction u-none () '(uint #xffffffff))
(define-shader-abstraction meta-start-base () '(uint 32))
(define-shader-abstraction meta-cursor-base () '(uint 64))
(define-shader-abstraction meta-invalid-slot () '(uint 96))

;;; grid_for in gpu_evolution.cc and the indirect bucket grids below
;;; both wrap at 8192 invocations per row for oversized dispatches.
(define-shader-function terrain-index (id)
  (+ (swizzle id :x) (ash (swizzle id :y) 13)))

(define-shader-function periodic-neighbor (i dx dz width height)
  (let* ((w (int width))
         (h (int height))
         (x0 (+ (int (rem i width)) dx))
         (z0 (+ (int (/ i width)) dz))
         (x1 (if (< x0 (int 0)) (+ x0 w) (if (= x0 w) (int 0) x0)))
         (z1 (if (< z0 (int 0)) (+ z0 h) (if (= z0 h) (int 0) z0))))
    (+ (* (uint z1) width) (uint x1))))

(define-shader-function cell-distance (i j width dx dz)
  (if (= (/ i width) (/ j width))
      dx
      (if (= (rem i width) (rem j width))
          dz
          (interpret (sqrt (+ (* dx dx) (* dz dz)))
                     :quantity :grid-spacing :unit :metre))))

(define-shader-function edge-endpoint (edge width height)
  (let* ((cell (/ edge (uint 2))))
    (if (/= (logand edge (uint 1)) (uint 0))
        (periodic-neighbor cell (int 0) (int 1) width height)
        (periodic-neighbor cell (int 1) (int 0) width height))))

(define-shader-function area-order (area)
  (- (uint 31) (count-leading-zeros area)))

(define-shader-abstraction cell-is-ocean (ocean idx)
  `(/= (logand (shift-right (buffer-element ,ocean (ash ,idx -5))
                            (logand ,idx (uint 31)))
               (uint 1))
       (uint 0)))

(define-shader-abstraction basin-label (basin comp)
  `(if (= ,basin (u-none)) (u-none) (buffer-element ,comp ,basin)))

;;; Pure IEEE-754 helpers (compiled with :MATH-MODE :PRECISE / NoContraction)
;;; matching fastflow.metal bit-for-bit.
(define-shader-function det-mix (a b tv)
  (+ a (* (- b a) tv)))

(define-shader-function det-smoothstep (edge0 edge1 x)
  (let* ((tv (clamp (/ (- x edge0) (- edge1 edge0)) 0.0 1.0)))
    (* (* tv tv) (- 3.0 (* 2.0 tv)))))

(define-shader-function det-sincos (x)
  (let* ((qf (floor (+ (* x 0.63661977236758134308) 0.5)))
         (q (int qf))
         (y (- (- (- x (* qf 1.5703125))
                  (* qf 4.837512969970703e-4))
               (* qf 7.549789948768648e-8)))
         (y2 (* y y))
         (s (+ y (* (* y y2)
                    (+ -1.6666654611e-1
                       (* y2 (+ 8.3321608736e-3
                                (* y2 -1.9515295891e-4)))))))
         (c (+ (- 1.0 (* 0.5 y2))
               (* (* y2 y2)
                  (+ 4.1666645683e-2
                     (* y2 (+ -1.3887316255e-3
                              (* y2 2.4433157118e-5)))))))
         (r (logand (uint q) (uint 3))))
    (if (= r (uint 0))
        (vec2 s c)
        (if (= r (uint 1))
            (vec2 c (- 0.0 s))
            (if (= r (uint 2))
                (vec2 (- 0.0 s) (- 0.0 c))
                (vec2 (- 0.0 c) s))))))

(define-shader-function det-sin (x)
  (swizzle (det-sincos x) :x))

(define-shader-function det-cos (x)
  (swizzle (det-sincos x) :y))

(define-shader-function det-log2 (x)
  (let* ((bits (bit-cast :uint x))
         (e0 (- (int (logand (ash bits -23) (uint #xff))) (int 127)))
         (m0 (bit-cast :float (logior (logand bits (uint #x007fffff))
                                      (uint #x3f800000))))
         (hi (>= m0 1.4142135623730951))
         (m (if hi (* m0 0.5) m0))
         (e (if hi (+ e0 (int 1)) e0))
         (f (/ (- m 1.0) (+ m 1.0)))
         (f2 (* f f))
         (poly (+ 1.0
                  (* f2 (+ 0.3333333433
                           (* f2 (+ 0.2000000030
                                    (* f2 (+ 0.1428571492
                                             (* f2 0.1111111119))))))))))
    (+ (float e) (* (* (* 2.0 f) poly) 1.4426950408889634))))

(define-shader-function det-exp2 (x)
  (let* ((tv (clamp x -126.0 127.0))
         (kf (floor (+ tv 0.5)))
         (u (* (- tv kf) 0.6931471805599453))
         (e (+ 1.0
               (* u (+ 1.0
                       (* u (+ 0.5
                               (* u (+ 0.1666666716
                                       (* u (+ 0.0416666679
                                               (* u (+ 0.0083333338
                                                       (* u 0.0013888889)))))))))))))
         (scale (bit-cast :float (ash (uint (+ (int kf) (int 127))) 23))))
    (* e scale)))

(define-shader-function det-pow (x y)
  (if (= y 0.5)
      (sqrt x)
      (if (= y 1.0)
          x
          (if (= y 0.0)
              1.0
              (det-exp2 (* y (det-log2 x)))))))

;;; Workgroup shared-memory compaction: 1 global atomic per 128 threads,
;;; order-independent, zero wave/subgroup intrinsics.
(define-shader-abstraction workgroup-append
    (keep item list meta count-index local-idx)
  `(progn
     (when (= ,local-idx (uint 0))
       (set-shared-element wg-count (uint 0) (uint 0)))
     (workgroup-barrier)
     (let-vars ((wg-slot (uint 0)))
       (when ,keep
         (let* ((s (atomic-add wg-count (uint 0) (uint 1))))
           (set-var wg-slot s)))
       (workgroup-barrier)
       (when (= ,local-idx (uint 0))
         (let* ((total (shared-element wg-count (uint 0))))
           (when (> total (uint 0))
             (let* ((base (atomic-add ,meta ,count-index total)))
               (set-shared-element wg-base (uint 0) base)))))
       (workgroup-barrier)
       (when ,keep
         (set-buffer-element ,list
                             (+ (shared-element wg-base (uint 0)) wg-slot)
                             ,item)))))

;;; -- 1. clear-buckets & 2. grids ------------------------------------------

(define-shader orogeny-clear-buckets-compute
    (:stage :compute :workgroup-size (64 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (meta :storage-buffer :binding 1 :element :uint
                       :access :read-write)
                 (dispatch-args :storage-buffer :binding 2 :element :uint
                                :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z)))
         (from-slot (bit-cast :uint (swizzle slots :y))))
    (when (< i count)
      (let* ((slot (+ from-slot i))
             (base (* slot (uint 4))))
        (set-buffer-element meta slot (uint 0))
        (set-buffer-element dispatch-args base (uint 0))
        (set-buffer-element dispatch-args (+ base (uint 1)) (uint 1))
        (set-buffer-element dispatch-args (+ base (uint 2)) (uint 1))
        (set-buffer-element dispatch-args (+ base (uint 3)) (uint 0))))))

(define-shader-program orogeny-clear-buckets
  :compute orogeny-clear-buckets-compute)

(define-shader orogeny-grids-compute
    (:stage :compute :workgroup-size (64 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (meta :storage-buffer :binding 1 :element :uint)
                 (dispatch-args :storage-buffer :binding 2 :element :uint
                                :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z)))
         (from-slot (bit-cast :uint (swizzle slots :y))))
    (when (< i count)
      (let* ((slot (+ from-slot i))
             (base (* slot (uint 4)))
             (n (buffer-element meta slot))
             (groups (/ (+ n (uint 127)) (uint 128)))
             (wide (> groups (uint 65535))))
        (set-buffer-element dispatch-args base
                            (if wide (uint 64) groups))
        (set-buffer-element dispatch-args (+ base (uint 1))
                            (if wide (/ (+ groups (uint 63)) (uint 64))
                                (uint 1)))))))

(define-shader-program orogeny-grids
  :compute orogeny-grids-compute)

;;; -- 3. receivers ---------------------------------------------------------

(define-shader-abstraction receiver-neighbor-step
    (k dx dz i width height dx-m dz-m diag-scale hi h)
  `(let* ((j (periodic-neighbor ,i (int ,dx) (int ,dz) ,width ,height))
          (run (* (cell-distance ,i j ,width ,dx-m ,dz-m)
                  ,(if (oddp k) diag-scale 1.0)))
          (grade (/ (- ,hi (buffer-element ,h j)) run)))
     (when (or (> grade best)
               (and (= grade best) (/= r ,i) (< j r)))
       (set-var r j)
       (set-var best grade))))

(define-shader orogeny-receivers-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id)
              (lid :uint :built-in :local-invocation-index))
     :shared ((wg-count :uint 1)
              (wg-base :uint 1))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (h :storage-buffer :binding 1 :element :float
                    :element-quantity :surface-elevation :element-unit :metre)
                 (ocean :storage-buffer :binding 2 :element :uint)
                 (parent :storage-buffer :binding 3 :element :uint
                         :access :read-write)
                 (component :storage-buffer :binding 4 :element :uint
                            :access :read-write)
                 (minima :storage-buffer :binding 5 :element :uint
                         :access :read-write)
                 (meta :storage-buffer :binding 6 :element :uint
                       :access :read-write)
                 (budget :storage-buffer :binding 7 :element orogeny-budget
                         :access :read-write)))
  (let* ((i (terrain-index gid))
         (width (bit-cast :uint (swizzle grid :x)))
         (height (bit-cast :uint (swizzle grid :y)))
         (count (bit-cast :uint (swizzle grid :z)))
         (step-n (bit-cast :uint (swizzle grid :w)))
         (dx-m (swizzle spacing :x))
         (dz-m (swizzle spacing :y))
         (live (< i count)))
    (let-vars ((keep nil))
      (when live
        (let* ((is-ocean (cell-is-ocean ocean i))
               (b-old (buffer-element budget i)))
          (set-buffer-element
           budget i
           (make-orogeny-budget
            :exported (orogeny-budget-exported b-old)
            :drained (if is-ocean (uint 1) (uint 0))))
          (let-vars ((r i) (best (quantity 0.0 :unit :one)))
            (when (not is-ocean)
              (let* ((h0 (+ (+ (* i (uint 747796405))
                               (* step-n (uint 2891336453)))
                            (uint 277803737)))
                     (h1 (* (logxor (shift-right h0 (+ (ash h0 -28) (uint 4)))
                                    h0)
                            (uint 277803737)))
                     (u (* (float (logand (logxor (ash h1 -22) h1)
                                          (uint #x3fffff)))
                           (/ 1.0 4194304.0)))
                     (diag-scale (assume-quantity (* (- 2.0 u) 0.70710678)
                                                  :unit :one))
                     (hi (buffer-element h i)))
                (receiver-neighbor-step 0 1 0 i width height dx-m dz-m diag-scale hi h)
                (receiver-neighbor-step 1 1 1 i width height dx-m dz-m diag-scale hi h)
                (receiver-neighbor-step 2 0 1 i width height dx-m dz-m diag-scale hi h)
                (receiver-neighbor-step 3 -1 1 i width height dx-m dz-m diag-scale hi h)
                (receiver-neighbor-step 4 -1 0 i width height dx-m dz-m diag-scale hi h)
                (receiver-neighbor-step 5 -1 -1 i width height dx-m dz-m diag-scale hi h)
                (receiver-neighbor-step 6 0 -1 i width height dx-m dz-m diag-scale hi h)
                (receiver-neighbor-step 7 1 -1 i width height dx-m dz-m diag-scale hi h)))
            (set-buffer-element parent i r)
            (set-buffer-element component i (if is-ocean (u-none) i))
            (set-var keep (and (= r i) (not is-ocean))))))
      (workgroup-append keep i minima meta (uint 0) lid))))

(define-shader-program orogeny-receivers
  :compute orogeny-receivers-compute)

;;; -- 4. roots -------------------------------------------------------------

(define-shader orogeny-roots-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (src :storage-buffer :binding 1 :element :uint)
                 (dst :storage-buffer :binding 2 :element :uint
                      :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z))))
    (when (< i count)
      (let-vars ((j (buffer-element src i))
                 (k (uint 1)))
        (while (< k (uint 8))
          (let* ((next (buffer-element src j)))
            (when (= j next)
              (break))
            (set-var j next))
          (set-var k (+ k (uint 1))))
        (set-buffer-element dst i j)))))

(define-shader-program orogeny-roots
  :compute orogeny-roots-compute)

;;; -- 5. borders -----------------------------------------------------------

(define-shader orogeny-borders-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id)
              (lid :uint :built-in :local-invocation-index))
     :shared ((wg-count :uint 1)
              (wg-base :uint 1))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (roots :storage-buffer :binding 1 :element :uint)
                 (ocean :storage-buffer :binding 2 :element :uint)
                 (basin :storage-buffer :binding 3 :element :uint
                        :access :read-write)
                 (border :storage-buffer :binding 4 :element :uint
                         :access :read-write)
                 (meta :storage-buffer :binding 5 :element :uint
                       :access :read-write)))
  (let* ((i (terrain-index gid))
         (width (bit-cast :uint (swizzle grid :x)))
         (height (bit-cast :uint (swizzle grid :y)))
         (count (bit-cast :uint (swizzle grid :z))))
    (let-vars ((keep nil))
      (when (< i count)
        (let* ((ra (buffer-element roots i))
               (rb (buffer-element roots
                                   (periodic-neighbor i (int 1) (int 0)
                                                      width height)))
               (rc (buffer-element roots
                                   (periodic-neighbor i (int 0) (int 1)
                                                      width height)))
               (a (if (cell-is-ocean ocean ra) (u-none) ra))
               (b (if (cell-is-ocean ocean rb) (u-none) rb))
               (c (if (cell-is-ocean ocean rc) (u-none) rc)))
          (set-buffer-element basin i a)
          (set-var keep (or (/= a b) (/= a c)))))
      (workgroup-append keep i border meta (uint 1) lid))))

(define-shader-program orogeny-borders
  :compute orogeny-borders-compute)

;;; -- 6. reset-choices & 7. saddles ----------------------------------------

(define-shader orogeny-reset-choices-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (minima :storage-buffer :binding 1 :element :uint)
                 (best :storage-buffer :binding 2 :element :uint
                       :access :read-write)
                 (meta :storage-buffer :binding 3 :element :uint)))
  (let* ((tid (terrain-index gid)))
    (when (< tid (buffer-element meta (uint 0)))
      (set-buffer-element best (buffer-element minima tid) (u-none)))))

(define-shader-program orogeny-reset-choices
  :compute orogeny-reset-choices-compute)

(define-shader-abstraction offer-saddle (root edge height best h width height-n)
  `(when (/= ,root (u-none))
     (let-vars ((old (buffer-element ,best ,root)))
       (while t
         (when (= old ,edge)
           (break))
         (when (/= old (u-none))
           (let* ((other (max (buffer-element ,h (/ old (uint 2)))
                              (buffer-element ,h (edge-endpoint old ,width ,height-n)))))
             (when (or (< other ,height)
                       (and (= other ,height) (< old ,edge)))
               (break))))
         (let* ((prev (atomic-compare-exchange ,best ,root old ,edge)))
           (if (= prev old)
               (break)
               (set-var old prev)))))))

(define-shader orogeny-saddles-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (h :storage-buffer :binding 1 :element :float)
                 (basin :storage-buffer :binding 2 :element :uint)
                 (comp :storage-buffer :binding 3 :element :uint)
                 (best :storage-buffer :binding 4 :element :uint
                       :access :read-write)
                 (border :storage-buffer :binding 5 :element :uint)
                 (meta :storage-buffer :binding 6 :element :uint)))
  (let* ((tid (terrain-index gid))
         (width (bit-cast :uint (swizzle grid :x)))
         (height-n (bit-cast :uint (swizzle grid :y))))
    (when (< tid (buffer-element meta (uint 1)))
      (let* ((i (buffer-element border tid))
             (a (basin-label (buffer-element basin i) comp))
             (hi (buffer-element h i)))
        (let-vars ((k (uint 0)))
          (while (< k (uint 2))
            (let* ((edge (+ (* (uint 2) i) k))
                   (j (edge-endpoint edge width height-n))
                   (b (basin-label (buffer-element basin j) comp)))
              (when (/= a b)
                (let* ((sh (max hi (buffer-element h j))))
                  (offer-saddle a edge sh best h width height-n)
                  (offer-saddle b edge sh best h width height-n))))
            (set-var k (+ k (uint 1)))))))))

(define-shader-program orogeny-saddles
  :compute orogeny-saddles-compute)

;;; -- 8. carve, 9. jump-components, 10. relabel, 11. next-merge ------------

(define-shader orogeny-carve-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (minima :storage-buffer :binding 1 :element :uint)
                 (best :storage-buffer :binding 2 :element :uint)
                 (basin :storage-buffer :binding 3 :element :uint)
                 (comp :storage-buffer :binding 4 :element :uint)
                 (merge :storage-buffer :binding 5 :element :uint
                        :access :read-write)
                 (parent :storage-buffer :binding 6 :element :uint
                         :access :read-write)
                 (meta :storage-buffer :binding 7 :element :uint)))
  (let* ((tid (terrain-index gid))
         (width (bit-cast :uint (swizzle grid :x)))
         (height-n (bit-cast :uint (swizzle grid :y))))
    (when (< tid (buffer-element meta (uint 0)))
      (let* ((root (buffer-element minima tid))
             (croot (buffer-element comp root)))
        (if (/= croot root)
            (set-buffer-element merge root croot)
            (let* ((edge (buffer-element best root)))
              (set-buffer-element merge root root)
              (when (/= edge (u-none))
                (let* ((e0 (/ edge (uint 2)))
                       (e1 (edge-endpoint edge width height-n))
                       (swap (/= (basin-label (buffer-element basin e0) comp) root))
                       (i0 (if swap e1 e0))
                       (j0 (if swap e0 e1))
                       (dest (basin-label (buffer-element basin j0) comp))
                       (mutual (and (/= dest (u-none))
                                    (= (buffer-element best dest) edge)
                                    (< root dest))))
                  (when (not mutual)
                    (set-buffer-element merge root dest)
                    (let-vars ((i i0) (j j0))
                      (while (/= i root)
                        (let* ((next (buffer-element parent i)))
                          (set-buffer-element parent i j)
                          (set-var j i)
                          (set-var i next)))
                      (set-buffer-element parent root j)))))))))))

(define-shader-program orogeny-carve
  :compute orogeny-carve-compute)

(define-shader orogeny-jump-components-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (minima :storage-buffer :binding 1 :element :uint)
                 (src :storage-buffer :binding 2 :element :uint)
                 (dst :storage-buffer :binding 3 :element :uint
                      :access :read-write)
                 (meta :storage-buffer :binding 4 :element :uint)))
  (let* ((tid (terrain-index gid)))
    (when (< tid (buffer-element meta (uint 0)))
      (let* ((i (buffer-element minima tid)))
        (let-vars ((j (buffer-element src i))
                   (k (uint 1)))
          (while (and (< k (uint 8)) (/= j (u-none)))
            (let* ((next (buffer-element src j)))
              (when (= next j)
                (break))
              (set-var j next))
            (set-var k (+ k (uint 1))))
          (set-buffer-element dst i j))))))

(define-shader-program orogeny-jump-components
  :compute orogeny-jump-components-compute)

(define-shader orogeny-relabel-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (minima :storage-buffer :binding 1 :element :uint)
                 (merge :storage-buffer :binding 2 :element :uint)
                 (comp :storage-buffer :binding 3 :element :uint
                       :access :read-write)
                 (meta :storage-buffer :binding 4 :element :uint
                       :access :read-write)))
  (let* ((tid (terrain-index gid)))
    (when (< tid (buffer-element meta (uint 0)))
      (let* ((i (buffer-element minima tid))
             (r (buffer-element merge i)))
        (set-buffer-element comp i r)
        (when (/= r (u-none))
          (atomic-add meta (uint 2) (uint 1)))))))

(define-shader-program orogeny-relabel
  :compute orogeny-relabel-compute)

(define-shader orogeny-next-merge-compute
    (:stage :compute :workgroup-size (1 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (meta :storage-buffer :binding 1 :element :uint
                       :access :read-write)
                 (dispatch-args :storage-buffer :binding 2 :element :uint
                                :access :read-write)))
  (when (= (terrain-index gid) (uint 0))
    (let* ((remaining (atomic-exchange meta (uint 2) (uint 0))))
      (when (= remaining (uint 0))
        (set-buffer-element dispatch-args (uint 0) (uint 0))
        (set-buffer-element dispatch-args (uint 4) (uint 0))))))

(define-shader-program orogeny-next-merge
  :compute orogeny-next-merge-compute)

;;; -- 12. donors, 13. start-rake, 14. rake, 15. catchments -----------------

(define-shader-abstraction donor-neighbor-step (dx dz i width height parent sibling)
  `(let* ((j (periodic-neighbor ,i (int ,dx) (int ,dz) ,width ,height)))
     (when (and (/= j ,i) (= (buffer-element ,parent j) ,i))
       (set-buffer-element ,sibling j head)
       (set-var head j))))

(define-shader orogeny-donors-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (parent :storage-buffer :binding 1 :element :uint)
                 (first-c :storage-buffer :binding 2 :element :uint
                          :access :read-write)
                 (sibling :storage-buffer :binding 3 :element :uint
                          :access :read-write)))
  (let* ((i (terrain-index gid))
         (width (bit-cast :uint (swizzle grid :x)))
         (height-n (bit-cast :uint (swizzle grid :y)))
         (count (bit-cast :uint (swizzle grid :z))))
    (when (< i count)
      (let-vars ((head (u-none)))
        (donor-neighbor-step 1 0 i width height-n parent sibling)
        (donor-neighbor-step 1 1 i width height-n parent sibling)
        (donor-neighbor-step 0 1 i width height-n parent sibling)
        (donor-neighbor-step -1 1 i width height-n parent sibling)
        (donor-neighbor-step -1 0 i width height-n parent sibling)
        (donor-neighbor-step -1 -1 i width height-n parent sibling)
        (donor-neighbor-step 0 -1 i width height-n parent sibling)
        (donor-neighbor-step 1 -1 i width height-n parent sibling)
        (set-buffer-element first-c i head)
        (when (= (buffer-element parent i) i)
          (set-buffer-element sibling i (u-none)))))))

(define-shader-program orogeny-donors
  :compute orogeny-donors-compute)

(define-shader orogeny-start-rake-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id)
              (lid :uint :built-in :local-invocation-index))
     :shared ((wg-count :uint 1)
              (wg-base :uint 1))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (first-c :storage-buffer :binding 1 :element :uint)
                 (sibling :storage-buffer :binding 2 :element :uint)
                 (nodes :storage-buffer :binding 3 :element :uvec4
                        :access :read-write)
                 (mirror :storage-buffer :binding 4 :element :uvec4
                         :access :read-write)
                 (active :storage-buffer :binding 5 :element :uint
                         :access :read-write)
                 (meta :storage-buffer :binding 6 :element :uint
                       :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z))))
    (let-vars ((keep nil))
      (when (< i count)
        (let* ((l (buffer-element first-c i))
               (r (buffer-element sibling i))
               (node (uvec4 l r (uint 1) (uint 0))))
          (set-buffer-element nodes i node)
          (set-buffer-element mirror i node)
          (set-var keep (or (/= l (u-none)) (/= r (u-none))))))
      (workgroup-append keep i active meta (uint 0) lid))))

(define-shader-program orogeny-start-rake
  :compute orogeny-start-rake-compute)

(define-shader-abstraction compress-link (link-var sum-var src)
  `(when (/= ,link-var (u-none))
     (let* ((cn (buffer-element ,src ,link-var))
            (cl (swizzle cn :x))
            (cr (swizzle cn :y)))
       (when (or (= cl (u-none)) (= cr (u-none)))
         (set-var ,sum-var (+ ,sum-var (swizzle cn :z)))
         (set-var ,link-var (if (= cl (u-none)) cr cl))))))

(define-shader orogeny-rake-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id)
              (lid :uint :built-in :local-invocation-index))
     :shared ((wg-count :uint 1)
              (wg-base :uint 1))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (src :storage-buffer :binding 1 :element :uvec4)
                 (dst :storage-buffer :binding 2 :element :uvec4
                      :access :read-write)
                 (active :storage-buffer :binding 3 :element :uint)
                 (next-a :storage-buffer :binding 4 :element :uint
                         :access :read-write)
                 (meta :storage-buffer :binding 5 :element :uint
                       :access :read-write)))
  (let* ((tid (terrain-index gid))
         (from-slot (bit-cast :uint (swizzle slots :y)))
         (to-slot (bit-cast :uint (swizzle slots :z)))
         (live (< tid (buffer-element meta from-slot))))
    (let-vars ((item (uint 0)) (keep nil))
      (when live
        (let* ((i (buffer-element active tid))
               (nd (buffer-element src i)))
          (set-var item i)
          (let-vars ((left (swizzle nd :x))
                     (right (swizzle nd :y))
                     (sum (swizzle nd :z)))
            (set-var keep (or (/= left (u-none)) (/= right (u-none))))
            (compress-link left sum src)
            (compress-link right sum src)
            (set-buffer-element dst i (uvec4 left right sum (uint 0))))))
      (workgroup-append keep item next-a meta to-slot lid))))

(define-shader-program orogeny-rake
  :compute orogeny-rake-compute)

(define-shader orogeny-catchments-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (first-c :storage-buffer :binding 1 :element :uint)
                 (nodes :storage-buffer :binding 2 :element :uvec4)
                 (area :storage-buffer :binding 3 :element :uint
                       :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z))))
    (when (< i count)
      (let* ((child (buffer-element first-c i)))
        (set-buffer-element
         area i
         (if (= child (u-none))
             (uint 1)
             (+ (uint 1) (swizzle (buffer-element nodes child) :z))))))))

(define-shader-program orogeny-catchments
  :compute orogeny-catchments-compute)

;;; -- 16. chains, 17. offsets, 18. bin-chains ------------------------------

;;; Also packs topo[i] = uvec4(parent, area, first, sibling) so incise and
;;; transport stay within 8 storage buffers and enjoy coalesced reads.
(define-shader orogeny-chains-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (parent :storage-buffer :binding 1 :element :uint)
                 (area :storage-buffer :binding 2 :element :uint)
                 (first-c :storage-buffer :binding 3 :element :uint)
                 (sibling :storage-buffer :binding 4 :element :uint)
                 (upstream :storage-buffer :binding 5 :element :uint
                           :access :read-write)
                 (meta :storage-buffer :binding 6 :element :uint
                       :access :read-write)
                 (ocean :storage-buffer :binding 7 :element :uint)
                 (topo :storage-buffer :binding 8 :element :uvec4
                       :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z))))
    (when (< i count)
      (let* ((pi (buffer-element parent i))
             (ai (buffer-element area i))
             (fi (buffer-element first-c i))
             (si (buffer-element sibling i))
             (lvl (area-order ai)))
        (set-buffer-element topo i (uvec4 pi ai fi si))
        (let-vars ((child (u-none)) (sum (uint 1)) (j fi))
          (while (/= j (u-none))
            (let* ((aj (buffer-element area j)))
              (set-var sum (+ sum aj))
              (when (= (area-order aj) lvl)
                (set-var child j)))
            (set-var j (buffer-element sibling j)))
          (when (or (/= sum ai)
                    (and (= pi i) (not (cell-is-ocean ocean i))))
            (set-buffer-element meta (meta-invalid-slot) (uint 1)))
          (set-buffer-element upstream i child)
          (when (and (= child (u-none))
                     (or (/= pi i) (/= fi (u-none))))
            (atomic-add meta lvl (uint 1))))))))

(define-shader-program orogeny-chains
  :compute orogeny-chains-compute)

(define-shader orogeny-offsets-compute
    (:stage :compute :workgroup-size (64 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (meta :storage-buffer :binding 1 :element :uint
                       :access :read-write)))
  (let* ((i (terrain-index gid))
         (levels (bit-cast :uint (swizzle slots :w))))
    (when (< i levels)
      (let-vars ((sum (uint 0)) (k (uint 0)))
        (while (< k i)
          (set-var sum (+ sum (buffer-element meta k)))
          (set-var k (+ k (uint 1))))
        (set-buffer-element meta (+ (meta-start-base) i) sum)
        (set-buffer-element meta (+ (meta-cursor-base) i) sum)))))

(define-shader-program orogeny-offsets
  :compute orogeny-offsets-compute)

(define-shader orogeny-bin-chains-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (topo :storage-buffer :binding 1 :element :uvec4)
                 (upstream :storage-buffer :binding 2 :element :uint)
                 (meta :storage-buffer :binding 3 :element :uint
                       :access :read-write)
                 (ends :storage-buffer :binding 4 :element :uvec2
                       :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z))))
    (when (< i count)
      (let* ((ti (buffer-element topo i))
             (pi (swizzle ti :x))
             (ai (swizzle ti :y))
             (fi (swizzle ti :z)))
        (when (and (= (buffer-element upstream i) (u-none))
                   (or (/= pi i) (/= fi (u-none))))
          (let* ((lvl (area-order ai)))
            (let-vars ((tail i))
              (while t
                (let* ((pt (swizzle (buffer-element topo tail) :x)))
                  (when (or (= pt tail)
                            (/= (area-order (swizzle (buffer-element topo pt) :y))
                                lvl))
                    (break))
                  (set-var tail pt)))
              (let* ((slot (atomic-add meta (+ (meta-cursor-base) lvl) (uint 1))))
                (set-buffer-element ends slot (uvec2 i tail))))))))))

(define-shader-program orogeny-bin-chains
  :compute orogeny-bin-chains-compute)

;;; -- analytical 3D lithology & fissures (unrolled from uniform block) -----

(define-shader-function eval-fissure-family (u v line shape warp-a warp-b modv)
  (let* ((two-pi 6.2831853071795864769)
         (raw-line (representation line))
         (raw-warp-a (representation warp-a))
         (raw-warp-b (representation warp-b))
         (raw-modv (representation modv))
         (wa (det-sin (+ (* two-pi (+ (* (swizzle raw-warp-a :x) u)
                                      (* (swizzle raw-warp-a :y) v)))
                         (representation (swizzle warp-a :z)))))
         (wb (det-sin (+ (* two-pi (+ (* (swizzle raw-warp-b :x) u)
                                      (* (swizzle raw-warp-b :y) v)))
                         (representation (swizzle warp-b :z)))))
         (phase (+ (+ (+ (* two-pi (+ (* (swizzle raw-line :x) u)
                                      (* (swizzle raw-line :y) v)))
                         (representation (swizzle line :z)))
                      (* (representation (swizzle shape :z)) wa))
                   (* (representation (swizzle shape :w)) wb)))
         (cycles (/ phase two-pi))
         (frac (- cycles (floor cycles)))
         (dist-m (* (assume-quantity (min frac (- 1.0 frac)) :unit :one)
                    (swizzle line :w)))
         (zero-m (quantity 0.0 :quantity :grid-spacing :unit :metre))
         (core-band (representation
                     (det-smoothstep (swizzle shape :x) zero-m dist-m)))
         (sag-band (representation
                    (det-smoothstep (* 2.1 (swizzle shape :x)) zero-m dist-m)))
         (mod-a (+ 0.5 (* 0.5 (det-cos (+ (* two-pi (+ (* (swizzle raw-modv :x) u)
                                                       (* (swizzle raw-modv :y) v)))
                                          (representation (swizzle warp-b :w)))))))
         (mod-b (+ 0.5 (* 0.5 (det-cos (+ (* two-pi (+ (+ (* (* 2.0 (swizzle raw-modv :x)) u)
                                                          (* (* 2.0 (swizzle raw-modv :y)) v))
                                                       0.37))
                                          (representation (swizzle warp-a :z)))))))
         (strike (+ (* 0.65 mod-a) (* 0.35 mod-b)))
         (continuity (- 1.0 (* (representation (swizzle warp-a :w))
                               (- 1.0 (* strike strike)))))
         (core (* (* core-band core-band) continuity))
         (sag (* (* sag-band sag-band) continuity)))
    (vec2 (+ 1.0 (* (- (representation (swizzle shape :y)) 1.0) core))
          (* (representation (swizzle modv :z)) sag))))

(define-shader-abstraction sample-fissure-from-uniforms (u v)
  `(let* ((e0 (eval-fissure-family ,u ,v f0-line f0-shape f0-warp-a f0-warp-b f0-mod))
          (e1 (eval-fissure-family ,u ,v f1-line f1-shape f1-warp-a f1-warp-b f1-mod))
          (e2 (eval-fissure-family ,u ,v f2-line f2-shape f2-warp-a f2-warp-b f2-mod))
          (boost (max (max (max 1.0 (swizzle e0 :x)) (swizzle e1 :x)) (swizzle e2 :x)))
          (supp (max (max (max 0.0 (swizzle e0 :y)) (swizzle e1 :y)) (swizzle e2 :y))))
     (vec2 boost (max 0.35 (- 1.0 supp)))))

(define-shader-abstraction sample-erodibility-from-uniforms
    (u v z-rock cover fissure-boost)
  `(if (= (bit-cast :uint (swizzle (representation lith-a) :x)) (uint 0))
       1.0
       (let* ((two-pi 6.2831853071795864769)
              (w0 (* (swizzle fold-0 :z)
                     (assume-quantity
                      (det-cos (+ (* two-pi (+ (* (swizzle (representation fold-0) :x) ,u)
                                               (* (swizzle (representation fold-0) :y) ,v)))
                                  (representation (swizzle fold-0 :w))))
                      :unit :one)))
              (w1 (* (swizzle fold-1 :z)
                     (assume-quantity
                      (det-cos (+ (* two-pi (+ (* (swizzle (representation fold-1) :x) ,u)
                                               (* (swizzle (representation fold-1) :y) ,v)))
                                  (representation (swizzle fold-1 :w))))
                      :unit :one)))
              (w2 (* (swizzle fold-2 :z)
                     (assume-quantity
                      (det-cos (+ (* two-pi (+ (* (swizzle (representation fold-2) :x) ,u)
                                               (* (swizzle (representation fold-2) :y) ,v)))
                                  (representation (swizzle fold-2 :w))))
                      :unit :one)))
              (w3 (* (swizzle fold-3 :z)
                     (assume-quantity
                      (det-cos (+ (* two-pi (+ (* (swizzle (representation fold-3) :x) ,u)
                                               (* (swizzle (representation fold-3) :y) ,v)))
                                  (representation (swizzle fold-3 :w))))
                      :unit :one)))
              (w4 (* (swizzle fold-4 :z)
                     (assume-quantity
                      (det-cos (+ (* two-pi (+ (* (swizzle (representation fold-4) :x) ,u)
                                               (* (swizzle (representation fold-4) :y) ,v)))
                                  (representation (swizzle fold-4 :w))))
                      :unit :one)))
              (w5 (* (swizzle fold-5 :z)
                     (assume-quantity
                      (det-cos (+ (* two-pi (+ (* (swizzle (representation fold-5) :x) ,u)
                                               (* (swizzle (representation fold-5) :y) ,v)))
                                  (representation (swizzle fold-5 :w))))
                      :unit :one)))
              (zero-sed (quantity 0.0 :quantity :sediment-depth :unit :metre))
              (dome0 (+ (+ (+ (+ zero-sed w0) w1) w2) w3))
              (sum (+ (+ dome0 w4) w5))
              (dome (representation
                     (det-smoothstep
                      (quantity 6.0 :quantity :sediment-depth :unit :metre)
                      (quantity 38.0 :quantity :sediment-depth :unit :metre)
                      dome0)))
              (unconf (+ (swizzle lith-a :y)
                         (assume-quantity (representation sum)
                                          :quantity :surface-elevation
                                          :unit :metre :character :difference)))
              (above-unconf (- (assume-quantity ,z-rock
                                                :quantity :surface-elevation
                                                :unit :metre)
                               unconf))
              (above-shale (- (assume-quantity (representation above-unconf)
                                               :quantity :sediment-depth
                                               :unit :metre)
                              (swizzle lith-a :z)))
              (trans (assume-quantity (representation (swizzle lith-a :w))
                                      :quantity :sediment-depth :unit :metre))
              (neg-trans (- zero-sed trans))
              (above-basement
                (representation
                 (det-smoothstep
                  neg-trans trans
                  (assume-quantity (representation above-unconf)
                                   :quantity :sediment-depth :unit :metre))))
              (raw-limestone (representation
                              (det-smoothstep neg-trans trans above-shale)))
              (limestone-thick (swizzle lith-c :w))
              (nappe-share (if (> limestone-thick zero-sed)
                               (representation
                                (det-smoothstep neg-trans trans
                                                (- above-shale limestone-thick)))
                               0.0))
              (limestone-share (max 0.0 (- raw-limestone nappe-share)))
              (basement-share (min 1.0 (+ (- 1.0 above-basement) nappe-share)))
              (shale-share (max 0.0 (- above-basement raw-limestone)))
              (bedding (+ 1.0 (* (representation (swizzle lith-b :y))
                                 (det-sin
                                  (representation
                                   (interpret
                                    (/ (* two-pi (max zero-sed above-shale))
                                       (swizzle lith-b :x))
                                    :unit :one))))))
              (basement-k (det-mix (representation (swizzle lith-c :x))
                                   (representation (swizzle lith-c :y))
                                   dome))
              (limestone-k (* (representation (swizzle lith-b :z)) bedding))
              (stratum-k (+ (+ (* basement-share basement-k)
                               (* shale-share (representation (swizzle lith-b :w))))
                            (* limestone-share limestone-k)))
              (bedrock-k (* stratum-k ,fissure-boost))
              (cover-blend
                (representation
                 (det-smoothstep zero-sed (swizzle lith-c :z)
                                 (assume-quantity ,cover
                                                  :quantity :sediment-depth
                                                  :unit :metre)))))
         (det-mix bedrock-k (max bedrock-k 1.0) cover-blend))))

;;; -- 19. incise & 20. transport -------------------------------------------

;;; flow[i] = vec4(solved, spill, load.x, load.y) written by incise.
;;; Transport writes outgoing load, spill, spare storage and a wet flag.
(define-shader orogeny-incise-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (lith :uniform-block :binding 1 :members #.*orogeny-lith*)
                 (topo :storage-buffer :binding 2 :element :uvec4)
                 (up :storage-buffer :binding 3 :element :uint)
                 (ends :storage-buffer :binding 4 :element :uvec2)
                 (meta :storage-buffer :binding 5 :element :uint)
                 (h :storage-buffer :binding 6 :element :float
                    :element-quantity :surface-elevation :element-unit :metre)
                 (uplift :storage-buffer :binding 7 :element :float
                         :element-quantity :elevation-rate
                         :element-unit ((:metre 1) (:julian-year -1)))
                 (material :storage-buffer :binding 8 :element :vec4)
                 (flow :storage-buffer :binding 9 :element :vec4
                       :access :read-write)))
  (let* ((tid (terrain-index gid))
         (lvl (bit-cast :uint (swizzle slots :x))))
    (when (< tid (buffer-element meta lvl))
      (let* ((width (bit-cast :uint (swizzle grid :x)))
             (height-n (bit-cast :uint (swizzle grid :y)))
             (dx-m (swizzle spacing :x))
             (dz-m (swizzle spacing :y))
             (dt (swizzle spacing :z))
             (uplift-dt (swizzle spacing :w))
             (rem-uplift-dt (swizzle model-a :x))
             (sea (swizzle model-a :y))
             (incision (swizzle model-a :z))
             (ref-area (swizzle model-a :w))
             (exponent (swizzle model-b :x))
             (channel-area (swizzle model-b :y))
             (concentration (swizzle model-b :z))
             (lith-on (/= (bit-cast :uint (swizzle (representation lith-a) :x)) (uint 0)))
             (start-off (buffer-element meta (+ (meta-start-base) lvl)))
             (i0 (swizzle (buffer-element ends (+ start-off tid)) :y)))
        (let-vars ((i i0))
          (while (/= i (u-none))
            (let* ((ti (buffer-element topo i))
                   (j (swizzle ti :x))
                   (hi (buffer-element h i)))
              (if (= i j)
                  (set-buffer-element
                   flow i
                   (vec4 (representation (max hi sea))
                         (representation (max hi sea))
                         0.0 0.0))
                  (let* ((fj (buffer-element flow j))
                         (solved-j (assume-quantity (swizzle fj :x)
                                                    :quantity :surface-elevation
                                                    :unit :metre))
                         (spill-i (max hi
                                       (assume-quantity
                                        (swizzle fj :y)
                                        :quantity :surface-elevation
                                        :unit :metre)))
                         (u (/ (float (rem i width)) (float width)))
                         (v (/ (float (/ i width)) (float height-n)))
                         (fis (if lith-on
                                  (sample-fissure-from-uniforms u v)
                                  (vec2 1.0 1.0)))
                         (eff-uplift
                           (* (buffer-element uplift i)
                              (assume-quantity (swizzle fis :y) :unit :one)))
                         (raised
                           (+ hi
                              (interpret (* uplift-dt eff-uplift)
                                         :quantity :surface-elevation
                                         :unit :metre :character :difference)))
                         (run (cell-distance i j width dx-m dz-m))
                         (ai (assume-quantity (float (swizzle ti :y))
                                              :unit :one))
                         (a (interpret (* (* ai dx-m) dz-m)
                                       :quantity :drainage-area
                                       :unit ((:metre 2))))
                         (share
                           (assume-quantity
                            (det-smoothstep
                             -1.0 1.0
                             (det-log2
                              (representation
                               (interpret (/ a channel-area) :unit :one))))
                            :unit :one))
                         (cover (swizzle (buffer-element material i) :x))
                         (z-rock
                           (+ (- hi
                                 (assume-quantity cover
                                                  :quantity :surface-elevation
                                                  :unit :metre
                                                  :character :difference))
                              (interpret (* rem-uplift-dt eff-uplift)
                                         :quantity :surface-elevation
                                         :unit :metre :character :difference)))
                         (rock-k
                           (assume-quantity
                            (sample-erodibility-from-uniforms
                             u v (representation z-rock) cover (swizzle fis :x))
                            :unit :one))
                         (area-pow
                           (assume-quantity
                            (det-pow
                             (representation
                              (interpret (/ a ref-area) :unit :one))
                             (representation exponent))
                            :unit :one))
                         (w (interpret
                             (/ (* (* (* (* (* dt incision) rock-k) share)
                                      area-pow)
                                   1.0)
                                run)
                             :unit :one))
                         (zero-dh
                           (quantity 0.0 :quantity :surface-elevation
                                         :unit :metre :character :difference))
                         (drop (max zero-dh (- raised solved-j)))
                         (cut (* drop (/ w (+ 1.0 w))))
                         ;; Route across water at the outlet's evolving level.
                         ;; Freezing the old spill for a full geological step
                         ;; would block incision upstream of even tiny pits.
                         (solved-i (if (and (> spill-i hi) (> solved-j hi))
                                       (min spill-i solved-j)
                                       (- raised cut)))
                         (cap (/ (* (* (* (* concentration dt) ai) share) drop)
                                 run)))
                    (set-buffer-element
                     flow i
                     (vec4 (representation solved-i)
                           (representation spill-i)
                           (representation cut)
                           (representation
                            (interpret cap :quantity :sediment-depth
                                           :unit :metre)))))))
            (set-var i (buffer-element up i))))))))

(define-shader-program orogeny-incise
  :compute orogeny-incise-compute)

;;; Only the downstream receiver can spend a finished donor's spare room.
;;; Stay in the same lake, or on dry banks below the new channel bed.
(define-shader-function bank-room (f bed wet spill level)
  (let* ((spare (swizzle f :z))
         (underwater (> (swizzle f :w) 0.0)))
    (assume-quantity
     (if wet
         (if (and underwater (= (swizzle f :y) (representation spill)))
             spare 0.0)
         (if underwater 0.0 (min spare (max 0.0 (representation (- level bed))))))
     :quantity :sediment-depth :unit :metre)))

;;; Share a limited supply in proportion to room, independent of which
;;; side comes first in the neighbor list. Leave carrying capacity in transit.
(define-shader-abstraction settle-overflow
    (first wet spill level excess topo flow h material)
  `(let-vars ((donor ,first) (total zero-sed))
     (while (/= donor (u-none))
       (set-var total (+ total (bank-room (buffer-element ,flow donor)
                                         (buffer-element ,h donor)
                                         ,wet ,spill ,level)))
       (set-var donor (swizzle (buffer-element ,topo donor) :w)))
     (when (> total zero-sed)
       (let* ((share (min (quantity 1.0 :unit :one)
                          (interpret (/ ,excess total) :unit :one))))
         (set-var donor ,first)
         (while (and (/= donor (u-none)) (> ,excess zero-sed))
           (let* ((bed (buffer-element ,h donor))
                  (room-d (bank-room (buffer-element ,flow donor) bed
                                     ,wet ,spill ,level))
                  (settled (min ,excess (* room-d share))))
             (when (> settled zero-sed)
               (let* ((dh (assume-quantity (representation settled)
                                           :quantity :surface-elevation
                                           :unit :metre :character :difference))
                      (m-donor (buffer-element ,material donor)))
                 (set-buffer-element ,h donor (+ bed dh))
                 (set-buffer-element ,material donor
                   (+ m-donor (vec4 (representation settled) 0.0
                                    (representation settled) 0.0)))
                 (set-var ,excess (- ,excess settled))))
             (set-var donor (swizzle (buffer-element ,topo donor) :w))))))))

(define-shader orogeny-transport-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (lith :uniform-block :binding 1 :members #.*orogeny-lith*)
                 (topo :storage-buffer :binding 2 :element :uvec4)
                 (ends :storage-buffer :binding 3 :element :uvec2)
                 (meta :storage-buffer :binding 4 :element :uint)
                 (flow :storage-buffer :binding 5 :element :vec4
                       :access :read-write)
                 (h :storage-buffer :binding 6 :element :float
                    :element-quantity :surface-elevation :element-unit :metre
                    :access :read-write)
                 (uplift :storage-buffer :binding 7 :element :float
                         :element-quantity :elevation-rate
                         :element-unit ((:metre 1) (:julian-year -1)))
                 (material :storage-buffer :binding 8 :element :vec4
                           :access :read-write)
                 (budget :storage-buffer :binding 9 :element orogeny-budget
                         :access :read-write)))
  (let* ((tid (terrain-index gid))
         (lvl (bit-cast :uint (swizzle slots :x))))
    (when (< tid (buffer-element meta lvl))
      (let* ((width (bit-cast :uint (swizzle grid :x)))
             (height-n (bit-cast :uint (swizzle grid :y)))
             (uplift-dt (swizzle spacing :w))
             (max-deposit (swizzle model-b :w))
             (lith-on (/= (bit-cast :uint (swizzle (representation lith-a) :x)) (uint 0)))
             (glacial-melt (> (swizzle (representation creep-p) :w) 0.5))
             (start-off (buffer-element meta (+ (meta-start-base) lvl)))
             (chain (buffer-element ends (+ start-off tid)))
             (chain-end (swizzle chain :y))
             (zero-sed (quantity 0.0 :quantity :sediment-depth :unit :metre)))
        (let-vars ((i (swizzle chain :x)))
          (while t
            (let* ((ti (buffer-element topo i))
                   (pi (swizzle ti :x))
                   (ai (swizzle ti :y))
                   (fi (swizzle ti :z))
                   (fl (buffer-element flow i))
                   (spill-i (assume-quantity (swizzle fl :y)
                                             :quantity :surface-elevation
                                             :unit :metre))
                   (hi (buffer-element h i))
                   (m (buffer-element material i)))
              (let-vars ((incoming
                           (if glacial-melt
                               (assume-quantity (swizzle fl :x)
                                                :quantity :sediment-depth
                                                :unit :metre)
                               zero-sed))
                         (j fi))
                (while (/= j (u-none))
                  (set-var incoming
                           (+ incoming
                              (assume-quantity
                               (swizzle (buffer-element flow j) :x)
                               :quantity :sediment-depth :unit :metre)))
                  (set-var j (swizzle (buffer-element topo j) :w)))
                (if (= i pi)
                    (let* ((headroom
                             (assume-quantity (representation (- spill-i hi))
                                              :quantity :sediment-depth
                                              :unit :metre))
                           (fill (min incoming (min max-deposit headroom)))
                           (fill-dh
                             (assume-quantity (representation fill)
                                              :quantity :surface-elevation
                                              :unit :metre
                                              :character :difference))
                           (b-old (buffer-element budget i)))
                      (set-buffer-element h i (+ hi fill-dh))
                      (set-buffer-element
                       material i
                       (vec4 (+ (swizzle m :x) (representation fill))
                             (swizzle m :y)
                             (+ (swizzle m :z) (representation fill))
                             (swizzle m :w)))
                      (set-buffer-element
                       budget i
                       (make-orogeny-budget
                        :exported (+ (orogeny-budget-exported b-old)
                                     (- incoming fill))
                        :drained ai)))
                    (let* ((depth (assume-quantity
                                   (representation (- spill-i hi))
                                   :quantity :sediment-depth :unit :metre))
                           (submerged (> depth zero-sed))
                           (capacity
                             (if submerged
                                 zero-sed
                                 (assume-quantity (swizzle fl :w)
                                                  :quantity :sediment-depth
                                                  :unit :metre)))
                           (cut (if submerged
                                    zero-sed
                                    (min (assume-quantity
                                          (swizzle fl :z)
                                          :quantity :sediment-depth
                                          :unit :metre)
                                         (max zero-sed (- capacity incoming)))))
                           (room (if submerged
                                     (min depth max-deposit)
                                     max-deposit))
                           (fill (min room (max zero-sed (- incoming capacity))))
                           (ufactor
                             (if lith-on
                                 (let* ((u (/ (float (rem i width))
                                              (float width)))
                                        (v (/ (float (/ i width))
                                              (float height-n))))
                                   (assume-quantity
                                    (swizzle (sample-fissure-from-uniforms u v) :y)
                                    :unit :one))
                                 (quantity 1.0 :unit :one)))
                           (rise (interpret
                                  (* (* uplift-dt (buffer-element uplift i))
                                     ufactor)
                                  :quantity :surface-elevation
                                  :unit :metre :character :difference))
                           (remaining-depth
                             (- (- depth fill)
                                (assume-quantity (representation rise)
                                                 :quantity :sediment-depth
                                                 :unit :metre)))
                           (spare (if submerged
                                      (min (- room fill)
                                           (max zero-sed remaining-depth))
                                      (if (> cut zero-sed) zero-sed
                                          (- room fill))))
                           (cut-dh
                             (assume-quantity (representation cut)
                                              :quantity :surface-elevation
                                              :unit :metre
                                              :character :difference))
                           (fill-dh
                             (assume-quantity (representation fill)
                                              :quantity :surface-elevation
                                              :unit :metre
                                              :character :difference))
                           (level (+ hi (+ (- rise cut-dh) fill-dh))))
                      (set-buffer-element h i level)
                      (set-buffer-element
                       material i
                       (vec4 (+ (max 0.0 (- (swizzle m :x) (representation cut)))
                                (representation fill))
                             (+ (swizzle m :y) (representation cut))
                             (+ (swizzle m :z) (representation fill))
                             (+ (swizzle m :w) (representation rise))))
                      (let-vars ((outgoing (- (+ incoming cut) fill)))
                        (when (> outgoing capacity)
                          (let-vars ((excess (- outgoing capacity)))
                            (settle-overflow fi submerged spill-i level excess
                                             topo flow h material)
                            (set-var outgoing (+ capacity excess))))
                        (set-buffer-element
                         flow i
                         (vec4 (representation outgoing)
                               (representation spill-i)
                               (representation spare)
                               (if submerged 1.0 0.0)))))))
              (when (= i chain-end)
                (break))
              (set-var i pi))))))))

(define-shader-program orogeny-transport
  :compute orogeny-transport-compute)

;;; -- 21. mobility & 22. creep ---------------------------------------------

(define-shader orogeny-mobility-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (lith :uniform-block :binding 1 :members #.*orogeny-lith*)
                 (h :storage-buffer :binding 2 :element :float
                    :element-quantity :surface-elevation :element-unit :metre)
                 (uplift :storage-buffer :binding 3 :element :float
                         :element-quantity :elevation-rate
                         :element-unit ((:metre 1) (:julian-year -1)))
                 (material :storage-buffer :binding 4 :element :vec4)
                 (mob :storage-buffer :binding 5 :element :float
                      :access :read-write)))
  (let* ((i (terrain-index gid))
         (width (bit-cast :uint (swizzle grid :x)))
         (height-n (bit-cast :uint (swizzle grid :y)))
         (count (bit-cast :uint (swizzle grid :z)))
         (rem-uplift-dt (swizzle model-a :x))
         (lith-on (/= (bit-cast :uint (swizzle (representation lith-a) :x)) (uint 0))))
    (when (< i count)
      (if (and lith-on (> (swizzle lith-c :w)
                          (quantity 0.0 :quantity :sediment-depth :unit :metre)))
          (let* ((hi (buffer-element h i))
                 (u (/ (float (rem i width)) (float width)))
                 (v (/ (float (/ i width)) (float height-n)))
                 (fis (sample-fissure-from-uniforms u v))
                 (eff-uplift (* (buffer-element uplift i)
                                (assume-quantity (swizzle fis :y) :unit :one)))
                 (cover (swizzle (buffer-element material i) :x))
                 (z-rock (+ (- hi
                               (assume-quantity cover
                                                :quantity :surface-elevation
                                                :unit :metre
                                                :character :difference))
                            (interpret (* rem-uplift-dt eff-uplift)
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
                 (rock-k (sample-erodibility-from-uniforms
                          u v (representation z-rock) cover (swizzle fis :x)))
                 (base-m (clamp (+ 0.45 (* 0.35 rock-k)) 0.45 1.0))
                 (m (det-mix base-m 1.0 (det-smoothstep 0.2 2.0 cover))))
            (set-buffer-element mob i m))
          (set-buffer-element mob i 1.0)))))

(define-shader-program orogeny-mobility
  :compute orogeny-mobility-compute)

;;; Use the same face slope for ice and nonlinear creep. The tangential
;;; component is the average of centered differences at the two cells.
(define-shader-function face-slope
    (normal sa-m sa-p sb-m sb-p d-cross)
  (let* ((tangent (interpret (/ (* 0.25 (+ (- sa-p sa-m) (- sb-p sb-m)))
                                d-cross) :unit :one)))
    (sqrt (+ (* normal normal) (* tangent tangent)))))

(define-shader-abstraction creep-neighbor-step
    (dx dz d-m cross-m i width height hi h ocean mob mi use-mob
        diffusion critical multiplier)
  (flet ((across (cell sign)
           `(buffer-element ,h
              (periodic-neighbor ,cell (int ,(* sign (abs dz)))
                                 (int ,(* sign (abs dx))) ,width ,height))))
   `(let* ((j (periodic-neighbor ,i (int ,dx) (int ,dz) ,width ,height)))
     (when (not (cell-is-ocean ,ocean j))
       (let* ((dh (- (buffer-element ,h j) ,hi))
              (slope (face-slope (interpret (/ dh ,d-m) :unit :one)
                                 ,(across i -1) ,(across i 1)
                                 ,(across 'j -1) ,(across 'j 1) ,cross-m))
              (gain (det-mix (quantity 1.0 :unit :one)
                             (assume-quantity (representation ,multiplier)
                                              :unit :one)
                             (det-smoothstep
                              (quantity 0.5 :unit :one)
                              (quantity 1.0 :unit :one)
                              (/ slope (assume-quantity (representation ,critical)
                                                         :unit :one)))))
              (base-change
                (interpret (/ (* (* ,diffusion gain) dh) (* ,d-m ,d-m))
                           :quantity :surface-elevation
                           :unit :metre :character :difference))
              (change (if ,use-mob
                          (* base-change
                             (assume-quantity
                              (* 0.5 (+ ,mi (buffer-element ,mob j)))
                              :unit :one))
                          base-change))
              (zero-dh (quantity 0.0 :quantity :surface-elevation
                                     :unit :metre :character :difference)))
         (set-var cut (+ cut (max zero-dh (- zero-dh change))))
         (set-var fill (+ fill (max zero-dh change))))))))

(define-shader orogeny-creep-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (h :storage-buffer :binding 1 :element :float
                    :element-quantity :surface-elevation :element-unit :metre)
                 (dst :storage-buffer :binding 2 :element :float
                      :element-quantity :surface-elevation :element-unit :metre
                      :access :read-write)
                 (ocean :storage-buffer :binding 3 :element :uint)
                 (material :storage-buffer :binding 4 :element :vec4
                           :access :read-write)
                 (mob :storage-buffer :binding 5 :element :float)))
  (let* ((i (terrain-index gid))
         (width (bit-cast :uint (swizzle grid :x)))
         (height-n (bit-cast :uint (swizzle grid :y)))
         (count (bit-cast :uint (swizzle grid :z)))
         (dx-m (swizzle spacing :x))
         (dz-m (swizzle spacing :y))
         (diffusion (swizzle creep-p :x))
         (critical (swizzle creep-p :y))
         (multiplier (swizzle creep-p :z))
         (use-mob (> (swizzle (representation creep-p) :w) 0.5)))
    (when (< i count)
      (let* ((hi (buffer-element h i))
             (mi (if use-mob (buffer-element mob i) 1.0)))
        (let-vars ((cut (quantity 0.0 :quantity :surface-elevation
                                      :unit :metre :character :difference))
                   (fill (quantity 0.0 :quantity :surface-elevation
                                       :unit :metre :character :difference)))
          (when (not (cell-is-ocean ocean i))
            (creep-neighbor-step 1 0 dx-m dz-m i width height-n hi h ocean mob mi
                                 use-mob diffusion critical multiplier)
            (creep-neighbor-step 0 1 dz-m dx-m i width height-n hi h ocean mob mi
                                 use-mob diffusion critical multiplier)
            (creep-neighbor-step -1 0 dx-m dz-m i width height-n hi h ocean mob mi
                                 use-mob diffusion critical multiplier)
            (creep-neighbor-step 0 -1 dz-m dx-m i width height-n hi h ocean mob mi
                                 use-mob diffusion critical multiplier))
          (set-buffer-element dst i (- (+ hi fill) cut))
          (let* ((m (buffer-element material i)))
            (set-buffer-element
             material i
             (vec4 (+ (max 0.0 (- (swizzle m :x) (representation cut)))
                      (representation fill))
                   (+ (swizzle m :y) (representation cut))
                   (+ (swizzle m :z) (representation fill))
                   (swizzle m :w)))))))))

(define-shader-program orogeny-creep
  :compute orogeny-creep-compute)

;;; -- 23..32. coupled 2D SIA glacial erosion & meltwater handoff -----------

(define-shader-function wrap-coord (coord size)
  (let* ((n (int size))
         (c (if (< coord (int 0))
                (+ coord n)
                (if (>= coord n) (- coord n) coord))))
    (uint c)))

(define-shader-function sia-face-flux
    (ha hb sa sb sa-m sa-p sb-m sb-p d-main d-cross d-cap a-def a-slide)
  (let* ((hf (* 0.5 (+ ha hb)))
         (min-ice (quantity 1.0e-3 :quantity :ice-thickness :unit :metre))
         (zero-q (quantity 0.0 :quantity :ice-diffusivity
                               :unit ((:metre 2) (:julian-year -1))))
         (has-ice (if (>= sa sb) (> ha min-ice) (> hb min-ice))))
    (if (not has-ice)
        zero-q
        (let* ((dh-main (interpret (/ (- sb sa) d-main) :unit :one))
               (s (min (quantity 1.0 :unit :one)
                       (face-slope dh-main sa-m sa-p sb-m sb-p d-cross)))
               (warm (* (det-smoothstep
                         (quantity 22.0 :quantity :ice-thickness :unit :metre)
                         (quantity 90.0 :quantity :ice-thickness :unit :metre)
                         hf)
                        (det-smoothstep
                         (quantity 1.4 :quantity :ice-thickness :unit :metre)
                         (quantity 9.0 :quantity :ice-thickness :unit :metre)
                         (* hf s))))
               (hf-raw (representation hf))
               (s-raw (representation s))
               (hf2 (* hf-raw hf-raw))
               (hf3 (* hf2 hf-raw))
               (hf5 (* hf3 hf2))
               (raw-d (assume-quantity
                       (+ (* (* a-def hf5) (* s-raw s-raw))
                          (* (* (* a-slide (representation warm)) hf3) s-raw))
                       :quantity :ice-diffusivity
                       :unit ((:metre 2) (:julian-year -1))))
               (eff-d (min d-cap raw-d)))
          (* (- zero-q eff-d) dh-main)))))

(define-shader orogeny-ice-downsample-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (h :storage-buffer :binding 1 :element :float)
                 (g-z :storage-buffer :binding 2 :element :float
                      :access :read-write)))
  (let* ((c (terrain-index gid))
         (fine-w (bit-cast :uint (swizzle ice-dims :x)))
         (fine-h (bit-cast :uint (swizzle ice-dims :y)))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (coarse-n (* gx gz)))
    (when (< c coarse-n)
      (let* ((bx (/ fine-w gx))
             (bz (/ fine-h gz))
             (cx (rem c gx))
             (cz (/ c gx))
             (inv-block (/ 1.0 (float (* bx bz)))))
        (let-vars ((sum 0.0) (dz-i (uint 0)))
          (while (< dz-i bz)
            (let* ((row (+ (* (+ (* cz bz) dz-i) fine-w) (* cx bx))))
              (let-vars ((dx-i (uint 0)))
                (while (< dx-i bx)
                  (set-var sum (+ sum (buffer-element h (+ row dx-i))))
                  (set-var dx-i (+ dx-i (uint 1))))))
            (set-var dz-i (+ dz-i (uint 1))))
          (set-buffer-element g-z c (* sum inv-block)))))))

(define-shader-program orogeny-ice-downsample
  :compute orogeny-ice-downsample-compute)

(define-shader orogeny-ice-ela-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (g-z :storage-buffer :binding 1 :element :float
                      :element-quantity :surface-elevation :element-unit :metre)
                 (g-ela :storage-buffer :binding 2 :element :float
                        :element-quantity :surface-elevation :element-unit :metre
                        :access :read-write)))
  (let* ((c (terrain-index gid))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (coarse-n (* gx gz)))
    (when (< c coarse-n)
      (let* ((dx-c (swizzle ice-grid :z))
             (dz-c (swizzle ice-grid :w))
             (ela-base (swizzle ice-clim :y))
             (aspect-shift (swizzle ice-clim :z))
             (i-xm (periodic-neighbor c (int -1) (int 0) gx gz))
             (i-xp (periodic-neighbor c (int 1) (int 0) gx gz))
             (i-zm (periodic-neighbor c (int 0) (int -1) gx gz))
             (i-zp (periodic-neighbor c (int 0) (int 1) gx gz))
             (dz-dx (interpret
                     (/ (- (buffer-element g-z i-xp) (buffer-element g-z i-xm))
                        (* 2.0 dx-c))
                     :unit :one))
             (dz-dz (interpret
                     (/ (- (buffer-element g-z i-zp) (buffer-element g-z i-zm))
                        (* 2.0 dz-c))
                     :unit :one))
             (one-u (quantity 1.0 :unit :one))
             (zero-u (quantity 0.0 :unit :one))
             (inv-n (/ one-u (sqrt (+ one-u (+ (* dz-dx dz-dx) (* dz-dz dz-dz))))))
             (warm-aspect (+ (* -0.50 (* (- zero-u dz-dx) inv-n))
                             (* 0.8660254 (* (- zero-u dz-dz) inv-n))))
             (shift (assume-quantity (representation (* aspect-shift warm-aspect))
                                     :quantity :surface-elevation
                                     :unit :metre :character :difference)))
        (set-buffer-element g-ela c (+ ela-base shift))))))

(define-shader-program orogeny-ice-ela
  :compute orogeny-ice-ela-compute)

(define-shader orogeny-ice-step-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (g-z :storage-buffer :binding 1 :element :float
                      :element-quantity :surface-elevation :element-unit :metre)
                 (g-ela :storage-buffer :binding 2 :element :float
                        :element-quantity :surface-elevation :element-unit :metre)
                 (h-in :storage-buffer :binding 3 :element :float
                       :element-quantity :ice-thickness :element-unit :metre)
                 (h-out :storage-buffer :binding 4 :element :float
                        :element-quantity :ice-thickness :element-unit :metre
                        :access :read-write)))
  (let* ((c (terrain-index gid))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (coarse-n (* gx gz)))
    (when (< c coarse-n)
      (let* ((dx-c (swizzle ice-grid :z))
             (dz-c (swizzle ice-grid :w))
             (sea (swizzle ice-clim :x))
             (gamma-mb (swizzle ice-clim :w))
             (dt-ice (swizzle ice-flow :x))
             (d-cap (swizzle ice-flow :y))
             (a-def (swizzle (representation ice-flow) :z))
             (a-slide (swizzle (representation ice-flow) :w))
             (b-acc-max (swizzle ice-misc :y))
             (b-abl-max (swizzle ice-misc :z))
             (zero-ice (quantity 0.0 :quantity :ice-thickness :unit :metre))
             (zero-dh (quantity 0.0 :quantity :surface-elevation
                                    :unit :metre :character :difference))
             (zero-rate (quantity 0.0 :quantity :elevation-rate
                                      :unit ((:metre 1) (:julian-year -1))))
             (zc (buffer-element g-z c))
             (hc (buffer-element h-in c))
             (ela (buffer-element g-ela c))
             (h-clim (+ zc (assume-quantity (representation (* 0.25 hc))
                                            :quantity :surface-elevation
                                            :unit :metre :character :difference)))
             (b0 (clamp (interpret (* gamma-mb (- h-clim ela))
                                   :quantity :elevation-rate
                                   :unit ((:metre 1) (:julian-year -1)))
                        (- zero-rate b-abl-max) b-acc-max))
             (h-float (assume-quantity
                       (representation (* 1.12 (max zero-dh (- sea zc))))
                       :quantity :ice-thickness :unit :metre))
             (b (if (and (< zc sea) (< hc h-float))
                    (quantity -25.0 :quantity :elevation-rate
                                    :unit ((:metre 1) (:julian-year -1)))
                    b0))
             (i-xm (periodic-neighbor c (int -1) (int 0) gx gz))
             (i-xp (periodic-neighbor c (int 1) (int 0) gx gz))
             (i-zm (periodic-neighbor c (int 0) (int -1) gx gz))
             (i-zp (periodic-neighbor c (int 0) (int 1) gx gz))
             (i-xm-zm (periodic-neighbor c (int -1) (int -1) gx gz))
             (i-xm-zp (periodic-neighbor c (int -1) (int 1) gx gz))
             (i-xp-zm (periodic-neighbor c (int 1) (int -1) gx gz))
             (i-xp-zp (periodic-neighbor c (int 1) (int 1) gx gz))
             (h-xm (buffer-element h-in i-xm))
             (h-xp (buffer-element h-in i-xp))
             (h-zm (buffer-element h-in i-zm))
             (h-zp (buffer-element h-in i-zp))
             (sc (+ zc (assume-quantity (representation hc)
                                        :quantity :surface-elevation
                                        :unit :metre :character :difference)))
             (s-xm (+ (buffer-element g-z i-xm)
                      (assume-quantity (representation h-xm)
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (s-xp (+ (buffer-element g-z i-xp)
                      (assume-quantity (representation h-xp)
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (s-zm (+ (buffer-element g-z i-zm)
                      (assume-quantity (representation h-zm)
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (s-zp (+ (buffer-element g-z i-zp)
                      (assume-quantity (representation h-zp)
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (s-xm-zm (+ (buffer-element g-z i-xm-zm)
                         (assume-quantity (representation (buffer-element h-in i-xm-zm))
                                          :quantity :surface-elevation
                                          :unit :metre :character :difference)))
             (s-xm-zp (+ (buffer-element g-z i-xm-zp)
                         (assume-quantity (representation (buffer-element h-in i-xm-zp))
                                          :quantity :surface-elevation
                                          :unit :metre :character :difference)))
             (s-xp-zm (+ (buffer-element g-z i-xp-zm)
                         (assume-quantity (representation (buffer-element h-in i-xp-zm))
                                          :quantity :surface-elevation
                                          :unit :metre :character :difference)))
             (s-xp-zp (+ (buffer-element g-z i-xp-zp)
                         (assume-quantity (representation (buffer-element h-in i-xp-zp))
                                          :quantity :surface-elevation
                                          :unit :metre :character :difference)))
             (qx-r (sia-face-flux hc h-xp sc s-xp s-zm s-zp s-xp-zm s-xp-zp
                                  dx-c dz-c d-cap a-def a-slide))
             (qx-l (sia-face-flux h-xm hc s-xm sc s-xm-zm s-xm-zp s-zm s-zp
                                  dx-c dz-c d-cap a-def a-slide))
             (qz-d (sia-face-flux hc h-zp sc s-zp s-xm s-xp s-xm-zp s-xp-zp
                                  dz-c dx-c d-cap a-def a-slide))
             (qz-u (sia-face-flux h-zm hc s-zm sc s-xm-zm s-xp-zm s-xm s-xp
                                  dz-c dx-c d-cap a-def a-slide))
             (div-q (interpret (+ (/ (- qx-r qx-l) dx-c) (/ (- qz-d qz-u) dz-c))
                               :quantity :elevation-rate
                               :unit ((:metre 1) (:julian-year -1))))
             (dh-step (interpret (* dt-ice (- b div-q))
                                 :quantity :ice-thickness :unit :metre)))
        (set-buffer-element h-out c (max zero-ice (+ hc dh-step)))))))

(define-shader-program orogeny-ice-step
  :compute orogeny-ice-step-compute)

(define-shader orogeny-ice-surface-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (g-z :storage-buffer :binding 1 :element :float
                      :element-quantity :surface-elevation :element-unit :metre)
                 (g-ela :storage-buffer :binding 2 :element :float
                        :element-quantity :surface-elevation :element-unit :metre)
                 (g-h :storage-buffer :binding 3 :element :float
                      :element-quantity :ice-thickness :element-unit :metre)
                 (g-surf :storage-buffer :binding 4 :element :vec4
                         :access :read-write)
                 (g-vel :storage-buffer :binding 5 :element :vec4
                        :access :read-write)))
  (let* ((c (terrain-index gid))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (coarse-n (* gx gz)))
    (when (< c coarse-n)
      (let* ((dx-c (swizzle ice-grid :z))
             (dz-c (swizzle ice-grid :w))
             (sea (swizzle ice-clim :x))
             (gamma-mb (swizzle ice-clim :w))
             (b-acc-max (swizzle ice-misc :y))
             (b-abl-max (swizzle ice-misc :z))
             (zero-rate (quantity 0.0 :quantity :elevation-rate
                                      :unit ((:metre 1) (:julian-year -1))))
             (zc (buffer-element g-z c))
             (hc (buffer-element g-h c))
             (ela (buffer-element g-ela c))
             (sc (+ zc (assume-quantity (representation hc)
                                        :quantity :surface-elevation
                                        :unit :metre :character :difference)))
             (i-xm (periodic-neighbor c (int -1) (int 0) gx gz))
             (i-xp (periodic-neighbor c (int 1) (int 0) gx gz))
             (i-zm (periodic-neighbor c (int 0) (int -1) gx gz))
             (i-zp (periodic-neighbor c (int 0) (int 1) gx gz))
             (s-xm (+ (buffer-element g-z i-xm)
                      (assume-quantity (representation (buffer-element g-h i-xm))
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (s-xp (+ (buffer-element g-z i-xp)
                      (assume-quantity (representation (buffer-element g-h i-xp))
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (s-zm (+ (buffer-element g-z i-zm)
                      (assume-quantity (representation (buffer-element g-h i-zm))
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (s-zp (+ (buffer-element g-z i-zp)
                      (assume-quantity (representation (buffer-element g-h i-zp))
                                       :quantity :surface-elevation
                                       :unit :metre :character :difference)))
             (dhx (representation (interpret (/ (- s-xp s-xm) (* 2.0 dx-c))
                                             :unit :one)))
             (dhz (representation (interpret (/ (- s-zp s-zm) (* 2.0 dz-c))
                                             :unit :one)))
             (grad (sqrt (+ (* dhx dhx) (* dhz dhz))))
             (s-h (min 0.65 grad))
             (ice-cov (representation
                       (det-smoothstep
                        (quantity 2.0 :quantity :ice-thickness :unit :metre)
                        (quantity 20.0 :quantity :ice-thickness :unit :metre)
                        hc)))
             (b-now (clamp (interpret
                            (* gamma-mb
                               (- (+ zc (assume-quantity
                                         (representation (* 0.25 hc))
                                         :quantity :surface-elevation
                                         :unit :metre :character :difference))
                                  ela))
                            :quantity :elevation-rate
                            :unit ((:metre 1) (:julian-year -1)))
                           (- zero-rate b-abl-max) b-acc-max))
             (ablation-w
               (representation
                (det-smoothstep
                 (quantity -0.1 :quantity :elevation-rate
                                :unit ((:metre 1) (:julian-year -1)))
                 (quantity -2.2 :quantity :elevation-rate
                                :unit ((:metre 1) (:julian-year -1)))
                 b-now)))
             (margin-w (- 1.0
                          (representation
                           (det-smoothstep
                            (quantity 5.0 :quantity :ice-thickness :unit :metre)
                            (quantity 40.0 :quantity :ice-thickness :unit :metre)
                            hc))))
             (melt-on
               (representation
                (det-smoothstep
                 zero-rate
                 (quantity -0.4 :quantity :elevation-rate
                                :unit ((:metre 1) (:julian-year -1)))
                 b-now)))
             (dep-frac (if (< zc (- sea (quantity 40.0
                                                  :quantity :surface-elevation
                                                  :unit :metre
                                                  :character :difference)))
                           0.0
                           (clamp (+ (* 0.12 ablation-w)
                                     (* (* 0.18 margin-w) melt-on))
                                  0.0 0.45)))
             (vel-mag (+ grad 1.0e-8))
             (ux (/ (- 0.0 dhx) vel-mag))
             (uz (/ (- 0.0 dhz) vel-mag))
             (w-px (max 0.0 ux))
             (w-mx (max 0.0 (- 0.0 ux)))
             (w-pz (max 0.0 uz))
             (w-mz (max 0.0 (- 0.0 uz)))
             (w-sum (max 1.0e-8 (+ (+ (+ w-px w-mx) w-pz) w-mz)))
             (move (* (representation
                       (det-smoothstep
                        (quantity 2.0 :quantity :ice-thickness :unit :metre)
                        (quantity 22.0 :quantity :ice-thickness :unit :metre)
                        hc))
                      0.72))
             (scale (/ move w-sum)))
        (set-buffer-element g-surf c (vec4 (representation sc) s-h ice-cov dep-frac))
        (set-buffer-element g-vel c
                            (vec4 (* w-px scale) (* w-mx scale)
                                  (* w-pz scale) (* w-mz scale)))))))

(define-shader-program orogeny-ice-surface
  :compute orogeny-ice-surface-compute)

(define-shader-abstraction sample-coarse-bilinear-float
    (buf fx fz fine-w fine-h gx gz)
  `(let* ((bx (/ (float ,fine-w) (float ,gx)))
          (bz (/ (float ,fine-h) (float ,gz)))
          (ux (- (/ (+ (float ,fx) 0.5) bx) 0.5))
          (uz (- (/ (+ (float ,fz) 0.5) bz) 0.5))
          (x0f (floor ux))
          (z0f (floor uz))
          (tx (- ux x0f))
          (tz (- uz z0f))
          (x0 (int x0f))
          (z0 (int z0f))
          (ix0 (wrap-coord x0 ,gx))
          (ix1 (wrap-coord (+ x0 (int 1)) ,gx))
          (iz0 (wrap-coord z0 ,gz))
          (iz1 (wrap-coord (+ z0 (int 1)) ,gz))
          (v00 (buffer-element ,buf (+ (* iz0 ,gx) ix0)))
          (v10 (buffer-element ,buf (+ (* iz0 ,gx) ix1)))
          (v01 (buffer-element ,buf (+ (* iz1 ,gx) ix0)))
          (v11 (buffer-element ,buf (+ (* iz1 ,gx) ix1)))
          (top (det-mix v00 v10 tx))
          (bot (det-mix v01 v11 tx)))
     (det-mix top bot tz)))

(define-shader orogeny-ice-erode-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (lith :uniform-block :binding 1 :members #.*orogeny-lith*)
                 (g-surf :storage-buffer :binding 2 :element :vec4)
                 (ocean :storage-buffer :binding 3 :element :uint)
                 (uplift :storage-buffer :binding 4 :element :float
                         :element-quantity :elevation-rate
                         :element-unit ((:metre 1) (:julian-year -1)))
                 (h :storage-buffer :binding 5 :element :float
                    :element-quantity :surface-elevation :element-unit :metre
                    :access :read-write)
                 (material :storage-buffer :binding 6 :element :vec4
                           :access :read-write)
                 (g-cut :storage-buffer :binding 7 :element :float
                        :element-quantity :sediment-depth :element-unit :metre
                        :access :read-write)
                 (g-weight :storage-buffer :binding 8 :element :float
                           :access :read-write)))
  (let* ((i (terrain-index gid))
         (fine-w (bit-cast :uint (swizzle ice-dims :x)))
         (fine-h (bit-cast :uint (swizzle ice-dims :y)))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (count (* fine-w fine-h)))
    (when (< i count)
      (let* ((fx (rem i fine-w))
             (fz (/ i fine-w))
             (bx (/ (float fine-w) (float gx)))
             (bz (/ (float fine-h) (float gz)))
             (ux (- (/ (+ (float fx) 0.5) bx) 0.5))
             (uz (- (/ (+ (float fz) 0.5) bz) 0.5))
             (x0f (floor ux))
             (z0f (floor uz))
             (tx (- ux x0f))
             (tz (- uz z0f))
             (x0 (int x0f))
             (z0 (int z0f))
             (ix0 (wrap-coord x0 gx))
             (ix1 (wrap-coord (+ x0 (int 1)) gx))
             (iz0 (wrap-coord z0 gz))
             (iz1 (wrap-coord (+ z0 (int 1)) gz))
             (s00 (buffer-element g-surf (+ (* iz0 gx) ix0)))
             (s10 (buffer-element g-surf (+ (* iz0 gx) ix1)))
             (s01 (buffer-element g-surf (+ (* iz1 gx) ix0)))
             (s11 (buffer-element g-surf (+ (* iz1 gx) ix1)))
             (h-surf (assume-quantity
                      (det-mix (det-mix (swizzle s00 :x) (swizzle s10 :x) tx)
                               (det-mix (swizzle s01 :x) (swizzle s11 :x) tx) tz)
                      :quantity :surface-elevation :unit :metre))
             (s-fine (det-mix (det-mix (swizzle s00 :y) (swizzle s10 :y) tx)
                              (det-mix (swizzle s01 :y) (swizzle s11 :y) tx) tz))
             (ice-cov (det-mix (det-mix (swizzle s00 :z) (swizzle s10 :z) tx)
                               (det-mix (swizzle s01 :z) (swizzle s11 :z) tx) tz))
             (sea (swizzle ice-clim :x))
             (ela-base (swizzle ice-clim :y))
             (k-g (swizzle ice-erode :x))
             (dt-geol (swizzle ice-erode :y))
             (rem-uplift-dt (swizzle ice-erode :w))
             (lith-on (/= (bit-cast :uint (swizzle (representation lith-a) :x))
                          (uint 0)))
             (hi (buffer-element h i))
             (m (buffer-element material i))
             (is-oc (cell-is-ocean ocean i))
             (zero-dh (quantity 0.0 :quantity :surface-elevation
                                    :unit :metre :character :difference))
             (h-fine (assume-quantity
                      (representation
                       (* (max zero-dh (- h-surf hi))
                          (assume-quantity ice-cov :unit :one)))
                      :quantity :ice-thickness :unit :metre))
             (tau (* (representation h-fine) s-fine))
             (w-warm (* (representation
                         (det-smoothstep
                          (quantity 20.0 :quantity :ice-thickness :unit :metre)
                          (quantity 85.0 :quantity :ice-thickness :unit :metre)
                          h-fine))
                        (det-smoothstep 1.5 9.0 tau)))
             (glac-k (if (and lith-on (and (> w-warm 0.0) (not is-oc)))
                         (let* ((u (/ (float fx) (float fine-w)))
                                (v (/ (float fz) (float fine-h)))
                                (fis (sample-fissure-from-uniforms u v))
                                (eff-u (* (buffer-element uplift i)
                                          (assume-quantity (swizzle fis :y)
                                                           :unit :one)))
                                (cover (swizzle m :x))
                                (z-rock (+ (- hi
                                              (assume-quantity
                                               cover
                                               :quantity :surface-elevation
                                               :unit :metre
                                               :character :difference))
                                           (interpret (* rem-uplift-dt eff-u)
                                                      :quantity :surface-elevation
                                                      :unit :metre
                                                      :character :difference)))
                                (rk (sample-erodibility-from-uniforms
                                     u v (representation z-rock) cover
                                     (swizzle fis :x))))
                           (clamp (sqrt (max 0.0 rk)) 0.55 1.60))
                         1.0))
             (zero-sed (quantity 0.0 :quantity :sediment-depth :unit :metre))
             (cut (if (and (not is-oc)
                           (and (>= hi (- sea (quantity 160.0
                                                        :quantity :surface-elevation
                                                        :unit :metre
                                                        :character :difference)))
                                (and (> w-warm 0.0) (> tau 1.0e-6))))
                      (let* ((rate (* (* (* k-g (assume-quantity glac-k :unit :one))
                                         (assume-quantity w-warm :unit :one))
                                      (assume-quantity (det-pow (/ tau 14.0) 1.35)
                                                       :unit :one)))
                             (cut-m (interpret (* rate dt-geol)
                                               :quantity :sediment-depth
                                               :unit :metre))
                             (cap-m (assume-quantity (representation (* 0.30 h-fine))
                                                     :quantity :sediment-depth
                                                     :unit :metre)))
                        (min cut-m cap-m))
                      zero-sed))
             (post-h (- hi (assume-quantity (representation cut)
                                            :quantity :surface-elevation
                                            :unit :metre :character :difference)))
             (trough-w (* (representation
                           (det-smoothstep
                            (quantity 32.0 :quantity :ice-thickness :unit :metre)
                            (quantity 100.0 :quantity :ice-thickness :unit :metre)
                            h-fine))
                          w-warm))
             (weight (if (> trough-w 0.0)
                         trough-w
                         (if (and (not is-oc)
                                  (and (< h-fine
                                          (quantity 12.0 :quantity :ice-thickness
                                                         :unit :metre))
                                       (> post-h
                                          (- ela-base
                                             (quantity 80.0
                                                       :quantity :surface-elevation
                                                       :unit :metre
                                                       :character :difference)))))
                             -1.0
                             0.0))))
        (set-buffer-element h i post-h)
        (set-buffer-element
         material i
         (vec4 (max 0.0 (- (swizzle m :x) (representation cut)))
               (+ (swizzle m :y) (representation cut))
               (swizzle m :z)
               (swizzle m :w)))
        (set-buffer-element g-cut i cut)
        (set-buffer-element g-weight i weight)))))

(define-shader-program orogeny-ice-erode
  :compute orogeny-ice-erode-compute)

(define-shader orogeny-ice-debris-gather-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (g-cut :storage-buffer :binding 1 :element :float
                        :element-quantity :sediment-depth :element-unit :metre)
                 (g-debris :storage-buffer :binding 2 :element :float
                           :element-quantity :sediment-depth :element-unit :metre
                           :access :read-write)
                 (g-dep :storage-buffer :binding 3 :element :float
                        :element-quantity :sediment-depth :element-unit :metre
                        :access :read-write)))
  (let* ((c (terrain-index gid))
         (fine-w (bit-cast :uint (swizzle ice-dims :x)))
         (fine-h (bit-cast :uint (swizzle ice-dims :y)))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (coarse-n (* gx gz)))
    (when (< c coarse-n)
      (let* ((bx (/ fine-w gx))
             (bz (/ fine-h gz))
             (cx (rem c gx))
             (cz (/ c gx))
             (till-share (swizzle ice-erode :z))
             (scale (/ till-share
                       (assume-quantity (float (* bx bz)) :unit :one)))
             (zero-sed (quantity 0.0 :quantity :sediment-depth :unit :metre)))
        (let-vars ((sum zero-sed) (dz-i (uint 0)))
          (while (< dz-i bz)
            (let* ((row (+ (* (+ (* cz bz) dz-i) fine-w) (* cx bx))))
              (let-vars ((dx-i (uint 0)))
                (while (< dx-i bx)
                  (set-var sum (+ sum (buffer-element g-cut (+ row dx-i))))
                  (set-var dx-i (+ dx-i (uint 1))))))
            (set-var dz-i (+ dz-i (uint 1))))
          (set-buffer-element g-debris c
                              (interpret (* sum scale)
                                         :quantity :sediment-depth :unit :metre))
          (set-buffer-element g-dep c zero-sed))))))

(define-shader-program orogeny-ice-debris-gather
  :compute orogeny-ice-debris-gather-compute)

(define-shader orogeny-ice-advect-debris-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (g-surf :storage-buffer :binding 1 :element :vec4)
                 (g-vel :storage-buffer :binding 2 :element :vec4)
                 (debris-in :storage-buffer :binding 3 :element :float
                            :element-quantity :sediment-depth :element-unit :metre)
                 (debris-out :storage-buffer :binding 4 :element :float
                             :element-quantity :sediment-depth :element-unit :metre
                             :access :read-write)
                 (g-dep :storage-buffer :binding 5 :element :float
                        :element-quantity :sediment-depth :element-unit :metre
                        :access :read-write)))
  (let* ((c (terrain-index gid))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (coarse-n (* gx gz)))
    (when (< c coarse-n)
      (let* ((max-till (swizzle ice-misc :x))
             (zero-sed (quantity 0.0 :quantity :sediment-depth :unit :metre))
             (i-xm (periodic-neighbor c (int -1) (int 0) gx gz))
             (i-xp (periodic-neighbor c (int 1) (int 0) gx gz))
             (i-zm (periodic-neighbor c (int 0) (int -1) gx gz))
             (i-zp (periodic-neighbor c (int 0) (int 1) gx gz))
             (dc (buffer-element debris-in c))
             (vc (buffer-element g-vel c))
             (out-f (assume-quantity
                     (+ (+ (+ (swizzle vc :x) (swizzle vc :y))
                           (swizzle vc :z))
                        (swizzle vc :w))
                     :unit :one))
             (inflow (+ (+ (+ (* (buffer-element debris-in i-xm)
                                 (assume-quantity
                                  (swizzle (buffer-element g-vel i-xm) :x)
                                  :unit :one))
                              (* (buffer-element debris-in i-xp)
                                 (assume-quantity
                                  (swizzle (buffer-element g-vel i-xp) :y)
                                  :unit :one)))
                           (* (buffer-element debris-in i-zm)
                              (assume-quantity
                               (swizzle (buffer-element g-vel i-zm) :z)
                               :unit :one)))
                        (* (buffer-element debris-in i-zp)
                           (assume-quantity
                            (swizzle (buffer-element g-vel i-zp) :w)
                            :unit :one))))
             (adv (+ (- dc (* dc out-f)) inflow))
             (dep-c (buffer-element g-dep c))
             (dep-f (assume-quantity (swizzle (buffer-element g-surf c) :w)
                                     :unit :one))
             (room (max zero-sed (- max-till dep-c)))
             (dep-now (min (* adv dep-f) room)))
        (set-buffer-element g-dep c (+ dep-c dep-now))
        (set-buffer-element debris-out c (- adv dep-now))))))

(define-shader-program orogeny-ice-advect-debris
  :compute orogeny-ice-advect-debris-compute)

(define-shader orogeny-ice-apply-till-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (g-dep :storage-buffer :binding 1 :element :float)
                 (g-debris :storage-buffer :binding 2 :element :float)
                 (g-cut :storage-buffer :binding 3 :element :float
                        :element-quantity :sediment-depth :element-unit :metre)
                 (ocean :storage-buffer :binding 4 :element :uint)
                 (h :storage-buffer :binding 5 :element :float
                    :element-quantity :surface-elevation :element-unit :metre
                    :access :read-write)
                 (material :storage-buffer :binding 6 :element :vec4
                           :access :read-write)
                 (g-melt :storage-buffer :binding 7 :element :float
                         :element-quantity :sediment-depth :element-unit :metre
                         :access :read-write)))
  (let* ((i (terrain-index gid))
         (fine-w (bit-cast :uint (swizzle ice-dims :x)))
         (fine-h (bit-cast :uint (swizzle ice-dims :y)))
         (gx (bit-cast :uint (swizzle ice-dims :z)))
         (gz (bit-cast :uint (swizzle ice-dims :w)))
         (count (* fine-w fine-h)))
    (when (< i count)
      (let* ((fx (rem i fine-w))
             (fz (/ i fine-w))
             (sea (swizzle ice-clim :x))
             (till-share (swizzle ice-erode :z))
             (zero-sed (quantity 0.0 :quantity :sediment-depth :unit :metre))
             (dep-fine (assume-quantity
                        (sample-coarse-bilinear-float g-dep fx fz fine-w fine-h gx gz)
                        :quantity :sediment-depth :unit :metre))
             (rem-fine (assume-quantity
                        (sample-coarse-bilinear-float g-debris fx fz fine-w fine-h gx gz)
                        :quantity :sediment-depth :unit :metre))
             (hi (buffer-element h i))
             (is-oc (cell-is-ocean ocean i))
             (dep-applied (if is-oc
                              (min dep-fine
                                   (max zero-sed
                                        (assume-quantity
                                         (representation (- sea hi))
                                         :quantity :sediment-depth :unit :metre)))
                              dep-fine))
             (dep-overflow (- dep-fine dep-applied))
             (melt (+ (+ (interpret
                          (* (- (quantity 1.0 :quantity :proportion :unit :one)
                                till-share)
                             (buffer-element g-cut i))
                          :quantity :sediment-depth :unit :metre)
                         rem-fine)
                      dep-overflow))
             (m (buffer-element material i)))
        (set-buffer-element h i
                            (+ hi (assume-quantity (representation dep-applied)
                                                   :quantity :surface-elevation
                                                   :unit :metre
                                                   :character :difference)))
        (set-buffer-element
         material i
         (vec4 (+ (swizzle m :x) (representation dep-applied))
               (swizzle m :y)
               (+ (swizzle m :z) (representation dep-applied))
               (swizzle m :w)))
        (set-buffer-element g-melt i melt)))))

(define-shader-program orogeny-ice-apply-till
  :compute orogeny-ice-apply-till-compute)

(define-shader-abstraction ice-smooth-neighbor-step
    (dx dz d-m i width height hi h-in ocean g-weight mi sea periglacial)
  `(let* ((j (periodic-neighbor ,i (int ,dx) (int ,dz) ,width ,height)))
     (when (not (cell-is-ocean ,ocean j))
       (let* ((hj (buffer-element ,h-in j))
              (dh (- hj ,hi))
              (mj (buffer-element ,g-weight j))
              (d-sq (* ,d-m ,d-m))
              (zero-dh (quantity 0.0 :quantity :surface-elevation
                                     :unit :metre :character :difference))
              (change
               (if ,periglacial
                   (if (and (or (< ,mi -0.5) (< mj -0.5))
                            (and (> ,hi ,sea) (> hj ,sea)))
                       (* (* (min (quantity 0.045 :unit :one)
                                  (/ (quantity 40.0 :unit ((:metre 2))) d-sq))
                             (det-smoothstep
                              (quantity 0.35 :unit :one)
                              (quantity 0.78 :unit :one)
                              (/ (abs dh) ,d-m)))
                          dh)
                       zero-dh)
                   (* (* (min (quantity 0.11 :unit :one)
                              (/ (quantity 135.0 :unit ((:metre 2))) d-sq))
                         (assume-quantity
                          (* 0.5 (+ (max 0.0 ,mi) (max 0.0 mj)))
                          :unit :one))
                      dh))))
         (set-var cut (+ cut (max zero-dh (- zero-dh change))))
         (set-var fill (+ fill (max zero-dh change)))))))

(define-shader orogeny-ice-smooth-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((ice :uniform-block :binding 0 :members #.*orogeny-ice*)
                 (h-in :storage-buffer :binding 1 :element :float
                       :element-quantity :surface-elevation :element-unit :metre)
                 (h-out :storage-buffer :binding 2 :element :float
                        :element-quantity :surface-elevation :element-unit :metre
                        :access :read-write)
                 (ocean :storage-buffer :binding 3 :element :uint)
                 (material :storage-buffer :binding 4 :element :vec4
                           :access :read-write)
                 (g-weight :storage-buffer :binding 5 :element :float)))
  (let* ((i (terrain-index gid))
         (fine-w (bit-cast :uint (swizzle ice-dims :x)))
         (fine-h (bit-cast :uint (swizzle ice-dims :y)))
         (count (* fine-w fine-h))
         (dx-m (swizzle ice-grid :x))
         (dz-m (swizzle ice-grid :y))
         (sea (swizzle ice-clim :x))
         (periglacial (> (swizzle (representation ice-misc) :w) 0.5)))
    (when (< i count)
      (let* ((hi (buffer-element h-in i))
             (mi (buffer-element g-weight i)))
        (let-vars ((cut (quantity 0.0 :quantity :surface-elevation
                                      :unit :metre :character :difference))
                   (fill (quantity 0.0 :quantity :surface-elevation
                                       :unit :metre :character :difference)))
          (when (not (cell-is-ocean ocean i))
            (ice-smooth-neighbor-step 1 0 dx-m i fine-w fine-h hi h-in ocean
                                      g-weight mi sea periglacial)
            (ice-smooth-neighbor-step 0 1 dz-m i fine-w fine-h hi h-in ocean
                                      g-weight mi sea periglacial)
            (ice-smooth-neighbor-step -1 0 dx-m i fine-w fine-h hi h-in ocean
                                      g-weight mi sea periglacial)
            (ice-smooth-neighbor-step 0 -1 dz-m i fine-w fine-h hi h-in ocean
                                      g-weight mi sea periglacial))
          (set-buffer-element h-out i (- (+ hi fill) cut))
          (let* ((m (buffer-element material i)))
            (set-buffer-element
             material i
             (vec4 (+ (max 0.0 (- (swizzle m :x) (representation cut)))
                      (representation fill))
                   (+ (swizzle m :y) (representation cut))
                   (+ (swizzle m :z) (representation fill))
                   (swizzle m :w)))))))))

(define-shader-program orogeny-ice-smooth
  :compute orogeny-ice-smooth-compute)

(define-shader orogeny-inject-melt-compute
    (:stage :compute :workgroup-size (128 1 1) :math-mode :precise
     :inputs ((gid :uvec3 :built-in :global-invocation-id))
     :resources ((params :uniform-block :binding 0 :members #.*orogeny-params*)
                 (ocean :storage-buffer :binding 1 :element :uint)
                 (g-melt :storage-buffer :binding 2 :element :float
                         :element-quantity :sediment-depth :element-unit :metre)
                 (flow :storage-buffer :binding 3 :element :vec4
                       :access :read-write)
                 (budget :storage-buffer :binding 4 :element orogeny-budget
                         :access :read-write)))
  (let* ((i (terrain-index gid))
         (count (bit-cast :uint (swizzle grid :z))))
    (when (< i count)
      (let* ((melt (buffer-element g-melt i))
             (fl (buffer-element flow i)))
        (if (cell-is-ocean ocean i)
            (let* ((b-old (buffer-element budget i)))
              (set-buffer-element
               budget i
               (make-orogeny-budget
                :exported (+ (orogeny-budget-exported b-old) melt)
                :drained (orogeny-budget-drained b-old)))
              (set-buffer-element
               flow i (vec4 0.0 (swizzle fl :y) (swizzle fl :z) (swizzle fl :w))))
            (set-buffer-element
             flow i (vec4 (representation melt)
                          (swizzle fl :y) (swizzle fl :z) (swizzle fl :w))))))))

(define-shader-program orogeny-inject-melt
  :compute orogeny-inject-melt-compute)
