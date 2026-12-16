#include <moppe/renderer/core/frames.hh>

#include <moppe/runtime/process.hh>
#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>

#include <algorithm>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace moppe::nhal::timeline {
  namespace {
    using Rule = nxtrt::bthread<Event>;
    using Sync = nxtrt::sync_spec<Event>;

    // The device owns the physical timeline. The host samples it once
    // between leases and delivers every crossed serial on the same turn.
    // Once delivered, the sync point owns the result until it is elected.
    class Timeline {
    public:
      explicit Timeline (std::uint32_t slots) : m_watches (slots) {}

      nxtrt::inbox<Event> input;

      void send (Event event) {
        if (!input.try_send (event))
          throw std::logic_error ("Unconsumed frame input");
      }

      nxtrt::task<Event> completion (Frame frame) {
        auto& watch = m_watches.at (frame.slot);
        if (watch.frame.serial || watch.ready.pending ())
          throw std::logic_error ("Duplicate frame watch");
        watch.frame = frame;
        release (watch);
        return watch.ready.receive ();
      }

      std::optional<Frame> oldest () const {
        std::optional<Frame> first;
        for (const auto& watch : m_watches)
          if (watch.frame.serial &&
              (!first || first->serial > watch.frame.serial))
            first = watch.frame;
        return first;
      }

      void update (std::uint64_t completed, std::optional<Event> event) {
        if (completed < m_completed)
          throw std::logic_error ("Frame timeline moved backwards");
        m_completed = completed;
        if (event)
          send (*event);
        for (auto& watch : m_watches)
          release (watch);
      }

    private:
      struct Watch {
        Frame frame {};
        nxtrt::inbox<Event> ready;
      };

      void release (Watch& watch) {
        if (!watch.frame.serial || watch.frame.serial > m_completed)
          return;
        if (!watch.ready.try_send (Event { Kind::retired, watch.frame }))
          throw std::logic_error ("Unconsumed GPU completion");
        watch.frame = {};
      }

      std::vector<Watch> m_watches;
      std::uint64_t m_completed = 0;
    };

    // The host sends a window offer or returns a recording, never both.
    // Keep a single input subscription across the lease. Cancelling and
    // rearming it at every acquire would unwind a C++ exception per frame.
    Rule listen (Timeline& timeline) {
      for (;;) {
        const Event e = co_yield Sync { .exec = timeline.input.receive () };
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
          throw std::logic_error ("Frame rules admitted an unsafe allocator");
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
    Rule protect (Target& target, Timeline& timeline, std::uint32_t slot) {
      for (;;) {
        const Event use = co_yield Sync { .wait = [slot] (Event e) {
          return e.kind == Kind::submitted && e.frame.slot == slot;
        } };
        co_yield Sync { .halt =
                          [slot] (Event e) {
                            return e.kind == Kind::acquire &&
                                   e.frame.slot == slot;
                          },
                        .exec = timeline.completion (use.frame) };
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
                            Timeline& timeline,
                            Counts& counts,
                            std::optional<Frame>& lease,
                            std::uint32_t slots,
                            Observer observer) {
      nxtrt::game<Event> game;
      // Retire old work before applying new input, then admit a frame.
      for (std::uint32_t i = 0; i < slots; ++i)
        game.add (protect (target, timeline, i), 2);
      game.add (listen (timeline), 1);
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
    Timeline timeline;
    std::optional<Window> pending;
    bool closed = false;
    runtime::Process process;

    Run (Target& t, std::uint32_t n, Observer observer)
        : target (t), slots (n), timeline (slots),
          process ([this, sink = std::move (observer)] () mutable {
            return play (
              target, timeline, counts, lease, slots, std::move (sink));
          }) {
      if (!slots || target.progress ().submitted)
        throw std::logic_error ("Expected a fresh frame ring");
      process.require_running ();
    }

    nhal::FrameProgress between_frames () const {
      if (closed || lease)
        throw std::logic_error ("Frame ring closed or already recording");
      const auto queue = target.progress ();
      if (queue.submitted != counts.submitted ||
          queue.completed > queue.submitted || queue.next_slot >= slots)
        throw std::logic_error ("Frame rules lost ownership of the queue");
      return queue;
    }
  };

  Frames::Frames (Target& target, std::uint32_t slots, Observer observer)
      : m_run (std::make_unique<Run> (target, slots, std::move (observer))) {}

  Frames::~Frames () = default;

  void Frames::resize (std::uint32_t width, std::uint32_t height) {
    Run& r = *m_run;
    const auto queue = r.between_frames ();
    r.pending.reset ();
    r.timeline.update (queue.completed,
                       Event { Kind::resize, {}, { width, height, r.slots } });
    r.process.require_running ();
  }

  std::optional<Frame> Frames::acquire (Window window) {
    Run& r = *m_run;
    if (!window.limit || window.limit > r.slots)
      throw std::invalid_argument ("Invalid frame offer");
    const auto queue = r.between_frames ();
    const auto misses = r.counts.misses;
    // Keep an identical offer live across polls. Its request and exec
    // remain parked until new input or an actual completion wakes them.
    std::optional<Event> input;
    if (r.pending != window)
      input = Event { Kind::tick, {}, window };
    r.timeline.update (queue.completed, input);
    r.process.require_running ();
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
    r.timeline.send (Event { Kind::recorded, frame });
    r.process.require_running ();
    if (r.lease || r.counts.submitted != frame.serial)
      throw std::logic_error ("Frame was not submitted");
  }

  std::optional<Frame> Frames::waiting_for () const {
    const Run& r = *m_run;
    if (r.closed || !r.pending || !r.pending->width || !r.pending->height)
      return std::nullopt;
    return r.timeline.oldest ();
  }

  void Frames::finish () {
    Run& r = *m_run;
    if (r.lease)
      throw std::logic_error ("Cannot close a recording frame");
    if (std::exchange (r.closed, true))
      return;
    r.timeline.update (r.target.progress ().completed, Event { Kind::quit });
    r.process.pump ();
    r.target.wait_idle ();
    const auto queue = r.target.progress ();
    r.timeline.update (queue.completed, std::nullopt);
    if (r.process.pump ())
      throw std::logic_error ("GPU did not drain on quit");
    if (queue.completed != r.counts.submitted ||
        r.counts.retired != r.counts.submitted)
      throw std::logic_error ("Missing frame completion");
  }

  Counts Frames::counts () const {
    return m_run->counts;
  }
}
