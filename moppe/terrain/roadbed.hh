#ifndef MOPPE_TERRAIN_ROADBED_HH
#define MOPPE_TERRAIN_ROADBED_HH

#include <moppe/gfx/math.hh>

namespace moppe::terrain {
  // What an unsealed road is made of and who looks after it. The
  // survey keeps one at each end of every segment.
  struct BedGround {
    // Soil water and peat.
    proportion_t damp = .35f * proportion[one];
    // From wind-blown fines, through till, to broken rock.
    proportion_t stone = .40f * proportion[one];
    // How much of the damage its keepers make good.
    proportion_t care = .60f * proportion[one];
    // Limestone in the gravel.
    proportion_t lime {};

    friend bool operator== (const BedGround&, const BedGround&) = default;
  };

  // A place on an unsealed carriageway, in the road's own coordinates.
  struct BedSite {
    meters_t along, across;
    meters_t half_width, shoulder;
    BedGround ground {};
  };

  // The height of the worn bed over the formation: two ruts, the
  // gravel they threw out, lumps, potholes, and the turf creeping in.
  // The wheels ride exactly what roadbed.lisp draws.
  meters_t roadbed_height (const BedSite& site);
}

#endif
