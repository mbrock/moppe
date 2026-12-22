#ifndef MOPPE_TERRAIN_ROADBED_HH
#define MOPPE_TERRAIN_ROADBED_HH

#include <moppe/gfx/math.hh>

namespace moppe::terrain {
  // What an unsealed way is made of and who looks after it. The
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
    // Bedrock at the surface, where nothing can be worn away.
    proportion_t rock {};
    // Trees near enough to send their roots across.
    proportion_t wood {};

    friend bool operator== (const BedGround&, const BedGround&) = default;
  };

  // How much of a way one pair of wheels takes up: zero where two carts
  // can meet, one on a track.
  proportion_t single_track (meters_t half_width);

  // One where only feet and single wheels fit. The two ruts of a track
  // draw together into one hollow as the way narrows.
  proportion_t on_foot (meters_t half_width);

  // Between a value for a cart road, a track and a walk.
  template <typename T>
  T by_width (meters_t half_width, T road, T track, T walk) {
    const auto lane =
      road +
      (track - road) * single_track (half_width).numerical_value_in (one);
    return lane + (walk - lane) * on_foot (half_width).numerical_value_in (one);
  }

  // A place on an unsealed way, in its own coordinates.
  struct BedSite {
    meters_t along, across;
    meters_t half_width, shoulder;
    BedGround ground {};
  };

  // The height of the worn bed over the formation: two ruts or the
  // one hollow of a walk, the gravel thrown out of them, lumps, potholes,
  // roots, bare rock, and the turf creeping in. Wheels and feet meet
  // exactly what roadbed.lisp draws.
  meters_t roadbed_height (const BedSite& site);
}

#endif
