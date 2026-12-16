#include <moppe/renderer/core/frames.hh>

#include <nxtrt/game.hpp>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace moppe::flight {
  namespace {
    using Rule = nxtrt::bthread<Event>;
    using Sync = nxtrt::sync_spec<Event>;

    // One host subscription feeds both the pacer and the recorder.
    // The host samples the native timeline between deck turns. A completed
    // value persists even if a rule has not armed its watch yet. Cancelling
    // an observation has no effect on work already submitted to the GPU.
    class FrameWand final : public nxtrt::wand {
    public:
      explicit FrameWand (std::uint32_t slots) : m_watches (slots + 1) {}

      nxtrt::task<Event> next_input () {
        co_return co_await prepare_watch (0, {});
      }

      nxtrt::task<Event> completion (Frame frame) {
        co_return co_await prepare_watch (frame.slot + 1, frame);
      }

      std::optional<Frame> oldest () const {
        std::optional<Frame> first;
        for (const auto& watch : m_watches)
          if (watch.frame.serial && !watch.cancelled &&
              (!first || first->serial > watch.frame.serial))
            first = watch.frame;
        return first;
      }

      void update (nxtrt::deck& deck,
                   std::uint64_t completed,
                   std::optional<Event> input) {
        if (completed < m_completed)
          throw std::logic_error ("Flight timeline moved backwards");
        m_completed = completed;
        m_input = input;
        wave (deck);
      }

      // Reading queue progress is only supported between leases.
      // Let the submission finish before taking the next sample.
      void recorded (nxtrt::deck& deck, Frame frame) {
        update (deck, m_completed, Event { Kind::recorded, frame });
      }

    private:
      struct Watch {
        Frame frame {};
        std::shared_ptr<nxtrt::urge_state<Event>> state;
        nxtrt::need parked {};
        bool cancelled = false;
      };

      nxtrt::urge<Event> prepare_watch (nxtrt::coin_t key, Frame frame) {
        Watch& watch = m_watches.at (key);
        if (watch.state)
          throw std::logic_error ("Duplicate flight watch");
        watch.frame = frame;
        watch.state = std::make_shared<nxtrt::urge_state<Event>> ();
        return { *this, key, watch.state, key ? "GPU fence" : "window" };
      }

      void suspend (nxtrt::coin_t key, nxtrt::need task) override {
        m_watches.at (key).parked = task;
      }

      void cancel (nxtrt::coin_t key) override {
        m_watches.at (key).cancelled = true;
      }

      void wave (nxtrt::deck& deck) override {
        for (auto& watch : m_watches) {
          if (!watch.parked.handle)
            continue;
          if (watch.cancelled) {
            watch.state->set_exception (
              std::make_exception_ptr (nxtrt::operation_cancelled {}));
          } else if (watch.frame.serial) {
            if (watch.frame.serial > m_completed)
              continue;
            watch.state->set_value ({ Kind::retired, watch.frame });
          } else {
            if (!m_input)
              continue;
            watch.state->set_value (*m_input);
            m_input.reset ();
          }
          std::exchange (watch, {}).parked.resume (deck);
        }
      }

      nxtrt::coin_t prep (nxtrt::deck&,
                          nxtrt::detail::promise_base&,
                          nxtrt::detail::prepared_wish) override {
        throw std::logic_error ("Frame wand only accepts frame watches");
      }

      std::vector<Watch> m_watches;
      std::uint64_t m_completed = 0;
      std::optional<Event> m_input;
    };

    // The host sends a window offer or returns a recording, never both.
    // Keep a single input subscription across the lease. Cancelling and
    // rearming it at every acquire would unwind a C++ exception per frame.
    Rule listen (FrameWand& wand) {
      for (;;) {
        const Event e = co_yield Sync { .exec = wand.next_input () };
        if (e.kind == Kind::quit)
          co_return;
      }
    }

    // One offer grants one attempt. A newer offer can supersede it while
    // the ring is full. A bare resize withdraws permission to acquire.
    Rule pace () {
      bool offered = false;
      for (;;) {
        const Event e = co_yield Sync {
          .wait =
            [] (Event e) {
              return e.kind == Kind::tick || e.kind == Kind::resize ||
                     e.kind == Kind::acquire;
            },
          .halt =
            [offered] (Event e) { return !offered && e.kind == Kind::acquire; }
        };
        offered = e.kind == Kind::tick;
      }
    }

    // Only this rule touches the swapchain. A missing drawable consumes
    // the offer, never a serial. Window changes occur outside the lease.
    Rule surface (Target& target, Counts& counts) {
      Window size;
      for (;;) {
        const Event e = co_yield Sync {
          .wait =
            [] (Event e) {
              return e.kind == Kind::tick || e.kind == Kind::resize ||
                     e.kind == Kind::quit || e.kind == Kind::acquire;
            },
          .halt =
            [&size] (Event e) {
              return (!size.width || !size.height) && e.kind == Kind::acquire;
            }
        };
        if (e.kind == Kind::quit)
          co_return;
        if (e.kind == Kind::tick || e.kind == Kind::resize) {
          if (size.width != e.window.width || size.height != e.window.height) {
            size = e.window;
            if (size.width && size.height)
              target.resize (size.width, size.height);
          }
          continue;
        }
        // This is a check on the rules, never a hidden fence wait.
        const auto queue = target.progress ();
        if (queue.completed < queue.reuse_after ||
            queue.submitted + 1 != e.frame.serial ||
            queue.next_slot != e.frame.slot)
          throw std::logic_error ("Flight admitted an unsafe allocator");
        if (!target.acquire ()) {
          ++counts.misses;
          co_yield Event { Kind::missed, e.frame };
          continue;
        }
        co_yield Event { Kind::acquired, e.frame };
        co_yield Sync { .wait = [] (Event e) {
          return e.kind == Kind::present;
        } };
        target.present ();
        ++counts.submitted;
        co_yield Event { Kind::submitted, e.frame };
      }
    }

    Rule draw (Target& target, std::optional<Frame>& lease) {
      for (;;) {
        const auto queue = target.progress ();
        const Frame frame { queue.submitted + 1, queue.next_slot };
        Sync request;
        request.post.push_back ({ Kind::acquire, frame });
        request.wait = [] (Event e) { return e.kind == Kind::quit; };
        const Event e = co_yield std::move (request);
        if (e.kind == Kind::quit)
          co_return;
        const Event reply = co_yield Sync { .wait = [] (Event e) {
          return e.kind == Kind::acquired || e.kind == Kind::missed;
        } };
        if (reply.kind == Kind::missed)
          continue;
        lease = frame;
        const Event done = co_yield Sync { .wait = [] (Event e) {
          return e.kind == Kind::recorded;
        } };
        if (done.kind != Kind::recorded || done.frame != frame)
          throw std::logic_error ("Lost the acquired frame");
        lease.reset ();
        co_yield Event { Kind::present, frame };
        co_yield Sync { .wait = [] (Event e) {
          return e.kind == Kind::submitted;
        } };
      }
    }

    // One independent rule per allocator. A display acknowledgement, a
    // failed acquisition or another slot's completion cannot unlock it.
    Rule protect (Target& target, FrameWand& wand, std::uint32_t slot) {
      for (;;) {
        const Event use = co_yield Sync { .wait = [slot] (Event e) {
          return e.kind == Kind::submitted && e.frame.slot == slot;
        } };
        co_yield Sync { .halt =
                          [slot] (Event e) {
                            return e.kind == Kind::acquire &&
                                   e.frame.slot == slot;
                          },
                        .exec = wand.completion (use.frame) };
        target.retire (use.frame);
      }
    }

    // A tighter latency policy can be changed even with frames in flight.
    // At full capacity only the slot rules decide when reuse is legal.
    Rule budget (std::uint32_t slots, Counts& counts) {
      std::uint32_t busy = 0, limit = slots;
      for (;;) {
        // A single watermark may release every slot. Keep later results
        // posted until we have acknowledged the whole preceding prefix,
        // even when a ring wrap puts the newest slot first in the roster.
        const auto next = counts.retired + 1;
        const Event e = co_yield Sync { .wait =
                                          [] (Event e) {
                                            return e.kind == Kind::tick ||
                                                   e.kind == Kind::submitted ||
                                                   e.kind == Kind::retired;
                                          },
                                        .halt =
                                          [=] (Event e) {
                                            if (e.kind == Kind::retired)
                                              return e.frame.serial != next;
                                            return e.kind == Kind::acquire &&
                                                   limit < slots &&
                                                   busy >= limit;
                                          } };
        if (e.kind == Kind::tick)
          limit = e.window.limit;
        else if (e.kind == Kind::submitted)
          counts.peak = std::max (counts.peak, ++busy);
        else {
          ++counts.retired;
          --busy;
        }
      }
    }

    // A passive b-thread can see the exact decisions without changing
    // eligibility, scheduling or the lifetime of the game.
    Rule observe (Observer sink) {
      for (;;) {
        const auto e =
          co_yield Sync { .wait = [] (const Event&) { return true; } };
        sink (e);
      }
    }

    nxtrt::task<void> play (Target& target,
                            FrameWand& wand,
                            Counts& counts,
                            std::optional<Frame>& lease,
                            std::uint32_t slots,
                            Observer observer) {
      nxtrt::game<Event> game;
      // Retire old work before applying new input, then admit a frame.
      for (std::uint32_t i = 0; i < slots; ++i)
        game.add (protect (target, wand, i), 2);
      game.add (listen (wand), 1);
      game.add (pace ());
      game.add (surface (target, counts));
      game.add (budget (slots, counts));
      game.add (draw (target, lease));
      if (observer)
        game.add (observe (std::move (observer)));
      return game.run ();
    }
  }

  struct Frames::Run {
    Target& target;
    std::uint32_t slots;
    Counts counts;
    std::optional<Frame> lease;
    FrameWand wand;
    nxtrt::deck deck;
    nxtrt::root_task<void> root;
    std::optional<Window> pending;
    bool closed = false;

    Run (Target& t, std::uint32_t n, Observer observer)
        : target (t), slots (n), wand (slots), deck (&wand),
          root (deck, [this, sink = std::move (observer)] () mutable {
            return play (target, wand, counts, lease, slots, std::move (sink));
          }) {
      if (!slots || target.progress ().submitted)
        throw std::logic_error ("Flight needs a fresh frame ring");
      root.start ();
      deck.run_until_idle ();
      check_running ();
    }

    nhal::FrameProgress between_frames () const {
      if (closed || lease)
        throw std::logic_error ("Frame ring closed or already recording");
      const auto queue = target.progress ();
      if (queue.submitted != counts.submitted ||
          queue.completed > queue.submitted || queue.next_slot >= slots)
        throw std::logic_error ("Flight lost ownership of the queue");
      return queue;
    }

    void check_running () {
      if (root.inner ().done ()) {
        root.inner ().result ();
        throw std::logic_error ("Flight rules stopped before quit");
      }
    }

    ~Run () {
      if (!root.inner ().done ()) {
        root.inner ().request_stop ();
        deck.run_until_idle ();
      }
    }
  };

  Frames::Frames (Target& target, std::uint32_t slots, Observer observer)
      : m_run (std::make_unique<Run> (target, slots, std::move (observer))) {}

  Frames::~Frames () = default;

  void Frames::resize (std::uint32_t width, std::uint32_t height) {
    Run& r = *m_run;
    const auto queue = r.between_frames ();
    r.pending.reset ();
    r.wand.update (r.deck,
                   queue.completed,
                   Event { Kind::resize, {}, { width, height, r.slots } });
    r.deck.run_until_idle ();
    r.check_running ();
  }

  std::optional<Frame> Frames::acquire (Window window) {
    Run& r = *m_run;
    if (!window.limit || window.limit > r.slots)
      throw std::invalid_argument ("Invalid flight frame offer");
    const auto queue = r.between_frames ();
    const auto misses = r.counts.misses;
    // Keep an identical offer live across polls. Its request and exec
    // remain parked until new input or an actual completion wakes them.
    std::optional<Event> input;
    if (r.pending != window)
      input = Event { Kind::tick, {}, window };
    r.wand.update (r.deck, queue.completed, input);
    r.deck.run_until_idle ();
    r.check_running ();
    if (r.lease || misses != r.counts.misses) {
      r.pending.reset ();
      return r.lease;
    }
    r.pending = window;
    if (window.width && window.height)
      ++r.counts.deferred;
    return {};
  }

  void Frames::present (Frame frame) {
    Run& r = *m_run;
    if (r.lease != frame)
      throw std::logic_error ("Unmatched frame submission");
    r.wand.recorded (r.deck, frame);
    r.deck.run_until_idle ();
    r.check_running ();
    if (r.lease || r.counts.submitted != frame.serial)
      throw std::logic_error ("Frame was not submitted");
  }

  std::optional<Frame> Frames::waiting_for () const {
    const Run& r = *m_run;
    if (r.closed || !r.pending || !r.pending->width || !r.pending->height)
      return std::nullopt;
    return r.wand.oldest ();
  }

  void Frames::finish () {
    Run& r = *m_run;
    if (r.lease)
      throw std::logic_error ("Cannot close a recording frame");
    if (std::exchange (r.closed, true))
      return;
    r.wand.update (
      r.deck, r.target.progress ().completed, Event { Kind::quit });
    r.deck.run_until_idle ();
    r.target.wait_idle ();
    const auto queue = r.target.progress ();
    r.wand.update (r.deck, queue.completed, std::nullopt);
    r.deck.run_until_idle ();
    if (!r.root.inner ().done ())
      throw std::logic_error ("GPU did not drain on quit");
    r.root.inner ().result ();
    if (queue.completed != r.counts.submitted ||
        r.counts.retired != r.counts.submitted)
      throw std::logic_error ("Missing flight completion");
  }

  Counts Frames::counts () const {
    return m_run->counts;
  }
}
