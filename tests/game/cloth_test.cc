#include <moppe/render/draw.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/cloth.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>

using namespace moppe;

namespace {
  // A motionless rig makes any flutter, drift or one-frame impulse
  // attributable to the solver rather than a changing animation.
  game::AvatarSkeleton cloth_rig () {
    game::AvatarSkeleton k;
    const auto at = [] (meters_t lateral, meters_t y, meters_t z) {
      return position_t (
        quantity_cast<isq::position_vector> (displacement (lateral, y, z)));
    };
    k.pelvis = at ({}, .94f * u::m, {});
    k.waist = at ({}, 1.04f * u::m, {});
    k.chest = at ({}, 1.31f * u::m, {});
    k.neck = at ({}, 1.51f * u::m, {});
    k.head = at ({}, 1.66f * u::m, {});
    for (int i = 0; i < 2; ++i) {
      const auto s = i == 0 ? -1 : 1;
      k.shoulder[i] = at (.21f * s * u::m, 1.433f * u::m, {});
      k.elbow[i] = at (.26f * s * u::m, 1.14f * u::m, -.03f * u::m);
      k.wrist[i] = at (.29f * s * u::m, .86f * u::m, .04f * u::m);
      k.hip[i] = at (.11f * s * u::m, .94f * u::m, {});
      k.knee[i] = at (.11f * s * u::m, .49f * u::m, .05f * u::m);
      k.ankle[i] = at (.13f * s * u::m, .08f * u::m, {});
    }
    return k;
  }

  position_t cloth_tip (const game::Cloth& cloth) {
    return cloth.point (game::Cloth::rows - 1, game::Cloth::columns / 2);
  }
}

MOPPE_TEST (cloak_pins_follow_the_shoulders_and_reset_on_a_cut) {
  const auto k = cloth_rig ();
  game::Cloth cloth;
  game::ClothInput in { .cloak = true, .backpack = true };
  cloth.step (k, in);
  const position_t pin = cloth.point (0, 4);
  const position_t rest = cloth_tip (cloth);
  for (int i = 1; i <= 30; ++i) {
    in.time = (i / 60.f) * u::s;
    in.origin = position (Vec3 (80000, 0, i * .1f));
    cloth.step (k, in);
    MOPPE_CHECK ((cloth.point (0, 4) - pin).magnitude () < .0001f * u::m);
  }
  const auto flying = cloth_tip (cloth);
  MOPPE_CHECK (z_of (flying) < z_of (rest) - .30f * u::m);
  // A second pass over the same actor must sample the same cloth.
  cloth.step (k, in);
  MOPPE_CHECK ((cloth_tip (cloth) - flying).magnitude () == meters_t {});
  in.time += .02f * u::s;
  in.origin = {};
  cloth.step (k, in);
  MOPPE_CHECK ((cloth_tip (cloth) - rest).magnitude () < .0001f * u::m);
  cloth.reset ();
  render::DrawList dl;
  cloth.draw (dl, {});
  MOPPE_CHECK (dl.vertices ().empty ());
}

MOPPE_TEST (the_cloak_weave_follows_the_cut_through_a_wet_gust) {
  using D = render::SurfaceDetail;
  auto k = cloth_rig ();
  game::Cloth cloth;
  game::ClothInput in { .cloak = true, .backpack = true };
  render::Texture atlas;
  const DisplayColor saffron { .96f, .58f, .095f };
  render::DrawList dry, wet, plain;
  cloth.step (k, in);
  cloth.draw (dry, saffron, &atlas, &k);
  MOPPE_CHECK (dry.runs ().size () == 1 && dry.runs ()[0].texture == &atlas);
  bool canvas = false, twill = false;
  const auto& d = dry.vertices ();
  for (std::size_t i = 0; i < d.size (); i += 3) {
    const auto& a = d[i];
    const auto& b = d[i + 1];
    const auto& c = d[i + 2];
    const auto kind = static_cast<D> (a.flutter);
    canvas |= kind == D::Canvas;
    twill |= kind == D::Twill;
    MOPPE_CHECK (a.flutter == b.flutter && b.flutter == c.flutter);
    // The thin bound rim needs its own nondegenerate UVs too.
    const auto area = (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u);
    MOPPE_CHECK (std::abs (area) > .001f);
    const auto span =
      length (Vec3 (a.px - b.px, a.py - b.py, a.pz - b.pz)) * u::m;
    const auto cut =
      std::hypot (b.u - a.u, b.v - a.v) * render::surface_period (kind);
    MOPPE_CHECK (span > .45f * cut && span < 1.65f * cut);
  }
  MOPPE_CHECK (canvas && twill);

  in.wind = velocity (Vec3 (5, 0, -6));
  in.wetness = k.wetness = 1.f * blend_weight[one];
  k.surface_water = 1.f * blend_weight[one];
  for (int i = 1; i <= 18; ++i) {
    in.time = (i / 60.f) * u::s;
    cloth.step (k, in);
  }
  cloth.draw (wet, saffron, &atlas, &k);
  cloth.draw (plain, saffron);
  MOPPE_CHECK (wet.vertices ().size () == d.size ());
  MOPPE_CHECK (plain.vertices ().size () == d.size ());
  MOPPE_CHECK (plain.runs ().size () == 1 && !plain.runs ()[0].texture);
  bool moved = false;
  for (std::size_t i = 0; i < d.size (); ++i) {
    const auto& w = wet.vertices ()[i];
    const auto& p = plain.vertices ()[i];
    moved |= std::abs (w.pz - d[i].pz) > .10f;
    MOPPE_CHECK (w.u == d[i].u && w.v == d[i].v);
    MOPPE_CHECK (d[i].lit == 2 && w.lit > 128);
    MOPPE_CHECK (w.surface.a > 128 && w.color.r < d[i].color.r);
    MOPPE_CHECK (w.surface.coat > d[i].surface.coat);
    MOPPE_CHECK (w.surface.roughness < d[i].surface.roughness);
    MOPPE_CHECK (p.px == w.px && p.py == w.py && p.pz == w.pz);
    MOPPE_CHECK (p.lit == 1 && !p.flutter && p.surface.a == w.surface.a);
  }
  MOPPE_CHECK (moved);
}

