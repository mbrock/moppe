#pragma once

#include <moppe/game/places.hh>

namespace moppe::game {
  struct BryggaMaterials {
    const render::Texture* timber = nullptr;
    const render::Texture* stone = nullptr;
  };

  // A static mesh in deck coordinates. Publish the walkable slab,
  // fittings and basal sections in the world frame at the same time.
  void draw_brygga (render::DrawList& dl,
                    const Jetty& pier,
                    BryggaMaterials materials,
                    std::vector<render::GroundContact>& contacts,
                    std::vector<mov::SolidBox>& floors,
                    std::vector<mov::Trunk>& obstacles,
                    std::vector<position_t>& lights);
}
