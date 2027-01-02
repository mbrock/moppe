#include <moppe/game/frame_view.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_digger.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

namespace moppe::test {
  namespace {
    using namespace game;
    namespace dig = game::sand::detail;

    struct SandRide {
      SandPlay p;
      KalnaSite site;
      SandRide (bool natural = false) {
        site.sand = { position (Vec3 (123, 18, 194)),
                      unit_direction (Vec3 (-.6f, 0, .8f)) };
        if (natural)
          sand::survey (p, site, [] (plan_position_t at) {
            return 18.f * u::m + .015f * (x_of (at) - 123.f * u::m);
          });
        sand::mount (p);
      }
      void wait (int seconds, int hz = 60) {
        for (int j = 0; j < seconds * hz; ++j)
          sand::step (p, (1.f / hz) * u::s);
      }
      void tap (SandLever key) {
        sand::drive (p, key, true);
        sand::drive (p, key, false);
      }
      cubic_meters_f64_t volume () const {
        cubic_meters_f64_t result =
          p.bucket.load + p.spoon.load + p.digger.load;
        for (const auto& g : p.falling)
          result += g.volume;
        for (const auto& h : p.depth)
          result += h * dig::cell * dig::cell;
        return result;
      }
      void point (radians_t yaw, points_t width, points_t height) {
        const auto f = sand::frame (site);
        const auto eye = sand::digger_camera (
          p, site, quantity_cast<aspect_ratio> (width / height));
        const auto at = dig::swing (yaw, .755f * u::m);
        const auto dest =
          f.world (displacement (x_of (at), dig::level (p, at), z_of (at)));
        const auto view = eye.view.transform_point (position_value (dest));
        const auto focal =
          .5f * height /
          std::tan (.5f * eye.field_of_view.numerical_value_in (u::rad));
        const auto x = width * .5f - focal * (view[0] / view[2]);
        const auto y = height * .5f + focal * (view[1] / view[2]);
        MOPPE_CHECK (x > points_t {} && x < width);
        MOPPE_CHECK (y > points_t {} && y < height);
        sand::pointer (p, x, y, width, height);
        MOPPE_CHECK (abs (p.digger.bearing - yaw) < .04f * u::rad);
      }
    };
  }

  MOPPE_TEST (sand_tray_and_dismounted_digger_support_the_walker) {
    SandRide v;
    mov::TrunkField field;
    const auto tray = sand::frame (v.site);
    field.set_trunks ({}, {});
    const auto probe = [&] (plan_position_t at) {
      return field.cast_down (
        tray.world (displacement (x_of (at), 1.2f * u::m, z_of (at))),
        .02f * u::m,
        1.3f * u::m);
    };
    const auto height = [&] (plan_position_t at) {
      const auto hit = probe (at);
      MOPPE_CHECK (hit.hit);
      return y_of (hit.point) - y_of (tray.at);
    };
    using enum sand::ObstacleState;
    MOPPE_CHECK (sand::obstacle_state (v.p) == playing);
    sand::begin (v.p);
    MOPPE_CHECK (sand::obstacle_state (v.p) == playing);
    sand::obstacles (field, 12, v.site, v.p);
    field.focus (tray.at);
    MOPPE_CHECK (abs (height (dig::axle) - dig::datum) < .01f * u::m);
    MOPPE_CHECK (height (plan_position (1.03f, 0)) > .16f * u::m);
    MOPPE_CHECK (!probe (plan_position (0, -.99f)).hit);
    sand::mount (v.p);
    v.tap (SandLever::scoop);
    sand::end (v.p);
    MOPPE_CHECK (sand::obstacle_state (v.p) == finishing);
    sand::obstacles (field, 12, v.site, v.p);
    MOPPE_CHECK (height (dig::axle) > .4f * u::m);
    v.wait (2);
    MOPPE_CHECK (sand::obstacle_state (v.p) == parked);
    sand::obstacles (field, 12, v.site, v.p);
    const auto arm = dig::mechanism (v.p.digger.boom, v.p.digger.curl);
    const auto scoop = dig::swing (v.p.digger.yaw, arm.bearing.x);
    MOPPE_CHECK (height (scoop) > dig::spindle (v.p) + arm.bearing.y);
    sand::begin (v.p);
    sand::obstacles (field, 12, v.site, v.p);
    MOPPE_CHECK (height (scoop) < .16f * u::m);
    MOPPE_CHECK (height (dig::axle) < .16f * u::m);
    SandRide patch (true);
    sand::obstacles (field, 12, patch.site, patch.p);
    MOPPE_CHECK (!probe (dig::axle).hit);
  }

