#pragma once

#include "view.hh"

#include <moppe/shared/cloth.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/shared/walker_pose.hh>

namespace moppe::garden {
  // All blocking is relative to the lounge, never to a map coordinate.
  struct Christmas {
    struct Mount {
      plan_position_t at {};
      degrees_t heading {};
      meters_t travel {};
      speed_t speed {};
      std::optional<game::SiteFrame> chassis;
      direction_t roof = unit_direction ({ 0, 1, 0 });
      RunningGear gear;
    };
    std::array<Mount, 3> rides {};
    bool outings = false;
    game::SiteFrame lounge;
    game::Cloth hat;
    game::WalkerPose marcel;
    game::AvatarSkeleton sofa_pose (seconds_t now) const;
    seconds_t idle {}, time {};
    bool playing = false, toasted = false;
    static constexpr auto pop = 7.8f * u::s, clink = 11.6f * u::s;
    static constexpr auto end = 16.f * u::s;

    static std::optional<Christmas> load (const Survey&);
    void start ();
    void finish ();
    void advance (seconds_t dt);
    position_t bottle () const;
    Frame camera (Frame) const;
    void draw (render::Renderer&, render::DrawList&, const View&);
    void
    wear_hat (render::DrawList&, game::AvatarSkeleton, position_t, seconds_t);
  };
}
