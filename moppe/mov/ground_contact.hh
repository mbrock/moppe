#ifndef MOPPE_MOV_GROUND_CONTACT_HH
#define MOPPE_MOV_GROUND_CONTACT_HH

#include <moppe/map/surface.hh>

namespace moppe::mov {
  struct GroundContact {
    meters_t height {};
    direction_t normal = unit_direction (Vec3 (0, 1, 0));
  };

  // Presentation only. Sample the near terrain triangle with the same
  // attached roads, floors and ice as the collision field.
  GroundContact mesh_contact (const map::SurfaceGeometry& surface,
                              plan_position_t at);
}

#endif