  MOPPE_TEST (sand_digger_scoops_carries_and_tips_real_sand) {
    for (bool patch : { false, true })
      for (int hz : { 15, 24, 60, 120 }) {
        SandRide v (patch);
        const auto total = v.volume ();
        const auto before = v.p.depth;
        const auto& d = v.p.digger;
        v.tap (SandLever::scoop);
        v.wait (2, hz);
        MOPPE_CHECK (d.load > .25f * dig::litre && d.load <= sand::shovel);
        MOPPE_CHECK (d.stroke == DigStroke::idle);
        MOPPE_CHECK (abs (total - v.volume ()) < .001f * dig::litre);
        const auto carried = d.load;
        sand::drive (v.p, SandLever::right, true);
        v.wait (1, hz);
        sand::drive (v.p, SandLever::right, false);
        MOPPE_CHECK (d.yaw == dig::left);
        MOPPE_CHECK (d.load == carried);
        v.tap (SandLever::dump);
        v.wait (3, hz);
        MOPPE_CHECK (d.load == cubic_meters_t {} && v.p.falling.empty ());
        MOPPE_CHECK (abs (d.tipped - carried) < .0001f * dig::litre);
        MOPPE_CHECK (abs (total - v.volume ()) < .001f * dig::litre);
        int dug = 0, filled = 0;
        for (std::size_t i = 0; i < before.size (); ++i) {
          dug += v.p.depth[i] < before[i] - .005f * u::m;
          filled += v.p.depth[i] > before[i] + .005f * u::m;
        }
        MOPPE_CHECK (dug > 3 && filled > 3);
      }
  }

  MOPPE_TEST (sand_castle_takes_three_real_catches_and_survives_leaving) {
    SandRide v;
    const auto total = v.volume ();
    for (int i = 1; i <= 3; ++i) {
      v.tap (SandLever::scoop);
      v.wait (2);
      v.tap (SandLever::dump);
      v.wait (3);
      MOPPE_CHECK (v.p.bucket.load >= SandCastle::mould);
      v.tap (SandLever::dump);
      v.wait (2);
      MOPPE_CHECK (v.p.castle.towers == i);
      MOPPE_CHECK (abs (total - v.volume () - i * SandCastle::mould) <
                   .001f * dig::litre);
    }
    sand::end (v.p);
    sand::begin (v.p);
    MOPPE_CHECK (v.p.castle.towers == 3);
    sand::mount (v.p);
    v.tap (SandLever::dump);
    MOPPE_CHECK (v.p.castle.towers == 3);
    v.wait (2);
    v.tap (SandLever::dump);
    MOPPE_CHECK (v.p.castle.towers == 0);
    MOPPE_CHECK (abs (total - v.volume ()) < .001f * dig::litre);
  }

  MOPPE_TEST (sand_digger_fast_drag_and_early_dismount_conserve_volume) {
    for (const auto width : { 430.f, 900.f, 1280.f }) {
      SandRide v;
      const auto total = v.volume ();
      v.point (.47f * u::rad, width * u::pt, 720.f * u::pt);
      sand::button (v.p, true, true);
      v.point (-.38f * u::rad, width * u::pt, 720.f * u::pt);
      sand::button (v.p, true, false);
      const auto chosen = v.p.digger.bearing;
      sand::pointer (
        v.p, 1.f * u::pt, 420.f * u::pt, width * u::pt, 720.f * u::pt);
      MOPPE_CHECK (v.p.digger.bearing == chosen);
      sand::end (v.p);
      v.wait (5);
      MOPPE_CHECK (!v.p.digger.riding && !v.p.active);
      MOPPE_CHECK (v.p.digger.tipped > .25f * dig::litre);
      MOPPE_CHECK (v.p.digger.stroke == DigStroke::idle);
      MOPPE_CHECK (v.p.falling.empty ());
      MOPPE_CHECK (abs (total - v.volume ()) < .001f * dig::litre);
      const auto bed = v.p.depth;
      sand::begin (v.p);
      MOPPE_CHECK (v.p.depth == bed && !v.p.digger.riding);
      sand::mount (v.p);
      MOPPE_CHECK (v.p.depth == bed && v.p.digger.riding);
    }
  }

