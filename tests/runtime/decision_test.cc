#include <moppe/runtime/decision.hh>
#include <tests/test.hh>

namespace moppe::runtime::test {
  namespace {
    struct Input {
      bool pressed;
      bool locked;
      bool operator== (const Input&) const = default;
    };
    enum class Action { rest, press };
    using Turn = Decision<Input, Action>;

    Turn::Rule rest () {
      for (;;) {
        co_yield Turn::begin ();
        co_yield Turn::offer (Action::rest);
      }
    }

    Turn::Rule press () {
      for (;;) {
        if (std::get<Input> (co_yield Turn::begin ()).pressed)
          co_yield Turn::offer (Action::press);
      }
    }

    Turn::Rule lock () {
      for (;;) {
        if (std::get<Input> (co_yield Turn::begin ()).locked)
          co_yield Turn::veto (
            [] (const Action& a) { return a == Action::press; });
      }
    }
  }

  MOPPE_TEST (decision_spends_even_a_blocked_press_exactly_once) {
    Turn::Game rules;
    rules.add (rest ());
    rules.add (press (), 1);
    rules.add (lock ());
    Turn turn (std::move (rules));
    for (int i = 0; i < 2048; ++i) {
      MOPPE_CHECK (turn.choose ({ true, true }) == Action::rest);
      MOPPE_CHECK (turn.choose ({ false, false }) == Action::rest);
      MOPPE_CHECK (turn.choose ({ true, false }) == Action::press);
      MOPPE_CHECK (turn.choose ({ false, true }) == Action::rest);
    }
  }

  MOPPE_TEST (cached_decisions_reuse_only_consecutive_equal_observations) {
    int elections = 0;
    const auto count = [&] () -> Turn::Rule {
      for (;;) {
        co_yield Turn::begin ();
        ++elections;
      }
    };
    Turn::Game rules;
    rules.add (count ());
    rules.add (press ());
    rules.add (lock ());
    rules.add (rest ());
    CachedDecision<Input, Action> turn (std::move (rules));
    for (int i = 0; i < 120; ++i)
      MOPPE_CHECK (turn.choose ({ true, false }) == Action::press);
    MOPPE_CHECK (elections == 1);
    MOPPE_CHECK (turn.choose ({ true, true }) == Action::rest);
    MOPPE_CHECK (turn.choose ({ false, true }) == Action::rest);
    MOPPE_CHECK (turn.choose ({ true, false }) == Action::press);
    MOPPE_CHECK (elections == 4);
  }

  MOPPE_TEST (decision_requires_a_winner_each_turn) {
    Turn::Game rules;
    rules.add (press ());
    Turn turn (std::move (rules));
    MOPPE_CHECK (turn.choose ({ true, false }) == Action::press);
    bool caught = false;
    try {
      turn.choose ({ false, false });
    } catch (const std::logic_error&) {
      caught = true;
    }
    MOPPE_CHECK (caught);
  }
}
