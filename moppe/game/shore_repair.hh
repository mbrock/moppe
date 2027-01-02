#pragma once

#include <moppe/gfx/math.hh>

#include <cstdint>
#include <optional>

namespace moppe::mov {
  class Boat;
  class TrunkField;
}

namespace moppe::game {
  struct Affordance;
  class Affordances;
  class GameSession;
  struct Boatyard;
  struct Jetty;
  struct Surroundings;
  struct WalkerPose;

  // One board, in one place. A loose board rests across the old treads.
  // A fastened board closes the last bay, flush with the rest of the deck.
  struct ShoreRepair {
    enum class Place { absent, loose, carried, fastened, bench, aboard };
    Place place = Place::absent;
    Place from = Place::loose;
    meters_t station {};
    seconds_t age {};
    scale_factor_t stature = 1.f * scale_factor[one];
    std::optional<position_t> last_top;
    position_t carried_top (const WalkerPose&, const Jetty&) const;
    static constexpr seconds_t touch = .39f * u::s;
    struct Rest {
      meters_t station {};
      bool fastened = false;
      bool operator== (const Rest&) const = default;
    };

    bool deliver (const Jetty& pier);
    bool prepare (const Boatyard& yard, const Jetty& pier);
    Place support () const {
      return place == Place::carried ? from : place;
    }
    std::optional<Rest> resting () const;
  };

  namespace repair {
    position_t cargo (const mov::Boat&);
    // When the helm is alongside an actual deck, step onto it before
    // trying the shallows. There is no landing from a moving boat.
    std::optional<position_t> landing (const mov::Boat&, const Surroundings&);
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
