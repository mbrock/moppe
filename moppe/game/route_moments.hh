#ifndef MOPPE_GAME_ROUTE_MOMENTS_HH
#define MOPPE_GAME_ROUTE_MOMENTS_HH

#include <moppe/game/directions.hh>

#include <deque>

namespace moppe::game {
  struct WorldGround;

  // Keep a moving strip of the itinerary, independent of trip length.
  class RouteMoments {
  public:
    proportion_t at (const WorldGround&, const Directions::Way&, meters_t);

  private:
    std::weak_ptr<const PostedRoute> m_way;
    int m_first = 0;
    std::deque<meters_t> m_open;
    std::deque<proportion_t> m_water;
  };
}

#endif
