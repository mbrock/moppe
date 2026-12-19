;;; A luv-shaderc input, evaluated in LUV.SHADER-USER. Leave the selected
;;; programs in the compiler's registry for normal linkage and lowering.
(defparameter *shader-batch* (uiop:getenv "MOPPE_BATCH"))
(defparameter *shader-inputs* nil)
(defparameter *output-dir* (uiop:ensure-directory-pathname (uiop:getenv "MOPPE_OUT")))
(defparameter *orogeny-p* (equal *shader-batch* "orogeny"))
(load (uiop:getenv "MOPPE_SOURCE"))

(defun emit (name text)
  ;; Preserve mtimes for Ninja restat, including on the frequently included
  ;; program list when only the body of a shader changed.
  (let ((path (merge-pathnames name *output-dir*)))
    (unless (and (probe-file path) (equal text (uiop:read-file-string path)))
      (with-open-file (out path :direction :output :if-exists :supersede)
        (write-string text out)))))

(defun layout (name rows &optional (prefix ""))
  (emit (format nil "~A.hh" name)
        (with-output-to-string (s)
          (format s "#pragma once~%namespace moppe::nhal::~A {~%" name)
          (loop for (field . values) in rows
                for id = (luv.shaderc:snake-identifier field)
                do (assert (uiop:string-prefix-p prefix id))
                   (format s "  inline constexpr unsigned ~A" (subseq id (length prefix)))
                   (if (rest values)
                       (format s "[] = {~{~D~^, ~}};~%" values)
                       (format s " = ~D;~%" (first values))))
          (format s "}~%"))))

(when (equal *shader-batch* "core") (layout "streamed_vertex" *streamed-vertex*))
(when (equal *shader-batch* "forest") (layout "tree_steps" *tree-steps* "tree_"))

(let ((programs (make-string-output-stream)) (guides (make-string-output-stream))
      (manifest (make-string-output-stream)))
  (dolist (program *shader-programs*)
    (let* ((name (luv.shaderc:snake-identifier (shader-object-name program)))
           (stages (shader-program-stages program))
           (kind (cond ((getf stages :compute) "COMPUTE")
                       ((getf stages :fragment) "DRAWN") (t "CASTER"))))
      (format programs "MOPPE_~A_~A(~A)~%" (if *orogeny-p* "OROGENY" "WORLD") kind name)
      (format manifest "program(~A~{ ~(~A~)~})~%" name
              (loop for (stage) on stages by #'cddr collect stage))
      (dolist (suffix '("_guided" "_overlay"))
        (when (uiop:string-suffix-p name suffix)
          (format guides "MOPPE_GUIDED(~A, ~A, ~A)~%"
                  (subseq name 0 (- (length name) (length suffix))) name
                  (if (equal suffix "_guided") "true" "false"))))))
  (flet ((write-part (suffix stream)
           (emit (concatenate 'string *shader-batch* suffix)
                 (get-output-stream-string stream))))
    (write-part "_programs.def" programs)
    (write-part ".cmake" manifest)
    (unless *orogeny-p* (write-part "_guides.def" guides))))

(defun dep-path (path)
  (with-output-to-string (s)
    (loop for c across (namestring path)
          do (when (find c " #") (write-char #\\ s))
             (when (char= c #\$) (write-char #\$ s))
             (write-char c s))))

(emit (format nil "~A.d" *shader-batch*)
      (format nil "~A:~{ ~A~}~%" (dep-path (uiop:getenv "MOPPE_STAMP"))
              (mapcar #'dep-path *shader-inputs*)))
