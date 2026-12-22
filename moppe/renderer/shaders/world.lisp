;;; Compiling this file directly builds the whole renderer. The build runs
;;; one batch at a time, loading prerequisite definitions without registering
;;; their programs a second time. Only files actually loaded are dependencies.
(defvar *shader-batch* nil)
(defvar *shader-inputs* nil)

(flet ((modules (owner users &rest files)
         (let ((own (or (null *shader-batch*) (equal owner *shader-batch*)))
               (*shader-programs* nil))
           (when (or own (eq users :all) (member *shader-batch* users :test #'equal))
             (dolist (file files)
               (let ((path (merge-pathnames file *load-truename*)))
                 (push (truename path) *shader-inputs*)
                 (load path))))
           (when own *shader-programs*))))
  (setf *shader-programs*
        (append
         (modules "core" :all "core/quantities.lisp" "core/shared.lisp"
                  "core/sky.lisp" "core/scene.lisp" "core/hzb.lisp")
         (modules "core" nil "core/enclosed.lisp")
         (modules "hud" nil "core/text.lisp" "core/dial.lisp")
         (modules "post" '("terrain" "forest" "ground" "water") "core/post.lisp")
         (modules "post" nil "core/material_guides.lisp" "core/ground_rays.lisp"
                  "core/indirect.lisp"
                  "../../site/shaders/genesis.lisp")
         (modules "terrain" '("forest" "ground" "water")
                  "world/terrain-snow.lisp" "world/ground-detail.lisp"
                  "world/stone.lisp" "world/shingle.lisp"
                  "world/flagstone.lisp" "world/contact.lisp"
                  "world/tread.lisp" "world/pavement.lisp"
                  "world/roadbed.lisp"
                  "world/terrain.lisp" "world/gi.lisp")
         (modules "terrain" nil "world/tread-tiles.lisp")
         (modules "forest" '("ground") "world/forest.lisp")
         (modules "forest" nil "world/far_canopy.lisp" "world/stand_bricks.lisp")
         (modules "ground" nil "world/shrub-beds.lisp" "world/sea-buckthorn.lisp"
                  "world/grass.lisp" "world/shrubs.lisp"
                  "world/bank-fibres.lisp" "world/boulders.lisp")
         (modules "water" nil "world/water.lisp")
         (modules "ground" nil "world/water-plants.lisp"))))
