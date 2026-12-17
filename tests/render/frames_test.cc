#include <moppe/renderer/core/frames.hh>

#include <moppe/nhal/table.hh>
#include <nxtrt/buffer-group.hpp>
#include <tests/test.hh>

#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

#ifdef MOPPE_PROFILE_ALLOCATIONS
#include <nxtrt/alloc_trace.hpp>
#endif

namespace moppe::nhal::timeline::test {
  namespace {
    // Four surface images rotate independently of a three-allocator ring.
    // The slot origin here matches Vulkan. The Metal origin is zero.
    class Queue final : public Target {
    public:
      std::uint64_t submitted = 0, completed = 0;
      std::uint32_t slot = 1, image = 0;
      std::uint32_t attempts = 0, resizes = 0, drains = 0;
      bool miss = false, lease = false, recorded = false;
      std::array<std::uint64_t, 3> used {};
      std::vector<Frame> frames;

      // The display, allocator, and data slots deliberately have
      // independent identities. A loan is the only permission to read.
      using Group = nxtrt::buffer_group<std::uint64_t, 3>;
      std::array<std::uint64_t, 3> words {};
      Group data { words };
      nhal::Retirement<Group::loan> readers;
      std::uint64_t released = 0;

      nhal::FrameProgress progress () const override {
        MOPPE_CHECK (!lease);
        return { submitted, completed, slot, used[slot] };
      }

      void resize (std::uint32_t w, std::uint32_t h) override {
        MOPPE_CHECK (w && h && !lease);
        ++resizes;
      }

      bool acquire () override {
        ++attempts;
        MOPPE_CHECK (!lease && used[slot] <= completed);
        if (miss)
          return false;
        lease = true;
        image = (image + 1) % 4;
        return true;
      }

      bool pump (Frames& run, Window window) {
        const auto frame = run.acquire (window);
        if (!frame)
          return false;
        record (*frame);
        run.present (*frame);
        return true;
      }

      void record (Frame f) {
        MOPPE_CHECK (lease && !recorded);
        MOPPE_CHECK (f.serial == submitted + 1 && f.slot == slot);
        auto writer = data.try_borrow ();
        MOPPE_CHECK (writer.has_value ());
        writer->writable ().front () = f.serial;
        readers.retire (f.serial, std::move (*writer).seal (1));
        frames.push_back (f);
        recorded = true;
      }

      void present () override {
        MOPPE_CHECK (lease && recorded);
        used[slot] = ++submitted;
        slot = (slot + 1) % used.size ();
        lease = recorded = false;
      }

      void retire (Frame f) override {
        MOPPE_CHECK (!lease && f.serial <= completed);
        MOPPE_CHECK (f.serial == released + 1);
        readers.collect (f.serial, [&] (const Group::loan& read) {
          MOPPE_CHECK (read.view ().front () == f.serial);
          ++released;
        });
        MOPPE_CHECK (released == f.serial);
      }

      void wait_idle () override {
        MOPPE_CHECK (!lease);
        ++drains;
        completed = submitted;
      }
    };
  }

  MOPPE_TEST (flight_gives_the_renderer_one_matched_lease) {
    Queue queue;
    std::vector<Kind> trace;
    Frames run (queue, 3, [&] (const Event& e) { trace.push_back (e.kind); });
    const Window view { 1280, 720, 3 };
    const auto frame = run.acquire (view);
    MOPPE_CHECK (frame && queue.lease && !queue.submitted);
    MOPPE_CHECK (trace.back () == Kind::acquired && !run.waiting_for ());
    const auto refused = [] (auto attempt) {
      try {
        attempt ();
        return false;
      } catch (const std::logic_error&) {
        return true;
      }
    };
    MOPPE_CHECK (refused ([&] { run.acquire (view); }));
    MOPPE_CHECK (refused ([&] { run.resize (800, 600); }));
    MOPPE_CHECK (refused ([&] { run.present ({ frame->serial, 0 }); }));
    MOPPE_CHECK (refused ([&] { run.finish (); }));
    queue.record (*frame);
    MOPPE_CHECK (!queue.submitted && trace.back () == Kind::acquired);
    run.present (*frame);
    MOPPE_CHECK (refused ([&] { run.present (*frame); }));
    MOPPE_CHECK (queue.submitted == 1 && !queue.lease && queue.released == 0);
    run.finish ();
    MOPPE_CHECK (queue.released == 1);
    const std::vector<Kind> expected { Kind::tick,     Kind::acquire,
                                       Kind::acquired, Kind::recorded,
                                       Kind::present,  Kind::submitted,
                                       Kind::quit,     Kind::retired };
    MOPPE_CHECK (trace == expected);
    MOPPE_CHECK (refused ([&] { run.acquire (view); }));
  }

