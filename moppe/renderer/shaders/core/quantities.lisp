;;; Shared semantic quantities for Moppe's NHAL renderer shaders.
;;;
;;; Mirrors Moppe's C++ mp-units vocabulary (moppe/quantities.hh and
;;; moppe/terrain/domain.hh) so uniform boundaries and internal shader math
;;; are checked for dimensions, exact units, and affine character at compile
;;; time with zero GPU runtime overhead.

(define-quantity-kind :wave-number :dimension ((:length -1)))

;; Sea wave train quantities (moppe/terrain/sea_waves.hh).
(define-quantity :wave-number :kind :wave-number)
(define-quantity :wave-vector :kind :wave-number
  :components (:wave-kx :wave-kz))
(define-quantity :wave-amplitude :kind :length)
(define-quantity :wavelength :kind :length)
(define-quantity :wave-frequency :kind :frequency)
(define-quantity :plan-displacement :kind :length
  :components (:plan-x :plan-z))

;; Check that an expression is unitless (dimension 1, unit :one) and reinterpret
;; it as radians without emitting any GPU instructions (matching sea_waves.hh,
;; where deep-water dispersion keeps k in 1/m and w in 1/s).
(define-shader-abstraction radians-from-unitless (expr)
  `(assume-quantity (representation (interpret ,expr :unit :one))
                    :quantity :angle :unit :radian))
