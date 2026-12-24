#include "christmas.hh"

#include <moppe/gfx/signal.hh>
#include <moppe/render/tube.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/model_mesh.hh>

#include <cmath>
#include <fstream>
#include <numbers>

namespace moppe::garden {
  namespace {
    using namespace render;
    using u::m;
    constexpr float pi = std::numbers::pi_v<float>;
    constexpr DisplayColor gold { 1.f, .72f, .22f }, pearl { 1.f, .97f, .81f },
      pine { .04f, .26f, .16f }, red { .84f, .07f, .08f };
    const Vec3 up (0, 1, 0), shelf (-.55f, 2.04f, -3.29f);

    void ball (DrawList& dl, Vec3 at, meters_t radius, DisplayColor color) {
      dl.push ();
      dl.translate (at);
      dl.color (color);
      dl.sphere (radius, 10, 7);
      dl.pop ();
    }

    void rod (DrawList& dl,
              Vec3 a,
              Vec3 b,
              meters_t r,
              meters_t end,
              DisplayColor color,
              int sides = 12) {
      dl.color (color);
      dl.begin (Prim::Triangles);
      tube (dl, position (a), position (b), { r, end, sides });
      dl.end ();
    }

    void star (DrawList& dl, Vec3 at, meters_t size) {
      if (size < .002f * m)
        return;
      dl.lit (false);
      for (Vec3 axis : { up, Vec3 (.72f, 0, 0), Vec3 (0, 0, .5f) })
        for (int sign : { -1, 1 })
          rod (dl,
               at,
               at + axis * (sign * meters_value (size)),
               .145f * size,
               .001f * m,
               pearl,
               5);
      dl.lit (true);
    }

    void decorations (DrawList& dl, seconds_t now) {
      const auto clock = seconds_value (now);
      // A tall oak back remains when the cutaway lifts the upper walls.
      for (int i = -4; i <= 4; ++i) {
        dl.push ();
        dl.translate (shelf[0] + i * .18f, 1.32f, -3.48f);
        dl.scale (.178f, 2.64f, .065f);
        dl.color (.28f + .018f * (i % 3), .16f, .087f);
        dl.cube (1.f);
        dl.pop ();
      }
      dl.push ();
      dl.translate (shelf + Vec3 (0, -.035f, -.09f));
      dl.scale (1.68f, .07f, .4f);
      dl.color (.47f, .23f, .10f);
      dl.cube (1.f);
      dl.pop ();
      for (int side : { -1, 1 }) {
        Vec3 p = shelf + Vec3 (.62f * side, 0, -.06f);
        rod (dl,
             p - up * .32f + Vec3 (0, 0, -.16f),
             p - up * .054f,
             .025f * m,
             .025f * m,
             gold);
        rod (dl, p, p + up * .18f, .047f * m, .047f * m, red);
        star (dl,
              p + up * .215f,
              .055f * m + .01f * m * std::sin (8 * clock + side));
      }
      const Vec3 base (1.79f, 0, -2.9f);
      rod (dl, base, base + up * .48f, .14f * m, .12f * m, gold);
      for (int i = 0; i < 5; ++i) {
        auto p = base + up * (.27f + .31f * i);
        rod (
          dl, p, p + up * .81f, .63f * m - .09f * m * i, .012f * m, pine, 19);
        for (int j = 0; j < 14; ++j) {
          const auto a = (j * 2 * pi / 14 + i * .29f) * u::rad;
          auto q = p +
                   Vec3 (std::cos (radians_value (a)),
                         0,
                         std::sin (radians_value (a))) *
                     (.59f - .085f * i) +
                   up * .07f;
          dl.lit (j % 2 == 0);
          ball (dl,
                q,
                j % 2 ? .024f * m : .053f * m,
                j % 2   ? pearl
                : j % 3 ? red
                        : gold);
          dl.lit (true);
        }
      }
      star (dl, base + up * 2.38f, .21f * m);
      Vec3 last;
      for (int i = 0; i <= 48; ++i) {
        auto p = Vec3 ((i - 24) * .097f,
                       2.6f - .24f * std::abs (std::sin (i * pi / 16)),
                       -3.32f);
        if (i)
          rod (dl, last, p, .009f * m, .009f * m, pine, 5);
        dl.lit (false);
        ball (dl,
              p,
              .027f * m + .009f * m * std::sin (clock * 3 + i),
              i % 3 ? gold : pearl);
        dl.lit (true);
        last = p;
      }
    }

