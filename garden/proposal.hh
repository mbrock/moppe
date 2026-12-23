#pragma once

#include "catalog.hh"

#include <moppe/spatial/footprint.hh>

#include <optional>
#include <string>

namespace moppe::garden {
  struct Bed;
  struct Building;
  class Shade;
  struct Survey;
  struct Tree;

  enum class Crop { soil, greens, carrots, tomatoes, berries, sisters };
  constexpr Crop crops[] = { Crop::soil,     Crop::greens,  Crop::carrots,
                             Crop::tomatoes, Crop::berries, Crop::sisters };
  std::string_view name (Crop);

  enum class Covering { none, straw, leaves };
  constexpr int mulch_depths_cm[] = { 2, 5, 8 };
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

  // Board thickness follows the physical box. Clearing a crop or
  // installing a planned bed on site must not change its usable area.
  struct BedBoards {
    meters_t end, side;
    bool operator== (const BedBoards&) const = default;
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
    BedBoards boards { rim, rim };
    meters_t soil_width () const {
      return width - 2 * boards.end;
    }
    meters_t soil_depth () const {
      return depth - 2 * boards.side;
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
      return roofed () || kind == Kind::fence || kind == Kind::bench ||
             fixture ();
    }
    Building building (const Survey&) const;
    position_t top_sensor (const Survey&) const;

    bool woody () const {
      return tool (kind).use == Use::tree;
    }

    static Proposal make (Kind, plan_position_t);
    static Proposal measured (const Survey&, const Bed&);
    Bed bed (const Survey&) const;
    bool site_feature () const {
      return garden::site_feature (kind) && !existing && crop == Crop::soil &&
             !mulch.present ();
    }
    plan_position_t point (float u, float v) const;
    bool contains (plan_position_t) const;
    bool valid_model () const;
    bool fits (const Survey&) const;
    bool overlaps (const Proposal&) const;
    std::string_view obstruction (const Survey&) const;
    bool on_clear_ground (const Survey& site) const {
      return obstruction (site).empty ();
    }
    bool fixture () const {
      return tool (kind).form == Form::fixture;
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
}
