;; SPDX-License-Identifier: CC0-1.0
;; Adapted from mbrock/wisp 90b1b94 web/town/room.wisp and
;; web/processes/{monitor,rehearse}.wisp.
;;; A room owns one deck. Only the driver sees claims. Their public numbers
;;; survive collection and are never reused, even for identical questions.
(defvar *room* (make-deck 2048))
(defvar *room-root* nil)
(defvar *room-now* 0)
(defvar *room-next* 0)
(defvar *room-waits* nil)
(defvar *room-display* nil)
(defvar *room-failure* nil)

;; A debugging host can name and observe tasks from birth, including MAIN.
;; Ordinary rooms keep no references to tasks after they leave the deck.
(defvar *room-spawner* nil)
(defvar *room-main-name* "Room main")
(defun room-spawn! (thunk &optional name)
  (if *room-spawner* (call *room-spawner* thunk name) (spawn! *room* thunk)))

;; The inspector can read the fourth field in a trusted copy. The kernel
;; still receives only fixnums, and remains the sole owner of the wait ID.
(defun %room-decision (topic)
  (fn (request resume raise)
    (let* ((keys (map (fn (p) (vector-get p 0)) (decision-presentations request)))
           (key (perform! (list 1 topic keys request))))
      (call resume (decision-pick request key)))))

(defmacro with-room-decisions (topic &rest body)
  `(call-with-effect-handler :decision (fn () ,@body) (%room-decision ,topic)))

(defun room-choose! (topic choices)
  (with-room-decisions topic
    (%offered topic (map (fn (entry)
                           (option (head entry) (print-to-string (head entry)) (tail entry)))
                         choices) nil nil)))

(defun room-effect! (service arguments)
  (perform! (list 2 service arguments)))

(defun %room-live? (wait)
  (with-vector-elements (tail wait) (task ticket)
    (eq? ticket (engine-ticket task))))

(defun %room-describe (wait)
  (let ((op (operation-request (tail wait))))
    (append (list (head wait) (head op) (second op) (length (third op))) (third op))))

(defun %room-deadline ()
  (let ((due nil))
    (for-each (parked-tasks *room*)
      (fn (task)
        (let ((op (engine-value task)))
          (when (and (pair? op) (eq? (head op) :select))
            (for-each (tail op)
              (fn (event)
                (when (and (eq? (head event) :timer)
                           (or (not due) (< (tail event) due)))
                  (set! due (tail event)))))))))
    (or due 0)))

(defun %room-pump (fuel)
  (cond ((or (finished? *room-root*) *room-failure*)
         (do (cancel-deck! *room*) (if *room-failure* 3 2)))
        ((eq? fuel 0) 1)
        (t (let ((task (step-deck! *room* *room-now*)))
             (if (not task) 0
               (do
                 (when (eq? (engine-state task) :failed) (set! *room-failure* task))
                 (let ((claim (claim-operation! task)))
                   (when claim
                     (inc! *room-next*)
                     (push! (cons *room-next* claim) *room-waits*)))
                 (%room-pump (- fuel 1))))))))

;; One bounded turn. Zero is a clock tick or continuation of a CPU slice.
;; The host supplies only an offered choice or an adapter receipt.
(defun room-turn (now id value)
  (unless (eq? 0 id)
    (let ((wait (assoc id *room-waits*)))
      (unless wait (error 'stale-wait id))
      (let ((op (operation-request (tail wait))))
        (when (and (eq? 1 (head op)) (not (includes? (third op) value)))
          (error 'invalid-decision value)))
      (unless (complete-operation! (tail wait) value) (error 'stale-wait id))))
  (set! *room-now* now)
  (let ((state (%room-pump 64)))
    (set! *room-waits* (filter *room-waits* #'%room-live?))
    (vector-from-list
      (append (list state (%room-deadline) (length (deck-tasks *room*))
                    (length *room-display*))
              *room-display*
              (append-map #'%room-describe (reverse *room-waits*))))))

(defun room-start (main)
  (set! *room-root* (room-spawn! main *room-main-name*))
  (room-turn 0 0 0))

;;; The process number supplies a default topic. An inner decision handler
;;; can choose another topic. Only Town mints wait IDs.
(defvar *processes* nil)

(defun %observed-spawn (thunk name)
  (let* ((pid (+ 1 (length *processes*)))
         (label (or name (string-append "Task " (print-to-string pid))))
         (task (spawn! *room* (fn () (with-room-decisions pid (call thunk))))))
    (push! (list pid label task) *processes*)
    task))

(defun observe-room! () (set! *room-spawner* #'%observed-spawn))

(defun %locals (scope)
  (vector-from-list
    (collecting
      (for-each-binding scope (fn (name value)
        (emit! (vector (symbol-name name) (describe-value value))))))))

(defun %process-view (process)
  (destructuring-bind (pid label task) process
    (let* ((wait (head (find *room-waits* (fn (w) (eq? task (claim-task (tail w)))))))
           (op (when wait (operation-request (tail wait))))
           (request (when (eq? 1 (head op)) (head (drop 3 op)))))
      (vector pid label (symbol-name (engine-state task))
              (when (finished? task) (describe-value (engine-value task)))
              (head wait)
              (when request
                (vector (if (string? (head request)) (head request) (describe-value (head request)))
                        (vector-from-list (decision-presentations request))
                        (when (decision-form request) (describe-value (decision-form request)))
                        (%locals (third request))))
              (when (eq? 2 (head op)) (second op))
              (when (and (not wait) (not (finished? task))) (describe-value (task-view task)))))))

(defun processes () (vector-from-list (map #'%process-view (reverse *processes*))))

;;; Call only on a private copy. A turn can wake a different process, retire
;;; another wait, or request I/O before the next answer in a batch.
(defun rehearse! (answers tick)
  (let ((state 0) (blocked nil) (service nil) (drain nil))
    (let ((turn (fn (now id value)
                  (set! state (vector-get (room-turn now id value) 0))
                  (when (eq? state 3) (set! blocked "A process would fail."))
                  (for-each *room-waits* (fn (w)
                    (let ((op (operation-request (tail w))))
                      (when (eq? 2 (head op))
                        (set! service (second op))
                        (set! blocked "This turn needs an external service."))))))))
      (when tick (call turn (%room-deadline) 0 nil))
      (for-each answers (fn (answer)
        (unless blocked
          (if (find *room-waits* (fn (w) (eq? (head w) (head answer))))
            (call turn *room-now* (head answer) (tail answer))
            (set! blocked "An earlier answer retires a later wait.")))))
      (set! drain (fn (fuel)
        (when (and (not blocked) (eq? state 1) (< 0 fuel))
          (call turn *room-now* 0 nil)
          (call drain (- fuel 1)))))
      (call drain 8)
      (when (and (not blocked) (eq? state 1))
        (set! blocked "This turn exceeds the rehearsal budget."))
      (vector blocked service (processes)))))