    void wine (DrawList& dl, Vec3 base, Vec3 axis, bool sealed) {
      auto layer =
        [&] (meters_t a, meters_t b, meters_t r, meters_t s, DisplayColor c) {
          rod (dl,
               base + axis * meters_value (a),
               base + axis * meters_value (b),
               r,
               s,
               c,
               20);
        };
      dl.material (.22f, .16f, .95f);
      layer (0.f * m, .22f * m, .069f * m, .067f * m, pine);
      layer (.22f * m, .293f * m, .067f * m, .025f * m, pine);
      layer (.293f * m, .415f * m, .025f * m, .022f * m, gold);
      layer (.383f * m, .402f * m, .031f * m, .031f * m, gold);
      layer (.053f * m, .177f * m, .070f * m, .070f * m, gold);
      layer (.063f * m, .167f * m, .071f * m, .071f * m, pearl);
      layer (.101f * m, .133f * m, .072f * m, .072f * m, red);
      if (sealed)
        layer (.413f * m, .453f * m, .026f * m, .03f * m, gold);
      dl.plain ();
    }

    void flute (DrawList& dl, Vec3 grip, seconds_t now) {
      auto bowl = grip + up * .062f;
      dl.material (.25f, .12f, 1.f);
      rod (
        dl, grip - up * .055f, grip - up * .048f, .039f * m, .036f * m, pearl);
      rod (dl, grip - up * .05f, bowl, .006f * m, .006f * m, pearl);
      rod (dl, bowl, bowl + up * .103f, .014f * m, .038f * m, gold);
      rod (
        dl, bowl + up * .103f, bowl + up * .111f, .039f * m, .039f * m, pearl);
      for (int i = 0; i < 7; ++i) {
        const auto a = i * 2.4f * u::rad;
        const auto rise = .12f * m / u::s * now + i * .03f * m;
        ball (dl,
              bowl + Vec3 (.022f * std::cos (radians_value (a)),
                           .11f + std::fmod (meters_value (rise), .07f),
                           .02f * std::sin (radians_value (a))),
              .004f * m,
              pearl);
      }
      dl.plain ();
    }

    // Drive just the arm from the held pose. Feet keep their walking gait.
    Vec3 grasp (game::AvatarSkeleton& k, int side, Vec3 target) {
      game::HoldPose hold;
      hold.pelvis = k.pelvis;
      hold.facing = k.forward;
      for (int i = 0; i < 2; ++i) {
        hold.ankle[i] = k.ankle[i];
        hold.wrist[i] = k.wrist[i];
        hold.knee_pole[i] = direction_value (k.forward);
        hold.elbow_pole[i] = direction_value (k.right) * (i ? .7f : -.7f) - up;
      }
      hold.grasp (side, position (target), { k.forward, k.right });
      const auto solved = game::pose_holding (hold);
      k.shoulder[side] = solved.shoulder[side];
      k.elbow[side] = solved.elbow[side];
      k.wrist[side] = solved.wrist[side];
      k.hand[side] = solved.hand[side];
      return position_value (game::hand_grip (k, side));
    }

    game::AvatarSkeleton
    walker (seconds_t now, radians_t yaw, speed_t pace = {}) {
      game::WalkerPose w;
      w.heading = unit_direction (
        { std::sin (radians_value (yaw)), 0, std::cos (radians_value (yaw)) });
      w.stride_speed = pace;
      w.stride_phase =
        std::fmod (seconds_value (now) * 1.13f, 1.f) * proportion[one];
      return game::pose_on_ground (w, now, false, nullptr);
    }
  }

  std::optional<Christmas> Christmas::load (const Survey& site) {
    if (!site.interior.floor || site.directory.empty ())
      return {};
    std::ifstream file (site.directory / "jul.txt");
    float x, z;
    if (!(file >> x >> z))
      return {};
    const auto& floor = *site.interior.floor;
    auto room = game::SiteFrame::at_height (floor.area.frame, floor.top);
    room.at = room.world (displacement (Vec3 (x, 0, z)));
    if (!floor.area.contains (plan (room.at)))
      return {};
    return Christmas { .lounge = room };
  }

  void Christmas::start () {
    playing = true;
    idle = {};
    time = {};
    hat.reset ();
  }

  void Christmas::finish () {
    playing = false;
    toasted = true;
    idle = {};
    hat.reset ();
  }

  void Christmas::advance (seconds_t dt) {
    if (!playing)
      idle += dt;
    else if ((time += dt) >= end)
      finish ();
  }

  position_t Christmas::bottle () const {
    return lounge.world (displacement (shelf + up * .2f));
  }

