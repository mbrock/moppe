#pragma once

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <optional>

namespace moppe::mov {
  class TrunkField;
}

namespace moppe::game {
  struct Affordance;
  class Affordances;
  class GameSession;
  struct Jetty;
  struct Surroundings;

  // One board, in one place. A loose board rests across the old treads.
  // A fastened board closes the last bay, flush with the rest of the deck.
  struct ShoreRepair {
    enum class Place { absent, loose, carried, fastened };
    Place place = Place::absent;
    meters_t station {};
    seconds_t age {};
    static constexpr seconds_t touch = .39f * u::s;
    struct Rest {
      meters_t station {};
      bool fastened = false;
      bool operator== (const Rest&) const = default;
    };

    bool deliver (const Jetty& pier);
    std::optional<Rest> resting () const;
  };

  namespace repair {
    bool offer (Affordances&, const GameSession&, const Surroundings&);
    void perform (GameSession&, const Surroundings&, const Affordance&);
    void step (GameSession&, const Surroundings&, seconds_t dt);
    // Refresh only when the plank actually meets or leaves the wood.
    void sync (mov::TrunkField& obstacles,
               std::uint64_t key,
               const Jetty& pier,
               const ShoreRepair& state,
               std::optional<ShoreRepair::Rest>& published);
  }
}
