#include <moppe/game/toboggan.hh>

#include <moppe/game/frame_view.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/render/draw.hh>

#include <cmath>

namespace moppe::game {
  void Toboggan::frame (FrameViewInput& input) const {
    auto& camera = input.selected_camera;
    const auto top = bed (start);
    auto eye = displacement (-19.f * u::m, top + 4.f * u::m, -56.f * u::m);
    auto look = displacement (-10.f * u::m, top + 1.f * u::m, -66.f * u::m);
    switch (view) {
    case View::ride: {
      const auto turn = phase == Phase::running
                          ? line (z + 3.f * u::m) - line (z - 3.f * u::m)
                          : meters_t {};
      eye = sled () + displacement (-turn * 2 / 3, 2.35f * u::m, -4.2f * u::m);
      look = sled () + displacement (turn / 2, .42f * u::m, 3.f * u::m);
      break;
    }
    case View::bend:
      eye = displacement (
        3.f * u::m, bed (-32.f * u::m) + 4.f * u::m, -38.f * u::m);
      look = displacement (-8.f * u::m, bed (-32.f * u::m), -32.f * u::m);
      break;
    case View::shore:
      eye = displacement ({ -16, 7, -7 });
      look = displacement ({ 0, 1, 6 });
      break;
    case View::boat:
      eye = displacement (-8.f * u::m, 3.f * u::m, boat - 5.f * u::m);
      look = displacement ({}, 1.f * u::m, boat + 1.f * u::m);
      break;
    case View::bus:
      eye = displacement (bus - 17.f * u::m, top + 4.f * u::m, -65.f * u::m);
      look = displacement (bus - 6.f * u::m, top + 1.f * u::m, -70.f * u::m);
      break;
    default:
      break;
    }
    auto lens = 62.f * u::deg;
    if (trailer) {
      const auto t = seconds_value (*trailer);
      const auto subject = sled () + displacement ({ 0, .84f, 0 });
      look = subject;
      lens = 48.f * u::deg;
      if (t < 1.75f) {
        eye = sled () + displacement ({ -2.4f + t, .58f, 2.9f });
      } else if (t < 4.7f) {
        eye = sled () + displacement ({ .5f, 1.82f, -3.4f });
        look += displacement ({ 0, -.16f, 2 });
        lens = 66.f * u::deg;
      } else if (t < 6.5f) {
        eye = displacement (
          -7.f * u::m, bed (-32.f * u::m) + 2.7f * u::m, -29.f * u::m);
      } else if (t < 9.5f) {
        eye = displacement ((3.f - (t - 6.5f)) * u::m,
                            bed (-32.f * u::m) + 4.f * u::m,
                            -38.f * u::m);
        look = displacement (
          -7.f * u::m, bed (-32.f * u::m) + .6f * u::m, -33.f * u::m);
      } else if (t < 12.75f) {
        eye = displacement ({ 5.7f, 1.6f, 6.f - (t - 9.5f) });
        lens = 42.f * u::deg;
      } else if (t < 15.25f) {
        eye = displacement (-19.f * u::m, top + 5.5f * u::m, -58.f * u::m);
        look = displacement (-11.f * u::m, top + 1.f * u::m, -67.f * u::m);
        lens = 56.f * u::deg;
      } else if (t < 18.25f) {
        eye = displacement (
          (-7.f - (t - 15.25f)) * u::m, top + 1.65f * u::m, -61.8f * u::m);
        look = displacement (-9.f * u::m, top + 1.1f * u::m, -65.8f * u::m);
        lens = 65.f * u::deg;
      } else if (t < 20.6f) {
        eye = sled () + displacement ({ -.9f, 1.95f, -3.65f });
        look += displacement ({ 0, -.45f, 2.5f });
        lens = 70.f * u::deg;
      } else if (t < 24.1f) {
        eye = displacement ({ 8.5f, 1.23f, 7.f + (t - 20.6f) * 1.2f });
        lens = 38.f * u::deg;
      } else {
        const auto pull = t - 24.1f;
        eye = displacement (
          { -6.f - 3 * pull, 3.f + 3.5f * pull, 18.f + 3 * pull });
        look = displacement ({ 0, 1.6f, 9.f - 2 * pull });
      }
    }
    camera.position = site.world (eye);
    const auto floor =
      mov::ground_under (input.surface, camera.position) + .65f * u::m;
    if (y_of (camera.position) < floor)
      camera.position = at_height (plan (camera.position), floor);
    camera.forward = direction_of (site.world (look) - camera.position);
    camera.eye_residual = {};
    camera.view = Mat4::look_at (
                    Vec3 (), direction_value (camera.forward), Vec3 (0, 1, 0)) *
                  Mat4::translation (-position_value (camera.position));
    camera.field_of_view = lens;
    input.capture_field_of_view = camera.field_of_view;
    input.hide_player = true;
    input.reveal_player = false;
    input.override_depth_of_field = FrameDepthOfField {};
  }

