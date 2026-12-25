#pragma once

#include <moppe/render/rain_roof.hh>

namespace moppe::terrain {
  class RoadSurface;
}

namespace moppe::game {
  struct PlacesPlan;
  struct TrailheadBasePlan;
  struct HolaSite;
  struct ConvivialPlacesPlan;
  render::RainRoofs weather_roofs (const PlacesPlan&,
                                   position_t eye,
                                   const terrain::RoadSurface* roads = nullptr,
                                   const TrailheadBasePlan* base = nullptr,
                                   const HolaSite* park = nullptr,
                                   const ConvivialPlacesPlan* camps = nullptr);
}
