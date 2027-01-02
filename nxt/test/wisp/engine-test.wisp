;; SPDX-License-Identifier: CC0-1.0
;; Adapted from mbrock/wisp 90b1b94 core/lisp/engine-test.wisp.
(defun %rotate (n x y)
  (if (< n 1) (list x y) (%rotate (- n 1) y (+ x 2))))

(deftest "a register loop stops at the same transition as single stepping"
  (let ((fast (run '(%rotate 101 3 8))) (slow (run '(%rotate 101 3 8))))
    (assert (eq? :paused (advance-run! fast 1037)))
    (dotimes (i 1037) (step! slow))
    (assert (eq? 'val (head (run-exp fast))))
    (assert (eq? (tail (run-exp fast)) (tail (run-exp slow))))
    (gc)
    (assert (eq? :done (advance-run! fast 4096)))
    (assert (equal? '(108 105) (run-val fast)))))

(defun %double (x) (if (< x 900000000) (%double (* x 2)) x))

(deftest "arithmetic faults resume at the failing operation"
  (assert (eq? 900000001
            (try (%double 1) (catch (e k) (call k 900000001)))))
  (assert (eq? 31 (function-call-count #'%double))))

(deftest "run budgets"
  (let ((r (run '(+ 20 22))))
    (assert (eq? (advance-run! r 0) :paused))
    (assert (eq? (advance-run! r 1) :paused))
    (gc)
    (assert (eq? (advance-run! r 200) :done))
    (assert (eq? (advance-run! r 0) :done))
    (assert (eq? (run-val r) 42))))

(deftest "recursive dispatch"
  (let ((r nil))
    (set! r (run '(advance-run! r 1)))
    (gc)
    (assert (eq? :failed (advance-run! r 512)))
    (assert (eq? :failed (advance-run! r 0)))
    (assert (string-search (print-to-string r) "#<CYCLE>"))
    (assert (try (do (advance-run! r (- 0 1)) nil) (catch (e k) t)))))

;; A child cannot borrow more fuel than its parent has. Termination
;; would be immediate if the outer engine could mint a fresh budget.
(defun %count-up (n) (if (< n 5000) (%count-up (+ 1 n)) n))
(deftest "nested budgets"
  (let* ((child (make-engine (fn () (%count-up 0))))
         (parent (make-engine (fn () (advance! child 1000000)))))
    (gc)
    (assert (eq? :paused (advance! parent 512)))
    (assert (< 0 (function-call-count #'%count-up)))
    (assert (eq? :paused (engine-state child)))
    (assert (eq? :done (advance! parent 512)))
    (assert (eq? :paused (engine-value parent)))))

(deftest "GC yields"
  (let ((job (make-engine (fn () (gc) 42))))
    (assert (eq? :paused (advance! job 2048)))
    (assert (eq? :done (advance! job 2048)))
    (assert (eq? 42 (engine-value job)))))

(deftest "ticket identity"
  (let ((job (make-engine (fn () (+ 1 (engine-await :first) (engine-await :second))))))
    (assert (eq? (advance! job 1) :paused))
    (assert (eq? (advance! job 2048) :blocked))
    (let ((first (engine-ticket job)))
      (assert (eq? :first (engine-value job)))
      (gc)
      (assert (answer! job first 20))
      (assert (eq? :paused (engine-state job)))
      (assert (eq? (advance! job 2048) :blocked))
      (assert (eq? :second (engine-value job)))
      (assert (not (answer! job first 100)))
      (assert (answer! job (engine-ticket job) 21))
      (assert (eq? (advance! job 2048) :done))
      (assert (eq? (engine-value job) 42)))))

(deftest "failed answer"
  (let ((job (make-engine (fn () (try (engine-await :read)
                                     (catch (e k) (type-of e)))))))
    (assert (eq? (advance! job 2048) :blocked))
    (assert (answer! job (engine-ticket job) :denied t))
    (assert (eq? (advance! job 2048) :done))
    (assert (eq? (engine-value job) :denied))))

(deftest "engine failure"
  (let ((job (make-engine (fn () (error :bad 3)))))
    (assert (eq? (advance! job 2048) :failed))
    (assert (equal? (%condition-list (engine-value job)) '(:bad 3)))))

(deftest "bounded inbox"
  (let* ((deck (make-deck 128)) (box (make-inbox 1))
         (reader (spawn! deck (fn () (receive! box)))))
    (assert (eq? :blocked (pump! deck 0 100)))
    (offer! box nil)
    (assert (eq? :full (offer! box 1)))
    (cancel-engine! reader)
    (assert (eq? :done (pump! deck 0 100)))
    (assert (equal? '(nil) (take! box)))
    (close-inbox! box)
    (assert (eq? :closed (offer! box 1)))))

(deftest "select order"
  (let* ((deck (make-deck 32)) (box (make-inbox 1)) (timer (timer-event 9))
         (task (spawn! deck (fn () (head (select-event! (list timer (inbox-event box))))))))
    (assert (eq? :blocked (pump! deck 8 100)))
    (assert (equal? '(:blocked (:timer 9) (:inbox 0 1 :open)) (task-view task)))
    (offer! box 7)
    (assert (eq? :done (pump! deck 9 100)))
    (assert (eq? timer (engine-value task)))
    (assert (equal? '(7) (take! box)))))

;; Reading and writing the counter span several turns and an explicit wait.
(deftest "actor serialization"
  (let* ((deck (make-deck 32)) (count 0)
         (counter (spawn-actor! deck 2
                    (fn (delta)
                      (let ((old count))
                        (sleep-until! 10)
                        (set! count (+ old delta))
                        count))))
         (a (spawn! deck (fn () (ask! counter 1))))
         (b (spawn! deck (fn () (ask! counter 2))))
         (ping (spawn! deck (fn () :pong))))
    (assert (eq? :blocked (pump! deck 0 500)))
    (assert (eq? :pong (engine-value ping)))
    (assert (eq? 0 count))
    (gc)
    (assert (eq? :blocked (pump! deck 10 500)))
    (assert (eq? 1 (engine-value a)))
    (assert (eq? 3 (engine-value b)))
    (close-actor! counter)
    (assert (eq? :done (pump! deck 10 100)))
    (assert (eq? 3 count))))

(defun %spin () (%spin))
(deftest "fairness"
  (let* ((deck (make-deck 16)) (busy (spawn! deck #'%spin))
         (ping (spawn! deck (fn () :pong))))
    (assert (eq? :limit (pump! deck 0 40)))
    (assert (eq? :pong (engine-value ping)))
    (assert (eq? 1 (length (deck-tasks deck))))
    (cancel-deck! deck)
    (assert (eq? :cancelled (engine-state busy)))))

;; A late answer goes only to the first, abandoned reply address.
(deftest "abandoned replies"
  (let* ((deck (make-deck 64))
         (a (spawn-actor! deck 2 (fn (x) (sleep-until! 10) x)))
         (client (spawn! deck (fn ()
                   (list (try (ask! a 11 5) (catch (e k) (type-of e))) (ask! a 12))))))
    (assert (eq? :blocked (pump! deck 0 200)))
    (assert (eq? :blocked (pump! deck 5 200)))
    (close-actor! a)
    (assert (eq? :done (pump! deck 10 200)))
    (assert (equal? '(:timeout 12) (engine-value client)))))

(deftest "actor errors"
  (let* ((deck (make-deck 64))
         (a (spawn-actor! deck 1 (fn (x) (if x x (error :bad x)))))
         (client (spawn! deck (fn ()
                   (list (try (ask! a nil) (catch (e k) (%condition-list e))) (ask! a 42))))))
    (assert (eq? :blocked (pump! deck 0 200)))
    (assert (equal? '((:bad nil) 42) (engine-value client)))
    (cancel-deck! deck)))

(defun %finish-group (group n)
    (assert (< 0 n))
    (when (eq? :running (step-group! group 0)) (%finish-group group (- n 1))))

(deftest "fail fast"
  (let ((g (make-group 32 :fail-fast (list #'%spin (fn () (error :oops))))))
    (%finish-group g 100)
    (assert (equal? '(:cancelled :failed) (map #'engine-state (group-tasks g))))))
(deftest "first success"
  (let ((g (make-group 32 :first-success (list (fn () (sleep-until! 100)) (fn () nil)))))
    (%finish-group g 100)
    (assert (equal? '(:cancelled :done) (map #'engine-state (group-tasks g))))))

(deftest "admission credit"
  (let ((pool (make-pool 2048 1)))
    (assert (submit! pool (fn () 12)))
    (assert (not (submit! pool #'%spin)))
    (gc)
    (assert (eq? :done (step-pool! pool 0)))
    (assert (not (submit! pool #'%spin)))
    (assert (eq? 12 (engine-value (take-result! pool))))
    (assert (submit! pool #'%spin))
    (close-pool! pool)
    (assert (not (take-result! pool)))
    (assert (not (submit! pool #'%spin)))))

(defun %settle (g now n)
    (assert (< 0 n))
    (let ((state (step-game! g now)))
      (if (eq? state :running) (%settle g now (- n 1)) state)))

;; Only eligible offers compete. The winner reaches posters and waiters.
(deftest "veto and priority"
  (let ((g (make-game 8 (list (fn () (sync! '(:low) '(:high) nil))
                              (fn () (sync! '(:never :high) nil nil nil 2))
                              (fn () (sync! nil '(:high) '(:never)))))))
    (assert (eq? :chosen (%settle g 0 200)))
    (assert (eq? :high (game-value g)))
    (assert (eq? :done (%settle g 0 200)))
    (assert (equal? '(:high :high :high) (map #'engine-value (game-rules g))))))

;; NXT's single-place inbox: 11 is held outside the queue until released.
(deftest "backpressure"
  (let* ((box (make-inbox 1)) (pull (fn () (head (receive! box))))
         (g (make-game 128
              (list (fn () (list (sync! nil nil nil pull) (sync! nil nil nil pull)))
                    (fn () (sync! nil nil '(11) (fn () (sleep-until! 5) :release)))))))
    (offer! box 11)
    (assert (eq? :blocked (%settle g 0 100)))
    (assert (eq? :sent (offer! box 12)))
    (assert (eq? :full (offer! box 13)))
    (gc)
    (for-each '(:release 11 12)
      (fn (event)
        (assert (eq? :chosen (%settle g 5 100)))
        (assert (eq? event (game-value g)))))
    (assert (eq? :done (%settle g 5 100)))
    (assert (equal? '(11 12) (engine-value (head (game-rules g)))))))

(deftest "stale questions"
  (let* ((panel (make-panel))
         (g (make-game 8 (list (fn () (present! panel :same) (present! panel :same))))))
    (assert (eq? :blocked (%settle g 0 200)))
    (let ((old (current-question panel)))
      (assert (eq? :same (question-view old)))
      (assert (reply! panel old nil))
      (assert (not (reply! panel old 10)))
      (assert (eq? :chosen (step-game! g 0)))
      (assert (not (current-question panel)))
      (assert (eq? :blocked (%settle g 0 200)))
      (assert (not (reply! panel old 20)))
      (cancel-game! g)
      (assert (not (current-question panel))))))

(deftest "invalid sync"
  (let ((g (make-game 64 (list (fn () (receive! (make-inbox 1)))))))
    (assert (eq? :failed (%settle g 0 100)))
    (assert (eq? :expected-sync (type-of (game-value g))))))

;; The decision withdraws an operation before either rule resumes.
(deftest "withdrawal"
  (let* ((panel (make-panel))
         (g (make-game 32
              (list (fn () (sync! nil '(:skip) nil (fn () (perform! :read))))
                    (fn () (present! panel :skip-or-wait))))))
    (assert (eq? :blocked (%settle g 0 100)))
    (let* ((producer (rule-producer (head (game-rules g))))
           (claim (claim-operation! producer)))
      (assert (eq? :read (operation-request claim)))
      (assert (not (claim-operation! producer)))
      (assert (equal? '(:blocked :claimed :read) (task-view producer)))
      (reply! panel (current-question panel) :skip)
      (assert (eq? :chosen (step-game! g 0)))
      (assert (eq? :cancelled (engine-state producer)))
      (assert (not (complete-operation! claim 42)))
      (assert (eq? :done (%settle g 0 100)))
      (assert (equal? '(:skip :skip) (map #'engine-value (game-rules g)))))))

;; The policy itself can park the engine. Its answer resumes the original
;; computation, and the next decision still sees the same closure.
(deftest "suspended policy"
  (let ((job (make-engine
               (fn ()
                 (let ((cached nil))
                   (with-decision-handler
                     (fn (q options)
                       (unless cached (set! cached (engine-await q)))
                       cached)
                     (list (choose :ink :red :blue) (choose :again :blue :red))))))))
    (assert (eq? :blocked (advance! job 10000)))
    (assert (eq? :ink (engine-value job)))
    (gc)
    (assert (answer! job (engine-ticket job) :blue))
    (assert (eq? :done (advance! job 10000)))
    (assert (equal? '(:blue :blue) (engine-value job)))))

;; Neither equality nor position identifies a presentation. NIL is data;
;; a policy declining to choose is different from choosing the zero key.
(deftest "lexical restarts"
  (let ((a (list 41)) (b (list 41)) (calls 0))
    (with-decision-handler (fn (q keys) (set! calls (+ calls 1)) 17)
      (with-decision-handler (fn (q keys) (when (eq? q :none) 0))
        (assert (eq? b (offer :pick (option 42 "same" a) (option 17 "same" b))))
        (assert (eq? b (offer :again (option 17 "again" b) (option 42 "other" a))))
        (assert (not (offer :none (option 0 "Nothing" nil))))
        (assert (eq? 42 (restart-choice :lost
                          (5 "Repeat" (error :unexpected))
                          (17 "Recover" (+ 1 (head b))))))))
    (assert (eq? calls 3))
    (assert (eq? a (with-decision-handler (fn (q xs) (list 41)) (choose :pick a))))
    (assert (eq? b (with-decision-handler (fn (q xs) b) (choose :pick a b))))))
(deftest "duplicate option"
  (assert (equal? '(duplicate-option 5)
            (try (offer :bad (option 5 "A" t) (option 5 "B" nil)) (catch (e k) (%condition-list e))))))
(deftest "invalid decision"
  (assert (equal? '(invalid-decision 8)
            (with-decision-handler (fn (q xs) 8)
              (try (offer :bad (option 7 "A" t)) (catch (e k) (%condition-list e)))))))
