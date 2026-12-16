#include <moppe/game/customization.hh>
#include <moppe/game/figure.hh>
#include <moppe/game/figure_detail.hh>
#include <moppe/game/garments.hh>

#include <tests/test.hh>

#include <cmath>

using namespace moppe;

MOPPE_TEST (water_persists_on_shore_and_a_breeze_and_sun_dry_the_jacket) {
  using namespace game::figure;
  Fabric lake;
  const Exposure noon { .sun = 1.f * proportion[one] };
  lake.step (0.f * u::s, noon, {}, true);
  MOPPE_CHECK (lake.saturation == 1.f * blend_weight[one]);
  MOPPE_CHECK (lake.warmth == blend_weight_t {});
  auto shade = lake, sunny = lake, breeze = lake, riding = lake;
  const auto wind = velocity (Vec3 (6.f, 0, 0));
  for (int i = 0; i < 900; ++i) {
    const auto dt = 1.f * u::s / 60;
    shade.step (dt, {}, {}, false);
    sunny.step (dt, noon, {}, false);
    breeze.step (dt, { .wind = wind }, {}, false);
    riding.step (dt, noon, wind, false);
  }
  MOPPE_CHECK (shade.saturation > .90f * blend_weight[one]);
  MOPPE_CHECK (sunny.warmth > .5f * blend_weight[one]);
  MOPPE_CHECK (sunny.saturation < shade.saturation);
  MOPPE_CHECK (breeze.saturation < shade.saturation);
  MOPPE_CHECK (riding.saturation < sunny.saturation);
  MOPPE_CHECK (riding.saturation > .2f * blend_weight[one]);
  sunny.step (.01f * u::s, noon, {}, true);
  MOPPE_CHECK (sunny.saturation == lake.saturation);
  MOPPE_CHECK (sunny.warmth == lake.warmth);
}

MOPPE_TEST (fabric_uptake_is_bounded_and_stable_across_frame_rates) {
  using namespace game::figure;
  auto storm = [] (int hz) {
    Fabric fabric;
    for (int i = 0; i < 12 * hz; ++i)
      fabric.step (1.f * u::s / hz,
                   { .rain = 1.f * scale_factor[one],
                     .sun = .18f * proportion[one],
                     .wind = velocity (Vec3 (3, 0, 4)) },
                   {},
                   false);
    return fabric.saturation.numerical_value_in (one);
  };
  MOPPE_CHECK (storm (30) > .7f);
  MOPPE_CHECK (storm (30) < .8f);
  MOPPE_CHECK (std::abs (storm (120) - storm (30)) < .0005f);
  Fabric dry;
  dry.step (1200.f * u::s, { .rain = 2.f * scale_factor[one] }, {}, false);
  MOPPE_CHECK (dry.saturation <= 1.f * blend_weight[one]);
  dry.step (1200.f * u::s, {}, {}, false);
  MOPPE_CHECK (dry.saturation >= blend_weight_t {});
  MOPPE_CHECK (dry.saturation < .001f * blend_weight[one]);
}

MOPPE_TEST (rain_beads_before_soaking_in_and_runs_off_before_drying) {
  using namespace game::figure;
  constexpr auto full = 1.f * blend_weight[one];
  const auto shower = [] (int hz) {
    Fabric jacket;
    for (int i = 0; i < hz; ++i)
      jacket.step (
        1.f * u::s / hz, { .rain = 1.f * scale_factor[one] }, {}, false);
    return jacket;
  };
  const auto wet = shower (24);
  MOPPE_CHECK (wet.surface_water > .7f * full);
  MOPPE_CHECK (wet.saturation < .13f * full);
  for (int hz : { 30, 60, 120 })
    MOPPE_CHECK (abs (wet.surface_water - shower (hz).surface_water) <
                 .0001f * full);
  auto lake = wet;
  lake.step ({}, {}, {}, true);
  MOPPE_CHECK (lake.surface_water == full && lake.saturation == full);
  auto riding = lake, fire = lake;
  const auto dt = 8.f * u::s;
  lake.step (dt, {}, {}, false);
  riding.step (dt, {}, velocity (Vec3 (18.f, 0, 0)), false);
  fire.step (dt, { .hearth = 1.f * proportion[one] }, {}, false);
  MOPPE_CHECK (lake.surface_water < .15f * full);
  MOPPE_CHECK (lake.saturation > .9f * full);
  MOPPE_CHECK (riding.surface_water < .4f * lake.surface_water);
  MOPPE_CHECK (fire.surface_water < .4f * lake.surface_water);
}

