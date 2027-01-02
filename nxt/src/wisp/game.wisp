;; SPDX-License-Identifier: CC0-1.0
;; Adapted from mbrock/wisp 90b1b94 core/lisp/game.wisp.
;;; Behavioral rules run to a common decision point. A CPU slice is
;;; invisible to the game. Only sync! declares offers and vetoes.

;; The immutable-by-convention view is separate from the answer slot.
(deflayout prompt-panel question response)

(defun make-panel () (make-prompt-panel nil nil))
(defun current-question (panel) (prompt-panel-question panel))
(defun question-view (question) (head question))

(defun reply! (panel question value)
  (when (and question (eq? question (current-question panel))
             (not (prompt-panel-response panel)))
    (setf (prompt-panel-response panel) (list value))
    t))

;; At a decision point: immediate posts, interests, vetoes, optional
;; producer, priority, and optionally the panel holding a human offer.
(deflayout sync-point posts waits vetoes producer priority panel question tag)

(defun sync! (posts waits vetoes &optional producer priority)
  (engine-await (make-sync-point posts waits vetoes (when producer (make-engine producer))
                            (or priority 0) nil nil :point)))

(defun present! (panel view &optional waits)
  (assert (and (vector? panel) (eq? 2 (vector-length panel))))
  (engine-await (make-sync-point nil waits nil nil 0 panel (list view) :point)))

(defun %point? (point)
  (and (vector? point) (eq? 8 (vector-length point))
       (eq? :point (sync-point-tag point))))

(deflayout game-data quantum rules state value)

(defun make-game (quantum rules)
  (assert (and (integer? quantum) (< 0 quantum)))
  (make-game-data quantum (map #'make-engine rules) :running nil))

(defun game-rules (game) (game-data-rules game))
(defun game-state (game) (game-data-state game))
(defun game-value (game) (game-data-value game))

(defun %game-state! (game state value)
  (setf (game-data-value game) value)
  (setf (game-data-state game) state))

(defun %withdraw! (rule)
  (when (eq? :blocked (engine-state rule))
    (let ((point (engine-value rule)))
      (when (%point? point)
        (let ((producer (sync-point-producer point)) (panel (sync-point-panel point)))
          (when producer (cancel-engine! producer))
          (when (and panel (eq? (current-question panel) (sync-point-question point)))
            (setf (prompt-panel-question panel) nil)
            (setf (prompt-panel-response panel) nil)))))))

(defun cancel-game! (game)
  (when (includes? '(:running :blocked :chosen) (game-state game))
    (for-each (game-rules game)
      (fn (rule) (%withdraw! rule) (cancel-engine! rule)))
    (%game-state! game :cancelled nil)))

(defun %offers (point)
  (let ((posts (sync-point-posts point))
        (producer (sync-point-producer point))
        (panel (sync-point-panel point)))
    (cond (panel (prompt-panel-response panel))
          ((and producer (eq? :done (engine-state producer)))
           (append posts (list (engine-value producer))))
          (t posts))))

(defun rule-producer (rule)
  (when (and (eq? :blocked (engine-state rule)) (%point? (engine-value rule)))
    (sync-point-producer (engine-value rule))))

(defun game-view (game)
  (map (fn (rule)
         (let ((point (engine-value rule)))
           (if (and (eq? :blocked (engine-state rule)) (%point? point))
               (let ((producer (sync-point-producer point)))
                 (append (list :offers (%offers point) :waits (sync-point-waits point)
                               :vetoes (sync-point-vetoes point) :priority (sync-point-priority point))
                         (when producer (list :producer (task-view producer)))
                         (when (sync-point-panel point)
                           (list :question (question-view (sync-point-question point))))))
             (task-view rule))))
       (game-rules game)))

(defun %choose (rules)
  (let ((winner nil) (best nil))
    (for-each rules
      (fn (rule)
        (let* ((point (engine-value rule)) (priority (sync-point-priority point)))
          (when (or (not winner) (< best priority))
            (let ((hit (find (%offers point)
                         (fn (event)
                           (not (some? (fn (r) (includes? (sync-point-vetoes (engine-value r)) event))
                                       rules))))))
              (when hit (set! winner hit) (set! best priority)))))))
    winner))

(defun %broadcast! (game rules event)
  ;; Freeze the audience and retire every interrupted producer before
  ;; making any participant runnable. Unrelated offers remain live.
  (let ((audience (filter rules
                    (fn (rule)
                      (let ((point (engine-value rule)))
                        (or (includes? (%offers point) event)
                            (includes? (sync-point-waits point) event)))))))
    (for-each audience #'%withdraw!)
    (for-each audience (fn (r) (answer! r (engine-ticket r) event)))
    (%game-state! game :chosen event)))

(defun %check-rule (task)
  (when (eq? :failed (engine-state task)) (error :rule-failed (engine-value task))))

(defun %decide! (game rules now)
  (let ((running nil) (pending nil))
    (for-each rules
      (fn (rule)
        (let ((point (engine-value rule)))
          (let ((work (sync-point-producer point))
                (panel (sync-point-panel point))
                (question (sync-point-question point)))
            (when panel
              (cond ((not (current-question panel)) (setf (prompt-panel-question panel) question))
                    ((not (eq? (current-question panel) question)) (error :panel-busy)))
              (unless (prompt-panel-response panel) (set! pending t)))
            (when work
              (%poll-task! work now)
              (advance! work (game-data-quantum game))
              (%check-rule work)
              (unless (finished? work) (set! pending t)))))))
    ;; Poll newly parked operations before reporting that the driver
    ;; needs outside input. A successful send leaves its sender runnable.
    (for-each rules
      (fn (rule)
        (let ((work (sync-point-producer (engine-value rule))))
          (when work
            (%poll-task! work now)
            (when (eq? :paused (engine-state work)) (set! running t))))))
    (let ((choice (%choose rules)))
      (cond (choice (%broadcast! game rules (head choice)))
            (running (%game-state! game :running nil))
            (pending (%game-state! game :blocked nil))
            (t (do (for-each rules #'%withdraw!) (%game-state! game :stalled nil)))))))

(defun step-game! (game now)
  (if (includes? '(:done :failed :cancelled :stalled) (game-state game)) (game-state game)
    (try
      (let ((rules (game-rules game)))
        (for-each rules
          (fn (rule)
            (advance! rule (game-data-quantum game))
            (%check-rule rule)
            (when (and (eq? :blocked (engine-state rule)) (not (%point? (engine-value rule))))
              (error :expected-sync))))
        (let ((live (filter rules (fn (r) (not (finished? r))))))
          (cond ((nil? live) (%game-state! game :done nil))
                ((some? (fn (r) (eq? :paused (engine-state r))) live)
                 (%game-state! game :running nil))
                (t (%decide! game live now)))))
      (catch (e k)
        (cancel-game! game)
        (%game-state! game :failed e)))))
