// A small CPU queue for work that can overlap drawing but borrows the
// current world. Every batch joins before the next simulation tick.
#ifndef MOPPE_FRAME_WORKERS_HH
#define MOPPE_FRAME_WORKERS_HH

#include <moppe/parallel.hh>

#include <algorithm>
#include <condition_variable>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace moppe {
  class FrameWorkers {
  public:
    FrameWorkers () = default;
    FrameWorkers (const FrameWorkers&) = delete;
    FrameWorkers& operator= (const FrameWorkers&) = delete;
    ~FrameWorkers () {
#ifndef __EMSCRIPTEN__
      {
        std::lock_guard lock (m_mutex);
        m_stop = true;
      }
      m_ready.notify_all ();
      for (auto& worker : m_workers)
        worker.join ();
#endif
    }

    class Batch {
    public:
      explicit Batch (FrameWorkers& pool) : m_pool (pool) {}
      Batch (const Batch&) = delete;
      Batch& operator= (const Batch&) = delete;
      ~Batch () {
        if (m_started)
          m_pool.drain ();
      }

      bool parallel () const {
#ifdef __EMSCRIPTEN__
        return false;
#else
        return parallel_width () >= 4;
#endif
      }

      void submit (std::function<void ()> job) {
        m_started = true;
        m_pool.enqueue (std::move (job));
      }

      void finish () {
        if (std::exchange (m_started, false))
          if (auto failure = m_pool.drain ())
            std::rethrow_exception (failure);
      }

    private:
      FrameWorkers& m_pool;
      bool m_started = false;
    };

  private:
    void enqueue (std::function<void ()> job) {
#ifndef __EMSCRIPTEN__
      if (m_workers.empty ()) {
        // Leave room for simulation and the fine terrain workers.
        const auto count = std::min<std::size_t> (4, parallel_width () / 2);
        for (std::size_t i = 0; i < count; ++i)
          m_workers.emplace_back ([this] { run (); });
      }
      if (!m_workers.empty ()) {
        {
          std::lock_guard lock (m_mutex);
          m_jobs.push_back (std::move (job));
          ++m_outstanding;
        }
        m_ready.notify_one ();
        return;
      }
#endif
      job ();
    }

    std::exception_ptr drain () {
#ifndef __EMSCRIPTEN__
      std::unique_lock lock (m_mutex);
      m_done.wait (lock, [this] { return !m_outstanding; });
      return std::exchange (m_failure, {});
#else
      return {};
#endif
    }

#ifndef __EMSCRIPTEN__
    void run () {
      std::unique_lock lock (m_mutex);
      for (;;) {
        m_ready.wait (lock, [this] { return m_stop || !m_jobs.empty (); });
        if (m_jobs.empty ())
          return;
        auto job = std::move (m_jobs.front ());
        m_jobs.pop_front ();
        lock.unlock ();
        std::exception_ptr failure;
        try {
          job ();
        } catch (...) {
          failure = std::current_exception ();
        }
        job = {};
        lock.lock ();
        if (failure && !m_failure)
          m_failure = failure;
        if (!--m_outstanding)
          m_done.notify_one ();
      }
    }

    std::mutex m_mutex;
    std::condition_variable m_ready, m_done;
    std::vector<std::thread> m_workers;
    std::deque<std::function<void ()>> m_jobs;
    std::exception_ptr m_failure;
    std::size_t m_outstanding = 0;
    bool m_stop = false;
#endif
  };
}

#endif
