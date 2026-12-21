#pragma once

#include <moppe/game/bird_shore.hh>
#include <moppe/game/flocks.hh>
#include <moppe/gfx/signal.hh>

namespace moppe::game::sky::sandpiper {
  // The midpoint sits on the water sheet. Bow the flight out from the
  // chord between two spits; reversing it visits exactly the same water.
  inline plan_position_t track (const Flock& f, proportion_t progress) {
    const auto t = progress.numerical_value_in (one);
    const auto a = plan (f.seats.front ()), b = plan (f.seats.back ());
    return a + (b - a) * t +
           (plan (f.centre) - (a + (b - a) * .5f)) * (4.f * t * (1.f - t));
  }

  inline void settle (std::vector<Flock>& out,
                      const WorldGround& land,
                      std::span<const BirdShore> shores,
                      unsigned seed) {
    const auto try_site = [&] (const BirdShore& a, unsigned id) {
      const auto normal = direction_value (a.out);
      const auto side = unit_direction ({ normal[2], 0, -normal[0] });
      for (int sign : { 1, -1 }) {
        const auto q = plan (a.feet) + plan (along (side, sign * 23.f * u::m));
        const auto probe = plan (along (a.out, 15.f * u::m));
        if (land.water_depth (q - probe) > terrain::ElevationChange {} ||
            land.water_depth (q + probe) <= terrain::ElevationChange {})
          continue;
        const auto b = bird_bank (land, q - probe, q + probe);
        if (!b || abs (b->level - a.level) > .12f * u::m)
          continue;
        const auto mid = plan (a.feet) +
                         (plan (b->feet) - plan (a.feet)) * .5f +
                         plan (along (a.out, 5.f * u::m));
        const auto crown = as_move (displacement ({}, .07f * u::m, {}));
        Flock f { .kind = Kind::sandpiper,
                  .site = Site::bank,
                  .seed = id,
                  .seats = { a.feet + crown, b->feet + crown },
                  .count = 1,
                  .centre = at_height (mid, (a.level + b->level) * .5f),
                  .escape = libm::atan2 (normal[0], normal[2]) };
        bool clear = true;
        for (int k = 1; k < 24; ++k) {
          const auto p = track (f, (k / 24.f) * proportion[one]);
          const auto level =
            y_of (terrain::at_elevation (p, land.still_water (p)));
          if (land.water_depth (p) <= terrain::ElevationChange {} ||
              abs (level - y_of (f.centre)) > .09f * u::m ||
              land.on_road (p, 1.f * u::m, true)) {
            clear = false;
            break;
          }
        }
        if (clear) {
          out.push_back (std::move (f));
          return;
        }
      }
    };
    for (unsigned i = 0; i < shores.size (); i += 2)
      try_site (shores[i], seed + i);
  }

  inline seconds_t duration (const Flock& f) {
    return (f.seats.back () - f.seats.front ()).magnitude () /
           traits (f.kind).cruise;
  }

  constexpr auto turn_time = .42f * u::s;

  inline void step (Flock& f,
                    plan_extent_t period,
                    std::span<const Presence> visitors,
                    seconds_t dt) {
    if (f.lift == seconds_t {}) {
      f.safe = std::max (seconds_t {}, f.safe - dt);
      const bool danger =
        std::ranges::any_of (visitors, [&] (const Presence& v) {
          const auto here =
            terrain::nearest_image (f.seats.front (), v.position, period);
          return (here - v.position).magnitude () <
                 traits (f.kind).wary * (v.machine ? 2.4f : 1.f);
        });
      if (!danger) {
        f.returning = false;
        return;
      }
      if (f.returning || f.safe > seconds_t {})
        return;
    }
    f.lift += dt;
    if (f.lift >= duration (f)) {
      std::swap (f.seats.front (), f.seats.back ());
      f.lift = {};
      // Don't shuttle endlessly between two occupied banks.
      f.returning = true;
      f.safe = turn_time;
    }
  }

  inline Pose pose (const Flock& f, play_time_t now) {
    const auto& bird = traits (f.kind);
    const auto from = f.seats.front (), to = f.seats.back ();
    const auto chord = to - from;
    const auto heading = libm::atan2 (x_of (chord), z_of (chord));
    if (f.lift == seconds_t {}) {
      const auto t =
        std::fmod (seconds_into_play (now) + f.seed % 31 * .17, 3.2);
      const auto rock =
        libm::sin ((t * 12.f + .55f * std::sin (t * 4)) * u::rad);
      const auto peck = 1.f - smoothstep (0.f, .17f, std::abs (t - 1.72));
      const auto step = smoothstep (.1f, .52f, t) - smoothstep (2.3f, 2.8f, t);
      const auto turn =
        smoothstep (0.f, 1.f, scalar_value (f.safe / turn_time));
      const auto yaw = heading + turn * PI * u::rad;
      const auto feet =
        from + as_move (along (direction_of (chord),
                               (1.f - turn) * (.065f * step - .032f) * u::m));
      return { .feet = feet,
               .yaw = yaw,
               .pitch = (.14f * rock - .78f * peck) * u::rad,
               .stride = (step * 2.f + turn) * PI * u::rad };
    }
    const auto flight = duration (f);
    const auto t = scalar_value (f.lift / flight);
    const auto p = track (f, t * proportion[one]);
    const auto tangent =
      plan (chord) +
      (plan (f.centre) - (plan (from) + plan (chord) * .5f)) * (4.f - 8.f * t);
    const auto edge = std::min (t, 1.f - t);
    const auto open = smoothstep (0.f, .045f, edge);
    const auto beat = scalar_value (bird.beat * f.lift) * 2.f * PI * u::rad;
    const auto burst =
      smoothstep (-.36f, .25f, libm::sin (beat * .11f + 1.f * u::rad));
    const auto stroke = -.24f + burst * (.21f + .41f * libm::sin (beat));
    const auto seat = t < .5f ? y_of (from) : y_of (to);
    const auto y =
      seat +
      (y_of (f.centre) + bird.height - seat) * smoothstep (0.f, .14f, edge) +
      .08f * u::m * libm::sin (std::min (1.f, edge * 6.f) * PI * u::rad);
    return { at_height (p, y),
             libm::atan2 (x_of (tangent), z_of (tangent)),
             .21f * (1.f - smoothstep (0.f, .1f, edge)) * u::rad,
             .16f * libm::sin (heading - f.escape) * open * u::rad,
             stroke * u::rad,
             open * proportion[one] };
  }
}
