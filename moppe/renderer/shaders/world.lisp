;;; Shader manifest for Moppe's NHAL-backed renderer, written in Luv's
;;; mathematical shader language and lowered by luv-shaderc to MSL, HLSL,
;;; SPIR-V, and WGSL.
;;;
;;; Core shaders (core/*.lisp) are self-contained and depend on nothing in
;;; world/. World shaders (world/*.lisp) layer Moppe's Nordic terrain, snow,
;;; forest, grass, boulders, and water on top of core/.

;; -- Layer A: Core engine shaders ------------------------------------------
(load (merge-pathnames "core/quantities.lisp" *load-truename*))
(load (merge-pathnames "core/shared.lisp" *load-truename*))
(load (merge-pathnames "core/sky.lisp" *load-truename*))
(load (merge-pathnames "core/scene.lisp" *load-truename*))
(load (merge-pathnames "core/hzb.lisp" *load-truename*))
(load (merge-pathnames "core/text.lisp" *load-truename*))
(load (merge-pathnames "core/dial.lisp" *load-truename*))
(load (merge-pathnames "core/post.lisp" *load-truename*))
(load (merge-pathnames "core/material_guides.lisp" *load-truename*))
(load (merge-pathnames "core/indirect.lisp" *load-truename*))

;; -- Layer B: Moppe Nordic world shaders -----------------------------------
(load (merge-pathnames "world/terrain-snow.lisp" *load-truename*))
(load (merge-pathnames "world/ground-detail.lisp" *load-truename*))
(load (merge-pathnames "world/terrain.lisp" *load-truename*))
(load (merge-pathnames "world/gi.lisp" *load-truename*))
(load (merge-pathnames "world/forest.lisp" *load-truename*))
(load (merge-pathnames "world/far_canopy.lisp" *load-truename*))
(load (merge-pathnames "world/stand_bricks.lisp" *load-truename*))
(load (merge-pathnames "world/shrub-beds.lisp" *load-truename*))
(load (merge-pathnames "world/sea-buckthorn.lisp" *load-truename*))
(load (merge-pathnames "world/grass.lisp" *load-truename*))
(load (merge-pathnames "world/shrubs.lisp" *load-truename*))
(load (merge-pathnames "world/boulders.lisp" *load-truename*))
(load (merge-pathnames "world/water.lisp" *load-truename*))
(load (merge-pathnames "world/water-plants.lisp" *load-truename*))

;; The same growing land that the site and the flight lab draw.
(load (merge-pathnames "../../site/shaders/genesis.lisp" *load-truename*))