  Frame Christmas::camera (Frame f) const {
    const auto t = seconds_value (time);
    displacement_t eye, focus;
    meters_t span;
    if (time < 1.08f * u::s) {
      eye = displacement (.16f * m, 1.82f * m, 2.85f * m);
      focus = displacement (-1.21f * m, .95f * m, 1.77f * m);
      span = 2.21f * m;
    } else if (time < 3.5f * u::s) {
      eye =
        displacement (1.8f * m - time * (.6f * m / u::s), 2.51f * m, 3.26f * m);
      focus = displacement (-.45f * m, 1.08f * m, time * (-.38f * m / u::s));
      span = 4.1f * m;
    } else if (time < 5.65f * u::s) {
      eye = displacement (-1.67f * m, 1.58f * m, -.59f * m);
      focus = displacement (-.41f * m, 1.78f * m, -2.96f * m);
      span = 1.96f * m;
    } else if (time < 9.9f * u::s) {
      eye = displacement ((-.38f + .15f * (t - 6)) * m, 1.53f * m, 1.74f * m);
      focus = displacement (-.32f * m, 1.47f * m, -.76f * m);
      span = 1.84f * m;
    } else {
      const auto ease = smoothstep (10, 16, t);
      eye = displacement (
        .32f * m - .56f * m * ease, 1.61f * m, 1.74f * m - .38f * m * ease);
      focus = displacement (0.f * m, 1.54f * m, -.54f * m);
      span = 1.64f * m - .21f * m * ease;
    }
    f.eye = lounge.world (eye);
    f.focus = lounge.world (focus);
    f.forward = normalized (position_value (f.focus) - position_value (f.eye));
    f.right = normalized (cross (f.forward, up));
    f.up = cross (f.right, f.forward);
    f.focal =
      std::min (f.height, f.width * .75f) * ((focus - eye).magnitude () / span);
    return f;
  }

  void Christmas::wear_hat (DrawList& dl,
                            game::AvatarSkeleton k,
                            position_t origin,
                            seconds_t now) {
    hat.step (k, { .time = now, .origin = origin, .yule = true });
    k.pompom_sway = hat.pompom ();
    game::draw_yule_hat (dl, k, false, {});
  }

