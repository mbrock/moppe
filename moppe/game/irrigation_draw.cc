#include <moppe/game/irrigation_detail.hh>

#include <moppe/game/avatar.hh>
#include <moppe/game/camp_tube.hh>
#include <moppe/game/model_mesh.hh>
#include <moppe/render/draw.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game::irrigation {
  using namespace detail;

  namespace art {
    using render::DrawList;
    using render::Prim;
    constexpr auto mm = .001f * m;
    const auto up = unit_direction (Vec3 (0, 1, 0));
    constexpr DisplayColor iron (.186f, .236f, .223f);
    constexpr DisplayColor glint (.613f, .662f, .61f);
    constexpr DisplayColor brass (.796f, .559f, .236f);
    constexpr DisplayColor seal (.084f, .125f, .135f);
    constexpr DisplayColor oxide (.513f, .253f, .112f);
    constexpr DisplayColor red (.882f, .189f, .065f);
    constexpr DisplayColor orange (1.f, .436f, .027f);
    constexpr DisplayColor green (.045f, .403f, .236f);
    constexpr DisplayColor lime (.674f, .849f, .189f);
    constexpr DisplayColor blue (.06f, .33f, .59f);
    constexpr DisplayColor cobalt (.038f, .449f, .986f);
    constexpr DisplayColor cream (.959f, .943f, .804f);
    constexpr DisplayColor clean (.932f, .993f, 1.f);
    constexpr DisplayColor stream (.356f, .719f, .919f);
    constexpr DisplayColor sky (.607f, .873f, .991f);

    radians_t lid_angle (const Irrigation& p) {
      return 1.876f * u::rad *
             smoothstep (0, 1, p.lid.numerical_value_in (one));
    }

    radians_t angle (proportion_t travel) {
      return (.5f * PI * u::rad) *
             (1.f - smoothstep (0, 1, travel.numerical_value_in (one)));
    }

    position_t
    lever_tip (RigaFrame base, proportion_t travel, meters_t length) {
      const auto a = angle (travel);
      return offset (base, libm::sin (a) * length, {}, libm::cos (a) * length);
    }

    // The operator leans with the cover and follows the handle around
    // the spindle, so the wrist and the moving geometry share one path.
    position_t lid_pull (const Irrigation& p, const Waterworks& w) {
      const auto a = lid_angle (p);
      constexpr auto r = Waterworks::lid_radius;
      return offset (w.well,
                     {},
                     Waterworks::lid_height + 1.58f * r * libm::sin (a),
                     r * (1.58f * libm::cos (a) - 1.f));
    }

    proportion_t washing (const Irrigation& p) {
      if (!p.gesture || p.gesture->control.action != Action::wash)
        return {};
      const auto t = scalar_value (p.elapsed / duration (Action::wash));
      return smoothstep (.21f, .42f, t) * (1.f - smoothstep (.74f, .94f, t)) *
             full;
    }

    position_t plate (const Irrigation& p, const Waterworks& w) {
      const auto lift = washing (p).numerical_value_in (one);
      return offset (w.basin,
                     (-.062f + .043f * lift) * m,
                     (-.253f + .389f * lift) * m,
                     (.014f - .04f * lift) * m);
    }

    position_t contact (const Irrigation& p, const Waterworks& w) {
      const auto& g = *p.gesture;
      const auto i = g.control.tap;
      switch (g.control.action) {
      case Action::supply_on:
      case Action::supply_off:
        return lever_tip ({ w.well.at, w.well.forward }, p.valve, .082f * m);
      case Action::raise_lid:
      case Action::lower_lid:
        return lid_pull (p, w);
      case Action::tap_on:
      case Action::tap_off:
        return lever_tip (
          { w.taps[i].handle, w.taps[i].base.forward }, p.handles[i], lever);
      case Action::wash:
        return plate (p, w);
      default:
        return g.at;
      }
    }

    direction_t
    facing (direction_t from, displacement_t d, proportion_t weight) {
      const auto x = displacement_value (d);
      const auto level = Vec3 (x[0], 0, x[2]);
      if (length2 (level) < .001f)
        return from;
      const auto angle =
        yaw_between (from, unit_direction (normalized (level)));
      return unit_direction (yawed (direction_value (from),
                                    angle * weight.numerical_value_in (one)));
    }
  }

  void pose (AvatarSkeleton& body,
             const WalkerPose& actor,
             const Irrigation& p,
             const Waterworks& w,
             plan_extent_t period) {
    if (!p.carrying () && !p.gesture)
      return;
    const auto local = [&] (position_t world) {
      return delta (terrain::nearest_image (world, actor.position, period),
                    actor.position);
    };
    const auto action =
      p.gesture ? p.gesture->control.action : Action::take_coil;
    const auto t =
      p.gesture ? scalar_value (p.elapsed / duration (action)) : 0.f;
    const auto reach =
      smoothstep (0, .39f, t) * (1.f - smoothstep (.68f, 1.f, t));
    const auto grip = local (p.grip.at);
    const auto target = p.gesture ? local (art::contact (p, w)) : grip;
    const auto axis = p.carrying () ? p.grip.forward : actor.heading;
    const auto f = art::facing (axis, target, reach * full);
    const auto ahead = direction_value (f);
    const auto side = RigaFrame { {}, f }.across ();
    const auto right = direction_value (side);
    const auto hand = moved ({}, target);
    const auto height = meters_value (y_of (target));
    const auto crouch = reach * std::clamp ((1.08f - height) / 1.11f, 0.f, 1.f);
    const auto lean = p.carrying () ? .211f : 0.f;
    const auto advance =
      std::clamp (plan (target).magnitude () - .55f * m, -.16f * m, .205f * m);
    // At small angles the shoulders can lead. When aiming behind
    // the walker or turning to a valve, pivot both feet with the hips
    // so the knees stay on the same side as the corresponding feet.
    const auto turn = yaw_between (body.forward, f);
    const auto pivot =
      turn * smoothstep (.42f, 2.26f, abs (turn).numerical_value_in (u::rad));
    const auto planted = [&] (position_t foot) {
      return moved (body.pelvis,
                    displacement (yawed (
                      displacement_value (delta (foot, body.pelvis)), pivot)));
    };
    HoldPose h;
    h.body = body.body;
    h.wearing_pack = body.wearing_pack;
    h.facing = f;
    h.sole = unit_direction (yawed (direction_value (body.forward), pivot));
    h.lean = (lean * (1.f - reach) + .27f * reach + 1.16f * crouch) * u::rad;
    h.pelvis = moved (body.pelvis,
                      along (art::up, -.621f * m * crouch * crouch) +
                        along (f, advance * reach));
    h.gaze = p.armed () && !p.gesture
               ? direction_value (p.aim)
               : ahead - Vec3 (0, .16f + .78f * crouch, 0);
    for (int i = 0; i < 2; ++i) {
      const auto sign = i ? 1.f : -1.f;
      h.ankle[i] = planted (body.ankle[i]);
      h.knee_pole[i] = ahead + right * (.44f * sign);
      h.elbow_pole[i] = right * (.75f * sign) - ahead * .53f -
                        Vec3 (0, .71f - .92f * crouch, 0);
      h.wrist[i] = body.wrist[i];
      h.relax[i] = body.relax[i];
      if (!p.carrying ())
        continue;
      if (p.armed ()) {
        // Right hand on the spring trigger, left hand under the collar.
        const auto support = along (p.aim, .102f * m);
        const auto palm = moved ({}, i ? grip : grip + support);
        h.grasp (i, palm, { f, i ? side : -side });
      } else {
        const auto palm = moved ({}, grip + along (side, sign * coil_radius));
        h.grasp (i, palm, { f, i ? side : -side });
      }
    }
    const auto lifting = action == Action::take_coil ||
                         action == Action::pick_up ||
                         action == Action::put_down || action == Action::stow;
    if (p.gesture && !(p.carrying () && lifting)) {
      const auto down = unit_direction (normalized (
        ahead * (.89f - .55f * crouch) - Vec3 (0, .38f + .56f * crouch, 0)));
      const auto scrub = action == Action::wash;
      const auto plate =
        scrub ? .064f * m * std::sin (seconds_value (p.elapsed) * 18.f)
              : meters_t {};
      h.grasp (1, moved (hand, along (side, plate)), { down, side });
      if (lifting && !p.fitting) {
        for (int i = 0; i < 2; ++i)
          h.grasp (i,
                   moved (hand, along (side, i ? coil_radius : -coil_radius)),
                   { down, i ? side : -side });
      } else if (scrub) {
        h.grasp (0, moved (hand, along (side, -.102f * m)), { down, -side });
      }
    }
    auto held = pose_holding (h);
    if (p.gesture && reach > .01f) {
      // Move the hips just far enough for the working hand to reach.
      // Limit the shift by the two planted legs and solve again. This
      // follows the lid through its arc and the high tap across the tub.
      const auto stretch = delta (h.wrist[1], held.wrist[1]);
      const auto size = stretch.magnitude ();
      if (size > .001f * m) {
        const auto amount =
          std::min (1.f, scalar_value (.146f * m / size)) * reach;
        auto pelvis = moved (h.pelvis, stretch * amount);
        auto y = std::min (y_of (pelvis), y_of (body.pelvis));
        constexpr auto length =
          (avatar_size::thigh + avatar_size::shin) * .998f;
        for (int i = 0; i < 2; ++i) {
          const auto hip =
            moved (pelvis, along (side, (i ? 1 : -1) * avatar_size::hip_width));
          const auto d = plan (delta (hip, h.ankle[i])).magnitude ();
          if (d < length)
            y =
              std::min (y, y_of (h.ankle[i]) + sqrt (length * length - d * d));
        }
        h.pelvis = detail::height (pelvis, y);
        held = pose_holding (h);
      }
      if (!lifting && action != Action::wash && !p.carrying () &&
          crouch > .01f) {
        // Brace the free hand just above the knee during a low reach.
        const auto knee =
          moved (held.knee[0],
                 along (side, -.026f * m) + along (f, -.06f * m) +
                   along (art::up, .064f * m));
        const auto down =
          unit_direction (normalized (ahead * .53f - Vec3 (0, .84f, 0)));
        const auto wrist = h.wrist[0];
        h.grasp (0, knee, { down, -side });
        h.wrist[0] = moved (
          wrist, delta (h.wrist[0], wrist) * smoothstep (0, .32f, crouch));
        held = pose_holding (h);
      }
    }
    if (!p.carrying ())
      release_shoulders (held, body, (1.f - reach) * full);
    // Keep the walker's planted feet, blink and cloth dynamics.
    for (int i = 0; i < 2; ++i) {
      held.toe[i] = planted (body.toe[i]);
      held.heel[i] = planted (body.heel[i]);
    }
    held.eyes_closed = body.eyes_closed;
    held.hair_trail = body.hair_trail;
    held.hem_sway = body.hem_sway;
    body = held;
  }
  namespace art {
    void enter (DrawList& dl, RigaFrame f) {
      dl.push ();
      dl.mult (model_mesh::body_frame (f.at, f.forward, up));
    }

    // Small turned metal parts. Work in a local frame so the knurled
    // ring on a nozzle is still visible on the largest terrain.
    position_t part (meters_t x, meters_t y, meters_t z) {
      return moved ({}, displacement (x, y, z));
    }

    void tube (DrawList& dl,
               position_t a,
               position_t b,
               meters_t radius,
               DisplayColor colour,
               int sides = 10) {
      dl.color (colour);
      dl.begin (Prim::Triangles);
      camp_parts::tube (dl, a, b, radius, sides);
      dl.end ();
    }

    void box (DrawList& dl,
              position_t at,
              displacement_t size,
              DisplayColor colour) {
      dl.push ();
      dl.translate (at);
      dl.scale (displacement_value (size));
      dl.color (colour);
      dl.cube (1.f * m);
      dl.pop ();
    }

    void band (DrawList& dl,
               meters_t height,
               meters_t radius,
               meters_t gauge,
               DisplayColor colour) {
      dl.push ();
      dl.translate (displacement ({}, height, {}));
      dl.rotate (.5f * PI * u::rad, 1, 0, 0);
      dl.color (colour);
      dl.torus (gauge, radius, 6, 32);
      dl.pop ();
    }

    void
    handle (DrawList& dl, RigaFrame frame, proportion_t travel, bool main) {
      enter (dl, frame);
      dl.material (.61f, .43f, .09f);
      dl.rotate (angle (travel), up);
      tube (dl,
            part ({}, -17 * mm, {}),
            part ({}, 12 * mm, {}),
            18 * mm,
            main ? blue : brass,
            8);
      tube (
        dl, part ({}, 12 * mm, {}), part ({}, 21 * mm, {}), 9 * mm, glint, 6);
      box (dl,
           part ({}, 4 * mm, .045f * m),
           displacement (23 * mm, 8 * mm, .091f * m),
           glint);
      dl.material (.026f, .47f, .28f);
      box (dl,
           part ({}, 4 * mm, .083f * m),
           displacement (28 * mm, 14 * mm, .079f * m),
           main ? cobalt : red);
      tube (dl,
            part (-14 * mm, 4 * mm, .12f * m),
            part (14 * mm, 4 * mm, .12f * m),
            7 * mm,
            main ? cobalt : red);
      dl.pop ();
    }

    void
    cover (DrawList& dl, const Irrigation& p, const Waterworks& w, bool close) {
      const auto r = Waterworks::lid_radius;
      const auto high = Waterworks::lid_height;
      enter (dl, w.well);
      if (p.lid > proportion_t {}) {
        // The small chamber is narrower than one terrain triangle.
        // Over the solid terrain draw its mouth with successively
        // darker collars and the exposed top of the blue line.
        dl.material (.05f, .86f, .01f);
        tube (dl,
              part ({}, 11 * mm, {}),
              part ({}, 20 * mm, {}),
              .974f * r,
              iron,
              36);
        tube (dl,
              part ({}, 20 * mm, {}),
              part ({}, 22 * mm, {}),
              .893f * r,
              seal,
              36);
        tube (dl,
              part ({}, 22 * mm, {}),
              part ({}, 24 * mm, {}),
              .756f * r,
              DisplayColor (.032f, .061f, .056f),
              36);
        tube (dl,
              part (-.171f * m, 23 * mm, {}),
              part (.171f * m, 23 * mm, {}),
              16 * mm,
              blue);
        tube (dl,
              part (-52 * mm, 26 * mm, {}),
              part (52 * mm, 26 * mm, {}),
              24 * mm,
              brass,
              8);
      }
      dl.pop ();
      if (p.lid > .09f * full)
        handle (dl,
                { offset (w.well, {}, .058f * m, {}), w.well.forward },
                p.valve,
                true);
      enter (dl, w.well);
      dl.material (.43f, .79f, .086f);
      dl.translate (displacement ({}, high, -r));
      dl.rotate (-lid_angle (p), 1, 0, 0);
      dl.translate (displacement ({}, {}, r));
      tube (dl,
            part ({}, -14 * mm, {}),
            part ({}, {}, {}),
            r,
            iron,
            close ? 40 : 16);
      if (close) {
        band (dl, {}, r - 6 * mm, 5 * mm, glint);
        band (dl, {}, r - 24 * mm, 4 * mm, seal);
        band (dl, -12 * mm, r - 21 * mm, 6 * mm, seal);
        for (int i = -4; i <= 4; ++i) {
          const auto x = i * 36 * mm;
          const auto half =
            std::sqrt (.183f * .183f - meters_value (x) * meters_value (x));
          tube (dl,
                part (x, {}, -half * m),
                part (x, {}, half * m),
                4 * mm,
                i == 3 ? oxide : glint,
                5);
        }
        for (int side : { -1, 1 }) {
          const auto x = side * 49 * mm;
          tube (dl,
                part (x, {}, .58f * r),
                part (x, 25 * mm, .58f * r),
                7 * mm,
                oxide);
          tube (dl,
                part (x, -10 * mm, -.109f * m),
                part (x, -23 * mm, -.109f * m),
                13 * mm,
                brass,
                6);
        }
      }
      tube (dl,
            part (-50 * mm, 25 * mm, .58f * r),
            part (50 * mm, 25 * mm, .58f * r),
            8 * mm,
            orange);
      tube (dl, part (-73 * mm, {}, -r), part (73 * mm, {}, -r), 17 * mm, seal);
      dl.pop ();
    }

    void dishes (DrawList& dl, const Irrigation& p, const Waterworks& w) {
      enter (dl, { plate (p, w), w.basin.forward });
      const auto lift = washing (p).numerical_value_in (one);
      dl.rotate ((.058f + .198f * lift) * u::rad, 1, 0, 0);
      dl.rotate (.18f * lift * std::sin (12.f * seconds_value (p.elapsed)) *
                   u::rad,
                 0,
                 0,
                 1);
      dl.material (.02f, .26f, .54f);
      tube (dl,
            part ({}, -8 * mm, {}),
            part ({}, 4 * mm, {}),
            .101f * m,
            cream,
            32);
      band (dl, {}, .108f * m, .011f * m, cream);
      band (dl, 8 * mm, .119f * m, .009f * m, cream);
      band (dl, 16 * mm, .121f * m, 2 * mm, blue);
      band (dl, 5 * mm, .089f * m, 2 * mm, blue);
      const auto clean_time =
        p.gesture && p.gesture->control.action == Action::wash
          ? scalar_value (p.elapsed / duration (Action::wash))
        : p.washed ? 1.f
                   : 0.f;
      if (clean_time < .74f) {
        for (int i = 0; i < 7; ++i) {
          const auto a = 2.4f * i * u::rad;
          const auto x = (.033f * libm::cos (a) - .01f) * m;
          const auto z = (.053f * libm::sin (a) - .003f) * m;
          const auto speck =
            1.f - smoothstep (.34f, .52f + .036f * i, clean_time);
          if (speck < .015f)
            continue;
          tube (dl,
                part (x, 4 * mm, z),
                part (x, 6 * mm, z),
                speck * (25 - 3 * i) * mm,
                i % 2 ? oxide : brass);
        }
      }
      if (lift > .05f) {
        // A small two-sided sponge follows the working hand.
        dl.push ();
        dl.translate (displacement (
          -.064f * m * std::sin (18.f * seconds_value (p.elapsed)),
          18 * mm,
          7 * mm));
        dl.scale (lift * scale_factor[one]);
        box (dl, {}, displacement (61 * mm, 8 * mm, 79 * mm), green);
        box (dl,
             part ({}, 12 * mm, {}),
             displacement (61 * mm, 19 * mm, 79 * mm),
             DisplayColor (.964f, .742f, .223f));
        dl.pop ();
        for (int i = 0; i < 15; ++i) {
          const auto a = 2.41f * i * u::rad;
          dl.push ();
          dl.translate (displacement (
            .068f * m * libm::cos (a), 13 * mm, .051f * m * libm::sin (a)));
          dl.scale (lift * (.55f + .19f * (i % 5)) * scale_factor[one]);
          dl.color (i % 3 ? clean : sky);
          dl.sphere (11 * mm, 7, 5);
          dl.pop ();
        }
      }
      dl.pop ();
      enter (dl, { drain_outlet (w), w.basin.forward });
      tube (dl,
            part ({}, 12 * mm, -112 * mm),
            part ({}, {}, 9 * mm),
            17 * mm,
            brass);
      if (!p.drain_open)
        tube (dl, {}, part ({}, {}, 21 * mm), 12 * mm, seal);
      dl.pop ();
    }

    // Sweep a closed, striped jacket over an arbitrary flexible path.
    // Parallel transport keeps the stripe continuous through tight loops.
    void
    cord (DrawList& dl, std::span<const displacement_t> points, bool close) {
      if (points.size () < 2)
        return;
      const int sides = close ? 8 : 5;
      std::vector<render::Vertex> verts;
      std::vector<std::uint16_t> tris;
      verts.reserve (points.size () * sides);
      tris.reserve ((points.size () - 1) * sides * 6);
      const auto writer = dl.vertex_writer ();
      auto last = Vec3 (0, 0, 1);
      auto previous = Vec3 (0, 1, 0);
      for (std::size_t i = 0; i < points.size (); ++i) {
        const auto d =
          points[std::min (i + 1, points.size () - 1)] - points[i ? i - 1 : 0];
        const auto path = d.magnitude () > .0001f * m
                            ? normalized (displacement_value (d))
                            : previous;
        auto normal = last - path * dot (last, path);
        if (length2 (normal) < .00001f)
          normal = cross (
            path, std::abs (path[0]) > .8f ? Vec3 (0, 1, 0) : Vec3 (1, 0, 0));
        last = normalized (normal);
        previous = path;
        const auto tangent = cross (path, last);
        for (int j = 0; j < sides; ++j) {
          const auto a = PI2 * j / sides * u::rad;
          const auto axis =
            unit_direction (last * libm::cos (a) + tangent * libm::sin (a));
          const auto colour = j == 0 ? lime : green;
          const auto q = points[i] + along (axis, tube_radius);
          verts.push_back (
            writer.pack (q, axis, { colour.red, colour.green, colour.blue }));
          if (i) {
            const int a = static_cast<int> (i) * sides + j;
            const int b = a + 1 - (j + 1 == sides ? sides : 0);
            for (int k : { a - sides, b - sides, b, a - sides, b, a })
              tris.push_back (static_cast<std::uint16_t> (k));
          }
        }
      }
      dl.append_triangles (verts, tris);
    }

    void winding (
      DrawList& dl, RigaFrame coil, meters_t length, bool flat, bool close) {
      if (length < .029f * m)
        return;
      enter (dl, coil);
      dl.material (.0f, .57f, .32f);
      const auto steps = close ? 30 : 17;
      const auto turns = scalar_value (length / (PI2 * coil_radius));
      const auto count = static_cast<int> (std::ceil (turns * steps));
      std::vector<displacement_t> points;
      points.reserve (count + 1);
      for (int i = 0; i <= count; ++i) {
        const auto turn = turns * i / count;
        const auto t = PI2 * turn * u::rad;
        const auto r =
          coil_radius -
          .032f * m * libm::cos ((.25f * PI + turn * .7854f) * u::rad);
        const auto rise = .024f * m * turn / 4.f;
        const auto x = libm::cos (t) * r;
        const auto y = libm::sin (t) * r;
        points.push_back (flat ? displacement (x, rise, y)
                               : displacement (x, y, rise - .045f * m));
      }
      cord (dl, points, close);
      if (!flat) {
        // The keeper straps hold the coil together in transit.
        for (int sign : { -1, 1 }) {
          box (dl,
               part (sign * coil_radius, {}, {}),
               displacement (.10f * m, 28 * mm, .12f * m),
               seal);
        }
        tube (dl,
              part (-.096f * m, -.207f * m, .072f * m),
              part (.075f * m, -.207f * m, .072f * m),
              24 * mm,
              orange);
        tube (dl,
              part (.075f * m, -.207f * m, .072f * m),
              part (.156f * m, -.207f * m, .072f * m),
              19 * mm,
              brass);
      }
      dl.pop ();
    }

    void fitting (DrawList& dl, position_t at) {
      dl.push ();
      dl.translate (at);
      dl.material (.071f, .52f, .19f);
      tube (dl, {}, part ({}, -54 * mm, {}), 22 * mm, orange);
      tube (dl, part ({}, -7 * mm, {}), part ({}, -23 * mm, {}), 25 * mm, seal);
      tube (
        dl, part ({}, -54 * mm, {}), part ({}, -81 * mm, {}), 17 * mm, brass);
      dl.pop ();
    }

    void nozzle (DrawList& dl, const Irrigation& p) {
      enter (dl, p.grip);
      dl.material (.012f, .61f, .22f);
      const auto heel = part ({}, -.14f * m, -.052f * m);
      tube (dl, heel, {}, 22 * mm, seal);
      tube (dl, heel, part ({}, -.1f * m, -.037f * m), 25 * mm, orange);
      const auto trigger = p.spraying ? 17 * mm : 38 * mm;
      tube (dl, part ({}, -79 * mm, trigger), {}, 9 * mm, red);
      dl.pop ();
      enter (dl, { p.grip.at, p.aim });
      const auto barrel =
        [&] (meters_t z, meters_t end, meters_t r, DisplayColor colour) {
          tube (dl, part ({}, {}, z), part ({}, {}, end), r, colour, 12);
        };
      barrel (-.054f * m, 21 * mm, 34 * mm, seal);
      barrel (0 * mm, .147f * m, 28 * mm, orange);
      barrel (.118f * m, .192f * m, 21 * mm, brass);
      barrel (.182f * m, .207f * m, 29 * mm, orange);
      barrel (.204f * m, .245f * m, 31 * mm, seal);
      for (int i = 0; i < 4; ++i)
        barrel ((205 + i * 11) * mm, (209 + i * 11) * mm, 34 * mm, iron);
      barrel (.242f * m, .263f * m, 29 * mm, orange);
      barrel (.263f * m, nozzle_length, 15 * mm, brass);
      barrel (nozzle_length, nozzle_length + mm, 8 * mm, seal);
      dl.pop ();
    }

    void
    hose (DrawList& dl, const Irrigation& p, const Waterworks& w, bool close) {
      if (!p.fitting) {
        winding (dl,
                 p.hose == Place::rack ? w.rack : p.grip,
                 Irrigation::hose_length,
                 false,
                 close);
        return;
      }
      const auto& tap = w.taps[*p.fitting];
      const auto from = coupling (tap);
      const auto start = anchor (p, w);
      fitting (dl, tap.spout);
      winding (dl, p.coil, Irrigation::hose_length - p.paid_out, true, close);
      std::vector<displacement_t> path;
      path.reserve (p.nodes.size () + 10);
      const auto lead = delta (from, start);
      for (int i = 0; i < 10; ++i) {
        const auto t = i / 10.f;
        path.push_back (displacement (x_of (lead) * (1.f - t * t),
                                      y_of (lead) * (1.f - t) * (1.f - t),
                                      z_of (lead) * (1.f - t * t)));
      }
      for (const auto& node : p.nodes)
        path.push_back (node.offset);
      dl.push ();
      dl.translate (start);
      cord (dl, path, close);
      dl.pop ();
      nozzle (dl, p);
    }
  }
  namespace art {
    void streak (DrawList& dl,
                 position_t eye,
                 position_t a,
                 position_t b,
                 meters_t width,
                 DisplayColor colour,
                 proportion_t opacity) {
      auto s = cross (displacement_value (delta (b, a)),
                      displacement_value (delta (eye, a)));
      if (length2 (s) < 1e-10f)
        return;
      const auto edge = along (unit_direction (normalized (s)), width);
      dl.color (colour, opacity);
      dl.vertex (moved (a, edge));
      dl.vertex (moved (b, edge));
      dl.vertex (moved (b, -edge));
      dl.vertex (moved (a, -edge));
    }

    void water (DrawList& dl,
                position_t eye,
                const Irrigation& p,
                const Waterworks& w) {
      // Join adjacent packets while they form a continuous stream. As
      // the trajectories diverge, let the threads part into individual
      // streaks. The core stays bright over the darker outer meniscus.
      std::array<std::optional<position_t>, 5> next {};
      const auto dish = plate (p, w);
      const auto running_over =
        washing (p) > .05f * full && y_of (dish) > surface (p, w);
      dl.begin (Prim::Quads);
      for (const auto& d : p.drops) {
        const auto i = d.source;
        const auto to = at (d, d.age);
        const auto previous = at (d, std::max (d.age - packet, seconds_t {}));
        if (i == 2 && running_over && y_of (to) < y_of (dish))
          continue;
        const auto atom = i == 3 && mist (d.seed);
        const auto seed = wave (d.seed).numerical_value_in (one);
        const auto age = seconds_value (d.age);
        const auto clear = 1.f - smoothstep (.52f, 1.66f, age);
        const auto radius = (i == 3 ? (atom ? .0051f : .0124f) : .0092f) * m;
        const auto coverage =
          (.47f + .43f * clear) * (atom ? .64f : 1.f) * full;
        const auto contin =
          !atom && next[i] &&
          delta (*next[i], to).magnitude () < (i == 3 ? .418f : .11f) * m;
        const auto end = contin ? *next[i] : to;
        const auto start = contin ? to
                           : atom ? moved (to, delta (previous, to) * .32f)
                                  : previous;
        streak (dl, eye, start, end, radius, stream, .82f * coverage);
        streak (dl,
                eye,
                start,
                end,
                radius * (.15f + .27f * seed),
                clean,
                .87f * coverage);
        if (i == 3) {
          const auto split = std::min (age * .47f, .24f);
          const auto phase = seed * PI2 * u::rad;
          const auto drift = displacement (
            Vec3 (libm::cos (phase) * split * .41f,
                  libm::sin (phase) * split * .51f - split * split,
                  libm::sin (phase) * split * .31f));
          for (int j = 0; j < 2; ++j) {
            const auto travel = drift * (j ? 1.f : -.59f);
            const auto front = moved (to, travel);
            const auto back =
              moved (front, delta (previous, to) * (.13f + seed * .21f));
            streak (dl,
                    eye,
                    back,
                    front,
                    (.0026f + .003f * seed) * m,
                    j ? sky : clean,
                    .62f * full);
          }
        }
        if (!atom)
          next[i] = to;
      }
      for (unsigned i = 0; i < next.size (); ++i) {
        if (!next[i])
          continue;
        const auto flowing =
          i == 3   ? p.spraying
          : i == 4 ? p.drain_open && p.water_in_tub > cubic_meters_t {}
                   : p.tap_open[i] && p.fitting != i && p.supply_open;
        if (!flowing)
          continue;
        const auto from = i == 3   ? mouth (p)
                          : i == 4 ? drain_outlet (w)
                                   : w.taps[i].spout;
        if (delta (*next[i], from).magnitude () < .19f * m) {
          streak (dl, eye, from, *next[i], .011f * m, stream, .78f * full);
          streak (dl, eye, from, *next[i], .004f * m, clean, .89f * full);
        }
      }
      if (running_over && next[2]) {
        // The column fans over the dish and runs off the low edge,
        // remaining within the crate. The water still enters the tub.
        const auto touch = height (w.taps[2].spout, y_of (dish) + 10 * mm);
        const auto g = standard_gravity;
        const auto floor = surface (p, w);
        const auto span = sqrt (2.f * (y_of (dish) - floor) / g);
        for (int side : { -1, 1 }) {
          const RigaFrame f { dish, w.basin.forward };
          const auto edge = offset (f, side * 55 * mm, -7 * mm, 101 * mm);
          streak (dl, eye, touch, edge, 9 * mm, clean, .46f * full);
          auto prev = edge;
          for (int n = 1; n <= 6; ++n) {
            const auto dt = span * (n / 6.f);
            const auto end = offset ({ edge, f.forward },
                                     side * .11f * m / u::s * dt,
                                     -.5f * g * dt * dt,
                                     .18f * m / u::s * dt);
            streak (dl, eye, prev, end, (10 - n) * mm, sky, .71f * full);
            prev = end;
          }
        }
      }
      dl.end ();
    }

    void crowns (DrawList& dl,
                 position_t eye,
                 const Irrigation& p,
                 const Waterworks& w) {
      dl.begin (Prim::Quads);
      for (const auto& splash : p.splashes) {
        const auto t = splash.age;
        const auto fade = 1.f - scalar_value (t / fade_time);
        const auto here =
          splash.basin ? height (splash.at, surface (p, w)) : splash.at;
        if (splash.basin) {
          // A capillary ripple runs out to the wall of the washtub.
          const auto length = .027f * m + .335f * m / u::s * t;
          const auto point = [&] (int i) {
            const auto a = 2.f * PI * i / 16 * u::rad;
            return moved (here,
                          displacement (libm::cos (a) * length,
                                        2 * mm,
                                        libm::sin (a) * length));
          };
          for (int i = 0; i < 16; ++i)
            streak (dl,
                    eye,
                    point (i),
                    point (i + 1),
                    2 * mm,
                    clean,
                    .73f * fade * full);
        }
        for (int i = 0; i < 9; ++i) {
          const auto seed = wave (splash.serial + i).numerical_value_in (one);
          const auto phase = (seed * PI2 + i * 2.4f) * u::rad;
          const auto rise = (.77f + seed * 1.03f) * m / u::s;
          const auto scatter =
            (splash.basin ? .43f : 1.f) * (.33f + seed * .75f) * m / u::s;
          const auto airborne = [&] (seconds_t age) {
            const auto y = (rise - .5f * standard_gravity * age) * age;
            const auto r = scatter * age;
            return moved (here,
                          displacement (libm::cos (phase) * r,
                                        y + 7 * mm,
                                        libm::sin (phase) * r));
          };
          const auto to = airborne (t);
          if (y_of (to) < y_of (here))
            continue;
          const auto from = airborne (t - .014f * u::s);
          streak (dl,
                  eye,
                  from,
                  to,
                  (.004f + .0031f * seed) * m,
                  i % 2 ? clean : sky,
                  fade * .96f * full);
        }
      }
      dl.end ();
    }

    void pool (DrawList& dl, const Irrigation& p, const Waterworks& w) {
      if (p.water_in_tub <= cubic_meters_t {})
        return;
      const auto y = surface (p, w);
      enter (dl, { height (w.basin.at, y), w.basin.forward });
      const auto scale = .501f;
      const auto point = [&] (int i) {
        const auto a = PI2 * i / 40 * u::rad;
        const auto x = libm::cos (a), z = libm::sin (a);
        const auto radius =
          scale / std::pow (std::pow (x, 8.f) + std::pow (z, 8.f), .125f);
        return displacement (x * radius * Waterworks::basin_width,
                             {},
                             z * radius * Waterworks::basin_depth);
      };
      dl.begin (Prim::Triangles);
      for (int i = 0; i < 40; ++i) {
        dl.color (DisplayColor (.28f, .55f, .67f), .21f);
        dl.vertex (displacement_t {});
        dl.color (DisplayColor (.178f, .467f, .523f), .44f);
        dl.vertex (point (i + 1));
        dl.vertex (point (i));
      }
      dl.end ();
      dl.pop ();
    }

    // Darken the actual soil, leaving the colour and detail of the
    // terrain visible beneath the irregular, soft-edged footprint.
    void damp (DrawList& dl, const Irrigation& p) {
      dl.begin (Prim::Triangles);
      int index = 0;
      for (const auto& patch : p.patches) {
        const auto n = direction_value (patch.normal);
        const auto age = scalar_value (patch.age / dry_time);
        const auto radius = patch.radius * (1.f - .39f * age);
        const auto centre = moved (patch.at, along (up, .013f * m));
        const auto offset = [&] (int i) {
          const auto a = PI2 * i / 13 * u::rad;
          const auto speck =
            wave (index * 19 + i % 13).numerical_value_in (one);
          const auto r = radius * (.79f + .25f * speck);
          const auto x = r * libm::cos (a);
          const auto z = r * libm::sin (a);
          return displacement (x, -(x * n[0] + z * n[2]) / n[1], z);
        };
        ++index;
        dl.normal (patch.normal);
        constexpr DisplayColor wet (.066f, .093f, .097f);
        for (int i = 0; i < 13; ++i) {
          dl.color (wet, .61f * (1.f - age));
          dl.vertex (centre);
          dl.color (wet, .025f * (1.f - age));
          dl.vertex (moved (centre, offset (i + 1)));
          dl.vertex (moved (centre, offset (i)));
        }
      }
      dl.end ();
    }
  }

  void draw (render::DrawList& dl,
             const Irrigation& p,
             const Waterworks& w,
             position_t eye,
             plan_extent_t period,
             bool shadows) {
    // All equipment in the same unwrapped copy as the survey.
    const auto here = terrain::nearest_image (eye, w.well.at, period);
    const auto view = [&] (position_t at) {
      return delta (at, here).magnitude ();
    };
    const auto carried = p.hose != Place::rack;
    const auto coil = carried ? p.grip.at : w.rack.at;
    if (view (w.rack.at) > 102.f * m && (!carried || view (coil) > 66.f * m))
      return;
    const auto saved = dl.state ();
    dl.push ();
    dl.translate (delta (eye, here));
    dl.lit (true);
    dl.set_texture (nullptr);
    dl.state (render::DrawState {});
    if (view (w.well.at) < 43.f * m)
      art::cover (dl, p, w, view (w.well.at) < 13.f * m);
    for (unsigned i = 0; i < w.taps.size (); ++i) {
      const auto& tap = w.taps[i];
      if (view (tap.handle) < 37.f * m)
        art::handle (dl, { tap.handle, tap.base.forward }, p.handles[i], false);
    }
    if (view (w.basin.at) < 31.f * m)
      art::dishes (dl, p, w);
    if (view (coil) < (carried ? 64.f : 34.f) * m)
      art::hose (dl, p, w, view (coil) < 13.f * m);
    dl.plain ();
    if (!shadows) {
      render::DrawState blend;
      blend.blend = true;
      blend.depth_write = false;
      blend.cull = false;
      dl.state (blend);
      art::damp (dl, p);
      dl.lit (false);
      art::pool (dl, p, w);
      art::water (dl, here, p, w);
      art::crowns (dl, here, p, w);
      dl.lit (true);
    }
    dl.state (saved);
    dl.pop ();
  }
}