  void Toboggan::draw (render::DrawList& d) const {
    using C = DisplayColor;
    constexpr C pine (.78f, .54f, .31f), oak (.47f, .29f, .16f),
      red (.82f, .12f, .055f), cream (1, .93f, .75f), sun (1, .64f, .04f),
      ink (.085f, .11f, .14f), blue (.13f, .27f, .53f), leaf (.27f, .43f, .12f);
    constexpr C jackets[] {
      red, blue, sun, { .16f, .56f, .48f }, { .72f, .36f, .57f }, cream
    };
    render::DrawList::Object world (d);
    d.translate (site.at);
    const auto f = direction_value (site.forward);
    d.rotate (std::atan2 (f[0], f[2]) * u::rad, 0, 1, 0);
    const auto box = [&] (C tint, displacement_t centre, displacement_t size) {
      d.push ();
      d.color (tint);
      d.translate (centre);
      d.scale (displacement_value (size));
      d.cube (1.f * u::m);
      d.pop ();
    };
    const auto ball = [&] (C tint, displacement_t centre, displacement_t size) {
      d.push ();
      d.color (tint);
      d.translate (centre);
      d.scale (displacement_value (size));
      d.sphere (1.f * u::m, 9, 6);
      d.pop ();
    };
    const auto flag = [&] (displacement_t p, C c) {
      d.push ();
      d.translate (p);
      box (cream, displacement ({ 0, 1, 0 }), displacement ({ .06f, 2, .06f }));
      for (int i = 0; i < 3; ++i)
        box (i == 1 ? cream : c,
             displacement ({ .38f, 1.94f - i * .14f, 0 }),
             displacement ({ .76f, .14f, .035f }));
      ball (sun,
            displacement ({ 0, 2.05f, 0 }),
            displacement ({ .07f, .07f, .07f }));
      d.pop ();
    };
    const auto seconds = seconds_value (clock);
    const auto since = seconds_value (age);
    // Damped heave from the impact velocity, shared by raft and sled.
    const auto heave = phase == Phase::landed
                         ? vertical.numerical_value_in (u::m / u::s) * .034f *
                             std::exp (-3.4f * since) * std::sin (12.f * since)
                         : .035f * std::sin (seconds * 2.2f);
    const auto person = [&] (int id, displacement_t p, bool seated, bool ice) {
      d.push ();
      d.translate (p);
      if (!seated)
        d.rotate (.056f * std::sin (seconds * 3.7f + id) * u::rad, 0, 0, 1);
      const auto coat = jackets[id % 6];
      constexpr C skin (.95f, .68f, .46f);
      const bool flying =
        seated && (phase == Phase::flying || phase == Phase::splash);
      const bool afraid = seated && id % 2 == 0 && id >= 7;
      for (int side : { -1, 1 }) {
        d.push ();
        d.translate (.12f * side, .64f, 0);
        if (seated)
          d.rotate (-1.3f * u::rad, 1, 0, 0);
        box (blue,
             displacement ({ 0, -.29f, 0 }),
             displacement ({ .18f, .56f, .2f }));
        box (ink,
             displacement ({ 0, -.57f, .04f }),
             displacement ({ .2f, .14f, .32f }));
        d.pop ();
        d.push ();
        d.translate (.24f * side, 1.03f, 0);
        d.rotate ((afraid   ? -2.6f
                   : flying ? 2.42f
                   : ice    ? -1.65f
                   : seated ? -1.3f
                            : .2f) *
                    u::rad,
                  1,
                  0,
                  0);
        ball (coat,
              displacement ({ 0, -.19f, 0 }),
              displacement ({ .099f, .26f, .1f }));
        ball (skin,
              displacement ({ 0, -.43f, 0 }),
              displacement ({ .09f, .1f, .09f }));
        d.pop ();
      }
      ball (coat,
            displacement ({ 0, .86f, 0 }),
            displacement ({ .27f, .4f, .22f }));
      box (cream,
           displacement ({ 0, .88f, 0 }),
           displacement ({ .51f, .069f, .43f }));
      ball (skin,
            displacement ({ 0, 1.36f, 0 }),
            displacement ({ .216f, .24f, .21f }));
      ball (oak,
            displacement ({ 0, 1.4f, -.075f }),
            displacement ({ .225f, .23f, .19f }));
      for (int side : { -1, 1 })
        ball (ink,
              displacement ({ side * .083f, 1.36f, .198f }),
              displacement ({ .025f, .03f, .015f }));
      ball (seated ? sun : coat,
            displacement ({ 0, 1.51f, 0 }),
            displacement ({ .25f, .18f, .25f }));
      ball (seated ? sun : coat,
            displacement ({ 0, 1.48f, .2f }),
            displacement ({ .2f, .035f, .134f }));
      if (ice) {
        box (pine,
             displacement ({ .25f, 1.13f, .43f }),
             displacement ({ .085f, .23f, .085f }));
        ball (cream,
              displacement ({ .25f, 1.28f, .43f }),
              displacement ({ .108f, .11f, .107f }));
      }
      d.pop ();
    };
    // Butt the sleepers together on the centreline. The outside edge of
    // the bank gets its own posts and a painted guard strip.
    for (int i = -256; i < 0; ++i) {
      const auto a = i * .25f * u::m, b = a + .25f * u::m;
      const auto x = meters_value (line (a)), y = meters_value (deck (a)),
                 s = meters_value (a);
      const auto dx = meters_value (line (b) - line (a));
      const auto dy = meters_value (deck (b) - deck (a));
      const bool timber =
        (works.bank && i >= -176 && i < -80) || (works.ramp && i >= -20);
      d.push ();
      d.translate (x, y, s);
      d.rotate (std::atan2 (dx, .25f) * u::rad, 0, 1, 0);
      const auto pitch = -std::atan2 (dy, std::hypot (.25f, dx)) * u::rad;
      d.rotate (pitch, 1, 0, 0);
      d.rotate (tilt (a), 0, 0, 1);
      const auto width = timber ? 4.4f : 3.8f;
      const auto shade = .025f * (i % 4);
      const C board = timber ? C (.84f + shade, .63f + shade, .39f + shade)
                             : C (.64f, .53f, .39f);
      box (board,
           displacement ({ 0, -.092f, .125f }),
           displacement ({ width, .18f, .29f + std::abs (dx) }));
      for (int side : { -1, 1 }) {
        if (!timber)
          box ({ .75f, .65f, .5f },
               displacement ({ side * .54f, .002f, .125f }),
               displacement ({ .39f, .012f, .28f + std::abs (dx) }));
        else {
          box (i / 4 % 2 ? red : cream,
               displacement ({ side * (width / 2 - .09f), .055f, .125f }),
               displacement ({ .18f, .13f, .28f + std::abs (dx) }));
          if (i % 5 == 0)
            box (oak,
                 displacement ({ side * 2.06f, -.17f, 0 }),
                 displacement ({ .16f, .52f, .15f }));
        }
      }
      if (i % 8 == 0) {
        box (pine,
             displacement ({ 0, -.25f, 0 }),
             displacement ({ 3.6f, .19f, .23f }));
        for (int side : { -1, 1 }) {
          d.push ();
          d.translate (side * 1.35f, -.26f, 0);
          d.rotate (-tilt (a), 0, 0, 1);
          d.rotate (-pitch, 1, 0, 0);
          box (
            oak, displacement ({ 0, -3, 0 }), displacement ({ .22f, 6, .22f }));
          d.pop ();
        }
      }
      d.pop ();
      if (works.lift && i % 4 == 0) {
        const auto next = a + 1.f * u::m;
        const auto across = meters_value (line (next)) - x;
        const auto up = meters_value (bed (next) - bed (a));
        d.push ();
        d.translate (x + 5, meters_value (bed (a)) + 1.54f, s);
        d.rotate (std::atan (across) * u::rad, 0, 1, 0);
        d.rotate (-std::atan2 (up, std::hypot (1.f, across)) * u::rad, 1, 0, 0);
        const auto span = std::hypot (across, up, 1.f);
        box (ink,
             displacement ({ 0, 0, span / 2 }),
             displacement ({ .06f, .06f, span + .01f }));
        d.pop ();
        if (i % 32 == 0)
          box (red,
               displacement ({ x + 5.56f, y - 1.3f, s }),
               displacement ({ .16f, 6, .16f }));
      }
    }
    for (int i = 0; i < 52; ++i) {
      const auto s = -35.f + float (i % 8) * .69f;
      const auto x = -14.f + (i / 8) * .66f + .28f * std::sin (float (i));
      const auto y = meters_value (bed (s * u::m));
      ball (i % 2 ? leaf : C (.4f, .54f, .17f),
            displacement ({ x, y - .27f, s }),
            displacement ({ .64f, .8f, .66f }));
      for (int j = 0; j < 3; ++j) {
        auto bounce = phase == Phase::berries
                        ? std::max (0.f, std::sin (seconds_value (age) * 4.f)) *
                            float (i % 9) * .21f
                        : 0.f;
        ball (blue,
              displacement ({ x + j * .13f, y + .51f + bounce, s - .11f * j }),
              displacement ({ .086f, .09f, .086f }));
      }
    }
    const auto h = meters_value (bed (start));
    for (int x = -20; x <= 0; x += 4)
      for (int s : { -71, -65 })
        box (oak,
             displacement ({ float (x), h - 4, float (s) }),
             displacement ({ .32f, 7.5f, .32f }));
    box (oak,
         displacement ({ -10, h - .25f, -68 }),
         displacement ({ 21, .45f, 8 }));
    for (int i = 0; i < 32; ++i)
      box (i % 3 ? pine : C (.71f, .48f, .3f),
           displacement ({ -10, h - .06f, -64.13f - i * .25f }),
           displacement ({ 21, .11f, .242f }));
    flag (displacement ({ -13.8f, h, -64 }), open ? leaf : red);
    box (ink,
         displacement ({ -10.6f, h + .36f, -64 }),
         displacement ({ .25f, .8f, .25f }));
    d.push ();
    d.translate (-10.6f, h + .7f, -64);
    d.rotate ((manual ? .66f : -.66f) * u::rad, 1, 0, 0);
    box (ink,
         displacement ({ 0, .32f, 0 }),
         displacement ({ .071f, .64f, .071f }));
    ball (
      red, displacement ({ 0, .64f, 0 }), displacement ({ .15f, .15f, .15f }));
    d.pop ();
    if (works.queue)
      for (int side : { -1, 1 }) {
        for (int i = 0; i < 5; ++i)
          box (cream,
               displacement ({ -12 + side * .69f, h + .47f, -65.f - i }),
               displacement ({ .107f, .97f, .107f }));
        box (red,
             displacement ({ -12 + side * .69f, h + .86f, -67 }),
             displacement ({ .11f, .1f, 4.2f }));
      }
    if (works.kiosk) {
      box (red,
           displacement ({ -6, h + 1.3f, -67 }),
           displacement ({ 3.8f, 2.6f, 2.7f }));
      box (ink,
           displacement ({ -6, h + 1.7f, -65.62f }),
           displacement ({ 3.15f, 1.24f, .09f }));
      box (cream,
           displacement ({ -6, h + 1, -65.39f }),
           displacement ({ 3.6f, .16f, .62f }));
      for (int i = 0; i < 13; ++i) {
        box (i % 2 ? red : cream,
             displacement ({ -8.04f + .34f * i, h + 2.7f, -66.5f }),
             displacement ({ .34f, .21f, 4 }));
        box (i % 2 ? red : cream,
             displacement ({ -8.04f + .34f * i, h + 2.5f, -64.5f }),
             displacement ({ .34f, .35f, .09f }));
      }
      ball (cream,
            displacement ({ -6, h + 3.27f, -66 }),
            displacement ({ .58f, .61f, .58f }));
      ball ({ 1, .58f, .52f },
            displacement ({ -6, h + 3.91f, -66 }),
            displacement ({ .44f, .45f, .44f }));
    }
    if (open || bus > -36.f * u::m || view == View::bus) {
      d.push ();
      d.translate (meters_value (bus) - 11, h, -70.5f);
      const auto settle = seconds_value (stop);
      d.rotate (-.055f * std::exp (-3.f * settle) * std::sin (10.f * settle) *
                  u::rad,
                0,
                0,
                1);
      box (
        sun, displacement ({ 0, 1.45f, 0 }), displacement ({ 8, 2.15f, 2.4f }));
      box (cream,
           displacement ({ 0, 2.57f, 0 }),
           displacement ({ 8.04f, .15f, 2.45f }));
      box (ink,
           displacement ({ 0, .89f, 0 }),
           displacement ({ 8.03f, .12f, 2.45f }));
      for (int i = 0; i < 7; ++i)
        box ({ .12f, .22f, .28f },
             displacement ({ i * 1.1f - 3.3f, 1.83f, 0 }),
             displacement ({ .99f, .93f, 2.43f }));
      for (int i : { -1, 1 })
        for (int side : { -1, 1 }) {
          ball (ink,
                displacement ({ 2.65f * i, .45f, side * 1.15f }),
                displacement ({ .49f, .49f, .24f }));
          ball (cream,
                displacement ({ 2.65f * i, .45f, side * 1.36f }),
                displacement ({ .21f, .21f, .064f }));
        }
      d.pop ();
      for (int i = 0; i < arriving; ++i) {
        auto t = seconds_value (stop) - i;
        if (t < 0 || t >= (buying ? 7 : 4))
          continue;
        // Walk around the awning before turning toward the counter.
        const auto a = std::min (1.f, t / 2);
        const auto counter = std::clamp (t - 2, 0.f, 1.f);
        const auto b = std::max (0.f, (t - 3) / 4);
        person (7 + (batch * 4 + i) % 6,
                displacement (
                  { buying ? -9 + 3 * counter - 6 * b : -9 - .75f * t,
                    h + .05f * std::abs (std::sin (t * 9)),
                    buying ? -69 + 4.4f * a - 1.5f * std::max (0.f, 2 * b - 1)
                           : -69 + t }),
                false,
                buying && t > 3);
      }
    }
    int n = 0;
    for (auto [id, ice] : visitors) {
      person (id,
              displacement ({ -12.f + (works.queue ? 0.f : float (n % 3) - 1),
                              h,
                              -65.15f - .68f * n }),
              false,
              ice);
      ++n;
    }
    if (works.raft) {
      d.push ();
      d.translate (0, heave, meters_value (landing ()));
      for (int i = 0; i < 24; ++i)
        box (i % 3 ? pine : oak,
             displacement ({ 0, .32f, i * .25f - 2.875f }),
             displacement ({ 5, .2f, .24f }));
      for (int i : { -1, 1 }) {
        flag (displacement ({ 2.35f * i, .42f, 2.75f }), red);
        for (int j = 0; j < 8; ++j)
          box (j % 2 ? cream : red,
               displacement ({ 2.26f * i, .13f, -2.625f + j * .75f }),
               displacement ({ .64f, .39f, .74f }));
      }
      d.pop ();
    }
    if (open || view == View::boat || splash > meters_t {}) {
      d.push ();
      d.translate (
        -4, .21f + .06f * std::sin (seconds * 2), meters_value (boat));
      ball (red, displacement ({ 0, 0, 0 }), displacement ({ 1, .38f, 1.97f }));
      ball (ink,
            displacement ({ 0, .15f, 0 }),
            displacement ({ .78f, .28f, 1.64f }));
      box (cream,
           displacement ({ 0, .42f, 0 }),
           displacement ({ 1.6f, .11f, .34f }));
      box (ink,
           displacement ({ 0, .49f, -1.65f }),
           displacement ({ .52f, .68f, .45f }));
      if (view == View::boat)
        person (player, displacement ({ 0, -.04f, 0 }), true, false);
      d.pop ();
    }
    if (splash > meters_t {}) {
      const auto t = phase == Phase::splash ? seconds_value (age) : 3.f;
      for (int i = 0; i < 32; ++i) {
        const auto a = i * PI / 16, r = 1.f + std::min (2.f, t);
        ball (cream,
              displacement (
                { r * std::cos (a),
                  .08f + std::max (0.f, 4 * t - 5 * t * t) * (1 + i % 3),
                  meters_value (splash) + r * std::sin (a) }),
              displacement ({ .13f, .085f, .14f }));
      }
    }
    d.push ();
    d.translate (sled ());
    if (phase == Phase::running || phase == Phase::ready ||
        phase == Phase::hauling) {
      d.rotate (
        std::atan2 (
          meters_value (line (z + .5f * u::m) - line (z - .5f * u::m)), 1.f) *
          u::rad,
        0,
        1,
        0);
      d.rotate (tilt (z), 0, 0, 1);
      d.rotate (
        -std::atan2 (meters_value (deck (z) - deck (z - .25f * u::m)), .25f) *
          u::rad,
        1,
        0,
        0);
    }
    if (phase == Phase::flying)
      d.rotate (-.8f *
                  std::atan2 (vertical.numerical_value_in (u::m / u::s),
                              speed.numerical_value_in (u::m / u::s)) *
                  u::rad,
                1,
                0,
                0);
    if (phase == Phase::landed) {
      d.translate (0, heave, 0);
      d.rotate (.33f * std::exp (-5.f * since) * std::cos (17.f * since) *
                  u::rad,
                1,
                0,
                0);
    }
    if (phase == Phase::berries) {
      d.translate (0,
                   .52f * std::exp (-2.f * since) *
                     std::abs (std::sin (10.f * since)),
                   0);
      d.rotate ((1.05f - std::exp (-4.f * since) * std::cos (12.f * since)) *
                  u::rad,
                0,
                0,
                1);
    }
    if (phase == Phase::splash)
      d.translate (0, -.33f, 0);
    box (
      red, displacement ({ 0, .29f, 0 }), displacement ({ .77f, .16f, 1.55f }));
    box (pine,
         displacement ({ 0, .39f, 0 }),
         displacement ({ .66f, .07f, 1.42f }));
    box (red,
         displacement ({ 0, .5f, .69f }),
         displacement ({ .78f, .23f, .12f }));
    for (int i : { -1, 1 })
      for (int j : { -1, 1 }) {
        ball (ink,
              displacement ({ i * .42f, .18f, j * .53f }),
              displacement ({ .113f, .18f, .18f }));
        ball (cream,
              displacement ({ i * .52f, .18f, j * .53f }),
              displacement ({ .035f, .09f, .09f }));
      }
    if (phase == Phase::running) {
      const auto chatter = .031f * std::sin (meters_value (z) * 3.14f);
      d.translate (0, chatter, 0);
      d.rotate (-.38f * tilt (z), 0, 0, 1);
      d.rotate ((.14f + chatter) * u::rad, 1, 0, 0);
    }
    if (phase != Phase::hauling)
      person (phase == Phase::ready ? player : rider,
              displacement ({ 0, -.08f, -.29f }),
              true,
              false);
    d.pop ();
  }
}
