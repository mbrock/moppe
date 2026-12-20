;;; Run the world's ray walk on fixed profiles without the camera,
;;; light sampler, hardware triangle path or temporal reconstruction.
(load (merge-pathnames "../../moppe/renderer/shaders/core/ground_rays.lisp"
                       *load-truename*))

(define-shader ground-probe-compute
    (:stage :compute
     :workgroup-size (1 1 1)
     :inputs ((invocation :uvec3 :built-in :global-invocation-id))
     :resources ((cells :storage-buffer :binding 0 :element :vec4)
                 (rays :storage-buffer :binding 1 :element :vec4)
                 (results :storage-buffer :binding 2 :element :vec2
                          :access :read-write)))
  (let* ((i (swizzle invocation :x))
         (at (* i (uint 2)))
         (ray (buffer-element rays at))
         (path (buffer-element rays (+ at (uint 1))))
         (hit (ground-crossing (swizzle ray :xyz) (swizzle path :xyz)
                               (swizzle path :w) (vec2 0.0 0.0) 0.5))
         (inside (ground-interior (swizzle ray :xyz) (swizzle path :xyz)
                                  (vec2 0.0 0.0) 0.5)))
    (set-buffer-element results i (vec2 hit inside))))

(define-shader-program ground-probe
  :compute ground-probe-compute)
