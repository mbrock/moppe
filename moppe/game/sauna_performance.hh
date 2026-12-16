#ifndef MOPPE_GAME_SAUNA_PERFORMANCE_HH
#define MOPPE_GAME_SAUNA_PERFORMANCE_HH

#include <moppe/game/frame_view.hh>
#include <moppe/game/sauna_site.hh>
#include <moppe/game/sauna_stove.hh>

#include <optional>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  struct AvatarSkeleton;
  struct SaunaRoom;

  namespace sauna_cast {
    void from_walk (AvatarSkeleton& body,
                    const AvatarSkeleton& base,
                    blend_weight_t weight);
  }

  // Sample the hand, the solid utensil and the water at the same clock.
  // The rigid transform is in the cabin's frame, pivoted on the grip.
  struct SaunaLadle {
    Mat4 grip;
    proportion_t fill {};
  };

  SaunaLadle sauna_ladle (seconds_t dip, proportion_t water);

  // Feet are already in the nearest image of the cabin. The walking pose
  // can therefore be solved in either the actor's or the shadow's frame.
  struct SaunaPerformance {
    displacement_t feet;
    direction_t lake;
    seconds_t dip;
    proportion_t water;
    StoveGesture stove {};
  };

  std::optional<SaunaPerformance>
  sauna_performance (const std::optional<SaunaSite>& site,
                     const SaunaRoom& room,
                     const std::optional<WalkerPose>& walker,
                     plan_extent_t period);

  AvatarSkeleton pose_sauna_performance (const WalkerPose& walker,
                                         seconds_t time,
                                         const SaunaPerformance& pour);

  void draw_sauna_water (render::DrawList& draw,
                         const SaunaSite& site,
                         const SaunaRoom& room,
                         const FrameView& frame);
}

#endif
