#ifndef MOPPE_MOV_GROUND_CONTACT_HH
#define MOPPE_MOV_GROUND_CONTACT_HH

#include <moppe/map/surface.hh>

#include <functional>
#include <optional>
#include <utility>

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
  // Physics needs the height under the capsule. Animation also needs
  // the triangle under each boot. They can come from the same streamed
  // mesh, or from separate collision and display surfaces in the game.
  struct WalkingGround {
    using Height = std::function<meters_t (plan_position_t)>;
    using Contact = std::function<GroundContact (plan_position_t)>;
    using Ice = std::function<std::optional<meters_t> (position_t)>;

    Height height;
    Contact contact;
    Ice ice;

    WalkingGround (Height sample, Contact mesh)
        : height (std::move (sample)), contact (std::move (mesh)) {}

    // Borrow the game's field and its walkable overlays for this call.
    WalkingGround (const map::SurfaceGeometry& surface);
  };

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

  // Height for a line of sight from the subject. A bridge above the
  // subject is a ceiling. Interior walls and floors have their own rig.
  meters_t terrain_floor (const map::SurfaceGeometry& surface,
                          plan_position_t at,
                          meters_t subject);
}

#endif
