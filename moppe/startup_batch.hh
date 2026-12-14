// A bounded startup queue. The caller can claim any job it needs while
// workers take the remaining jobs in order. All inputs must outlive the
// batch, and jobs may neither depend on one another nor touch caller state.
#ifndef MOPPE_STARTUP_BATCH_HH
#define MOPPE_STARTUP_BATCH_HH

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <utility>
#include <vector>

namespace moppe {
  template <class State>
  class StartupBatch {
  public:
    using Pending = std::shared_future<State>;

    template <class Work>
    Pending add (Work work) {
      // The first wait or get runs a job exactly once, even when a
      // worker and the caller request the same job concurrently.
      m_jobs.push_back (
        std::async (std::launch::deferred, std::move (work)).share ());
      return m_jobs.back ();
    }

    void start (std::size_t workers) {
      if (!workers) {
        run (1);
        return;
      }
      finish ();
      if (!m_jobs.empty ())
        m_running = std::async (std::launch::async, dispatch (workers));
    }

    void run (std::size_t workers) {
      finish ();
      if (!m_jobs.empty ())
        dispatch (workers) ();
    }

    void poll () {
      if (m_running.valid () && m_running.wait_for (std::chrono::seconds (0)) ==
                                  std::future_status::ready)
        finish ();
    }

    void finish () {
      if (m_running.valid ())
        m_running.get ();
    }

  private:
    auto dispatch (std::size_t workers) {
      const auto count = std::min (workers, m_jobs.size ());
      return [all = std::exchange (m_jobs, {}), count] () mutable {
        // Release results when the workers finish, even if the caller
        // keeps the completion future to observe exceptions later.
        auto jobs = std::move (all);
        std::atomic_size_t next = 0;
        const auto work = [&] {
          for (;;) {
            auto i = next.fetch_add (1, std::memory_order_relaxed);
            if (i >= jobs.size ())
              return;
            jobs[i].wait ();
          }
        };
        {
          std::vector<std::jthread> pool;
          for (std::size_t i = 1; i < count; ++i)
            pool.emplace_back (work);
          work ();
        }
        // Report errors even for jobs the caller never requested.
        for (const auto& job : jobs)
          (void)job.get ();
      };
    }

    std::vector<Pending> m_jobs;
    // The last async future joins on destruction, including on an error
    // path. Declare this batch after the inputs it borrows.
    std::future<void> m_running;
  };
}

#endif
