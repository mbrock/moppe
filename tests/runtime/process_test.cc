#include <moppe/runtime/process.hh>
#include <tests/test.hh>

#include <nxtui/presentation.hpp>

namespace moppe::runtime::test {
  namespace {
    struct Question {
      nxtui::presentation<int, int> view;
      int answer = 0;
      bool cancelled = false;

      nxtrt::task<void> ask () {
        auto offer = view.present (7);
        try {
          answer = co_await offer.accept ();
        } catch (const nxtrt::operation_cancelled&) {
          cancelled = true;
          throw;
        }
      }
    };
  }

  MOPPE_TEST (process_waits_for_the_host_and_advances_only_on_a_turn) {
    Question question;
    {
      Process unused ([&] { return question.ask (); });
    }
    MOPPE_CHECK (!question.cancelled);
    Process process ([&] { return question.ask (); });
    MOPPE_CHECK (!question.view.current ());
    process.require_running ();
    const auto first = question.view.current ();
    MOPPE_CHECK (first && *first == 7);
    MOPPE_CHECK (process.pump ());
    MOPPE_CHECK (question.view.answer (first, 42));
    MOPPE_CHECK (question.answer == 0);
    MOPPE_CHECK (!process.pump ());
    MOPPE_CHECK (question.answer == 42);
    MOPPE_CHECK (!question.view.current ());
    MOPPE_CHECK (!process.pump ());
  }

  MOPPE_TEST (process_drains_a_borrower_before_the_owner_disappears) {
    Question question;
    auto& view = question.view;
    decltype (view.current ()) snapshot;
    {
      Process first ([&] { return question.ask (); });
      first.require_running ();
      snapshot = view.current ();
    }
    MOPPE_CHECK (question.cancelled);
    MOPPE_CHECK (snapshot && !view.current ());
    Process next ([&] { return question.ask (); });
    next.require_running ();
    MOPPE_CHECK (!view.answer (snapshot, 20));
    MOPPE_CHECK (view.answer (view.current (), 11));
    MOPPE_CHECK (!next.pump () && question.answer == 11);
  }

  MOPPE_TEST (process_propagates_the_root_failure_to_its_driver) {
    struct Failure {};
    auto fail = [] () -> nxtrt::task<void> {
      throw Failure {};
      co_return;
    };
    Process process (fail);
    bool caught = false;
    try {
      process.require_running ();
    } catch (const Failure&) {
      caught = true;
    }
    MOPPE_CHECK (caught);
  }
}
