// RFC-0007 experiment. Only the designated host runs this decision. No
// packets, clock changes or new gameplay are part of the experiment.
#include <moppe/runtime/decision.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>

namespace moppe::test {
  namespace {
    struct Ballot {
      int world, round;
      bool operator== (const Ballot&) const = default;
    };
    struct Vote {
      Ballot ballot;
      int player, revision;
      bool ready;
      bool operator== (const Vote&) const = default;
    };
    enum class Result { wait, dawn, ignored };
    using Turn = runtime::Decision<Vote, Result>;

    Turn::Rule request (Result result) {
      for (;;) {
        co_yield Turn::begin ();
        co_yield Turn::offer (result);
      }
    }

    // Each camper remembers only their own latest statement. A wake can
    // overtake the ready message it withdraws.
    Turn::Rule camper (int player) {
      int revision = 0;
      bool ready = false;
      for (;;) {
        const auto vote = std::get<Vote> (co_yield Turn::begin ());
        if (vote.player == player && vote.revision > revision) {
          revision = vote.revision;
          ready = vote.ready;
        }
        if (!ready)
          co_yield Turn::veto (
            [] (const Result& r) { return r == Result::dawn; });
      }
    }

    Turn::Game rules (int first, int second) {
      Turn::Game game;
      game.add (request (Result::dawn), 1);
      game.add (request (Result::wait));
      game.add (camper (first));
      game.add (camper (second));
      return game;
    }

    struct Round {
      Ballot ballot;
      int first, second;
      Turn turn { rules (first, second) };
      bool closed = false;

      Result receive (Vote vote) {
        if (closed || vote.ballot != ballot ||
            (vote.player != first && vote.player != second))
          return Result::ignored;
        const auto result = turn.choose (vote);
        closed = result == Result::dawn;
        return result;
      }

      // Host loss and any roster change invalidate the whole ballot.
      void cancel () {
        closed = true;
      }
    };
  }

  MOPPE_TEST (dawn_needs_both_campers_and_commits_once_in_any_delivery_order) {
    constexpr Ballot ballot { 42, 7 };
    std::array players { 3, 3, 8, 8 };
    do {
      Round host { ballot, 3, 8 };
      const auto send = [&] (int player) {
        return host.receive ({ ballot, player, 1, true });
      };
      MOPPE_CHECK (send (players[0]) == Result::wait);
      const bool duplicate = players[0] == players[1];
      MOPPE_CHECK (send (players[1]) ==
                   (duplicate ? Result::wait : Result::dawn));
      MOPPE_CHECK (send (players[2]) ==
                   (duplicate ? Result::dawn : Result::ignored));
      MOPPE_CHECK (send (players[3]) == Result::ignored);
    } while (std::next_permutation (players.begin (), players.end ()));
  }

  MOPPE_TEST (a_wake_withdraws_consent_even_if_it_arrives_before_the_vote) {
    constexpr Ballot ballot { 42, 7 };
    const Vote ready { ballot, 3, 1, true };
    const Vote wake { ballot, 3, 2, false };
    const Vote other { ballot, 8, 1, true };
    for (bool reordered : { false, true }) {
      Round host { ballot, 3, 8 };
      MOPPE_CHECK (host.receive (reordered ? wake : ready) == Result::wait);
      MOPPE_CHECK (host.receive (reordered ? ready : wake) == Result::wait);
      MOPPE_CHECK (host.receive (other) == Result::wait);
      MOPPE_CHECK (host.receive (ready) == Result::wait);
      MOPPE_CHECK (host.receive ({ ballot, 3, 3, true }) == Result::dawn);
      MOPPE_CHECK (host.receive (wake) == Result::ignored);
    }
    // The host cannot know about a withdrawal still in transit.
    Round committed { ballot, 3, 8 };
    MOPPE_CHECK (committed.receive (ready) == Result::wait);
    MOPPE_CHECK (committed.receive (other) == Result::dawn);
    MOPPE_CHECK (committed.receive (wake) == Result::ignored);
  }

  MOPPE_TEST (a_cancelled_dawn_vote_cannot_leak_into_a_new_round) {
    Round old { { 42, 7 }, 3, 8 };
    MOPPE_CHECK (old.receive ({ old.ballot, 3, 1, true }) == Result::wait);
    old.cancel ();
    MOPPE_CHECK (old.receive ({ old.ballot, 8, 1, true }) == Result::ignored);
    Round next { { 42, 8 }, 3, 9 };
    MOPPE_CHECK (next.receive ({ next.ballot, 9, 1, true }) == Result::wait);
    for (Vote late : { Vote { old.ballot, 3, 5, true },
                       Vote { { 41, 8 }, 3, 5, true },
                       Vote { next.ballot, 8, 5, true } })
      MOPPE_CHECK (next.receive (late) == Result::ignored);
    MOPPE_CHECK (next.receive ({ next.ballot, 3, 1, true }) == Result::dawn);
  }
}
