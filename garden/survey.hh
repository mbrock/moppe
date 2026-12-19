#pragma once

#include "parcel.hh"
#include "proposal.hh"

#include <moppe/gfx/math.hh>
#include <moppe/platform/picture.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/daylight.hh>
#include <moppe/shared/lawn.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/spatial/geometry.hh>

#include <cstdint>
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

  // Obstacles to walking may leave room for low planting underneath.
  struct Barrier : Segment {
    meters_t clearance;
    Barrier (plan_position_t a, plan_position_t b, meters_t gap = {})
        : Segment { a, b }, clearance (gap) {}
  };

  struct Platform {
    spatial::Footprint area;
    meters_t top;
  };

  // The axis joins the centres of the two ends of the footprint.
  // The vertical interval is in the same frame as the terrain.
  struct Fitting {
    Segment axis;
    meters_t depth, bottom, top;
    spatial::Footprint footprint () const;
    bool contains (plan_position_t) const;
  };

  // Surveyed joinery uses the same local +Z hinge frame as the yard.
  // A pair shares one latch and opens in opposite directions.
  struct Doorway {
    Segment sill;
    meters_t floor, height;
    radians_t turn;
    int count = 1;
    std::string name;

    game::SiteFrame hinge (int leaf = 0) const;
    meters_t width () const {
      return length (sill.b - sill.a) / count;
    }
    game::SiteFrame threshold () const;
    std::string model (int index) const;
  };

  struct Stairs {
    plan_position_t bottom, top;
    Fitting flight;
  };

  struct Interior {
    std::optional<Platform> floor, loft;
    std::optional<Stairs> stairs;
    std::vector<Fitting> upstairs;
    std::vector<Doorway> doors;
  };

  struct Tree {
    position_t foot;
    meters_t height, east_radius, north_radius, trunk_radius;
    std::string kind;
    bool local = false;
    bool evergreen () const {
      return kind == "spruce" || kind == "pine";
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
    position_t vertex (int x, int z) const {
      return at_height (point (x, z), samples[z * width + x] * u::m);
    }
    direction_t normal (int x, int z) const;
    direction_t plane_normal () const;
    plan_position_t limit (plan_position_t, meters_t inset = {}) const;
    struct Ring {
      int left {}, top {}, right {}, bottom {};
      bool operator() (int x, int z) const {
        return x < left || z < top || x >= right || z >= bottom;
      }
    };
    Ring cells (ParcelBounds) const;
    Ring outside (const Grid& finer) const;
  };

  using Triangle = std::array<Vec3, 3>;
  struct Building {
    game::SiteFrame frame;
    meters_t width {}, depth {}, eaves {}, rise {}, bottom {};
    std::string name;
    bool shed = false;
  };

  // One revision is immutable. It may stop at a single height field
  // or include registered scans, city meshes and measured objects.
  struct SurveySource {
    struct Detail {
      std::string file;
      bool roof = false, cloth = false, textured = true;
    };
    std::string revision;
    std::vector<std::string> grids;
    // Close details are separate from the surrounding buildings. The
    // on-screen cutaway, picking and printout all use these same layers.
    std::vector<Detail> details;
    std::string atlas;
    std::string horizontal, vertical, credit, note;
    std::string epsg;
    bool kalna = false;
    bool aerial = false, drone = false;
    bool photographs () const {
      return aerial || drone;
    }
    bool can_lift_roofs () const;
    std::string grid_columns () const;
    std::string level_column (std::string quantity) const;
    std::string level_unit () const;
  };

  struct Survey {
    struct Arrival {
      degrees_t heading, pitch;
      meters_t distance;
    };
    fs::path directory;
    std::string name;
    // Only the original, detached MOPPE_GARDEN study lacks an ID.
    // A project may acquire a survey without rebinding any layouts.
    std::string plot_id;
    SurveySource source;
    std::vector<Building> buildings;
    // Imported architecture already has its own mesh and shadow geometry.
    // Use these eaves only for the rainwater calculation.
    std::vector<Building> catchments;
    // Surfaces and furniture keep their catalogue shapes. Roofs and
    // trunks use the same survey geometry regardless of their source.
    std::vector<Proposal> hardscape;
    bool managed () const {
      return !plot_id.empty ();
    }
    bool planar () const {
      return source.grids.empty ();
    }
    bool accepts_posts () const {
      return managed () && !source.kalna;
    }
    fs::path assets () const {
      return source.revision.empty () ? directory
                                      : directory / "surveys" / source.revision;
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
    std::optional<Arrival> arrival;
    std::optional<plan_position_t> rear;
    std::string scan_date;
    Parcel parcel;
    std::vector<plan_position_t> path;
    std::vector<Grid> ground;
    // One byte per sample of the finest grid. Empty means natural turf
    // everywhere. The survey can leave drives, paving and bare rock clear.
    std::vector<game::lawn::Cover> turf;
    game::lawn::Cover grass (plan_position_t) const;
    // Bounds of the immutable samples, to clip long camera rays.
    std::optional<std::pair<meters_t, meters_t>> relief;
    std::vector<proportion_t> crossings (plan_position_t,
                                         plan_position_t) const;
    std::vector<Barrier> walls;
    std::vector<Fitting> fittings;
    std::vector<Platform> platforms;
    Interior interior;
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
    meters_t walking_level (plan_position_t) const;
    meters_t elevation (plan_position_t at) const {
      return level (at) + datum;
    }
    position_t on_ground (plan_position_t, meters_t rise = {}) const;
    std::optional<position_t> pick (position_t eye, direction_t ray) const;
    bool clear (plan_position_t, meters_t radius) const;
    std::vector<Triangle> imported_surfaces () const;
    std::vector<Triangle> fixed_surfaces () const;
    bool has_structures () const {
      return !buildings.empty () || !hardscape.empty () ||
             (!source.kalna && !parcel.boundary ().empty ());
    }
  };

  using Photo = platform::Picture;
  Photo read_photo (const fs::path&);
  render::IndexedMesh read_mesh (const fs::path&);
}