  void Christmas::draw (Renderer& r, DrawList& dl, const View& view) {
    const auto now = view.elapsed;
    const auto clock = seconds_value (now);
    const auto t = playing ? seconds_value (time) : -1.f;
    dl.clear ();
    dl.push ();
    dl.mult (game::model_mesh::body_frame (
      lounge.at, lounge.forward, unit_direction (up)));
    dl.lit (true);
    decorations (dl, now);
    if (t < 4.45f) {
      wine (dl, shelf, up, true);
      for (int i = 0; i < 6; ++i) {
        const auto a = clock * 1.8f + i * 2.4f;
        star (dl,
              shelf + Vec3 (.16f * std::sin (a), .07f + i * .076f, .1f),
              .115f * m * std::pow (std::abs (std::sin (a * 1.7f)), 7.f));
      }
    }
    const game::figure::ScopedStream stream (r, 1, now);
    auto draw_person = [&] (game::AvatarSkeleton body,
                            bool marcel,
                            displacement_t at,
                            radians_t recline = {}) {
      const game::figure::ScopedAvatar look (&looks[marcel ? 3 : 2].style);
      dl.push ();
      dl.translate (at);
      if (recline != radians_t {}) {
        dl.translate (0, .95f, 0);
        dl.rotate (recline, 1, 0, 0);
        dl.translate (0, -.95f, 0);
      }
      game::figure::draw (dl, body);
      if (marcel)
        wear_hat (dl, body, lounge.world (at), now);
      dl.pop ();
    };
    if (t < 9.9f) {
      const auto phase = std::fmod (seconds_value (idle), 24.f);
      const auto rest =
        (1 - smoothstep (7, 8.4f, phase) + smoothstep (21, 22.4f, phase)) *
        (1 - smoothstep (.38f, 1.14f, t));
      const auto wander =
        smoothstep (8.4f, 12, phase) - smoothstep (17, 21, phase);
      const auto walk = smoothstep (.95f, 3.65f, t);
      const auto back = smoothstep (5.05f, 6.66f, t);
      const auto from =
        Vec3 (-.89f - .49f * rest, -.26f * rest, 1.77f - 2.43f * wander);
      auto at = from * (1 - walk) + Vec3 (-.32f, 0, -2.98f) * walk +
                Vec3 (-.13f, 0, 2.28f) * back;
      at +=
        up * (.21f * (smoothstep (3.7f, 4.37f, t) - smoothstep (4.5f, 5, t)));
      const auto yaw =
        playing ? pi * (1 - smoothstep (4.68f, 5.65f, t))
                : pi * (.5f + .5f * rest + .5f * smoothstep (8, 9, phase) -
                        smoothstep (12, 14, phase) +
                        .5f * smoothstep (20, 21, phase));
      const speed_t pace =
        playing ? 1.7f * m / u::s * std::abs (std::sin (pi * (walk + back)))
                : 1.1f * m / u::s * std::sin (pi * wander);
      auto man = walker (now, yaw * u::rad, pace);
      if (rest > .5f)
        man.eyes_closed = rest * blend_weight[one];
      if (t > 3.55f) {
        auto raise = smoothstep (3.55f, 4.42f, t);
        auto down = smoothstep (4.45f, 5.48f, t);
        auto reach = shelf + up * .09f - at;
        auto target = Vec3 (-.25f, .92f, .06f) * (1 - raise) +
                      reach * (raise - down) + Vec3 (.29f, 1.24f, .42f) * down;
        auto grip = at + grasp (man, 1, target);
        if (t >= 4.45f) {
          auto axis =
            normalized (up + Vec3 (.92f, 0, .15f) * smoothstep (6, 7, t));
          auto base = grip - axis * .09f;
          auto neck = base + axis * .42f;
          wine (dl, base, axis, time < pop);
          if (t > 6.1f) {
            auto draw = smoothstep (6.1f, 7.14f, t);
            auto sweep = smoothstep (7.57f, 8.03f, t);
            auto lower = smoothstep (8.08f, 9.34f, t);
            auto hand =
              at + grasp (man,
                          0,
                          { -.26f + .26f * sweep - .38f * lower,
                            .88f + .29f * draw + .23f * sweep - .43f * lower,
                            .48f });
            auto aim = normalized (neck - hand);
            aim[1] += -1.f * (1 - draw) + .81f * (sweep - .5f) - 1.46f * lower;
            auto tip = hand + normalized (aim) * (.88f * draw + .01f);
            auto a = normalized (tip - hand);
            dl.material (.92f, .12f, .7f);
            rod (
              dl, hand - a * .12f, hand + a * .1f, .026f * m, .026f * m, gold);
            rod (
              dl, hand + a * .09f, hand + a * .12f, .088f * m, .086f * m, gold);
            if (draw > .18f) {
              auto bend = hand + (tip - hand) * .73f;
              rod (dl, hand + a * .12f, bend, .028f * m, .033f * m, pearl, 6);
              rod (dl, bend, tip + up * .052f, .033f * m, .002f * m, pearl, 6);
              star (dl,
                    tip + up * .052f,
                    .10f * m * std::abs (std::sin (clock * 7)));
            }
            dl.plain ();
          }
          if (time >= pop) {
            const auto age = seconds_value (time - pop);
            auto fly = neck + axis * (age * 3.6f) - up * (age * age * 2.4f);
            rod (dl, fly, fly + axis * .062f, .027f * m, .033f * m, gold);
            for (int i = 0; i < 96; ++i) {
              const auto d = age - i * .009f;
              if (d < 0 || d > 1)
                continue;
              const auto v =
                axis * (1.3f + .16f * (i % 11)) +
                Vec3 (std::cos (i * 2.4f), .47f, std::sin (i * 2.4f)) * .67f;
              auto p = neck + v * d - up * (d * d * 2.6f);
              ball (dl, p, .017f * m * (1 - d), i % 2 ? gold : pearl);
            }
          }
        }
      }
      if (playing || view.avatar != 3)
        draw_person (man, true, displacement (at), rest * 1.49f * u::rad);
      if (playing || view.avatar == 3)
        draw_person (walker (now, -1.92f * u::rad),
                     false,
                     displacement (1.34f * m, 0.f * m, .05f * m));
    } else {
      const auto meet =
        smoothstep (10.15f, 11.6f, t) - .62f * smoothstep (11.85f, 13.4f, t);
      for (int side : { -1, 1 }) {
        const bool marcel = side < 0;
        const displacement_t at =
          displacement (.55f * m * side, 0.f * m, -.67f * m);
        auto body = walker (
          now, -side * (.92f - .58f * smoothstep (12.7f, 14, t)) * u::rad);
        auto grip =
          grasp (body,
                 marcel ? 1 : 0,
                 { -side * (.27f + .24f * meet), 1.12f + .25f * meet, .33f });
        draw_person (body, marcel, at);
        flute (dl, displacement_value (at) + grip, now);
      }
      if (time >= clink) {
        auto age = seconds_value (time - clink);
        star (
          dl, { 0, 1.54f, -.31f }, .22f * m * (1 - smoothstep (0, .55f, age)));
        for (int i = 0; i < 62; ++i) {
          auto d = std::fmod (age * .36f + i * .137f, 1.f);
          star (dl,
                { 1.4f * std::sin (i * 2.4f + age * .12f),
                  .42f + 2.2f * d,
                  -1.3f - .18f * (i % 7) },
                .049f * m * std::sin (d * pi) * smoothstep (0, .7f, age));
        }
      }
    }
    dl.pop ();
    r.draw_list (dl);
  }
}
