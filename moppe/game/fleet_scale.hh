#pragma once

#include <moppe/game/machine.hh>
#include <moppe/render/model_scale.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>

namespace moppe::game {
  // Car poses start at axle height, bikes higher, tractors at the
  // ground. Keep the tyres on the road even when the frame grows.
  inline position_t fleet_pivot (Machine m, position_t origin) {
    const auto& tyres = machine_kind (m).tyres;
    return at_height (plan (origin),
                      y_of (origin) + y_of (tyres.rear) - tyres.rear_radius);
  }

  struct FleetScale : render::ModelScale {
    FleetScale (Machine m, position_t origin)
        : ModelScale (fleet_pivot (m, origin),
                      figure::ScopedAvatar::wearer ().vehicle_scale (m)) {}
  };
}
