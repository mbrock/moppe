#pragma once

#include <moppe/game/daylight.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>

#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace moppe::garden {
  namespace fs = std::filesystem;

  inline position_t moved (position_t p, displacement_t d) {
    return at_height (plan (p) + plan (d), y_of (p) + y_of (d));
  }

  struct Mark {
    plan_position_t at;
    std::string name;
  };

  struct Segment {
    plan_position_t a, b;
    bool touches (plan_position_t, meters_t radius) const;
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
  };

  using Triangle = std::array<Vec3, 3>;
  struct ParcelBounds {
    plan_position_t lo, hi;
    meters_t width () const {
      return x_of (hi - lo);
    }
    meters_t depth () const {
      return z_of (hi - lo);
    }
    plan_position_t centre () const {
      return lo + (hi - lo) / 2;
    }
  };

  struct Building {
    game::SiteFrame frame;
    meters_t width {}, depth {}, eaves {}, rise {}, bottom {};
    std::string name;
  };

  struct Survey {
    fs::path directory;
    std::string name;
    // The original MOPPE_GARDEN format is the measured Kalna study.
    // Local plots have a stable identity independent of their title.
    std::string plot_id;
    std::vector<Building> buildings;
    bool local_plot () const {
      return !plot_id.empty ();
    }
    plan_position_t spawn () const {
      return local_plot () ? rear : plan_position (1.1f, 13.2f);
    }

    using coordinate_t = mp_units::quantity<si::metre, double>;
    coordinate_t east {}, north {};
    meters_t datum {};
    degrees_t latitude {}, longitude {}, convergence {};
    game::CivilClock clock;
    plan_position_t gate {}, rear {}, scan_focus {};
    std::string scan_date;
    std::vector<plan_position_t> parcel;
    std::vector<plan_position_t> path;
    std::vector<Grid> ground;
    std::vector<Segment> walls;
    std::vector<Fitting> fittings;
    std::vector<Tree> trees;
    std::vector<Mark> marks, landmarks;
    // Measured fittings that supersede individual game assets.
    std::set<std::string> places;
    game::KalnaSite yard;

    static Survey load (const fs::path&);
    void add_solid (Fitting);
    ParcelBounds bounds () const;
    square_meters_t area () const;
    bool contains (plan_position_t) const;
    meters_t level (plan_position_t) const;
    position_t on_ground (plan_position_t, meters_t rise = {}) const;
    std::optional<position_t> pick (position_t eye, direction_t ray) const;
    bool clear (plan_position_t, meters_t radius) const;
    std::vector<Triangle> roofs () const;
  };

  struct Photo {
    int width, height;
    std::vector<std::uint8_t> rgb;
  };
  Photo read_photo (const fs::path&);
  render::IndexedMesh read_mesh (const fs::path&);
}
