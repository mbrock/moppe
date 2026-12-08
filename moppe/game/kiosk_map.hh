#ifndef MOPPE_GAME_KIOSK_MAP_HH
#define MOPPE_GAME_KIOSK_MAP_HH

#include <moppe/game/places.hh>
#include <moppe/terrain/route_graph.hh>

namespace moppe::game {
  // North-up survey printed on the enamel panel of this particular kiosk.
  render::TexturePtr kiosk_map (render::Renderer& renderer,
                                plan_position_t here,
                                const PlaceGround& ground,
                                const terrain::RouteGraph& routes);
}

#endif