MOPPE_TEST (the_pose_distinguishes_exposure_absorption_and_perspiration) {
  using namespace game::figure;
  using D = render::SurfaceDetail;
  constexpr auto full = 1.f * blend_weight[one];
  game::AvatarSkeleton k;
  k.body.active = true;
  k.body.depth = k.body.arousal = .84f * full;
  const auto up = unit_direction (Vec3 (0, 1, 0));
  const auto down = -up;
  MOPPE_CHECK (surface_water (k, D::Skin, up) > .3f * full);
  MOPPE_CHECK (surface_water (k, D::Linen, up) == blend_weight_t {});
  MOPPE_CHECK (surface_water (k, D::Hair, up) == blend_weight_t {});
  Fabric local;
  local.step (1.f * u::s, { .rain = 1.f * scale_factor[one] }, {}, false);
  Wardrobe wardrobe;
  const ScopedWeather live (wardrobe, {}, false, &local);
  const ScopedGarments player (
    0, 2.f * u::s, position_t {}, false, false, false);
  render::DrawList dl;
  apply_garments (dl, k, {}, 1, false);
  MOPPE_CHECK (k.surface_water == local.surface_water);
  MOPPE_CHECK (k.wetness == local.saturation);
  MOPPE_CHECK (surface_water (k, D::Leather, up) >
               surface_water (k, D::Leather, down));
  MOPPE_CHECK (surface_water (k, D::Metal, up) >
               surface_water (k, D::Canvas, up));
  MOPPE_CHECK (surface_water (k, D::Canvas, up) >
               surface_water (k, D::Linen, up));
  k.wetness = full;
  MOPPE_CHECK (surface_water (k, D::Twill, up) ==
               surface_water (k, D::Twill, down));
  k.surface_water = {};
  MOPPE_CHECK (surface_water (k, D::Hair, up) > .5f * full);
  MOPPE_CHECK (surface_water (k, D::Leather, up) == blend_weight_t {});
}

MOPPE_TEST (swimming_mirror_repeats_and_closed_cabs_keep_separate_exposures) {
  using namespace game::figure;
  Wardrobe wardrobe;
  const Exposure rain { .rain = 1.f * scale_factor[one] };
  const ScopedWeather live (wardrobe, rain, false);
  const position_t here {};
  {
    const ScopedGarments player (0, 1.f * u::s, here, true, false, false);
    const ScopedGarments peer (1, 1.f * u::s, here, false, true, true);
  }
  const ScopedGarments player (0, 5.f * u::s, here, false, true, true);
  const auto wet = player.state->fabric.saturation;
  MOPPE_CHECK (wet < 1.f * blend_weight[one]);
  MOPPE_CHECK (wet > .9f * blend_weight[one]);
  {
    const ScopedGarments peer (1, 5.f * u::s, here, false, true, true);
    MOPPE_CHECK (peer.state->fabric.saturation == blend_weight_t {});
    const ScopedGarments repeat (0, 5.f * u::s, here, false, false, false);
    MOPPE_CHECK (repeat.state->fabric.saturation == wet);
    const ScopedWeather mirror (wardrobe, rain, true);
    const ScopedGarments change (0, 3.f * u::s, here, false, false, false);
    MOPPE_CHECK (change.state->fabric.saturation == blend_weight_t {});
  }
  MOPPE_CHECK (player.state->fabric.saturation == wet);
  const ScopedGarments rewind (0, 0.f * u::s, here, false, false, false);
  MOPPE_CHECK (rewind.state->fabric.saturation == blend_weight_t {});
}
