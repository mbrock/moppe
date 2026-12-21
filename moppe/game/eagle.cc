#include <moppe/game/eagle.hh>
#include <moppe/game/forest.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/gfx/signal.hh>

#include <algorithm>
#include <cmath>
#include <random>

namespace moppe::game::sky::eagle {
  namespace {
    constexpr auto lap = 36.f * u::s;
    constexpr auto half = lap / 2.f;
    constexpr auto lip = 26.f * u::m;

    // Local +Z faces the valley. Launch diagonally off the lip, then
    // follow the contour on the near side of each circuit.
    position_t track (position_t seat,
                      radians_t aspect,
                      seconds_t t,
                      seconds_t lift,
                      meters_t thermal = {}) {
      const auto a = scalar_value (t / lap) * (2.f * PI * u::rad);
      const auto edge =
        std::max (0.f, 1.f - scalar_value (lift / (4.f * u::s)));
      const auto clear = 1.f - edge * edge;
      const auto climb = smoothstep (0.f, 1.f, scalar_value (lift / half));
      const auto dip = smoothstep (0.f, 1.8f, seconds_value (t)) *
                       (1.f - smoothstep (2.f, 6.f, seconds_value (t)));
      const auto across =
        traits (Kind::eagle).cruise * lap * .18f * libm::sin (a);
      const auto out = lip * clear + 73.f * u::m * (1.f - libm::cos (a));
      const auto height =
        (traits (Kind::eagle).height + thermal + 9.f * u::m * libm::sin (a)) *
          climb -
        5.f * u::m * dip;
      const auto s = libm::sin (aspect), c = libm::cos (aspect);
      return seat + as_move (displacement (
                      out * s + across * c, height, out * c - across * s));
    }

    bool has_room (const WorldGround& land, position_t seat, radians_t aspect) {
      constexpr auto sample = .25f * u::s;
      for (auto t = sample; t < 2.f * lap; t += sample) {
        const auto at = track (seat, aspect, t, std::min (t, 2.f * lap - t));
        const auto clearance =
          std::min ({ t, 2.f * lap - t, 5.f * u::s }) * (1.5f * u::m / u::s);
        if (y_of (at) < y_of (land.on_ground (plan (at))) + clearance)
          return false;
      }
      return true;
    }
  }

  void settle (std::vector<Flock>& birds,
               const WorldGround& land,
               const AnimalGround& ground,
               const ForestLandscape& forest,
               unsigned seed) {
    // Search independently of the lowland flocks. A windward face lifts
    // the prevailing breeze; on the other face look for sun on bare rock.
    std::mt19937 rng (seed ^ 0xa911au);
    const auto first = birds.size ();
    for (auto face :
         { -direction_value (WildfireSystem::wind_direction ({})),
           direction_value (sun_direction_for (.7f * proportion[one])) }) {
      const auto aspect = libm::atan2 (face[0], face[2]);
      const auto downhill = plan_unit_direction (normalized (plan (face)));
      struct Lip {
        position_t at;
        meters_t drop;
      };
      std::vector<Lip> ridges;
      for (int i = 0; i < 4096; ++i) {
        const auto x = (rng () >> 8) * 0x1p-24f;
        const auto z = (rng () >> 8) * 0x1p-24f;
        const auto p =
          plan_position (x * x_of (ground.period), z * z_of (ground.period));
        const auto at = terrain::at_elevation (p, land.elevation (p));
        const auto valley = p + along (downhill, 145.f * u::m);
        const auto drop =
          y_of (at) -
          y_of (terrain::at_elevation (valley, land.elevation (valley)));
        if (drop < 28.f * u::m || !ground.dry (p) ||
            land.on_road (p, 12.f * u::m, true))
          continue;
        if (birds.size () != first &&
            length (terrain::torus_offset (
              p, plan (birds.back ().centre), ground.period)) < 2200.f * u::m)
          continue;
        ridges.push_back ({ at, drop });
      }
      std::ranges::sort (ridges, std::greater {}, &Lip::drop);
      int searches = 0;
      for (const auto& ridge : ridges) {
        auto seat = ridge.at;
        auto site = Site::crag;
        if (ground.pasture (plan (seat)).forest > .12f * proportion[one]) {
          if (++searches > 6)
            continue;
          for (const auto& tree : forest.gather_trunks (seat, 28.f * u::m))
            if (tree.species ==
                static_cast<int> (render::ForestSpecies::Snag)) {
              seat = tree.point (tree.height / .95f);
              site = Site::tree;
              break;
            }
          if (site != Site::tree)
            continue;
        }
        if (!has_room (land, seat, aspect))
          continue;
        birds.push_back ({ .kind = Kind::eagle,
                           .site = site,
                           .seed = unsigned (rng ()),
                           .seats = { seat },
                           .count = 1,
                           .centre = seat,
                           .outward = aspect });
        if (site == Site::crag && rng () % 6 == 0) {
          const auto mate =
            land.on_ground (plan (seat) + plan_displacement (9.f * u::m, {}));
          if (ground.dry (plan (mate)) && has_room (land, mate, aspect)) {
            birds.back ().seats.push_back (mate);
            ++birds.back ().count;
          }
        }
        break;
      }
    }
  }

