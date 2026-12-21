#ifndef MOPPE_GAME_TRIP_PLANNER_HH
#define MOPPE_GAME_TRIP_PLANNER_HH

#include <moppe/game/directions.hh>
#include <moppe/game/doing.hh>

#include <memory>
#include <optional>

namespace moppe::game {
  // A proposal belongs to a pin and a seat. A road accepted earlier
  // keeps guiding its vehicle while this one is being considered.
  struct Destination {
    plan_position_t at, from;
    std::string name;
    std::optional<Machine> vehicle;
    DrivePlan plan;
    Directions::Way walk;
  };

  using RoutePreview = std::shared_ptr<const Destination>;

  class TripPlanner {
  public:
    TripPlanner ();
    ~TripPlanner ();

    // No invitation for a passive marker. A pin dropped by the player
    // can still offer a ride even when the location has no name.
    void update (const PostGraph& graph,
                 const terrain::RoadNetwork& roads,
                 plan_extent_t period,
                 plan_position_t here,
                 Doing mode,
                 const std::optional<plan_position_t>& pin,
                 const std::optional<std::string>& name,
                 bool refresh = false,
                 Directions::Way path = {},
                 const WorldGround* water = nullptr);

    RoutePreview current () const;
    enum class Answer { ride, walk, remove };
    bool reply (const RoutePreview& seen, Answer);
    void withdraw ();

  private:
    struct Play;
    std::unique_ptr<Play> m_play;
  };
}

#endif
