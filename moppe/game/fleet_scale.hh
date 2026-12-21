#pragma once

#include <moppe/game/machine.hh>
#include <moppe/render/model_scale.hh>
#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>

namespace moppe::game {
  struct FleetScale : render::ModelScale {
    FleetScale (Machine m, position_t origin)
        : ModelScale (origin,
                      figure::ScopedAvatar::wearer ().vehicle_scale (m)) {}
  };
}
