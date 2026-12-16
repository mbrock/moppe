#ifndef MOPPE_GAME_DIRECTIONS_HH
#define MOPPE_GAME_DIRECTIONS_HH

#include <moppe/terrain/roads.hh>

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct Fingerpost;

  // A board is expanded only while someone is reading its post. The
  // chosen line can outlive that reading, in a map or a driver's hands.
  struct PostedRoute {
    struct Section {
      terrain::WayTier tier;
      bool trail;
      bool abandoned;
      bool gap;
      bool paved;
    };
    std::string name;
    meters_t distance {};
    plan_position_t place {};
    plan_direction_t bearing = plan_unit_direction (Vec2 (1.f, 0.f));
    // Unwrapped from the junction, in travel order. Sections[i] runs
    // from points[i] to points[i+1], also at a turn between two roads.
    terrain::Road line;
    std::vector<Section> sections;
    bool trail = false, abandoned = false, broken = false;
    std::size_t bridges = 0;

    bool rideable () const {
      return !trail && !abandoned && !broken && !sections.empty ();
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
  };

  struct Directions {
    using Way = std::shared_ptr<const PostedRoute>;
    std::vector<Way> ways;
    bool riding = false;
  };

  std::shared_ptr<const Directions>
  read_post (const Fingerpost&,
             const terrain::RoadNetwork&,
             std::span<const std::string> names,
             plan_extent_t period,
             bool riding);
}

#endif
