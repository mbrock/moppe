#ifndef MOPPE_RUNTIME_PROCESS_HH
#define MOPPE_RUNTIME_PROCESS_HH

#include <nxtrt/task.hpp>

// NXT includes Winsock and windows.h even for a synchronous decision.
#if defined(_WIN32)
#include <moppe/platform/windows.hh>
#endif

#include <functional>
#include <stdexcept>
#include <utility>

namespace moppe::runtime {
  // A root on a clock driven by the host. Construct it last, after
  // everything the task borrows. The factory builds a suspended task.
  // Its first turn waits for pump(), so the owner can finish setting up.
  class Process {
  public:
    template <class Factory>
    explicit Process (Factory&& entry)
        : m_root (m_deck, std::forward<Factory> (entry)) {}

    template <class Factory>
    Process (nxtrt::deck_task_storage_ref storage, Factory&& entry)
        : m_deck (storage), m_root (m_deck, std::forward<Factory> (entry)) {}

    template <class Service, class Factory>
    Process (Service& service, Factory&& entry)
        : m_deck (&service), m_root (m_deck, std::forward<Factory> (entry)) {
      if constexpr (requires { service.poll (m_deck, false); })
        m_poll = [this, &service] (bool wait) { service.poll (m_deck, wait); };
    }

    // Ordinary turns never wait for I/O. Only shutdown can have to join
    // outstanding work, e.g. a worker still writing a borrowed raster.
    ~Process () {
      auto& task = m_root.inner ();
      if (!m_started || task.done ())
        return;
      task.request_stop ();
      // A wand may have a cancellation to submit even on an empty deck.
      m_deck.run_ready ();
      m_deck.run_until_idle ();
      while (!task.done ()) {
        if (!m_poll)
          std::terminate ();
        m_poll (true);
        m_deck.run_until_idle ();
      }
    }

    // False means normal completion. Propagate a failed turn to the host.
    bool pump () {
      if (!m_started) {
        m_root.start ();
        m_started = true;
      }
      if (m_poll && !m_root.inner ().done ())
        m_poll (false);
      m_deck.run_until_idle ();
      if (!m_root.inner ().done ())
        return true;
      m_root.inner ().result ();
      return false;
    }

    void require_running () {
      if (!pump ())
        throw std::logic_error ("NXT process stopped before its host");
    }

  private:
    nxtrt::deck m_deck;
    nxtrt::root_task<void> m_root;
    std::function<void (bool)> m_poll;
    bool m_started = false;
  };
}

#endif
