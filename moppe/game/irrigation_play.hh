#pragma once

#include <moppe/game/riga_play.hh>
#include <moppe/map/surface.hh>

namespace moppe::game {
  struct InputFrame;

  namespace irrigation_play {
    bool bed_tap (const Affordance&);
    bool offer (Affordances&,
                const RigaPlay&,
                const KalnaSite&,
                position_t feet,
                plan_extent_t period);
    void targets (const RigaPlay&,
                  const KalnaSite&,
                  position_t eye,
                  meters_t range,
                  plan_extent_t period,
                  riga::Pick);
    void perform (RigaPlay&,
                  const KalnaSite&,
                  const Affordance&,
                  position_t feet,
                  plan_extent_t period);
    std::string label (const RigaPlay&, const Affordance&);
    std::string button_label (const RigaPlay&, const Affordance&);

    meters_t soil (const KalnaSite&,
                   plan_position_t,
                   plan_extent_t,
                   const map::SurfaceGeometry&);
    void before (GameSession&, const Surroundings&, InputFrame&);
    void
    after (GameSession&, const Surroundings&, const InputFrame&, seconds_t);
  }
}
