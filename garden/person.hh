#pragma once

#include "plumbing.hh"

#include <moppe/game/frame_view.hh>
#include <moppe/game/irrigation.hh>
#include <moppe/game/local_route.hh>
#include <moppe/game/yard.hh>
#include <moppe/mov/ground_contact.hh>

#include <map>

namespace moppe::garden {
  struct Steering {
    degrees_t heading {};
    int right = 0, forward = 0;
    bool run = false;
  };

  struct Arrival {
    std::optional<Proposal> placed;
    bool blocked = false;
    bool sowing = false;
  };

  struct Chore {
    Station station;
    game::irrigation::Target target;
    bool door = false;
    bool opening = false;

    int id () const;
    std::string_view label (game::WaterService) const;
  };

  // Landed water in a 20 cm grid. Volumes on bed soil are also counted
  // exactly at impact, independent of how the grid cuts across the beds.
  struct Watering {
    static constexpr auto spacing = .2f * u::m;
    static constexpr auto litre = .001f * u::m * u::m * u::m;
    using Cell = std::pair<int, int>;
    std::map<Cell, cubic_meters_t> ground;
    std::vector<std::pair<plan_position_t, cubic_meters_t>> beds;
    cubic_meters_t landed {}, in_beds {};
    void record (plan_position_t, cubic_meters_t, const Bed*);
    cubic_meters_t on (const Bed&) const;
    static plan_position_t centre (Cell);
  };

  // The door latch and a set-down button supplement the fixtures.
  using Chores = game::ActionList<Chore, game::irrigation::max_targets + 2>;

  // The actual on-foot character and local point-and-click pathfinder in
  // a fixed (non-periodic) survey. No generated surface or world cache.
  class Gardener {
  public:
    explicit Gardener (const Survey&);
    void load (plan_position_t at, degrees_t, const Plan&);
    void proposals (const Plan&);
    bool walk (plan_position_t);
    bool place (Proposal, bool sowing = false);
    void cancel ();
    Arrival advance (seconds_t dt, Steering);
    Chores tasks () const;
    Chores task_buttons () const {
      return m_water.gesture ? m_before_use : tasks ();
    }
    std::optional<Chore> nearby () const;
    bool use (int id);
    bool put_down ();
    void flow (seconds_t,
               const game::irrigation::Input&,
               const Shade&,
               const Shade& proposed);
    const Watering& watering () const {
      return m_delivery;
    }
    const auto& chore () const {
      return m_task;
    }
    bool within_hose (plan_position_t) const;
    bool at_store () const;
    game::WalkerPose pose () const;
    const game::Waterworks& supply () const {
      return m_supply;
    }
    const game::Irrigation& water () const {
      return m_water;
    }
    const game::YardPlay& yard () const {
      return m_yard;
    }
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
      return m_goal || m_plant || m_task || m_water.gesture || door_moving ();
    }

  private:
    bool clear (position_t, position_t, meters_t radius) const;
    bool free_at (plan_position_t) const;
    bool follow (position_t);
    bool accessible () const;
    bool door_moving () const;
    bool operate (const Chore&);
    void step (seconds_t, Steering, Arrival&);

    const Survey& m_site;
    mov::WalkingGround m_ground;
    mov::TrunkField m_obstacles;
    mov::TrunkField m_spray_obstacles;
    std::vector<spatial::Footprint> m_solids;
    game::Walker m_body;
    game::Waterworks m_supply;
    game::Irrigation m_water;
    Watering m_delivery;
    std::optional<Chore> m_task;
    Chores m_before_use;
    std::optional<position_t> m_aim;
    game::YardPlay m_yard;
    game::LocalRoute m_search;
    game::LocalRoute::Path m_route;
    std::optional<position_t> m_goal;
    std::optional<Proposal> m_plant;
    bool m_sowing = false;
    seconds_t m_gesture = game::WalkerPose::pick_time;
    seconds_t m_still {};
    int m_attempts = 0;
  };
}
