#ifndef MOPPE_GAME_FABRIC_HH
#define MOPPE_GAME_FABRIC_HH

#include <moppe/gfx/math.hh>

namespace moppe::game::figure {
  struct Exposure {
    scale_factor_t rain {};
    proportion_t sun {};
    velocity_t wind {};
    proportion_t hearth {};
    // Free vapour from a hot pour. Unlike rain it condenses most
    // readily on cool fabric and slows evaporation.
    proportion_t vapour {};
  };

  struct Fabric {
    blend_weight_t saturation {};
    blend_weight_t warmth {};
    // Free water drains off well before the fibres themselves dry.
    blend_weight_t surface_water {};

    void step (seconds_t dt, Exposure sky, velocity_t motion, bool swimming);
  };

  Exposure exposure_at (seconds_t time,
                        scale_factor_t rain,
                        proportion_t sun,
                        proportion_t clouds,
                        direction_t wind);
}

#endif
