#include <moppe/site/wiki/simulation.hh>

#include <nxtrt/game.hpp>

namespace moppe::site {
  namespace {
    enum class Note { low, high };
    using Point = nxtrt::sync_spec<Note>;
    using Rule = nxtrt::bthread<Note>;

    Rule voice (Note note) {
      for (int i = 0; i < 6; ++i)
        co_yield note;
    }

    Rule score (Trace& trace, bool alternate) {
      int low = 6, high = 6;
      Point::set blocked;
      while (low || high) {
        const auto winner =
          co_yield Point { .wait = nxtrt::any_event, .halt = blocked };
        // One lane per voice: silent, requesting, elected or blocked.
        auto mark = [&] (Note note, int left) {
          if (!left)
            return 0.f;
          if (blocked (note))
            return -1.f;
          return winner == note ? 2.f : 1.f;
        };
        trace.push_back ({ mark (Note::low, low), mark (Note::high, high) });
        --(winner == Note::low ? low : high);
        if (alternate)
          blocked = nxtrt::one_of (winner);
      }
    }
  }

  void elections (const Lanes& controls, Trace& samples) {
    nxtrt::game<Note> rules;
    rules.add (voice (Note::low));
    rules.add (voice (Note::high), int (controls[1]));
    rules.add (score (samples, controls[2] != 0));
    nxtrt::deck queue;
    queue.sync_wait ([&] { return rules.run (); });
  }
}
