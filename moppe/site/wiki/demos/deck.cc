#include <moppe/site/wiki/simulation.hh>

#include <nxtrt/inbox.hpp>

namespace moppe::site {
  namespace {
    nxtrt::task<void>
    tiles (Trace& trace, int batch, nxtrt::inbox<bool>& ready) {
      for (int i = 1; i <= 10; ++i) {
        trace.push_back ({ 0 });
        if (i < 10 && i % batch == 0)
          co_await nxtrt::yield ();
      }
      (void)ready.try_send (true);
    }

    nxtrt::task<void> picture (Trace& trace, nxtrt::inbox<bool>* needed) {
      for (int i = 0; i < 3; ++i) {
        trace.push_back ({ 1 });
        co_await nxtrt::yield ();
      }
      if (needed)
        co_await needed->receive ();
      for (int i = 0; i < 3; ++i) {
        trace.push_back ({ 2 });
        if (i < 2)
          co_await nxtrt::yield ();
      }
    }
  }

  void deck (const Lanes& controls, Trace& samples) {
    nxtrt::deck queue;
    nxtrt::inbox<bool> ready;
    nxtrt::root_task background (
      queue, [&] { return tiles (samples, int (controls[1]), ready); });
    nxtrt::root_task frame (
      queue, [&] { return picture (samples, controls[3] ? &ready : nullptr); });
    background.start ();
    frame.start ();
    queue.run_until_idle ();
    background.inner ().result ();
    frame.inner ().result ();
  }
}
