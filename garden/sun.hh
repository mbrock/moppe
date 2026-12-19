#pragma once

#include "calendar.hh"
#include "survey.hh"

#include <memory>
#include <stop_token>

namespace moppe::garden {
  game::SkyReading sky_at (const Survey& site, Date date, hours_t hour);
  degrees_t altitude (direction_t ray);
  degrees_t azimuth (const Survey&, direction_t ray);

  // The same envelopes drive both the rendered trees and the solar study.
  struct Crown {
    position_t centre;
    displacement_t radii;
  };
  std::array<Crown, 3> crowns (const Tree& tree);

  enum class Block : std::uint8_t {
    clear,
    night,
    building,
    structure,
    trunk,
    leaves,
    ground,
    proposal
  };
  std::string_view name (Block);

  struct Visibility {
    bool foliage = true;
    bool buildings = true;
    bool proposed = true;
    // Transient cutaways affect the cursor and walk camera only.
    bool open_store = false;
    bool lift_roofs = false;
    // Ignore one proposal when measuring sun at the top of that item.
    // The full index remains read-only and reusable by the other sensors.
    int except = -1;
  };
  enum class Cover : std::uint8_t { fixed, store, roof, store_roof };

  struct Hit {
    Block kind = Block::clear;
    meters_t distance {};
    int item = -1;
  };

  struct Bed {
    position_t soil;
    meters_t width, depth;
    degrees_t angle;
    // The first survey recorded narrower end grain and side boards.
    BedBoards boards { .0325f * u::m, .033f * u::m };
    spatial::Footprint footprint () const;
    bool contains (plan_position_t) const;
    plan_position_t probe (int column, int row) const;
  };

  // Immutable once indexed. Each worker traces the exact same triangles.
  class Shade {
  public:
    void triangle (const Triangle&, Block, Cover = Cover::fixed, int item = -1);
    void tree (const Tree&, int item = -1);
    void surroundings (const Survey&);
    // Soil is distinct from bare earth in a raised bed. A sensor placed
    // under the rim or inside its box would report spurious shade.
    void bed (Bed);
    std::span<const Bed> beds () const {
      return m_beds;
    }
    const Bed* bed_at (plan_position_t, meters_t tolerance = {}) const;
    // Select the solid surface below a cursor even when pointing down.
    // Leaves are intentionally transparent for ground actions.
    Hit pick (position_t, direction_t, Visibility = {}) const;
    meters_t soil (plan_position_t, meters_t ground) const;
    void index ();
    Hit first (position_t, direction_t, Visibility) const;
    bool lit (position_t, direction_t, Visibility) const;

  private:
    // Compact untyped storage for the ray kernel. Distances are local
    // metres. Each leaf holds triangles or inverse ellipsoid radii.
    struct Shape {
      Vec3 a, b, c;
      Block kind;
      bool ellipsoid;
      bool deciduous = false;
      Cover cover = Cover::fixed;
      int item = -1;
    };
    struct Bounds {
      Vec3 lo, hi;
    };
    struct Node {
      Bounds box;
      int start, count, right;
    };
    std::vector<Shape> m_shapes;
    std::vector<Bed> m_beds;
    std::vector<Node> m_nodes;
    void crown (const Crown&, Block, int item);
    int split (int start, int count);
    Hit trace (position_t,
               direction_t,
               Visibility,
               bool nearest,
               bool cursor = false) const;
  };

  inline constexpr auto step_time = .25f * si::hour;
  inline constexpr auto sensor_height = .15f * si::metre;
  position_t sensor_at (const Survey&,
                        const Shade&,
                        plan_position_t,
                        Visibility,
                        const Shade* proposals = nullptr);
  struct SunDay {
    std::array<direction_t, 96> rays;
    SunDay (const Survey&, Date);
    hours_t daylight () const;
    hours_t at (const Shade&,
                position_t,
                Visibility,
                const Shade* proposals = nullptr) const;
  };

  struct LightDay {
    std::array<Block, 96> sky;
    hours_t direct () const;
  };

  // The chosen day and twelve comparable, seasonally adjusted days.
  // Each interval records what intercepts the ray nearest the sensor.
  struct LightStudy {
    position_t sensor;
    LightDay today;
    std::array<LightDay, 12> months;
    hours_t with_city, without_city;
    struct BedRange {
      hours_t least, most;
    };
    std::optional<BedRange> bed;
    struct Change {
      hours_t today;
      std::array<hours_t, 12> months;
    };
    std::optional<Change> change;
  };
  LightStudy study_light (const Survey&,
                          const Shade& world,
                          const Shade& proposals,
                          plan_position_t,
                          Date,
                          Visibility,
                          const Shade* previous = nullptr);

  struct Cell {
    position_t point;
    hours_t sun {};
    hours_t change {};
    meters_t previous_soil {};
  };
  struct SunArea {
    square_meters_t six_hours {}, lost {}, gained {};
  };
  struct SunMap {
    struct Soil {
      Bed bed;
      bool measured;
      std::array<Cell, 9> readings {};
    };
    Date date {};
    Visibility visibility;
    meters_t step {};
    std::vector<Cell> cells;
    bool comparing = false;
    SunArea area;
    std::vector<Soil> beds;
    fs::path save (const Survey&,
                   const fs::path& directory,
                   std::string_view current = {},
                   std::string_view reference = {}) const;
  };
  // One sampler serves the desktop workers and the page's animation loop.
  // Disjoint ranges can run concurrently. Keep the site and shades alive
  // and unchanged until the last batch has finished.
  class SunSampler {
  public:
    SunSampler (const Survey&,
                const Shade&,
                Date,
                Visibility,
                meters_t,
                const Shade* proposals,
                const Shade* previous);
    std::size_t size () const;
    void sample (std::size_t first, std::size_t last, std::stop_token = {});
    SunMap finish () &&;

  private:
    const Survey& m_site;
    const Shade& m_world;
    const Shade* m_proposals;
    const Shade* m_previous;
    SunDay m_day;
    SunMap m_map;
  };

  SunMap sample_day (const Survey&,
                     const Shade&,
                     Date,
                     Visibility,
                     meters_t,
                     const Shade* proposals = nullptr,
                     std::stop_token cancel = {},
                     const Shade* previous = nullptr);
}