MOPPE_TEST (cloak_responds_to_wind_and_a_wet_hem_streams_less) {
  const auto k = cloth_rig ();
  const auto stream = [&] (int rate, blend_weight_t wet) {
    game::Cloth cloth;
    game::ClothInput in { .wind = velocity (Vec3 (0, 0, -6)),
                          .wetness = wet,
                          .cloak = true,
                          .backpack = true };
    for (int i = 0; i <= rate; ++i) {
      in.time = (float (i) / rate) * u::s;
      cloth.step (k, in);
    }
    return cloth_tip (cloth);
  };
  const auto dry = stream (60, {});
  const auto wet = stream (60, 1.f * blend_weight[one]);
  MOPPE_CHECK (z_of (dry) < z_of (wet) - .07f * u::m);
  MOPPE_CHECK (y_of (dry) > y_of (wet) + .08f * u::m);
  MOPPE_CHECK ((dry - stream (30, {})).magnitude () < .05f * u::m);
}

MOPPE_TEST (cloak_does_not_show_the_rucksack_lid_through_the_yoke) {
  const auto k = cloth_rig ();
  game::Cloth cloth;
  game::ClothInput in { .cloak = true, .backpack = true };
  // Rounded envelope of the padded lid in tools/figure/build.py,
  // measured from the chest at 1.33 m in the bind pose.
  const auto lid = k.chest + quantity_cast<isq::position_vector> (displacement (
                               meters_t {}, .091f * u::m, -.210f * u::m));
  for (int i = 0; i <= 30; ++i) {
    in.time = (i / 60.f) * u::s;
    cloth.step (k, in);
    for (int r = 0; r < game::Cloth::rows; ++r)
      for (int c = 0; c < game::Cloth::columns; ++c) {
        const auto d =
          quantity_cast<isq::displacement> (cloth.point (r, c) - lid);
        const auto outside =
          displacement (std::max (abs (x_of (d)) - .133f * u::m, meters_t {}),
                        std::max (abs (y_of (d)) - .039f * u::m, meters_t {}),
                        std::max (abs (z_of (d)) - .066f * u::m, meters_t {}));
        MOPPE_CHECK (outside.magnitude () >= .024f * u::m);
      }
  }
}

MOPPE_TEST (the_lifted_carry_loop_stays_beneath_the_cloth_between_particles) {
  auto k = cloth_rig ();
  game::Cloth cloth;
  game::ClothInput in { .cloak = true, .backpack = true };
  constexpr auto mid = game::Cloth::columns / 2;
  // The leather grip sits 201 mm above and 214 mm behind the chest.
  // It fits between two rows, so checking the particles alone can
  // miss a visible cut across the handle.
  for (int i = 0; i <= 60; ++i) {
    in.time = (i / 60.f) * u::s;
    k.pack_lift = .037f * u::m * (std::min (i, 60 - i) / 30.f);
    cloth.step (k, in);
    const auto top = y_of (k.chest) + k.pack_lift + .201f * u::m;
    const auto back = z_of (k.chest) - .214f * u::m;
    for (int c = mid - 1; c <= mid + 1; ++c) {
      bool crossed = false;
      for (int r = 1; r <= 4; ++r) {
        const auto a = cloth.point (r - 1, c);
        const auto b = cloth.point (r, c);
        if (z_of (a) >= back && z_of (b) < back) {
          const auto t = (back - z_of (a)) / (z_of (b) - z_of (a));
          const auto y = y_of (a) + (y_of (b) - y_of (a)) * scalar_value (t);
          MOPPE_CHECK (y > top + .002f * u::m);
          crossed = true;
        }
      }
      MOPPE_CHECK (crossed);
    }
  }
}

