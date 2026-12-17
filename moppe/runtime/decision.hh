#ifndef MOPPE_RUNTIME_DECISION_HH
#define MOPPE_RUNTIME_DECISION_HH

#include <moppe/runtime/process.hh>

#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>

#include <optional>
#include <stdexcept>
#include <utility>
#include <variant>

namespace moppe::runtime {
  // A host turn broadcasts a snapshot, then returns one elected action.
  // Rules can post and veto independently. Every bid expires with the
  // winner, including a vetoed bid. Apply the result outside the deck.
  template <class Facts, class Action>
  class Decision {
  public:
    using Event = std::variant<Facts, Action>;
    using Game = nxtrt::game<Event>;
    using Rule = nxtrt::bthread<Event>;
    using Point = nxtrt::sync_spec<Event>;

    explicit Decision (Game rules, typename Game::observer observe = {})
        : m_process (m_tasks.ref (),
                     [this,
                      rules = std::move (rules),
                      observe = std::move (observe)] () mutable {
                       rules.add (turns ());
                       return rules.run (std::move (observe));
                     }) {}

    // The sets are data: an election reads which alternative an event
    // holds and calls nothing, except to ask a veto about an action.
    static Point begin () {
      return { .wait = nxtrt::alternative<Facts> };
    }

    static Point offer (Action action) {
      return { .post = { std::move (action) },
               .wait = nxtrt::alternative<Action> };
    }

    static Point veto (bool (*blocks) (const Action&)) {
      return { .wait = nxtrt::alternative<Action>,
               .halt = nxtrt::alternative<Action>.where (blocks) };
    }

    Action choose (Facts facts) {
      m_answer.reset ();
      if (!m_input.try_send (std::move (facts)))
        throw std::logic_error ("Unconsumed decision input");
      m_process.require_running ();
      if (!m_answer)
        throw std::logic_error ("No decision for this turn");
      return std::move (*m_answer);
    }

  private:
    Rule turns () {
      for (;;) {
        co_yield Point { .input = &m_input };
        auto event = co_yield Point { .wait = nxtrt::alternative<Action> };
        m_answer = std::get<Action> (std::move (event));
      }
    }

    nxtrt::inbox<Event> m_input;
    std::optional<Action> m_answer;
    // The game and room for rules that start helpers.
    // B-threads themselves never occupy deck task slots.
    nxtrt::static_deck_task_storage<8> m_tasks;
    Process m_process;
  };

  // Only for rules whose complete input is the facts value. Reuse the
  // answer, never the effects (e.g. following a moving host every step).
  // Rules that remember prior winners need a fresh Decision turn instead.
  template <class Facts, class Action>
  class CachedDecision {
  public:
    explicit CachedDecision (typename Decision<Facts, Action>::Game rules)
        : m_turn (std::move (rules)) {}

    Action choose (const Facts& facts) {
      if (!m_last || m_last->first != facts)
        m_last.emplace (facts, m_turn.choose (facts));
      return m_last->second;
    }

  private:
    Decision<Facts, Action> m_turn;
    std::optional<std::pair<Facts, Action>> m_last;
  };
}

#endif
