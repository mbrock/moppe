#ifndef MOPPE_FLIGHT_REACTOR_HH
#define MOPPE_FLIGHT_REACTOR_HH

#include <nxtrt/task.hpp>

#include <cerrno>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include <poll.h>

namespace moppe::flight {
  // The host needs only fd readiness (worker completion pipes and the
  // companion socket). A small poll set also keeps the rest of the NXT
  // platform stack and Boost out of a standalone build. No kernel interest
  // survives poll, so a settled record is immediately safe to retire.
  class Reactor final : public nxtrt::wand {
  public:
    void poll (nxtrt::deck& deck, bool wait = false) {
      m_fds.clear ();
      for (const auto& entry : m_entries)
        m_fds.push_back (entry.fd);
      if (m_fds.empty ()) {
        if (wait)
          throw std::logic_error ("Flight stalled without a pending wish");
        return;
      }
      int result;
      do {
        result = ::poll (m_fds.data (), m_fds.size (), wait ? -1 : 0);
      } while (result < 0 && errno == EINTR);
      if (result < 0)
        throw std::system_error (errno, std::generic_category (), "poll");
      if (!result)
        return;
      for (std::size_t i = 0; i < m_fds.size (); ++i) {
        const auto ready = m_fds[i].revents;
        if (!ready)
          continue;
        auto& entry = m_entries[i];
        if (ready & POLLNVAL)
          entry.state->set_exception (std::make_exception_ptr (
            std::system_error (EBADF, std::generic_category (), "poll")));
        else
          entry.state->set_value (ready);
        std::exchange (entry.parked, {}).resume (deck);
      }
      retire ();
    }

    // Stop can have to join a worker. Do that only when retiring the
    // enclosing game. The ordinary pump never waits for a worker.
    template <class T>
    void stop (nxtrt::deck& deck, nxtrt::task<T>& task) {
      task.request_stop ();
      for (;;) {
        deck.run_until_idle ();
        if (task.done ())
          break;
        poll (deck, true);
      }
    }

  private:
    struct Entry {
      nxtrt::coin_t token;
      pollfd fd;
      std::shared_ptr<nxtrt::urge_state<int>> state;
      nxtrt::need parked {};
      bool cancelled = false;
    };

    nxtrt::coin_t prep (nxtrt::deck&,
                        nxtrt::detail::promise_base&,
                        nxtrt::detail::prepared_wish wish) override {
      auto* request = std::get_if<nxtrt::op::poll> (&wish.wish);
      if (!request || request->fd < 0)
        throw std::invalid_argument ("Flight expects a valid poll wish");
      const auto token = ++m_last;
      m_entries.push_back (
        { token,
          { request->fd, request->events, 0 },
          std::static_pointer_cast<nxtrt::urge_state<int>> (wish.state) });
      return token;
    }

    void suspend (nxtrt::coin_t token, nxtrt::need task) override {
      if (m_entries.back ().token != token)
        throw std::logic_error ("Unknown flight poll token");
      m_entries.back ().parked = task;
    }

    void cancel (nxtrt::coin_t token) override {
      for (auto& entry : m_entries)
        if (entry.token == token && entry.parked.handle)
          entry.cancelled = true;
    }

    void wave (nxtrt::deck& deck) override {
      for (auto& entry : m_entries)
        if (entry.cancelled) {
          entry.state->set_exception (
            std::make_exception_ptr (nxtrt::operation_cancelled {}));
          std::exchange (entry.parked, {}).resume (deck);
        }
      retire ();
    }

    void retire () {
      std::erase_if (m_entries,
                     [] (const Entry& entry) { return !entry.parked.handle; });
    }

    nxtrt::coin_t m_last = 0;
    std::vector<Entry> m_entries;
    std::vector<pollfd> m_fds;
  };
}

#endif
