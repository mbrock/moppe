#include <moppe/game/cable_cabin_model.hh>
#include <moppe/game/cable_cradle_model.hh>
#include <moppe/game/cable_houses_model.hh>
#include <moppe/game/cable_motor_model.hh>
#include <moppe/game/cable_oskars_model.hh>
#include <moppe/game/cable_station_model.hh>
#include <moppe/game/cable_supper_model.hh>
#include <moppe/game/cable_tower_model.hh>
#include <moppe/game/game.hh>
#include <moppe/gfx/signal.hh>

#include <cmath>

namespace moppe::game {
  void MoppeGame::draw_cable (render::Renderer& r,
                              position_t eye,
                              bool shadows) const {
    namespace motor = cable_motor_model;
    namespace tower = cable_tower_model;
    namespace houses = cable_houses_model;
    namespace supper = cable_supper_model;
    using model_mesh::Mesh;
    const auto& c = logic ().m_cable;
    const auto& line = c.line;
    const auto ground = world_ground ();
    const auto right = direction_value (c.right);
    const auto frame =
      Mat4::basis (right, Vec3 (0, 1, 0), direction_value (c.forward));
    const auto offset = [&] (position_t at, meters_t x, meters_t z) {
      return ground.on_ground (
        plan (at + as_move (along (c.right, x) + along (c.forward, z))));
    };
    const auto near = [&] (position_t at, meters_t reach) {
      const auto d = eye - at;
      return dot (d, d) < reach * reach;
    };
    // Each exported assembly is a static descriptor. Keep just one GPU
    // copy per renderer, including for repeated tower bays and village roofs.
    const auto draw = [&] (const Mesh& mesh,
                           position_t at,
                           const Mat4& axes,
                           unsigned part = 0) {
      const auto& shape = r.cached_resource<render::MeshPtr> (
        &mesh, [&] (render::Renderer& device) {
          return model_mesh::bake (device, mesh);
        });
      if (shape)
        r.draw_mesh_at (
          *shape, { axes, at }, shadows || !part ? 0 : 0xca810000ULL + part);
    };
    const auto shift = [] (auto x, auto y, auto z) {
      return Mat4::translation (Vec3 (x, y, z));
    };
    const auto lamp = [&] (position_t at, const Mat4& axes, bool on) {
      if (!shadows && near (at, 120.f * u::m))
        draw (on ? motor::signal_green : motor::signal_red, at, axes);
    };
    const auto hut = offset (c.top, -8.8f * u::m, 3.f * u::m);
    draw (near (hut, 85.f * u::m) ? houses::hut : houses::hut_far, hut, frame);
    struct Site {
      meters_t x, z;
      radians_t yaw;
    };
    constexpr Site village[] = {
      { -9.f * u::m, 13.f * u::m, .18f * u::rad },
      { 0.f * u::m, 14.f * u::m, -.06f * u::rad },
      { 8.f * u::m, 15.f * u::m, -.3f * u::rad },
      { -8.f * u::m, 21.f * u::m, -.12f * u::rad },
      { 1.f * u::m, 22.f * u::m, .2f * u::rad },
      { 10.f * u::m, 24.f * u::m, .1f * u::rad },
      { -5.f * u::m, 29.f * u::m, .4f * u::rad },
    };
    for (unsigned i = 0; i < std::size (village); ++i) {
      const auto& site = village[i];
      const auto at = offset (c.bottom, site.x, site.z);
      const bool close = near (at, 65.f * u::m);
      const auto& house = i % 3 == 0 ? (close ? houses::red : houses::red_far)
                          : i % 3 == 1
                            ? (close ? houses::pine : houses::pine_far)
                            : (close ? houses::blue : houses::blue_far);
      draw (house, at, frame * Mat4::rotation (site.yaw, Vec3 (0, 1, 0)));
    }
    const auto carrying = [&] (position_t at, const Mat4& axes) {
      if (!near (at, 180.f * u::m))
        return;
      const bool close = near (at, 36.f * u::m);
      draw (close ? cable_oskars_model::carrying
                  : cable_oskars_model::carrying_far,
            at,
            axes,
            1);
      draw (close ? supper::pot : supper::pot_far,
            at,
            axes * shift (0, .89f, -.4f),
            2);
    };
    if (!line.boarded && !line.arrived ())
      carrying (c.top, frame * shift (-2.35f, 1.51f, -3.1f));

    // A fork of saffron flags turns off the red piste at the tool path.
    for (const auto to : { c.generator, c.path }) {
      const bool service = to == c.path;
      const auto from = service ? c.top : c.start;
      const auto count =
        std::max (2,
                  int (meters_value (length (plan (to) - plan (from))) /
                       (service ? 5 : 16)));
      for (int i = 1; i <= count; ++i) {
        const auto p = from + (to - from) * (i / static_cast<float> (count));
        for (const auto s : { -1.f, 1.f }) {
          const auto at = offset (p, s * (service ? 1.f : 4.5f) * u::m, {});
          if (!near (at, 240.f * u::m))
            continue;
          const bool close = near (at, 32.f * u::m);
          draw (service ? (close ? motor::flag_yellow : motor::flag_yellow_far)
                        : (close ? motor::flag_red : motor::flag_red_far),
                at,
                frame * Mat4::scaling (Vec3 (s, 1, s)));
        }
      }
    }
    const auto spin = (line.haul () + line.crossing) * (2.f * u::rad / u::s);
    const auto wheel = [&] (position_t at, const Mat4& axes) {
      draw (near (at, 38.f * u::m) ? tower::sheave : tower::sheave_far,
            at,
            axes * Mat4::rotation (spin, Vec3 (1, 0, 0)));
    };
    for (const auto at : { c.top, c.bottom }) {
      const bool close = near (at, 80.f * u::m);
      namespace station = cable_station_model;
      draw (at == c.top ? (close ? station::upper : station::upper_far)
                        : (close ? station::lower : station::lower_far),
            at,
            frame);
      for (auto x : { 0.f, 3.2f })
        wheel (at, frame * shift (x, 5.44f, 0));
      lamp (at,
            frame * shift (2.4f, 2.7f, -.24f),
            line.repaired () || line.pulls > line.catches);
      lamp (at,
            frame * shift (2.4f, 2.35f, -.24f),
            line.latched & CableSignal::power);
      lamp (at,
            frame * shift (2.4f, 2.f, -.24f),
            line.repaired () || line.trims > line.catches);
    }
    draw (near (c.generator, 50.f * u::m) ? motor::generator
                                          : motor::generator_far,
          c.generator,
          frame);
    if (near (c.generator, 60.f * u::m)) {
      auto dial = frame * shift (.5f, .84f, 1.3f);
      if (line.trims <= line.catches && !line.repaired ())
        dial = dial * Mat4::rotation (2.f * c.tilt (), Vec3 (0, 0, 1));
      draw (motor::needle, c.generator, dial, 3);
      lamp (c.generator,
            frame * shift (-.5f, 1.4f, 1.75f),
            line.latched & CableSignal::power);
    }

    const auto cradle =
      frame * Mat4::rotation (c.cradle_tilt (), Vec3 (0, 0, 1));
    const auto trolley = c.trolley ();
    // Keep the braid at its authored pitch near the camera. Further away
    // one lightweight section can span several metres of the same curve.
    for (const auto service : { false, true }) {
      const auto load = c.carriage (service);
      const auto side =
        as_move (along (c.right, (service ? 3.2f : 0.f) * u::m));
      auto last = c.cable ({}, service) + side;
      bool clamped = false;
      const int count =
        2 * std::max (1, int (std::ceil (meters_value (c.span) / 16.f)));
      for (int i = 0; i < count; ++i) {
        const bool close = near (last, 32.f * u::m);
        const int steps = close ? 8 : 1;
        const auto section = [&] (position_t p) {
          const auto axis = displacement_value (p - last);
          if (length2 (axis) < 1.e-6f)
            return;
          draw (close ? tower::rope : tower::rope_far,
                last,
                Mat4::basis (right, normalized (cross (axis, right)), axis));
          last = p;
        };
        for (int j = 1; j <= steps; ++j) {
          const auto t = (i + float (j) / steps) / count;
          // Split both ropes at the moving load. A level splice makes
          // a kink on steep spans; an unsplit chord misses the grip.
          if (!clamped && t >= load.numerical_value_in (one)) {
            section (c.cable (load, service) + side);
            clamped = true;
          }
          section (c.cable (t * proportion[one], service) + side);
        }
      }
    }
    const auto head = c.cable (.5f * proportion[one]);
    draw (
      near (head, 90.f * u::m) ? tower::head : tower::head_far, head, frame);
    for (auto at = head; y_of (at) > y_of (c.tower) - 3.f * u::m;
         at = at - as_move (displacement (Vec3 (0, 3, 0))))
      draw (near (at, 58.f * u::m) ? tower::bay : tower::bay_far, at, frame);
    for (const auto s : { -1.f, 1.f }) {
      lamp (head,
            frame * shift (s < 0 ? -3.85f : 4.1f, 2.76f, s < 0 ? .48f : 0.f),
            line.repaired ());
      const auto t = (.5f + s * .65f / meters_value (c.span)) * proportion[one];
      for (auto x : { 0.f, 3.2f }) {
        const bool service = x != 0.f;
        const auto rope = c.cable (t, service);
        const auto load = c.carriage (service);
        const auto gap = abs (portion (c.span, load - t));
        // The groove rides 43 cm above the rope, but the rim has a
        // 50 cm radius. Let the sprung roller ride over the moving jaw,
        // accounting for the difference in height on a steep approach.
        const auto jaw = (service ? .38f : .68f) * u::m;
        auto height = .43f * u::m;
        if (gap < jaw + .5f * u::m) {
          const auto lift =
            y_of (c.cable (load, service)) - y_of (rope) + .09f * u::m;
          height += portion (std::max (meters_t {}, lift),
                             band (jaw + .5f * u::m, jaw, gap));
        }
        wheel (rope, frame * shift (x, meters_value (height), 0));
      }
    }
    draw (near (trolley, 50.f * u::m) ? cable_cradle_model::cradle
                                      : cable_cradle_model::cradle_far,
          trolley,
          cradle,
          4);
    for (int i = 0; i < 3; ++i)
      lamp (
        trolley, cradle * shift (.76f, .85f, (i - 1) * .38f), i < line.catches);
    const auto cabin = c.cabin_axes ();
    const auto car = c.cabin ();
    draw (near (car, 80.f * u::m) ? cable_cabin_model::cabin
                                  : cable_cabin_model::cabin_far,
          car,
          cabin,
          5);
    if (line.boarded && c.supper == seconds_t {})
      carrying (car, cabin * shift (0, 0, 1));

    const auto deck = c.bottom + as_move (along (c.forward, 6.f * u::m));
    const bool close = near (deck, 42.f * u::m);
    draw (close ? supper::terrace : supper::terrace_far, deck, frame);
    if (c.supper > seconds_t {}) {
      draw (close ? supper::feast : supper::feast_far, deck, frame);
      draw (close ? supper::pot : supper::pot_far,
            deck,
            frame * shift (0, .96f, 0));
      draw (close ? cable_oskars_model::dining : cable_oskars_model::dining_far,
            deck,
            frame * shift (0, 0, 1.68f));
    }
  }
}
