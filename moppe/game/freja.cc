#include <moppe/environment.hh>
#include <moppe/game/freja.hh>

#include <iostream>

#if defined(MOPPE_NATIVE_FREJA)
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include <nxtai/chatgpt.hpp>
#include <nxtai/responses_websocket_transport.hpp>

namespace moppe::game {
  namespace {
    using Request = nxtai::responses::openai_responses_request;

    nxtrt::task<std::string> respond (Request request, std::string mode) {
      if (const auto* model = environment ("MOPPE_FREJA_MODEL"))
        request.model = model;
      if (mode == "chatgpt") {
        const auto* home = environment ("HOME");
        if (!home)
          co_return std::string {};
        nxtai::chatgpt::session account (std::filesystem::path (home) /
                                         ".config/moppe/chatgpt");
        request.api_key = co_await account.access_token ();
      } else if (const auto* key = environment ("OPENAI_API_KEY")) {
        request.api_key = key;
      }
      nxtai::responses::final_text_observer observer;
      nxtai::responses::response_result result;
      if (mode == "api-ws") {
        nxtai::responses_websocket_transport transport;
        result = co_await transport (std::move (request), observer);
      } else {
        nxtai::responses_transport transport;
        result = co_await transport (std::move (request), observer);
      }
      co_return co_await nxtai::responses::final_text (result);
    }

    // One in flight, one replaceable pending turn. Each promise belongs to
    // its own text, so a discarded future cannot deliver into another world.
    struct Worker {
      std::mutex mutex;
      std::condition_variable_any ready;
      std::packaged_task<std::string ()> pending;
      std::jthread thread { [this] (std::stop_token stop) {
        while (!stop.stop_requested ()) {
          std::unique_lock lock (mutex);
          ready.wait (lock, stop, [&] { return pending.valid (); });
          if (stop.stop_requested ())
            return;
          auto work = std::move (pending);
          lock.unlock ();
          work ();
        }
      } };
    };
  }
}
#endif

namespace moppe::game {
  Freja freja_from_environment () {
    const auto* setting = environment ("MOPPE_FREJA");
    if (!setting)
      return {};
#if defined(MOPPE_NATIVE_FREJA)
    const std::string mode (setting);
    if (mode != "chatgpt" && mode != "api" && mode != "api-ws")
      return {};
    return [worker = std::make_shared<Worker> (), mode] (Request request) {
      std::lock_guard lock (worker->mutex);
      worker->pending = std::packaged_task<std::string ()> (
        [request = std::move (request), mode] () mutable {
          try {
            return nxtai::chatgpt::run (respond (std::move (request), mode));
          } catch (...) {
            // Never log provider payloads or credentials.
            std::cerr << "Freja offline. Check sign-in and model access.\n";
            return std::string {};
          }
        });
      worker->ready.notify_one ();
      return worker->pending.get_future ();
    };
#else
    std::cerr << "Freja: built without native OpenAI support.\n";
    return {};
#endif
  }
}
