#ifndef MOPPE_GAME_TRAILHEAD_BASE_HH
#define MOPPE_GAME_TRAILHEAD_BASE_HH

// The trailhead homestead and engineered world landmarks:
// - At the trailhead spawn: a walkable little Swedish cottage.
// - On a roadside shoulder: the five-bay timber workshop and Programming
//   House with its three radars (fallback at the trailhead).
// - Country road: the fire bay and its rescue lane (fallback at trailhead).
// - Out in the world: a bush airfield (graded asphalt runway + helipad for the
//   propeller plane and helicopter), remote Survey Shuttle and NASA LC-39A
//   launch complexes, and cleared thematic natural glades (logging landing,
//   highland bowl, mossy forest clearing, and high sanctuary ridge).
// Every built structure stands on a balanced cut-and-fill GradingPad with solid
// walls, piers, lintels, roofs, and level floor slabs.

#include <moppe/game/chase_camera.hh>
#include <moppe/game/machine.hh>
#include <moppe/game/places.hh>
#include <moppe/game/station_render.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/route_graph.hh>
#include <moppe/terrain/site_earthworks.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace moppe::game {
  class StructureShading;

  struct GaragePlan {
    position_t at {};
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    meters_t floor_height = 0.06f * u::m;
    // Where the fire truck parks inside the bay, facing out through the door.
    position_t bay_spot {};
    // Bright red alarm box mounted beside the bay doorway.
    position_t alarm_box {};
    // Road centre to the lip of the forecourt, empty at a fallback bay.
    std::vector<plan_position_t> driveway;
    bool valid = false;
  };

  // The workshop, offices, staircase and radars share one terrace.
  struct VehicleGaragePlan {
    static constexpr std::size_t bay_count = 5;
    position_t at {};
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    meters_t floor_height = 0.06f * u::m;
    std::array<Machine, bay_count> bay_machines { Machine::tractor,
                                                  Machine::jeep,
                                                  Machine::caddy,
                                                  Machine::rally_car,
                                                  Machine::pickup };
    std::array<position_t, bay_count> bay_spots {};
    // Road first, then the forecourt. The sighting is from a public
    // road within range of the centre dish. Both empty at the trailhead.
    std::vector<plan_position_t> driveway;
    std::optional<plan_position_t> viewpoint;
    bool valid = false;
  };

  struct LittleHousePlan {
    // Inside the level apron: outside it, the bank can bury the stone.
    static inline const displacement_t gate_stone =
      displacement (2.55f * u::m, .28f * u::m, 5.55f * u::m);
    Building building { .kind = Building::Kind::house };
    position_t chimney_top {};
    bool valid = false;
  };

  struct HelipadPlan {
    position_t at {};
    direction_t forward = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    meters_t radius = 6.0f * u::m;
    meters_t deck_height = 0.10f * u::m;
    position_t windsock_top {};
    bool valid = false;
  };

  struct RunwayPlan {
    static constexpr std::size_t stations = 25;
    position_t start {};
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    meters_t length = 80.0f * u::m;
    meters_t half_width = 5.5f * u::m;
    meters_t deck_height = 0.08f * u::m;
    // +1 if the airfield helipad sits on the +left side of the runway, -1 on
    // the right.
    int taxiway_side = 1;
    // Linear graded asphalt deck elevations at stations 0..24 along length.
    std::array<meters_t, stations> profile {};
    // Where the propeller plane parks at the threshold, lined up for takeoff.
    position_t plane_spot {};
    bool valid = false;
  };

  // Remote concrete launch pad with gantry tower (Survey Shuttle or LC-39A).
  struct LaunchSitePlan {
    position_t at {};
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    meters_t half_extent = 9.5f * u::m;
    meters_t deck_height = 0.08f * u::m;
    position_t pad_spot {};
    bool valid = false;
  };

  struct TrailheadBasePlan {
    // Fire station, radar workshop and little house.
    GaragePlan garage;
    VehicleGaragePlan vehicle_garage;
    LittleHousePlan house;
    // Remote bush airfield (graded runway + helipad).
    RunwayPlan runway;
    HelipadPlan helipad;
    // Remote orbital launch complexes.
    LaunchSitePlan launch_site;
    LaunchSitePlan nasa_site;
    // Fire rescue cutscene staging spot beside the fire garage's driveway.
    position_t harvester_spot {};
    direction_t harvester_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_harvester_spot = false;
    // Remote thematic natural clearings (forest logging landing, highland bowl,
    // mossy forest glade, high sanctuary/ridge clearing).
    position_t logging_spot {};
    direction_t logging_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_logging_spot = false;
    position_t timber_spot {};
    direction_t timber_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_timber_spot = false;
    position_t monster_spot {};
    direction_t monster_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_monster_spot = false;
    // Cut-and-fill earthworks pads backing every engineered structure above.
    terrain::SiteEarthworks earthworks;
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };

  // True when `at` stays clear of the trailhead structures, airfield, launch
  // pads, and driveways by at least `margin`.
  [[nodiscard]] bool clear_of_trailhead_base (const TrailheadBasePlan& base,
                                              const position_t& at,
                                              meters_t margin = 6.0f * u::m);

  // Fire station garage interior dimensions in its local frame (x left, y up,
  // z forward out of the bay door).
  inline constexpr meters_t garage_half_width = 3.8f * u::m;
  inline constexpr meters_t garage_half_depth = 5.1f * u::m;
  inline constexpr meters_t garage_wall_height = 4.0f * u::m;
  inline constexpr meters_t garage_bay_half_width = 2.25f * u::m;
  inline constexpr meters_t garage_bay_height = 3.65f * u::m;

  // Compact 5-bay workshop dimensions in its local frame.
  inline constexpr meters_t vehicle_garage_bay_width = 4.6f * u::m;
  inline constexpr meters_t vehicle_garage_half_width =
    0.5f * static_cast<float> (VehicleGaragePlan::bay_count) *
    vehicle_garage_bay_width;
  inline constexpr meters_t vehicle_garage_half_depth = 4.8f * u::m;
  inline constexpr meters_t vehicle_garage_wall_height = 3.6f * u::m;
  inline constexpr meters_t vehicle_garage_ridge_height = 5.6f * u::m;
  inline constexpr meters_t vehicle_garage_apron_depth = 5.5f * u::m;

  // Second-story Programming House (coding & mission-control loft) perched
  // directly above the workshop, topped with 3 rotating radars.
  inline constexpr meters_t programming_house_floor_y = 3.88f * u::m;
  inline constexpr meters_t programming_house_wall_height = 3.12f * u::m;
  inline constexpr meters_t programming_house_roof_y =
    programming_house_floor_y + programming_house_wall_height;
  inline constexpr meters_t programming_house_roof_deck_y =
    programming_house_roof_y + 0.26f * u::m;
  inline constexpr meters_t programming_house_half_width = 10.8f * u::m;
  inline constexpr meters_t programming_house_half_depth = 4.55f * u::m;
  inline constexpr meters_t programming_house_balcony_front_z = 5.95f * u::m;
  inline constexpr std::array<meters_t, 3> programming_house_radar_x {
    -7.1f * u::m,
    0.0f * u::m,
    7.1f * u::m,
  };
  inline constexpr meters_t programming_house_radar_z = -0.35f * u::m;

  // Local x centre of bay `col` (0..4) in the workshop.
  [[nodiscard]] inline meters_t vehicle_garage_bay_x (std::size_t col) {
    return -vehicle_garage_half_width +
           (0.5f + static_cast<float> (col)) * vehicle_garage_bay_width;
  }

  // Frame matrix for any structure standing on `at` facing `forward` on the
  // level: +x to its left, +y up, +z forward.
  [[nodiscard]] Mat4 structure_frame (const position_t& at,
                                      const direction_t& forward);

  // Plans the trailhead homestead, remote bush airfield, launch complexes,
  // thematic vehicle clearings, and their cut-and-fill SiteEarthworks pads.
  [[nodiscard]] TrailheadBasePlan
  plan_trailhead_base (const PlaceGround& ground,
                       const position_t& spawn,
                       const direction_t& trail_heading,
                       const terrain::ElevationField& water_sheet = {},
                       const PlacesPlan* places = nullptr,
                       const terrain::RouteGraph* routes = nullptr);

  // Registers tree/boulder clearings for every structure, runway, launch pad,
  // and thematic glade in `places.clearings` before forest/boulder streaming.
  void append_base_clearings (const TrailheadBasePlan& base,
                              PlacesPlan& places);

  // Surface elevation along the runway's graded centerline profile at `z`
  // metres from the start threshold.
  [[nodiscard]] meters_t runway_elevation_at (const RunwayPlan& rw, meters_t z);

  // Walkable/drivable concrete or asphalt floor elevation atop any built
  // structure slab (garages, cottage, helipad, runway, launch complexes).
  [[nodiscard]] std::optional<terrain::SurfaceElevation>
  base_floor_at (const TrailheadBasePlan& base, const plan_position_t& at);

  // Interior camera confinement rooms for the garages and little house.
  [[nodiscard]] std::vector<IndoorRoom>
  base_rooms (const TrailheadBasePlan& base);

  // Kind of interactive workstation at hand inside the Programming House (or
  // beside its rooftop radar array).
  enum class ComputerStationKind : std::uint8_t { coding, radar };

  // Returns which Programming House workstation (if any) `feet` stands close
  // enough to operate.
  [[nodiscard]] std::optional<ComputerStationKind>
  programming_house_station_at (const TrailheadBasePlan& base,
                                const position_t& feet);

  // Live rooftop radar state driven from the Programming House computer.
  struct RadarVisualState {
    scale_factor_t spin_multiplier = 1.0f * scale_factor[one];
    // World-space compass bearing (0 deg = North/-Z, 90 deg = East/+X) when
    // the parabolic dish is locked onto a tracked target.
    std::optional<degrees_t> locked_world_bearing;
    seconds_t pulse_age = 100.0f * u::s;
  };

  // Baked meshes, dynamic garage door & windsock, additive beacon halos, and
  // solid capsule + box colliders for all base and landmark structures.
  class TrailheadBaseLandscape {
  public:
    StationInstruments instruments;

    void rebuild (render::Renderer& renderer,
                  const TrailheadBasePlan& plan,
                  const PlaceGround& ground,
                  StructureShading* shading = nullptr);

    void clear () {
      m_garage_mesh.reset ();
      m_vehicle_garage_mesh.reset ();
      m_launch_site_mesh.reset ();
      m_nasa_site_mesh.reset ();
      m_helipad_mesh.reset ();
      m_runway_mesh.reset ();
      m_house_yard_mesh.reset ();
      for (auto& m : m_house_tiers)
        m.reset ();
      m_airstrip.reset ();
      m_concrete.reset ();
      instruments = {};
      m_materials = {};
      m_colliders.clear ();
      m_box_colliders.clear ();
      m_plan = {};
    }

    // Draws baked static structures (garages, little house, airfield, launch
    // complexes).
    void draw (render::Renderer& renderer,
               const position_t& camera,
               std::uint64_t motion_base) const;

    // Draws the animated sectional fire-garage door (`door_open` in 0..1),
    // the airfield windsock, and the 3 rooftop Programming House radars.
    void draw_dynamic (render::DrawList& dl,
                       const position_t& camera,
                       proportion_t door_open,
                       const direction_t& wind,
                       seconds_t time,
                       const RadarVisualState& radar = {}) const;

    // Draws additive halos for the airfield/helipad aviation lights, fire bay
    // lamp & alarm beacon, cottage porch/window glow, LC-39A beacons, and
    // Programming House radar beacons & pulse wave.
    void draw_glows (render::Renderer& renderer,
                     const position_t& camera,
                     proportion_t daylight,
                     seconds_t time,
                     bool alarm_active,
                     const RadarVisualState& radar = {}) const;

    // Sun shadow casters for all static landmark structures.
    void cast_shadows (render::Renderer& renderer,
                       const position_t& camera) const;

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }

    const std::vector<mov::SolidBox>& box_colliders () const noexcept {
      return m_box_colliders;
    }

    const TrailheadBasePlan& plan () const noexcept {
      return m_plan;
    }

  private:
    position_t near_copy (const position_t& at, const position_t& camera) const;

    TrailheadBasePlan m_plan;
    BuildingMaterials m_materials;
    render::TexturePtr m_airstrip, m_concrete;
    render::MeshPtr m_garage_mesh;
    render::MeshPtr m_vehicle_garage_mesh;
    render::MeshPtr m_launch_site_mesh;
    render::MeshPtr m_nasa_site_mesh;
    render::MeshPtr m_helipad_mesh;
    render::MeshPtr m_runway_mesh;
    render::MeshPtr m_house_yard_mesh;
    std::array<render::MeshPtr, 3> m_house_tiers;
    std::vector<mov::Trunk> m_colliders;
    std::vector<mov::SolidBox> m_box_colliders;
  };
}

#endif
