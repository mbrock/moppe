#ifndef MOPPE_MOV_GROUND_CONTACT_HH
#define MOPPE_MOV_GROUND_CONTACT_HH

#include <moppe/map/surface.hh>

#include <functional>

namespace moppe::terrain {
  struct FineTerrainSnapshot;
  class RoadSurface;
}

namespace moppe::mov {
  struct GroundContact {
    meters_t height {};
    direction_t normal = unit_direction (Vec3 (0, 1, 0));
  };

  // Presentation only. Sample the near terrain triangle with the same
  // attached roads, floors and ice as the collision field.
  // A layer such as snow must shift the triangle's three vertices,
  // before interpolating height and computing the surface normal.
  using GroundOffset = std::function<meters_t (plan_position_t)>;
  // Sample the strip itself. Streaming jobs must use their pinned
  // snapshot, with no mutable world attachments or walkable overlays.
  GroundContact mesh_triangle (const map::SurfaceGeometry& surface,
                               plan_position_t at,
                               const terrain::FineTerrainSnapshot* fine,
                               const terrain::RoadSurface* roads,
                               const GroundOffset& offset = {});

  GroundContact mesh_contact (const map::SurfaceGeometry& surface,
                              plan_position_t at,
                              const GroundOffset& offset = {});
}

#endif
