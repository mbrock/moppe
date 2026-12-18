#pragma once

#include "plan.hh"

#include <moppe/game/frame_view.hh>
#include <moppe/game/local_route.hh>
#include <moppe/mov/ground_contact.hh>

namespace moppe::garden {
  struct Steering {
    degrees_t heading {};
    int right = 0, forward = 0;
    bool run = false;
  };

  struct Arrival {
    std::optional<Plant> placed;
    bool blocked = false;
    bool sowing = false;
  };

  // The actual on-foot character and local point-and-click pathfinder in
  // a fixed (non-periodic) survey. No generated surface or world cache.
  class Gardener {
  public:
    explicit Gardener (const Survey&);
    void load (plan_position_t at, degrees_t, const Plan&);
    void proposals (const Plan&);
    bool walk (plan_position_t);
    bool place (Plant, bool sowing = false);
    void cancel ();
    Arrival advance (seconds_t dt, Steering);
    game::WalkerPose pose () const;
    position_t feet () const {
      return m_body.position ();
    }
    const mov::WalkingGround& ground () const {
      return m_ground;
    }
    const mov::TrunkField& obstacles () const {
      return m_obstacles;
    }
    const auto& route () const {
      return m_route;
    }
    auto goal () const {
      return m_goal;
    }
    const auto& pending () const {
      return m_plant;
    }
    bool busy () const {
      return m_goal || m_plant;
    }

  private:
    bool clear (position_t, position_t, meters_t radius) const;
    bool free_at (plan_position_t) const;
    bool follow (position_t);
    void step (seconds_t, Steering, Arrival&);

    const Survey& m_site;
    mov::WalkingGround m_ground;
    mov::TrunkField m_obstacles;
    std::vector<Plant> m_solids;
    game::Walker m_body;
    game::LocalRoute m_search;
    game::LocalRoute::Path m_route;
    std::optional<position_t> m_goal;
    std::optional<Plant> m_plant;
    bool m_sowing = false;
    seconds_t m_gesture = game::WalkerPose::pick_time;
    seconds_t m_still {};
    int m_attempts = 0;
  };
}
