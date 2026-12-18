#pragma once

#include "sun.hh"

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
    bool on_clear_ground (const Survey&) const;
    Plant footprint () const;
    bool overlaps (const Plant&) const;
    std::optional<Tree> tree (const Survey&) const;
    void shadows (const Survey&, Shade&) const;
  };

  struct Plan {
    std::vector<Plant> items;

    std::optional<int> find (plan_position_t p) const;
    bool accepts (const Survey&, const Plant&, int except = -1) const;
    std::optional<int> sow (const Plant&);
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
