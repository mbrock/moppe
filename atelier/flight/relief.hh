#ifndef MOPPE_FLIGHT_RELIEF_HH
#define MOPPE_FLIGHT_RELIEF_HH

#include <atelier/flight/formation.hh>

#include <nxtrt/buffer-group.hpp>

#include <functional>
#include <stop_token>

namespace moppe::flight {
  // A draft, up to ten regular intervals, four extra samples in the
  // early uplift, and one optional step requested for inspection.
  using Rasters = nxtrt::buffer_group<terrain::SurfaceElevation, 16>;

  struct Plate {
    int step, total;
    Rasters::loan samples;
    bool operator== (const Plate&) const = default;
  };

  Plate sketch (const Recipe& recipe, Rasters& pool, std::stop_token stop);
  World raise_land (const Recipe& recipe,
                    std::stop_token stop,
                    Rasters& pool,
                    int extra,
                    const std::function<void (Plate)>& publish);
}

#endif
