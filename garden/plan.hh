#pragma once

#include "catalog.hh"
#include "sun.hh"

#include <moppe/spatial/footprint.hh>

#include <optional>

namespace moppe::garden {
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

  struct Proposal {
    bool operator== (const Proposal&) const = default;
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
    meters_t outlet {}, rise {};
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
      return tool (kind).use == Use::cover;
    }

    bool walkable () const {
      return tool (kind).use == Use::path || cover ();
    }

    bool roofed () const {
      return tool (kind).use == Use::building;
    }

    bool structure () const {
      return roofed () || kind == Kind::fence || kind == Kind::bench;
    }
    Building building (const Survey&) const;
    position_t top_sensor (const Survey&) const;

    bool woody () const {
      return tool (kind).use == Use::tree;
    }

    static Proposal make (Kind, plan_position_t);
    static Proposal measured (const Survey&, const Bed&);
    plan_position_t point (float u, float v) const;
    bool contains (plan_position_t) const;
    bool fits (const Survey&) const;
    std::string_view obstruction (const Survey&) const;
    bool on_clear_ground (const Survey& site) const {
      return obstruction (site).empty ();
    }
    bool round () const {
      return tool (kind).form == Form::round;
    }
    Proposal placed (plan_position_t point, bool snap) const;
    // Drag a run along its centreline, or draw opposite corners of a
    // rectangle in the orientation chosen with the rotation tool.
    Proposal
    stretched (plan_position_t start, plan_position_t end, bool snap) const;
    spatial::Footprint outline () const {
      return { spatial::PlanFrame::rotated (at, angle), width, depth };
    }
    spatial::Footprint footprint () const;
    std::optional<Tree> tree (const Survey&) const;
    void shadows (const Survey&, Shade&, int item) const;
  };

  struct Plan {
    std::vector<Proposal> items;

    std::optional<int> find (plan_position_t p) const;
    // A single placement rule for the pointer, live preview and commit.
    std::string_view
    conflict (const Survey&, const Proposal&, int except = -1) const;
    bool accepts (const Survey& s, const Proposal& p, int except = -1) const {
      return conflict (s, p, except).empty ();
    }
    std::optional<int> sow (const Proposal&);
    cubic_meters_t required (Covering) const;
    Shade shadows (const Survey& site) const;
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
