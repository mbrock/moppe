#include <moppe/game/figure_detail.hh>

#include <moppe/gfx/signal.hh>

#include <cmath>

namespace moppe::game::figure {
  blend_weight_t surface_water (const AvatarSkeleton& k,
                                render::SurfaceDetail kind,
                                const direction_t& normal) {
    using D = render::SurfaceDetail;
    // Exposed shoulders and the top of a cap collect rain first. Once
    // soaked through, the whole surface carries water, even underneath.
    const auto wet = k.wetness.numerical_value_in (one);
    const auto up = smoothstep (-.65f, .85f, direction_value (normal)[1]);
    const auto drops =
      k.surface_water * (1.f - .73f * (1.f - wet) * (1.f - up));
    switch (kind) {
    case D::Skin: {
      // Ventilation lingers after a climb, whereas an isolated scare
      // raises alertness without the same sustained physical effort.
      if (!k.body.active || k.body.held)
        return drops;
      const auto breath =
        smoothstep (.31f, .76f, k.body.depth.numerical_value_in (one));
      const auto strain =
        smoothstep (.18f, .74f, k.body.arousal.numerical_value_in (one));
      const auto sweat = breath * (.24f + .27f * strain);
      return drops + (1.f * blend_weight[one] - drops) * sweat;
    }
    case D::Hair:
      // Damp strands stay together after the visible drops have gone.
      return drops + (1.f * blend_weight[one] - drops) * (.63f * wet);
    // Thirsty dry linen takes in the first few drops. Dressed leather
    // and painted steel shed the same shower almost immediately.
    case D::Linen:
      return drops * (.16f + .42f * wet);
    case D::Twill:
      return drops * (.33f + .38f * wet);
    case D::Canvas:
      return drops * (.47f + .31f * wet);
    case D::Leather:
      return drops * (.83f + .14f * wet);
    case D::Wood:
      return drops * (.31f + .38f * wet);
    case D::Metal:
      return drops;
    default:
      return {};
    }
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