  MOPPE_TEST (sand_digger_short_click_carries_then_fills_the_hand_pail) {
    SandRide v;
    const auto volume = v.volume ();
    MOPPE_CHECK (length (v.p.spoon.at - dig::axle) > .67f * u::m);
    v.point (.49f * u::rad, 960.f * u::pt, 540.f * u::pt);
    sand::button (v.p, true, true);
    sand::step (v.p, .08f * u::s);
    sand::button (v.p, true, false);
    v.wait (2);
    const auto carried = v.p.digger.load;
    MOPPE_CHECK (carried > .25f * dig::litre);
    // The kid can switch tools to move the pail under the raised load.
    sand::end (v.p);
    sand::begin (v.p);
    const auto target = dig::swing (-.36f * u::rad, .70f * u::m);
    v.p.bucket.at = target;
    sand::end (v.p);
    sand::mount (v.p);
    MOPPE_CHECK (v.p.bucket.at == target && v.p.digger.load == carried);
    v.point (-.36f * u::rad, 960.f * u::pt, 540.f * u::pt);
    sand::button (v.p, true, true);
    sand::button (v.p, true, false);
    v.wait (3);
    MOPPE_CHECK (v.p.digger.load == cubic_meters_t {});
    MOPPE_CHECK (v.p.bucket.load > .5f * carried);
    MOPPE_CHECK (abs (v.volume () - volume) < .001f * dig::litre);
  }

  MOPPE_TEST (sand_digger_feet_and_tray_follow_the_moving_surface) {
    for (bool patch : { false, true }) {
      SandRide v (patch);
      sand::drive (v.p, SandLever::right, true);
      for (int tick = 0; tick < 125; ++tick) {
        if (tick == 52) {
          sand::drive (v.p, SandLever::right, false);
          sand::drive (v.p, SandLever::left, true);
        }
        sand::step (v.p, (1.f / 60) * u::s);
        const auto origin = sand::seat (v.p, v.site).at;
        const auto rig = sand::rider (v.p, v.site);
        for (int side : { 0, 1 })
          for (const auto& foot : { rig.heel[side], rig.toe[side] }) {
            const auto at = origin + (foot - position_t {});
            const auto above =
              y_of (at) - sand::height (v.p, v.site, plan (at));
            MOPPE_CHECK (above > -.016f * u::m && above < .067f * u::m);
          }
      }
      render::DrawList dl;
      const auto eye =
        sand::digger_camera (v.p, v.site, 1.6f * aspect_ratio[one]);
      for (bool shadow : { false, true }) {
        dl.clear (eye.position);
        sand::draw (dl, v.p, v.site, {}, shadow);
        MOPPE_CHECK (!dl.empty ());
        for (const auto& q : dl.vertices ()) {
          MOPPE_CHECK (std::abs (q.px) + std::abs (q.py) + std::abs (q.pz) <
                       11.f);
          MOPPE_CHECK (std::isfinite (q.nx + q.ny + q.nz));
        }
      }
    }
  }

  MOPPE_TEST (sand_digger_four_bar_and_grips_follow_the_stroke) {
    SandRide v;
    v.tap (SandLever::scoop);
    for (int i = 0; i < 250; ++i) {
      if (i == 120)
        v.tap (SandLever::dump);
      sand::step (v.p, (1.f / 60) * u::s);
      const auto& d = v.p.digger;
      const auto links = dig::mechanism (d.boom, d.curl);
      MOPPE_CHECK (links.grip[0].x > .212f * u::m);
      const auto distance = [] (dig::Link a, dig::Link b) {
        return length (plan_displacement (a.x - b.x, a.y - b.y));
      };
      MOPPE_CHECK (abs (distance (links.nose, links.pin) - .47871f * u::m) <
                   .0001f * u::m);
      MOPPE_CHECK (abs (distance (links.rocker, links.elbow) - .49142f * u::m) <
                   .0001f * u::m);
      const auto hits = dig::targets (v.p, v.site);
      const auto rig = sand::rider (v.p, v.site);
      for (int side : { 0, 1 }) {
        const auto to_grip = hits[1 + side] - hits[0];
        const auto where = hand_grip (rig, side) - position_t {};
        MOPPE_CHECK ((to_grip - where).magnitude () < .03f * u::m);
      }
    }
  }
}
