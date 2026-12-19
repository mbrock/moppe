#include <moppe/shared/figure_detail.hh>

#include <moppe/gfx/signal.hh>

#include <cmath>

namespace moppe::game::figure {
  SurfaceWater::SurfaceWater (const AvatarSkeleton& k)
      : m_wetness (k.wetness), m_drops (k.surface_water),
        m_shelter (.73f * (1.f * blend_weight[one] - k.wetness)) {
    // Ventilation lingers after a climb, whereas an isolated scare
    // raises alertness without the same sustained physical effort.
    if (!k.body.active || k.body.held)
      return;
    const auto breath =
      smoothstep (.31f, .76f, k.body.depth.numerical_value_in (one));
    const auto strain =
      smoothstep (.18f, .74f, k.body.arousal.numerical_value_in (one));
    m_sweat = (breath * (.24f + .27f * strain)) * blend_weight[one];
  }

  Detail detail_at (const Vertex& rest, render::SurfaceDetail kind) {
    // All coordinates live on the bind mesh. In particular, neither
    // opening the mouth nor moving the camera moves a freckle.
    using D = render::SurfaceDetail;
    const auto x = rest.position[0] * u::m;
    const auto y = rest.position[1] * u::m;
    const auto z = rest.position[2] * u::m;
    const auto period = render::surface_period (kind);
    if (kind == D::Skin) {
      // Unroll the cheeks around the temples. Continue the same chart
      // down the neck to avoid a band at the bottom of the jaw.
      const auto dx = (abs (x) - .042f * u::m) / (.033f * u::m);
      const auto dy = (y - 1.664f * u::m) / (.028f * u::m);
      const auto flush =
        z > .061f * u::m
          ? std::exp (-scalar_value (dx * dx + dy * dy)) * blend_weight[one]
          : blend_weight_t {};
      const auto spread =
        1.f +
        .29f * std::tanh (scalar_value ((.091f * u::m - z) / (.052f * u::m)));
      return { .5f * one + spread * x / period,
               .5f * one +
                 (y - 1.668f * u::m + .11f * (z - .09f * u::m)) / period,
               flush };
    }
    if (kind == D::Hair) {
      // Hair grows along V. Comb the beard toward the chin and sweep
      // locks back over the ear. Blend across the sideburn.
      const auto back =
        .5f +
        .5f * std::tanh (scalar_value ((.041f * u::m - z) / (.015f * u::m)));
      const auto h = y - 1.661f * u::m;
      const auto jaw =
        x * (1.f - .39f * std::tanh (scalar_value (h / (.049f * u::m))));
      const auto wave = h + .28f * z;
      return { (jaw * (1.f - back) + wave * back) / period,
               (h * (back - 1.f) + (z + .34f * abs (x)) * back) / period };
    }
    if (kind == D::Twill)
      return { (x + .24f * z) / period, (y + .48f * z) / period };
    // Offset the chart on side faces so the threads run around the
    // sleeves, the cover of the pack and its leather piping as well.
    return { (x + .51f * z) / period, (y - .24f * z) / period };
  }
}
