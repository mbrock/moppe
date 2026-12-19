#pragma once

#include <moppe/game/frame_view.hh>
#include <moppe/shared/avatar.hh>

#include <cstdint>
#include <optional>
#include <span>

namespace moppe::render {
  class DrawList;
  class Renderer;
}

namespace moppe::game {
  struct CompanionSnapshot;
  struct FrameView;
  struct GameLogicState;
  struct RigaSites;
  struct WorldGround;
  enum class RigaAction : std::uint8_t;
  class SceneLights;

  namespace riga {
    // Like a free walk, solve the reach in a frame at the hiker's feet.
    // The animation, shadow and held object all use the same joints.
    struct Handwork {
      AvatarSkeleton body;
      RigaAction action;
      seconds_t age;
      displacement_t target;
      direction_t facing;
    };

    std::optional<Handwork> handling (const GameLogicState&,
                                      const RigaSites&,
                                      const WorldGround&,
                                      const FrameActors&,
                                      seconds_t);
    void props (render::DrawList&, position_t feet, const Handwork&);

    void furnishings (render::DrawList&,
                      const GameLogicState&,
                      const RigaSites&,
                      plan_extent_t,
                      std::span<const CompanionSnapshot>);
    void illuminate (SceneLights&,
                     const FrameView&,
                     const GameLogicState&,
                     const RigaSites&,
                     plan_extent_t);
    void effects (render::Renderer&,
                  const FrameView&,
                  const GameLogicState&,
                  const RigaSites&,
                  plan_extent_t);
  }
}
