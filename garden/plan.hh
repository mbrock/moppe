#pragma once

#include "sun.hh"

#include <moppe/spatial/footprint.hh>

#include <optional>

namespace moppe::garden {
  // Keep the numeric order of the stored design format.
  enum class Kind {
    bed,
    shrub,
    fruit,
    path,
    compost,
    barrel,
    hedge,
    clover,
    meadow
  };
  constexpr Kind kinds[] = { Kind::bed,   Kind::shrub,   Kind::fruit,
                             Kind::path,  Kind::compost, Kind::barrel,
                             Kind::hedge, Kind::clover,  Kind::meadow };
  std::string_view name (Kind);

  enum class Crop { soil, greens, carrots, tomatoes, berries };
  constexpr Crop crops[] = {
    Crop::soil, Crop::greens, Crop::carrots, Crop::tomatoes, Crop::berries
  };
  std::string_view name (Crop);

  enum class Covering { none, straw, leaves };
  constexpr Covering coverings[] = { Covering::none,
                                     Covering::straw,
                                     Covering::leaves };
  std::string_view name (Covering);

  struct Mulch {
    Covering material = Covering::none;
    meters_t thickness {};
    bool operator== (const Mulch&) const = default;
    bool present () const {
      return material != Covering::none;
    }
    bool valid () const;
  };

  struct Plant {
    Kind kind = Kind::bed;
    plan_position_t at {};
    meters_t width {}, depth {}, height {};
    degrees_t angle {};
    std::string label;
    Crop crop = Crop::soil;
    // A sowing on a surveyed bed borrows its geometry. A proposal
    // cannot move or reconstruct the existing boards.
    bool existing = false;
    Mulch mulch;
    // A zero override follows the original model as its height changes.
    meters_t outlet {};
    meters_t tap_height () const {
      return outlet == meters_t {} ? height * .21f : outlet;
    }

    // Inside the timber, before settling, ignoring plant stems.
    static constexpr auto rim = .042f * u::m;
    meters_t soil_width () const {
      return width - (existing ? .065f * u::m : 2 * rim);
    }
    meters_t soil_depth () const {
      return depth - (existing ? .066f * u::m : 2 * rim);
    }
    auto soil_area () const {
      return soil_width () * soil_depth ();
    }
    cubic_meters_t mulch_volume () const {
      return soil_area () * mulch.thickness;
    }

    bool cover () const {
      return kind == Kind::clover || kind == Kind::meadow;
    }

    bool walkable () const {
      return kind == Kind::path || cover ();
    }

    static Plant make (Kind, plan_position_t);
    static Plant measured (const Survey&, const Bed&);
    plan_position_t point (float u, float v) const;
    bool contains (plan_position_t) const;
    bool fits (const Survey&) const;
    std::string_view obstruction (const Survey&) const;
    bool on_clear_ground (const Survey& site) const {
      return obstruction (site).empty ();
    }
    bool round () const {
      return kind == Kind::barrel || kind == Kind::fruit || kind == Kind::shrub;
    }
    Plant placed (plan_position_t point, bool snap) const;
    // Drag a run along its centreline, or draw opposite corners of a
    // rectangle in the orientation chosen with the rotation tool.
    Plant
    stretched (plan_position_t start, plan_position_t end, bool snap) const;
    spatial::Footprint outline () const {
      return { spatial::PlanFrame::rotated (at, angle), width, depth };
    }
    spatial::Footprint footprint () const;
    std::optional<Tree> tree (const Survey&) const;
    void shadows (const Survey&, Shade&) const;
  };

  struct Plan {
    std::vector<Plant> items;

    std::optional<int> find (plan_position_t p) const;
    // A single placement rule for the pointer, live preview and commit.
    std::string_view
    conflict (const Survey&, const Plant&, int except = -1) const;
    bool accepts (const Survey& s, const Plant& p, int except = -1) const {
      return conflict (s, p, except).empty ();
    }
    std::optional<int> sow (const Plant&);
    cubic_meters_t required (Covering) const;
    Shade shadows (const Survey& site, int except = -1) const;
    void save (const Survey&, const fs::path& file) const;
    static Plan read (const Survey&, const fs::path& file);
  };

  class History {
  public:
    void remember (const Plan&);
    bool undo (Plan&);
    bool redo (Plan&);

  private:
    std::vector<Plan> m_back, m_forward;
  };
}
