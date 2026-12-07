;;; Shared semantic quantities for Moppe's NHAL renderer shaders.
;;;
;;; Mirrors Moppe's C++ mp-units vocabulary (moppe/quantities.hh and
;;; moppe/terrain/domain.hh) so uniform boundaries and internal shader math
;;; are checked for dimensions, exact units, and affine character at compile
;;; time with zero GPU runtime overhead.

(define-quantity-kind :raster-length :dimension :raster-length)
(define-quantity-kind :display-length :dimension :display-length)
(define-quantity-kind :wave-number :dimension ((:length -1)))
(define-quantity-kind :attenuation :dimension ((:length -1)))
(define-quantity-kind :inverse-length :dimension ((:length -1)))
(define-quantity-kind :speed :dimension ((:length 1) (:duration -1)))

;; Screen/raster lengths stay distinct from world metres (moppe/quantities.hh).
(define-unit :pixel :dimension :raster-length :quantity-kind :raster-length)
(define-unit :display-point :dimension :display-length
  :quantity-kind :display-length)

;; Spatial frames and kinematics.
(define-quantity :world-position :kind :length :character :point
  :components (:world-x :world-y :world-z))
(define-quantity :world-displacement :kind :length
  :components (:world-dx :world-dy :world-dz))
(define-quantity :plan-position :kind :length :character :point
  :components (:plan-px :plan-pz))
(define-quantity :plan-displacement :kind :length
  :components (:plan-x :plan-z))
(define-quantity :plan-extent :kind :length
  :components (:extent-x :extent-z))
(define-quantity :inverse-length :kind :inverse-length)
(define-quantity :inverse-period :kind :inverse-length
  :components (:inv-period-x :inv-period-z))
(define-quantity :velocity :kind :speed
  :components (:vel-x :vel-y :vel-z))

;; Raster / post-processing quantities.
(define-quantity :raster-length :kind :raster-length)
(define-quantity :blur-radius :kind :raster-length)
(define-quantity :extinction :kind :attenuation)

;; Sea wave train quantities (moppe/terrain/sea_waves.hh).
(define-quantity :wave-number :kind :wave-number)
(define-quantity :wave-vector :kind :wave-number
  :components (:wave-kx :wave-kz))
(define-quantity :wave-amplitude :kind :length)
(define-quantity :wavelength :kind :length)
(define-quantity :wave-frequency :kind :frequency)

;; Check that an expression is unitless (dimension 1, unit :one) and reinterpret
;; it as radians without emitting any GPU instructions (matching sea_waves.hh,
;; where deep-water dispersion keeps k in 1/m and w in 1/s).
(define-shader-abstraction radians-from-unitless (expr)
  `(assume-quantity (representation (interpret ,expr :unit :one))
                    :quantity :angle :unit :radian))
