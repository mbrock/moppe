#pragma once

#include "parcel.hh"
#include "proposal.hh"

#include <moppe/game/daylight.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/gfx/math.hh>
#include <moppe/platform/picture.hh>
#include <moppe/render/draw.hh>
#include <moppe/spatial/geometry.hh>

#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace moppe::garden {
  namespace fs = std::filesystem;

  using spatial::moved;

  struct Mark {
    plan_position_t at;
    std::string name;
  };

  // The axis joins the centres of the two ends of the footprint.
  // The vertical interval is in the same frame as the terrain.
  struct Fitting {
    Segment axis;
    meters_t depth, bottom, top;
    spatial::Footprint footprint () const;
    bool contains (plan_position_t) const;
  };

  struct Tree {
    position_t foot;
    meters_t height, east_radius, north_radius, trunk_radius;
    std::string kind;
    bool local = false;
    bool evergreen () const {
      return kind == "spruce";
    }
  };

  // Heights are relative to the same vertical datum as the roofs. Each
  // grid includes its last row and column, even at a resolution change.
  struct Grid {
    plan_position_t first;
    meters_t spacing {};
    int width = 0, height = 0;
    std::vector<float> samples;

    static Grid read (const fs::path&);
    std::optional<meters_t> sample (plan_position_t) const;
    plan_position_t point (int x, int z) const;
    direction_t plane_normal () const;
    plan_position_t limit (plan_position_t, meters_t inset = {}) const;
  };

  using Triangle = std::array<Vec3, 3>;
  struct Building {
    game::SiteFrame frame;
    meters_t width {}, depth {}, eaves {}, rise {}, bottom {};
    std::string name;
    bool shed = false;
  };

  struct Survey {
    fs::path directory;
    std::string name;
    // The original MOPPE_GARDEN format is the measured Kalna study.
    // Local plots have a stable identity independent of their title.
    std::string plot_id;
    std::vector<Building> buildings;
    // Surfaces and furniture keep their catalogue shapes. Roofs and
    // trunks use the same survey geometry regardless of their source.
    std::vector<Proposal> hardscape;
    bool local_plot () const {
      return !plot_id.empty ();
    }
    plan_position_t spawn () const {
      return start;
    }

    using coordinate_t = mp_units::quantity<si::metre, double>;
    struct GridPoint {
      coordinate_t east, north;
    };
    // Report coordinates are grid east and north in metres. The +Z
    // drawing axis points south. Convergence rotates the solar frame.
    GridPoint coordinates (plan_position_t p) const {
      return { east + x_of (p), north - z_of (p) };
    }
    coordinate_t east {}, north {};
    meters_t datum {};
    degrees_t latitude {}, longitude {}, convergence {};
    game::CivilClock clock;
    plan_position_t start {}, scan_focus {};
    std::optional<plan_position_t> rear;
    std::string scan_date;
    Parcel parcel;
    std::vector<plan_position_t> path;
    std::vector<Grid> ground;
    std::vector<Segment> walls;
    std::vector<Fitting> fittings;
    std::vector<Tree> trees;
    std::vector<Mark> marks, landmarks;
    // Measured fittings that supersede individual game assets.
    std::set<std::string> places;
    game::KalnaSite yard;
    // A project may override this shared hose in an individual layout.
    meters_t hose_length = game::WaterService {}.hose_length;

    static Survey load (const fs::path&);
    void add_solid (Fitting);
    void add_building (Building);
    meters_t level (plan_position_t) const;
    meters_t elevation (plan_position_t at) const {
      return level (at) + datum;
    }
    position_t on_ground (plan_position_t, meters_t rise = {}) const;
    std::optional<position_t> pick (position_t eye, direction_t ray) const;
    bool clear (plan_position_t, meters_t radius) const;
    std::vector<Triangle> fixed_surfaces () const;
    bool has_structures () const {
      return !buildings.empty () || !hardscape.empty () ||
             !parcel.boundary ().empty ();
    }
  };

  using Photo = platform::Picture;
  Photo read_photo (const fs::path&);
  render::IndexedMesh read_mesh (const fs::path&);
}