MOPPE_TEST (cloak_clears_a_moving_vehicle_capsule) {
  const auto k = cloth_rig ();
  game::Cloth cloth;
  std::array<game::ClothCollider, 1> wheel;
  game::ClothInput in {
    .cloak = true, .seated = true, .obstacles = wheel, .riding = true
  };
  for (int i = 0; i < 45; ++i) {
    in.time = (i / 60.f) * u::s;
    const auto z = -.16f - i * .004f;
    wheel[0] = { position (Vec3 (-.24f, .55f, z)),
                 position (Vec3 (.24f, .55f, z)),
                 .17f * u::m };
    cloth.step (k, in);
    for (int r = 1; r < game::Cloth::rows; ++r)
      for (int c = 0; c < game::Cloth::columns; ++c) {
        const auto p = position_value (cloth.point (r, c));
        const auto q = Vec3 (std::clamp (p[0], -.24f, .24f), .55f, z);
        MOPPE_CHECK (length (p - q) * u::m > wheel[0].radius - .001f * u::m);
      }
  }
  render::DrawList dl;
  cloth.draw (dl, { .22f, .44f, .35f });
  MOPPE_CHECK (!dl.vertices ().empty ());
  for (const auto& v : dl.vertices ())
    MOPPE_CHECK_NEAR (length (Vec3 (v.nx, v.ny, v.nz)), 1.f, .001f);
}

MOPPE_TEST (cloak_keeps_its_momentum_across_the_saddle_transition) {
  const auto k = cloth_rig ();
  game::Cloth cloth;
  const std::array<game::ClothCollider, 1> seat { {
    { position (Vec3 (0, .74f, -.36f)),
      position (Vec3 (0, .74f, .22f)),
      .14f * u::m },
  } };
  game::ClothInput in { .wind = velocity (Vec3 (0, 0, -6)),
                        .cloak = true,
                        .backpack = true,
                        .obstacles = seat };
  for (int i = 0; i <= 60; ++i) {
    in.time = (i / 60.f) * u::s;
    cloth.step (k, in);
  }
  const auto before = cloth_tip (cloth);
  in.time += (1.f / 60) * u::s;
  in.riding = in.seated = true;
  cloth.step (k, in);
  MOPPE_CHECK ((cloth_tip (cloth) - before).magnitude () < .08f * u::m);
}

MOPPE_TEST (cloak_streams_behind_the_rider_during_hard_acceleration) {
  const auto k = cloth_rig ();
  game::Cloth cloth;
  game::ClothInput in { .cloak = true, .backpack = true };
  // A cut straight to a moving rider should neither turn the cloak
  // inside out nor send the hem sailing over the head.
  for (int i = 0; i <= 75; ++i) {
    in.time = (i / 60.f) * u::s;
    in.origin = position (Vec3 (0, 0, i * .36f));
    cloth.step (k, in);
    MOPPE_CHECK (y_of (cloth_tip (cloth)) < y_of (k.head) + .25f * u::m);
    MOPPE_CHECK (z_of (cloth_tip (cloth)) < -.10f * u::m);
  }
  MOPPE_CHECK (z_of (cloth_tip (cloth)) < -.90f * u::m);
}

MOPPE_TEST (hair_cuffs_and_pompom_are_live_without_the_cloak) {
  const auto k = cloth_rig ();
  game::Cloth cloth;
  game::ClothInput in;
  in.yule = true;
  meters_t deflection {};
  for (int i = 0; i <= 60; ++i) {
    in.time = (i / 30.f) * u::s;
    in.origin = position (Vec3 (0, 0, std::min (i, 25) * .72f));
    cloth.step (k, in);
    deflection = std::max (deflection, cloth.hair ().magnitude ());
    if (i == 20)
      MOPPE_CHECK (z_of (cloth.pompom ()) < -.07f * u::m);
    MOPPE_CHECK (cloth.pompom ().magnitude () <= .1251f * u::m);
    MOPPE_CHECK (cloth.hem ().magnitude () <= .0501f * u::m);
    MOPPE_CHECK (cloth.cuff (0).magnitude () <= .0301f * u::m);
    MOPPE_CHECK (cloth.cuff (1).magnitude () <= .0301f * u::m);
  }
  MOPPE_CHECK (deflection > .15f * u::m);
  MOPPE_CHECK (deflection <= .3501f * u::m);
  MOPPE_CHECK (cloth.pompom ().magnitude () < .005f * u::m);
  render::DrawList dl;
  cloth.draw (dl, {});
  MOPPE_CHECK (dl.vertices ().empty ());
}
