#ifndef MOPPE_GAME_DIRECTIONS_HH
#define MOPPE_GAME_DIRECTIONS_HH

#include <moppe/terrain/roads.hh>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct Fingerpost;
  struct PostGraph;

  inline bool hiking_path (const terrain::Road& road) {
    return road.kind == terrain::Road::Kind::Footpath ||
           road.tier == terrain::WayTier::Trail ||
           road.tier == terrain::WayTier::FaintPath;
  }

  inline bool road_for_driving (const terrain::Road& road) {
    return !hiking_path (road) && road.abandoned <= age_t {};
  }

  // A board is expanded only while someone is reading its post. The
  // chosen line can outlive that reading, in a map or a driver's hands.
  struct PostedRoute {
    struct Section {
      terrain::WayTier tier;
      bool trail;
      bool abandoned;
      bool gap;
      bool paved;
      meters_t end {}; // distance along the traced line to its far end
      bool driveway = false;
    };
    enum class Turn { left, right, straight };
    struct Exit {
      std::size_t edge;
      bool reverse;
      std::optional<std::size_t> place;
      bool operator== (const Exit&) const = default;
    };
    struct Junction {
      Turn turn;
      meters_t distance {};
      plan_position_t at {};
      std::optional<Exit> exit {}, back {};
    };
    std::string name;
    meters_t distance {};
    // Straight-line distance from the last safe road point to the pin.
    meters_t walk {};
    plan_position_t place {};
    plan_direction_t bearing = plan_unit_direction (Vec2 (1.f, 0.f));
    // Unwrapped from the junction, in travel order. Sections[i] runs
    // from points[i] to points[i+1], also at a turn between two roads.
    terrain::Road line;
    std::vector<Section> sections;
    // In travel order, with distances measured from the first point.
    std::vector<Junction> junctions;
    struct Turnoff {
      std::size_t place, section;
      plan_position_t at;
      meters_t station, miss, right {};
    };
    std::optional<Turnoff> turnoff (std::size_t place_index,
                                    plan_position_t pin,
                                    plan_extent_t period) const;
    bool trail = false, abandoned = false, broken = false;
    bool club_trail = false;
    bool water = false;
    std::size_t bridges = 0;

    bool rideable () const {
      return (!trail || club_trail) && !abandoned && !broken &&
             !sections.empty ();
    }

    // A continuous site path has been surveyed for the walker. A road
    // itinerary containing stretches of trail does not promise that.
    bool walkable () const {
      return trail && line.kind == terrain::Road::Kind::Footpath &&
             line.points.size () >= 2 && !abandoned && !broken;
    }

    struct TrailEntry {
      plan_displacement_t shift;
      plan_position_t ahead;
      std::size_t next;
      meters_t miss;
      meters_t remaining;
    };
    std::optional<TrailEntry> join_trail (plan_position_t here,
                                          plan_extent_t period) const;

    bool finishes_on_foot () const {
      return walk > 30.f * u::m;
    }

    struct Bounds {
      meters_t left, right, top, bottom;
      void include (plan_position_t p);
      plan_position_t middle () const;
    };
    Bounds bounds () const;
    std::string length_label () const;
    std::string compass () const;
    std::string surface () const;
    std::string description () const;
    std::string ride_label () const;
    std::string walk_label () const;
    std::string last_stretch () const;
    bool detour = false;
  };

  struct Directions {
    using Way = std::shared_ptr<const PostedRoute>;
    std::vector<Way> ways;
    bool riding = false;
    Way path () const {
      return ways.size () == 1 && ways.front ()->walkable () ? ways.front ()
                                                             : nullptr;
    }
  };

  // A pin can be useful on foot, on a mountain or across a lake even
  // when the road network has no route there.
  struct DrivePlan {
    enum Status {
      found,
      already_here,
      off_network,
      no_road,
      disconnected,
      no_water
    };
    Status status = no_road;
    Directions::Way route;
    const char* explanation () const;
  };

  std::vector<PostedRoute::Exit> exits (const PostGraph&,
                                        const terrain::RoadNetwork&,
                                        const PostedRoute::Junction&);
  Directions::Way take_exit (const PostGraph&,
                             const terrain::RoadNetwork&,
                             plan_extent_t period,
                             const PostedRoute&,
                             const PostedRoute::Junction&,
                             PostedRoute::Exit,
                             plan_position_t destination,
                             std::string name);

  struct WorldGround;
  DrivePlan plan_water (const WorldGround& ground,
                        plan_position_t from,
                        plan_position_t pin,
                        std::string name);
  Directions::Way water_path (std::span<const plan_position_t> points,
                              std::string name,
                              plan_extent_t period);

  // A map tap hits a drivable road within the given radius, in the
  // same image as the tap. Connectivity still belongs to plan_drive.
  [[nodiscard]] std::optional<plan_position_t>
  snap_road (const PostGraph&,
             const terrain::RoadNetwork&,
             plan_extent_t period,
             plan_position_t at,
             meters_t radius);

  DrivePlan plan_drive (const PostGraph&,
                        const terrain::RoadNetwork&,
                        plan_extent_t period,
                        plan_position_t rider,
                        plan_position_t destination,
                        std::string name,
                        bool detour = false,
                        const PostedRoute* approach = nullptr);

  std::shared_ptr<const Directions>
  read_post (const Fingerpost&,
             const terrain::RoadNetwork&,
             std::span<const std::string> names,
             plan_extent_t period,
             bool riding,
             const PostGraph* graph = nullptr,
             plan_position_t rider = {});
}

#endif