  MOPPE_TEST (flight_resize_does_not_spend_a_frame_or_revive_an_old_offer) {
    Queue queue;
    Frames run (queue, 3);
    const Window small { 640, 360, 1 };
    const Window wide { 1920, 1080, 1 };
    run.resize (small.width, small.height);
    MOPPE_CHECK (queue.resizes == 1 && !queue.attempts);
    MOPPE_CHECK (queue.pump (run, small));
    MOPPE_CHECK (!run.acquire (small) && run.waiting_for ());
    // The limit became free in the same round as the resize.
    queue.completed = 1;
    run.resize (wide.width, wide.height);
    MOPPE_CHECK (queue.released == 1 && queue.attempts == 1);
    MOPPE_CHECK (queue.resizes == 2 && !run.waiting_for ());
    run.resize (0, 0);
    MOPPE_CHECK (!queue.pump (run, { 0, 0, 1 }));
    MOPPE_CHECK (queue.pump (run, wide) && queue.attempts == 2);
    MOPPE_CHECK (queue.resizes == 3 && run.counts ().peak == 1);
    run.finish ();
  }

  MOPPE_TEST (flight_holds_the_fourth_frame_until_the_allocator_retires) {
    Queue queue;
    Frames run (queue, 3);
    const Window view { 640, 360, 3 };
    for (int i = 0; i < 3; ++i)
      MOPPE_CHECK (queue.pump (run, view));
    MOPPE_CHECK (!queue.pump (run, view));
    MOPPE_CHECK (queue.attempts == 3 && run.counts ().peak == 3);
    MOPPE_CHECK (!queue.data.try_borrow () && queue.released == 0);
    queue.completed = 1;
    MOPPE_CHECK (queue.pump (run, view));
    MOPPE_CHECK (queue.frames[3].slot == 1 && queue.image == 0);
    MOPPE_CHECK (run.counts ().retired == 1);
    run.finish ();
    MOPPE_CHECK (run.counts ().retired == 4 && queue.drains == 1);
    MOPPE_CHECK (queue.released == 4 && queue.data.in_use () == 0);
  }

  MOPPE_TEST (flight_retries_a_missed_drawable_and_suspends_at_zero_size) {
    Queue queue;
    Frames run (queue, 3);
    queue.miss = true;
    MOPPE_CHECK (!queue.pump (run, { 640, 360, 3 }));
    MOPPE_CHECK (queue.attempts == 1 && queue.submitted == 0);
    MOPPE_CHECK (!queue.pump (run, { 0, 0, 3 }));
    MOPPE_CHECK (!queue.pump (run, { 640, 0, 3 }));
    MOPPE_CHECK (queue.attempts == 1);
    queue.miss = false;
    MOPPE_CHECK (queue.pump (run, { 1280, 720, 3 }));
    MOPPE_CHECK (queue.resizes == 2 && queue.frames[0].serial == 1);
    MOPPE_CHECK (queue.frames[0].slot == 1 && run.counts ().misses == 1);
    run.finish ();
    run.finish ();
    MOPPE_CHECK (queue.drains == 1);
  }

