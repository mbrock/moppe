#pragma once

#include <moppe/shared/riga_sites.hh>

namespace moppe::terrain {
  struct RiverNetwork;
  struct RoadNetwork;
  class SiteEarthworks;
}

namespace moppe::game {
  struct PlaceGround;
  struct PlacesPlan;
  struct WorldGround;

  // Fit each independent footing to the final, graded walking triangles.
  // Keep the temporary ground only while building the two sites.
  [[nodiscard]] PlaceGround fit_riga_sites (const WorldGround& ground,
                                            RigaSites& sites);

  // After planning the other buildings and railway, before indexing.
  [[nodiscard]] RigaSites plan_riga_sites (const WorldGround& ground,
                                           PlacesPlan& places,
                                           terrain::SiteEarthworks& works,
                                           position_t spawn,
                                           std::uint32_t seed);

  // The same survey on terrain supplied by a caller.
  [[nodiscard]] RigaSites plan_riga_sites (const PlaceGround& ground,
                                           const terrain::RiverNetwork& rivers,
                                           const terrain::RoadNetwork& roads,
                                           PlacesPlan& places,
                                           terrain::SiteEarthworks& works,
                                           position_t spawn,
                                           std::uint32_t seed);
}
