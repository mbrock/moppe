#ifndef MOPPE_GAME_CONVIVIAL_PLACES_HH
#define MOPPE_GAME_CONVIVIAL_PLACES_HH

// Stage 4 of RFC-016: 3D convivial places worth stopping at along the
// multi-tier route graph (terrain/route_graph.hh):
// - ViewBench: weathered Nordic timber overlook bench facing its peak vista ray
// - Campsite: open-fronted timber lean-to shelter (vindskydd) with a split-log
//   bench, stacked firewood, and a lightable fire ring registered in PlacesPlan
// - Fountain: octagonal granite square basin with central pedestal and water
// - Garden: split-rail enclosed herb & flower beds with stepping stones
// - Trailhead: roofed timber noticeboard & trail-map shelter at modal seams
// - Cairn: hand-stacked granite fieldstone marker at passes, summits, and
//   multi-way trail junctions.
//
// Each archetype bakes once into a shared MeshPtr and instances via Mat4
// frames aligned to RoutePlace::facing, keeping memory and startup cost
// constant across 10 km, 80 km, and 160 km worlds.

#include <moppe/game/places.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/gfx/math.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/renderer.hh>
#include <moppe/terrain/route_graph.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace moppe::game {
  enum class ConvivialPropKind : std::uint8_t {
    ViewBench,
    Campsite,
    Fountain,
    Garden,
    Trailhead,
    Cairn,
    Count,
  };

  inline constexpr std::size_t convivial_prop_kind_count =
    static_cast<std::size_t> (ConvivialPropKind::Count);

  struct ConvivialProp {
    ConvivialPropKind kind = ConvivialPropKind::ViewBench;
    position_t at {};
    // Level horizontal direction the prop's front faces (+Z in prop space):
    // for ViewBench and Campsite, aligned with the viewshed peak vista ray.
    direction_t forward = unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
    scale_factor_t scale = 1.0f * scale_factor[one];
    meters_t clearing_radius = 3.5f * u::m;
    meters_t reach = 320.0f * u::m;
  };

  struct ConvivialPlacesPlan {
    std::vector<ConvivialProp> props;
    // Fire ring positions belonging to sheltered Campsites (also merged into
    // PlacesPlan::hearths so players can light campfires in them).
    std::vector<position_t> campsite_hearths;
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };

  // Plans grounded 3D placements for every convivial micro/meso stop in
  // `graph`, skipping sites submerged in water, on built road treads, or on
  // overly steep cliffs.
  [[nodiscard]] ConvivialPlacesPlan
  plan_convivial_places (const terrain::RouteGraph& graph,
                         const PlaceGround& ground,
                         std::uint32_t seed);

  // Registers each convivial prop's clearing radius in `places.clearings`
  // before forest and boulder generation so trees never intersect benches,
  // shelters, gardens, or fountains.
  void append_convivial_clearings (const ConvivialPlacesPlan& convivial,
                                   PlacesPlan& places);

  // Registers each sheltered Campsite's stone fire ring in `places.hearths`
  // so existing hearth rendering and campfire lighting work directly there.
  void append_convivial_hearths (const ConvivialPlacesPlan& convivial,
                                 PlacesPlan& places);

  // Baked shared meshes, per-instance transforms, and Trunk colliders for all
  // convivial place props in the world.
  class ConvivialPlacesLandscape {
  public:
    void rebuild (render::Renderer& renderer,
                  const ConvivialPlacesPlan& plan);

    void draw (render::Renderer& renderer,
               const position_t& camera,
               std::uint64_t motion_base) const;

    void cast_shadows (render::Renderer& renderer,
                       const position_t& camera) const;

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }

    std::size_t instance_count () const noexcept {
      return m_instances.size ();
    }

  private:
    struct Instance {
      ConvivialPropKind kind = ConvivialPropKind::ViewBench;
      position_t origin {};
      meters_t reach = 300.0f * u::m;
      Mat4 frame {};
    };

    position_t near_copy (const position_t& at, const position_t& camera) const;

    std::array<render::MeshPtr, convivial_prop_kind_count> m_meshes;
    std::vector<Instance> m_instances;
    std::vector<mov::Trunk> m_colliders;
    plan_extent_t m_period = plan_extent (0.0f * u::m, 0.0f * u::m);
  };
}

#endif
