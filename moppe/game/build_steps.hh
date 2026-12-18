#ifndef MOPPE_GAME_BUILD_STEPS_HH
#define MOPPE_GAME_BUILD_STEPS_HH

#include <chrono>
#include <coroutine>
#include <exception>
#include <utility>

namespace moppe::game {
  // A render-thread bake, suspended only between complete uploads. Nothing
  // is submitted from another thread. The survey can present, or the host
  // can cancel by destroying the remaining work, at each batch boundary.
  class [[nodiscard]] BuildSteps {
  public:
    struct promise_type;
    using Handle = std::coroutine_handle<promise_type>;
    struct promise_type {
      std::exception_ptr error;
      BuildSteps get_return_object () {
        return BuildSteps (Handle::from_promise (*this));
      }
      std::suspend_always initial_suspend () noexcept {
        return {};
      }
      std::suspend_always final_suspend () noexcept {
        return {};
      }
      void return_void () noexcept {}
      void unhandled_exception () noexcept {
        error = std::current_exception ();
      }
    };

    BuildSteps (const BuildSteps&) = delete;
    BuildSteps (BuildSteps&& other) noexcept
        : m_work (std::exchange (other.m_work, {})) {}
    ~BuildSteps () {
      if (m_work)
        m_work.destroy ();
    }

    // One yield in a child bake is one yield in its parent. Only the
    // outermost caller sets a time budget.
    bool step () {
      if (!m_work || m_work.done ())
        return true;
      m_work.resume ();
      if (m_work.promise ().error)
        std::rethrow_exception (m_work.promise ().error);
      return m_work.done ();
    }

    bool advance () {
      using clock = std::chrono::steady_clock;
      const auto until = clock::now () + std::chrono::milliseconds (10);
      do {
        if (step ())
          return true;
      } while (clock::now () < until);
      return false;
    }

    void finish () {
      while (!step ()) {}
    }

  private:
    explicit BuildSteps (Handle work) : m_work (work) {}
    Handle m_work;
  };
}

#endif
