#pragma once

// Hola Sauna's garden as a playground: plunges, showers, beds, seats,
// a stage, a lantern, a tea bar and a stopwatch. Each fixture offers
// its uses on E and T. A click lists them as a dial (FixtureChoice).
#include <moppe/game/riga_play.hh>

#include <string>
#include <vector>

namespace moppe::render {
  class DrawList;
  class Renderer;
}

namespace moppe::game {
  struct Affordance;
  class Affordances;
  class GameSession;
  struct GameLogicState;
  struct FrameView;
  struct HolaSite;
  class SceneLights;
  struct Surroundings;

  namespace hola {
    // The uses of the fixture nearest the feet, E first.
    bool offer (Affordances&,
                const GameLogicState&,
                const Surroundings&,
                const HolaSite&,
                position_t feet,
                plan_extent_t);
    // From a seat, a bed or the water.
    bool resting_offer (Affordances&,
                        const GameLogicState&,
                        const HolaSite&,
                        plan_extent_t);
    // Visible part, place to stand, pick radius and the first use.
    void targets (const GameSession&,
                  const Surroundings&,
                  const HolaSite&,
                  position_t eye,
                  meters_t range,
                  plan_extent_t,
                  riga::Pick);
    // Every use of the fixture `a` names, as it stands now.
    std::vector<Affordance> uses (const GameLogicState&,
                                  const Surroundings&,
                                  const HolaSite&,
                                  const Affordance& a);
    bool owns (RigaAction);
    const char* fixture_name (const Affordance&);
    void perform (GameSession&,
                  const Surroundings&,
                  const HolaSite&,
                  const Affordance&,
                  position_t feet,
                  plan_extent_t);
    void step (RigaPlay&, play_time_t now);
    std::string label (const RigaPlay&, const Affordance&, play_time_t);

    void furnishings (render::DrawList&,
                      const GameLogicState&,
                      const HolaSite&,
                      plan_extent_t);
    void illuminate (SceneLights&,
                     const FrameView&,
                     const GameLogicState&,
                     const HolaSite&,
                     plan_extent_t);
    void effects (render::Renderer&,
                  const FrameView&,
                  const GameLogicState&,
                  const HolaSite&,
                  plan_extent_t);
  }
}
