#pragma once

#include <moppe/game/bird_shore.hh>
#include <moppe/game/flocks.hh>
#include <moppe/gfx/signal.hh>

namespace moppe::game::sky::oystercatcher {
  constexpr auto warning = .36f * u::s;
  constexpr auto stagger = .095f * u::s;
  constexpr auto lap = 8.f * u::s;
  constexpr auto climb_time = 1.45f * u::s;

  inline Pose pose (const Flock&, int, seconds_t, radians_t);

  // A high spit or the opposite side of a narrow inlet can cut right
  // through a low circuit. Check the route once, including the descent.
  inline bool clear_route (const WorldGround& land, Flock& trial) {
    for (int i : { 0, trial.count - 1 }) {
      for (int j = 1; j < 80; ++j) {
        const auto age = j * lap / 80.f;
        if (i && age >= climb_time && lap - age >= climb_time)
          continue; // All birds share the leader's track at full height.
        trial.lift = warning + i * stagger + age;
        const auto feet = pose (trial, i, {}, {}).feet;
        const auto p = plan (feet);
        if (y_of (feet) <
            y_of (terrain::at_elevation (p, land.elevation (p))) + .06f * u::m)
          return false;
      }
    }
    return true;
  }

  // Line up behind the lookout. The water is to the file's right.
  inline void settle (const WorldGround& land,
                      const AnimalGround& ground,
                      position_t home,
                      unsigned seed,
                      const auto& add) {
    const auto shores = bird_shores (land, home, seed);
    for (size_t i = 1; i < shores.size (); i += 2) {
      const auto& bank = shores[i];
      const auto out = direction_value (bank.out);
      const auto along_bank = unit_direction ({ -out[2], 0, out[0] });
      const auto yaw = libm::atan2 (-out[2], out[0]);
      const auto seats_at = [&] (position_t start, int count, Site site) {
        Flock trial { .kind = Kind::oystercatcher,
                      .site = site,
                      .seats = {},
                      .centre = start,
                      .escape = yaw,
                      .returning = true };
        auto& seats = trial.seats;
        for (int j = 0; j < count; ++j) {
          const auto p =
            plan (start) - plan (along (along_bank, j * 1.15f * u::m));
          const auto feet = terrain::at_elevation (p, land.elevation (p));
          if (!ground.dry (p) || land.on_road (p, 1.f * u::m, true) ||
              ground.ground (p) != land.elevation (p) ||
              abs (y_of (feet) - y_of (start)) > .32f * u::m)
            break;
          seats.push_back (feet);
        }
        if (seats.size () >= 2) {
          if (seats.size () < 6)
            seats.resize (2);
          trial.count = int (seats.size ());
          if (clear_route (land, trial))
            add (site, std::move (seats), Kind::oystercatcher).escape = yaw;
        }
      };
      seats_at (bank.feet, i % 6 == 3 ? 8 : 2, Site::coast);
      const auto field =
        plan (bank.feet) - plan (along (bank.out, 95.f * u::m));
      const auto cover = ground.pasture (field);
      if (cover.forest < .1f * proportion[one] &&
          (cover.grazed > .15f * proportion[one] ||
           cover.fell + cover.bog < .1f * proportion[one]))
        seats_at (terrain::at_elevation (field, land.elevation (field)),
                  2,
                  Site::field);
    }
  }

  // Finish the circuit even if the walker turns away mid-flight. Hold
  // the file above the bank on subsequent passes until it is safe.
  inline void step (Flock& f, bool fly, seconds_t dt) {
    if (fly || f.lift > seconds_t {})
      f.lift += dt;
    if (f.lift < warning + lap - climb_time)
      f.returning = !fly;
    const auto finish = warning + (f.count - 1) * stagger + lap;
    if (f.returning && f.lift >= finish)
      f.lift = {};
    else if (f.lift >= finish + climb_time)
      f.lift -= lap;
  }

  inline Pose pose (const Flock& f, int i, seconds_t t, radians_t stroke) {
    const auto seat = f.seats[i];
    const auto yaw = f.escape;
    const auto forward =
      unit_direction ({ libm::sin (yaw), 0, libm::cos (yaw) });
    const auto out = unit_direction ({ libm::cos (yaw), 0, -libm::sin (yaw) });
    const auto age = f.lift - warning - i * stagger;
    const auto remaining = f.returning ? lap - age : lap;
    if (age <= seconds_t {} || remaining <= seconds_t {}) {
      // Two short steps, then a jab into the wrack. On a crowded shelf
      // only the sentinel stays alert, the others tuck a foot away.
      if (f.count > 2 || f.lift > seconds_t {})
        return { seat, yaw, {}, {}, {}, {} };
      const auto phase = t * 1.45f * u::rad / u::s + i * 2.f * u::rad;
      const auto stride = libm::sin (phase);
      const auto probe = smoothstep (.78f, .98f, libm::cos (phase));
      return { seat + as_move (along (forward, .11f * stride * u::m)),
               yaw,
               -.78f * probe * u::rad,
               {},
               {},
               {},
               {},
               .36f * libm::sin (phase * 6.f) * u::rad };
    }
    const auto& bird = traits (f.kind);
    // Two straight runs joined by half circles. Reflect the second half
    // about the centre so the file comes home along the same wrack line.
    constexpr auto run = .58f * u::s;
    constexpr auto arc = lap / 2.f - 2.f * run;
    const auto half = int (scalar_value (age / (lap / 2.f)));
    const auto leg = age - half * (lap / 2.f);
    const auto bend = std::clamp (leg - run, seconds_t {}, arc);
    const auto turn = scalar_value (bend / arc) * PI * u::rad;
    const auto radius = bird.cruise * arc / PI;
    const auto sign = half % 2 ? -1.f : 1.f;
    const auto straight = run - abs (leg - run - bend);
    const auto bank = smoothstep (
      -.18f, .25f, seconds_value (std::min (leg, lap / 2.f - leg) - run));
    const auto height =
      std::min (1.f, scalar_value (std::min (age, remaining) / climb_time));
    const auto spread = smoothstep (0.f, .12f, height);
    const auto offset =
      along (forward,
             sign * (bird.cruise * straight + radius * libm::sin (turn))) +
      along (out, radius * (1.f - sign * libm::cos (turn))) +
      displacement ({}, bird.height * height * (2.f - height), {});
    // Slip into the leader's track; keeping the seat offset on the
    // opposite heading would bring the trailing birds through each other.
    const auto origin = seat + as_move ((f.centre - seat) * height);
    return { origin + as_move (offset),
             yaw + half * PI * u::rad + turn,
             {},
             -.82f * bank * u::rad,
             stroke,
             spread * proportion[one] };
  }
}