  namespace {
    // Ease into the shared bus phase after clearing the valley. A late
    // packet can delay a flush but cannot permanently separate two views.
    seconds_t circuit (const Flock& f, play_time_t now) {
      if (f.lift == seconds_t {})
        return {};
      const auto age = seconds_between (now, f.departed);
      const auto phase =
        std::fmod (seconds_into_play (now), seconds_value (lap));
      if (age >= 2.f * lap)
        return lap + static_cast<float> (phase) * u::s;
      const auto drift =
        std::remainder (seconds_into_play (f.departed), seconds_value (lap));
      const auto sync = smoothstep (.5f, 2.f, scalar_value (age / lap));
      return age + static_cast<float> (drift) * sync * u::s;
    }
  }

  void step (Flock& f, bool fly, play_time_t now, seconds_t dt) {
    if (f.lift == seconds_t {}) {
      if (!fly)
        return;
      f.departed = now - dt;
    }
    // A visitor under the final approach sends the bird round again.
    // Keep turning forward, only reverse the descent.
    if (fly)
      f.returning = false;
    if (f.returning)
      f.lift = std::max (seconds_t {}, f.lift - dt);
    else {
      f.lift = std::min (half, f.lift + dt);
      if (!fly && seconds_between (now, f.departed) >= 2.f * lap) {
        const auto phase = circuit (f, now) - lap;
        if (phase >= half && phase < half + dt) {
          f.returning = true;
          f.lift = lap - phase;
        }
      }
    }
  }

  Pose pose (const Flock& f, int member, play_time_t now) {
    const auto seat = f.seats[member];
    const auto t = circuit (f, now);
    const auto open = smoothstep (0.f, .44f, seconds_value (f.lift));
    // Gain height over several turns in a column of warm air, then
    // glide back down to the ridge. The clearance test uses its trough.
    const auto column =
      std::fmod (seconds_into_play (now), 144.) * (2.f * PI / 144.) * u::rad;
    const meters_t thermal = 19.f * u::m * (1.f - libm::cos (column)) *
                             smoothstep (0.f, 1.f, scalar_value (t / half));
    const auto path = [&] (seconds_t offset) {
      return track (seat,
                    f.outward,
                    t + offset,
                    f.lift + (f.returning ? -offset : offset),
                    thermal);
    };
    const auto at = path ({});
    const auto ahead = path (.03f * u::s) - path (-.03f * u::s);
    const auto a = scalar_value (t / lap) * (2.f * PI * u::rad);
    const auto beat =
      scalar_value ((t - 1.6f * u::s) * traits (Kind::eagle).beat);
    const auto stroke =
      (.125f + .035f * libm::sin (3.f * a + member * u::rad) +
       .84f * libm::sin (std::clamp (beat, 0.f, 3.f) * (2.f * PI * u::rad))) *
      u::rad;
    return { at,
             libm::atan2 (x_of (ahead), z_of (ahead)),
             libm::atan2 (y_of (ahead), length (plan (ahead))) +
               (1.f - open) * .68f * u::rad,
             open * (.22f - .085f * libm::cos (2.f * a)) * u::rad,
             stroke,
             open * proportion[one] };
  }
}