  MOPPE_TEST (flight_updates_the_limit_and_can_quit_while_blocked) {
    Queue queue;
    Frames run (queue, 3);
    MOPPE_CHECK (queue.pump (run, { 640, 360, 1 }));
    MOPPE_CHECK (!queue.pump (run, { 640, 360, 1 }));
    MOPPE_CHECK (queue.pump (run, { 640, 360, 2 }));
    MOPPE_CHECK (!queue.pump (run, { 640, 360, 2 }));
    queue.completed = 1;
    MOPPE_CHECK (!queue.pump (run, { 1024, 576, 1 }));
    MOPPE_CHECK (queue.resizes == 2 && queue.attempts == 2);
    MOPPE_CHECK (run.counts ().deferred == 3);
    run.finish ();
    MOPPE_CHECK (queue.submitted == 2 && run.counts ().retired == 2);
  }

#ifdef MOPPE_PROFILE_ALLOCATIONS
  MOPPE_TEST (the_frame_protocol_reuses_its_storage_across_slot_wraps) {
    using nxtrt::alloc_trace::snapshot;
    Queue queue;
    Frames run (queue, 3);
    const Window window { 1280, 720, 3 };
    for (int i = 0; i < 3; ++i)
      MOPPE_CHECK (queue.pump (run, window));
    for (int i = 0; i < 120; ++i) {
      ++queue.completed;
      const auto before = snapshot ();
      const auto frame = run.acquire (window);
      MOPPE_CHECK (frame.has_value ());
      MOPPE_CHECK (snapshot ().calls == before.calls);
      // Recording includes the test queue's own growing log.
      queue.record (*frame);
      const auto recorded = snapshot ();
      run.present (*frame);
      MOPPE_CHECK (snapshot ().calls == recorded.calls);
    }
    run.finish ();
  }
#endif

  MOPPE_TEST (flight_matches_direct_admission_across_scrambled_offers) {
    Queue queue;
    queue.slot = 0;
    Frames run (queue, 3);
    std::uint32_t state = 0x7ad139u;
    for (int i = 0; i < 4000; ++i) {
      state = 1664525u * state + 1013904223u;
      const std::uint32_t limit = 1 + (state >> 16) % 3;
      queue.miss = (state % 13) == 0;
      if ((state & 4) != 0)
        queue.completed +=
          (state >> 8) % (1 + queue.submitted - queue.completed);
      const bool visible = (state % 7) != 0;
      const bool allowed = visible && queue.submitted - queue.completed < limit;
      const auto attempts = queue.attempts;
      const bool submitted =
        queue.pump (run, { visible ? 800u : 0u, 600, limit });
      MOPPE_CHECK (queue.attempts == attempts + allowed);
      MOPPE_CHECK (submitted == (allowed && !queue.miss));
    }
    run.finish ();
    MOPPE_CHECK (queue.submitted > 500);
    MOPPE_CHECK (run.counts ().retired == queue.submitted);
  }

  MOPPE_TEST (flight_keeps_one_offer_and_retires_in_submission_order) {
    Queue queue;
    std::vector<Frame> retired;
    unsigned ticks = 0;
    Frames run (queue, 3, [&] (const Event& e) {
      if (e.kind == Kind::tick)
        ++ticks;
      if (e.kind == Kind::retired)
        retired.push_back (e.frame);
    });
    const Window view { 640, 360, 3 };
    for (int i = 0; i < 3; ++i)
      MOPPE_CHECK (queue.pump (run, view));
    for (int i = 0; i < 10; ++i) {
      MOPPE_CHECK (!queue.pump (run, view));
      MOPPE_CHECK (run.waiting_for () == queue.frames.front ());
    }
    MOPPE_CHECK (ticks == 4 && retired.empty ());
    // Slot 0 was used last. All three of its peers' and its own execs
    // complete at once, with slot 0 first in registration order.
    queue.completed = 3;
    MOPPE_CHECK (queue.pump (run, view));
    MOPPE_CHECK (ticks == 4 && !run.waiting_for ());
    MOPPE_CHECK (retired.size () == 3);
    run.finish ();
    MOPPE_CHECK (retired == queue.frames);
  }
}
