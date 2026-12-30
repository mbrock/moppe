#include <moppe/shared/customization.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/figure_detail.hh>
#include <moppe/shared/garments.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cmath>

using namespace moppe;

MOPPE_TEST (rain_and_headwinds_narrow_exposed_eyes) {
  using namespace game;
  using namespace game::figure;
  auto face = [] (Exposure sky, bool indoors, Eyewear glasses) {
    Wardrobe wardrobe;
    const ScopedWeather live (wardrobe, sky, false);
    const ScopedGarments player (0, 1.f * u::s, {}, false, indoors, false);
    AvatarSkeleton k;
    AvatarCustomization style;
    style.eyewear = glasses;
    fit_garments (k, style, {}, 0);
    return k.eyes_closed;
  };
  const Exposure rain { .rain = 1.f * scale_factor[one] };
  const auto bare = face (rain, false, Eyewear::None);
  MOPPE_CHECK (bare > face (rain, false, Eyewear::Glasses));
  MOPPE_CHECK (face (rain, true, Eyewear::None) == blend_weight_t {});
  const Exposure gust { .wind = velocity (Vec3 (0, 0, -10)) };
  const Exposure tail { .wind = velocity (Vec3 (0, 0, 10)) };
  MOPPE_CHECK (face (gust, false, Eyewear::None) >
               face (tail, false, Eyewear::None));
}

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
  const SurfaceWater after_climb (k);
  MOPPE_CHECK (after_climb.on (D::Skin, up) > .3f * full);
  MOPPE_CHECK (after_climb.on (D::Linen, up) == blend_weight_t {});
  MOPPE_CHECK (after_climb.on (D::Hair, up) == blend_weight_t {});
  k.body.held = true;
  MOPPE_CHECK (SurfaceWater (k).on (D::Skin, up) == blend_weight_t {});
  k.body.held = false;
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
  const SurfaceWater rain (k);
  MOPPE_CHECK (rain.on (D::Leather, up) > rain.on (D::Leather, down));
  MOPPE_CHECK (rain.on (D::Metal, up) > rain.on (D::Canvas, up));
  MOPPE_CHECK (rain.on (D::Canvas, up) > rain.on (D::Linen, up));
  MOPPE_CHECK (rain.on (D::Twill, up) > rain.on (D::Wood, up));
  k.wetness = full;
  const SurfaceWater soaked (k);
  MOPPE_CHECK (soaked.on (D::Twill, up) == soaked.on (D::Twill, down));
  k.surface_water = {};
  const SurfaceWater drying (k);
  MOPPE_CHECK (drying.on (D::Hair, up) > .5f * full);
  MOPPE_CHECK (drying.on (D::Leather, up) == blend_weight_t {});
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

MOPPE_TEST (the_sun_and_camera_share_one_moving_wardrobe) {
  using namespace game;
  struct Lens : test::RecordingRenderer, render::DeformedCaster {
    std::vector<Vec3> corners;
    position_t anchor;
    int skins = 0;
    bool close = false;
    bool visible = true;
    bool in_scene (position_t, meters_t) const override {
      return visible;
    }
    render::DeformedCaster* deformed_caster (position_t) override {
      return close ? this : nullptr;
    }
    bool silhouette (const render::ShadowSkin& skin) override {
      ++skins;
      const auto relative = skin.model.relative_to (position_value (anchor));
      for (const auto& run : skin.runs) {
        MOPPE_CHECK (run.first + run.count <= skin.indices.size ());
        for (auto index : skin.indices.subspan (run.first, run.count)) {
          MOPPE_CHECK (index < skin.positions.size ());
          const auto& p = skin.positions[index];
          corners.push_back (
            relative.transform_point (Vec3 (p[0], p[1], p[2])));
        }
      }
      return false;
    }
    void ray_proxy (const render::Mesh&,
                    const render::MeshTransform&) override {
      MOPPE_CHECK (false);
    }
  } r;
  AvatarCustomization style;
  style.cloak = Cloak::Saffron;
  style.hairstyle = HairStyle::Long;
  figure::Wardrobe wardrobe;
  const figure::Exposure gust { .rain = .5f * scale_factor[one],
                                .wind = velocity (Vec3 (5, 0, -4)) };
  constexpr std::uint32_t slot = 3;
  const figure::ScopedAvatar owner (&style);
  render::DrawList visible;
  for (int i = 0; i < 7; ++i) {
    const figure::ScopedWeather sky (wardrobe, gust, false);
    const auto time = (.05f * i) * u::s;
    const auto k = pose_avatar (WalkerPose {}, time);
    r.anchor = position (Vec3 (71426, 17, 69407 + .12f * i));
    r.close = i > 0;
    r.skins = 0;
    r.corners.clear ();
    const bool indoors = i == 6;
    const auto basis =
      indoors ? Mat4::rotation (.84f * u::rad, Vec3 (0, 1, 0)) : Mat4 {};
    {
      const figure::ScopedGarments gear (
        slot, time, r.anchor, false, indoors, indoors);
      figure::cast_shadow (r, k, r.anchor, time, basis);
    }
    auto& outfit = wardrobe.actors.at (slot);
    if (!r.close) {
      MOPPE_CHECK (outfit.bodies.empty ());
      continue;
    }
    MOPPE_CHECK (r.skins == (indoors ? 1 : 2));
    MOPPE_CHECK (outfit.bodies.size () == 1);
    const auto& motion = outfit.bodies.begin ()->second;
    const auto& cloth = motion.cloth;
    const auto panel = cloth.surface ();
    MOPPE_CHECK (panel.corners.empty () == indoors);
    MOPPE_CHECK (panel.offsets.empty () == indoors);
    if (i == 5) {
      MOPPE_CHECK (cloth.hair ().magnitude () > .001f * u::m);
      MOPPE_CHECK (cloth.hem ().magnitude () > .001f * u::m);
      for (int side : { 0, 1 })
        MOPPE_CHECK (cloth.cuff (side).magnitude () > .0001f * u::m);
    }
    const auto wet = outfit.fabric.saturation;
    const figure::ScopedStream stream (
      static_cast<render::DeformedRenderer&> (r), slot, time);
    const figure::ScopedGarments gear (
      slot, time, r.anchor, false, indoors, indoors);
    visible.clear (r.anchor);
    visible.translate (r.anchor);
    visible.mult (basis);
    if (i == 4) {
      // A seated guest may be submitted before the boarding driver,
      // even when the guest is culled in the camera pass.
      const figure::ScopedAvatar passenger (nullptr);
      r.visible = false;
      figure::draw (visible, k);
      r.visible = true;
    }
    figure::draw (visible, k);
    MOPPE_CHECK (outfit.bodies.size () == 1);
    MOPPE_CHECK (outfit.fabric.saturation == wet);
    MOPPE_CHECK (motion.frame == wardrobe.frame);
    MOPPE_CHECK (motion.time == time);
    MOPPE_CHECK (r.corners.size () == visible.vertices ().size ());
    std::size_t corner = 0;
    for (const auto& v : visible.vertices ()) {
      const auto delta = r.corners.at (corner++) - Vec3 (v.px, v.py, v.pz);
      MOPPE_CHECK (length (delta) < .00001f);
    }
  }
}
