// Startup compilation shared between a bounded pool and the first frame.
// Jobs own the results independently of the device's mutable handle table.
#ifndef MOPPE_NHAL_PIPELINE_BATCH_HH
#define MOPPE_NHAL_PIPELINE_BATCH_HH

#include <moppe/nhal/nhal.hh>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <utility>
#include <vector>

namespace moppe::nhal {
  template <class State>
  class PipelineBatch {
  public:
    using Pending = std::shared_future<State>;

    template <class Compile>
    Pending add (Compile compile) {
      // The first wait or get runs this job once. A loading screen can
      // claim a pipeline out of order, even while all workers are busy.
      m_jobs.push_back (
        std::async (std::launch::deferred, std::move (compile)).share ());
      return m_jobs.back ();
    }

    void start (std::size_t workers, PipelineCompilation mode) {
      finish ();
      if (m_jobs.empty ())
        return;
      const auto count = std::min (workers, m_jobs.size ());
      auto run = [jobs = std::exchange (m_jobs, {}), count] {
        std::atomic_size_t next = 0;
        const auto compile = [&] {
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
            pool.emplace_back (compile);
          compile ();
        }
        // Report errors even for programs the scene has yet to bind.
        for (const auto& job : jobs)
          (void)job.get ();
      };
      if (mode == PipelineCompilation::background && workers)
        m_running = std::async (std::launch::async, std::move (run));
      else
        run ();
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
    std::vector<Pending> m_jobs;
    // The last async future joins on destruction, including on an error
    // path. Declare this batch after the inputs it borrows.
    std::future<void> m_running;
  };
}

#endif
