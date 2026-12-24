#pragma once

#include "plumbing.hh"
#include "ride_render.hh"

#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/irrigation.hh>
#include <moppe/shared/local_route.hh>
#include <moppe/shared/walker_pose.hh>
#include <moppe/shared/yard.hh>

#include <array>
#include <map>

namespace moppe::garden {
  struct Steering {
    degrees_t heading {};
    int right = 0, forward = 0;
    bool run = false;
  };

  struct Arrival {
    std::optional<Proposal> placed;
    std::optional<Care> tended;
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
    Gardener (const Gardener&) = delete;
    Gardener& operator= (const Gardener&) = delete;
    void load (plan_position_t at, degrees_t, const Plan&);
    // Ground midpoints in car, bike, horse order.
    void parked (const std::array<game::SiteFrame, 3>&,
                 std::optional<Ride> active = {});
    bool step_off (plan_position_t, degrees_t);
    void proposals (const Plan&);
    bool walk (plan_position_t);
    bool hurry ();
    bool approach (const Proposal&);
    bool indoors () const;
    bool upstairs () const {
      return m_upstairs;
    }
    bool cutaway () const;
    bool climbing () const {
      return m_stair.has_value ();
    }
    bool show_loft () const;
    bool enter (int door, bool through);
    bool stairs ();
    const auto& doors () const {
      return m_doors;
    }
    game::SiteFrame leaf (int door, int panel) const;
    std::optional<int> door_hit (position_t eye, direction_t) const;
    bool stair_hit (position_t eye, direction_t) const;
    bool place (Proposal, bool sowing = false);
    void plantings (const Plan&);
    const CropBed* planting (plan_position_t) const;
    bool tend (const Proposal&, Care);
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
      return m_stair ? m_stair->position : m_body.position ();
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
      return m_goal || m_plant || m_task || m_passage || m_climb || m_stair ||
             m_water.gesture || door_moving ();
    }

  private:
    bool clear (position_t, position_t, meters_t radius) const;
    bool free_at (plan_position_t) const;
    bool follow (position_t);
    bool accessible () const;
    void update_doors ();
    void operate_door (Arrival&);
    bool begin_stair ();
    void climb (seconds_t dt);
    meters_t tread (plan_position_t) const;
    position_t walking_point (plan_position_t p) const;
    bool approach_side (const Proposal&, bool edge);
    bool try_next_side ();
    struct Passage {
      int door;
      bool through, opening;
      plan_position_t beyond;
      bool started = false;
    };
    bool m_upstairs = false;
    std::vector<game::YardDoor> m_doors;
    std::optional<Passage> m_passage;
    bool m_climb = false;
    std::optional<game::WalkerPose> m_stair;
    seconds_t m_stair_time {};
    bool door_moving () const;
    bool operate (const Chore&);
    void step (seconds_t, Steering, Arrival&);

    const Survey& m_site;
    mov::WalkingGround m_ground;
    mov::TrunkField m_obstacles;
    mov::TrunkField m_spray_obstacles;
    std::vector<spatial::Footprint> m_solids;
    std::vector<spatial::Footprint> m_parked;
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
    std::vector<plan_position_t> m_sides;
    std::optional<position_t> m_goal;
    std::optional<Proposal> m_plant;
    struct Planting {
      plan_position_t at;
      CropBed bed;
    };
    std::vector<Planting> m_plantings;
    std::optional<Care> m_care;
    game::play_time_t m_time {};
    bool m_sowing = false, m_fast = false;
    seconds_t m_gesture = game::WalkerPose::pick_time;
    seconds_t m_still {};
    std::optional<meters_t> m_best_gap;
    int m_attempts = 0;
  };
}
