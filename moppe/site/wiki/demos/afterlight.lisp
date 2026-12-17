(define-shader afterlight-fragment
    (:stage :fragment
     :inputs ((uv :vec2 :location 0))
     :outputs ((color :vec4 :location 0))
     :resources ((settings :uniform-block :binding 0 :members ((knobs :vec4)))))
  (let* ((scene (wiki-lake uv (swizzle knobs :x) (swizzle knobs :y)
                          (swizzle knobs :z))))
    (set-output color (vec4 (aces scene) 1.0))))

(define-shader-program afterlight :vertex present-vertex :fragment afterlight-fragment)
