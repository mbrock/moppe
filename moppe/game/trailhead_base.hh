#ifndef MOPPE_GAME_TRAILHEAD_BASE_HH
#define MOPPE_GAME_TRAILHEAD_BASE_HH

// The trailhead station planned beside the player's start: a Falu-red fire
// garage with an animated roll-up bay door (housing the fire truck), a
// walkable little Swedish cottage across the yard with a fence and smoking
// chimney, and a raised concrete helipad with a painted H, perimeter beacon
// lights, and windsock (where the helicopter stands).

#include <moppe/game/chase_camera.hh>
#include <moppe/game/machine.hh>
#include <moppe/game/places.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace moppe::game {
  struct GaragePlan {
    position_t at {};
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    meters_t floor_height = 0.08f * u::m;
    // Where the fire truck parks inside the bay, facing out through the door.
    position_t bay_spot {};
    // Bright red alarm box mounted beside the bay doorway.
    position_t alarm_box {};
    bool valid = false;
  };

  struct LittleHousePlan {
    Building building { .kind = Building::Kind::house };
    position_t chimney_top {};
    bool valid = false;
  };

  struct HelipadPlan {
    position_t at {};
    direction_t forward = unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
    meters_t radius = 5.6f * u::m;
    meters_t deck_height = 0.14f * u::m;
    position_t windsock_top {};
    bool valid = false;
  };

  struct RunwayPlan {
    static constexpr std::size_t stations = 25;
    position_t start {};
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    meters_t length = 68.0f * u::m;
    meters_t half_width = 4.8f * u::m;
    meters_t deck_height = 0.14f * u::m;
    // +1 if the garage sits on the +left side of the runway, -1 on the right.
    int taxiway_side = 1;
    // Smoothed world-Y asphalt deck elevations at stations 0..24 along length.
    std::array<meters_t, stations> profile {};
    // Where the propeller plane parks beside the garage, lined up for takeoff.
    position_t plane_spot {};
    bool valid = false;
  };

  struct FleetDepot {
    position_t centre {};
    direction_t forward = unit_direction (Vec3 (0, 0, 1));
    std::array<position_t, machine_count> parking {};
    std::array<direction_t, machine_count> heading {};
    position_t launch_pad {};
    position_t nasa_pad {};
    bool valid = false;
  };

  struct TrailheadBasePlan {
    GaragePlan garage;
    FleetDepot depot;
    LittleHousePlan house;
    HelipadPlan helipad;
    RunwayPlan runway;
    // Where the forest machine (harvester) stands staged beside the compound.
    position_t harvester_spot {};
    direction_t harvester_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_harvester_spot = false;
    // Open cleared staging pads around the compound for the garbage truck,
    // timber truck, and LEGO X-Wing.
    position_t garbage_spot {};
    direction_t garbage_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_garbage_spot = false;
    position_t timber_spot {};
    direction_t timber_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_timber_spot = false;
    position_t x_wing_spot {};
    direction_t x_wing_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_x_wing_spot = false;
    position_t monster_spot {};
    direction_t monster_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_monster_spot = false;
    position_t ice_cream_spot {};
    direction_t ice_cream_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_ice_cream_spot = false;
    position_t ufo_spot {};
    direction_t ufo_forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    bool has_ufo_spot = false;
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };

  // True when `at` stays clear of the garage, its forward drive corridor, the
  // little house, and the helipad by at least `margin`.
  [[nodiscard]] bool clear_of_trailhead_base (const TrailheadBasePlan& base,
                                              const position_t& at,
                                              meters_t margin = 6.0f * u::m);

  // Garage interior dimensions in its local frame (x left, y up, z forward out
  // of the bay door).
  inline constexpr meters_t garage_half_width = 3.8f * u::m;
  inline constexpr meters_t garage_half_depth = 5.1f * u::m;
  inline constexpr meters_t garage_wall_height = 4.0f * u::m;
  inline constexpr meters_t garage_bay_half_width = 2.25f * u::m;
  inline constexpr meters_t garage_bay_height = 3.65f * u::m;
  inline constexpr meters_t depot_half_width = 43.5f * u::m;
  inline constexpr meters_t depot_half_depth = 12.5f * u::m;

  // Frame matrix for any structure standing on `at` facing `forward` on the
  // level: +x to its left, +y up, +z forward.
  [[nodiscard]] Mat4 structure_frame (const position_t& at,
                                      const direction_t& forward);

  // Plans the garage, little house, helipad, and harvester staging spot around
  // `spawn` on dry, gentle ground, choosing a clear drive corridor ahead of the
  // garage toward the woods.
  [[nodiscard]] TrailheadBasePlan
  plan_trailhead_base (const PlaceGround& ground,
                       const position_t& spawn,
                       const direction_t& trail_heading,
                       const terrain::ElevationField& water_sheet = {});

  // Registers tree/boulder clearings for the compound and driveway corridor in
  // `places.clearings` before forest and boulder streaming begins.
  void append_base_clearings (const TrailheadBasePlan& base,
                              PlacesPlan& places);

  // Surface elevation along the runway's smoothed centerline profile at `z`
  // metres from the start threshold.
  [[nodiscard]] meters_t runway_elevation_at (const RunwayPlan& rw, meters_t z);

  // Walkable/drivable floor elevation inside the garage, inside the little
  // house, or atop the helipad deck.
  [[nodiscard]] std::optional<terrain::SurfaceElevation>
  base_floor_at (const TrailheadBasePlan& base, const plan_position_t& at);

  // Interior camera confinement rooms for the garage and little house.
  [[nodiscard]] std::vector<ChaseCamera::Room>
  base_rooms (const TrailheadBasePlan& base);

  // Baked meshes, dynamic garage door & windsock, additive beacon halos, and
  // collision walls for the trailhead base.
  class TrailheadBaseLandscape {
  public:
    void rebuild (render::Renderer& renderer,
                  const TrailheadBasePlan& plan,
                  const PlaceGround& ground);

    void clear () {
      m_garage_mesh.reset ();
      m_helipad_mesh.reset ();
      m_runway_mesh.reset ();
      m_house_yard_mesh.reset ();
      for (auto& m : m_house_tiers)
        m.reset ();
      m_airstrip.reset ();
      m_concrete.reset ();
      m_materials = {};
      m_colliders.clear ();
      m_plan = {};
    }

    // Draws baked static structures (garage shell, little house, helipad).
    void draw (render::Renderer& renderer,
               const position_t& camera,
               std::uint64_t motion_base) const;

    // Draws the animated sectional garage door (`door_open` in 0..1) and the
    // helipad's fluttering windsock into the world draw list.
    void draw_dynamic (render::DrawList& dl,
                       const position_t& camera,
                       proportion_t door_open,
                       const direction_t& wind,
                       seconds_t time) const;

    // Draws additive halos for the helipad's aviation lights, garage bay lamp /
    // fire-alarm beacon, and the little house's warm porch & window glow.
    void draw_glows (render::Renderer& renderer,
                     const position_t& camera,
                     proportion_t daylight,
                     seconds_t time,
                     bool alarm_active) const;

    // Sun shadow casters for the garage, little house, and helipad.
    void cast_shadows (render::Renderer& renderer,
                       const position_t& camera) const;

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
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
    render::MeshPtr m_helipad_mesh;
    render::MeshPtr m_runway_mesh;
    render::MeshPtr m_house_yard_mesh;
    std::array<render::MeshPtr, 3> m_house_tiers;
    std::vector<mov::Trunk> m_colliders;
  };
}

#endif
