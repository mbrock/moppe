#include <moppe/game/bird_shore.hh>
#include <moppe/game/waterfowl.hh>
#include <moppe/game/world_places.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/render/draw.hh>

#include <random>

namespace moppe::game::sky {
  namespace {
    constexpr auto drift = .74f * u::m;
    constexpr auto dash = 1.65f * u::m;
    direction_t bearing (radians_t a) {
      return unit_direction (Vec3 (libm::sin (a), 0, libm::cos (a)));
    }
  }

  void settle_mallards (std::vector<Flock>& out,
                        const WorldPlaces& places,
                        const WorldGround& land,
                        position_t home,
                        unsigned seed) {
    std::mt19937 rng (seed ^ 0xdaa7u);
    const auto add = [&] (Site site, std::vector<position_t> seats) {
      const auto centre = seats.front ();
      const int count = int (seats.size ());
      out.push_back ({ .kind = Kind::mallard,
                       .site = site,
                       .seed = unsigned (rng ()),
                       .seats = std::move (seats),
                       .count = count,
                       .centre = centre });
    };
    int rafts = 0;
    const auto raft = [&] (plan_position_t at, int size) {
      std::vector<position_t> seats;
      for (int i = 0; i < size; ++i) {
        const auto p =
          at + plan_displacement ((i % 3) * 1.45f * u::m,
                                  (i / 3 * 1.6f + i % 2 * .56f) * u::m);
        if (land.water_depth (p) < .4f * u::m || land.frozen_water (p) ||
            land.on_road (p, 2.f * u::m, true))
          continue;
        // Reserve room for the full paddle in any escape direction.
        bool wet = true;
        for (int j = 0; j < 8; ++j) {
          const auto q =
            p + plan (along (bearing (j * PI / 4 * u::rad), drift + dash));
          if (land.water_depth (q) < .22f * u::m || land.frozen_water (q)) {
            wet = false;
            break;
          }
        }
        if (wet)
          seats.push_back (terrain::at_elevation (p, land.still_water (p)));
      }
      if (seats.size () >= 2) {
        if (seats.size () < 6)
          seats.resize (2);
        add (Site::afloat, std::move (seats));
        ++rafts;
      }
    };
    const auto pier = [&] (const Jetty& j) {
      const auto tip = j.root + as_move (along (j.out, j.length));
      if (j.length < 3.f * u::m || land.frozen_water (plan (tip)))
        return;
      if (j.decay < .35f * proportion[one])
        add (Site::bank,
             { tip - as_move (along (j.out, .5f * u::m)),
               tip - as_move (along (j.out, 1.3f * u::m)) });
      raft (plan (tip + as_move (along (j.out, 13.f * u::m))), 2);
    };
    if (places.layout.landing)
      pier (places.layout.landing->jetty);
    for (const auto& j : places.layout.stages)
      pier (j);

    for (const auto& bank : bird_shores (land, home, seed ^ 0xdaa7u)) {
      if (rafts >= 64)
        break;
      const auto other = plan (bank.feet) - plan (along (bank.out, .9f * u::m));
      if (land.water_depth (other) <= meters_t {})
        add (Site::bank, { bank.feet, land.on_ground (other) });
      raft (plan (bank.feet) + plan (along (bank.out, 7.f * u::m)),
            rng () % 3 ? 2 : 6 + rng () % 13);
    }
  }

  Pose swim (const Flock& f, int i, seconds_t t, seconds_t age) {
    // Stop the water clock at lift-off. A trailing wake can reconstruct
    // the launch point even after the bird is well clear of the lake.
    if (!f.returning)
      t -= std::max (age, seconds_t {});
    const auto phase =
      (f.seed % 41 * .16f + i * .45f) * u::rad + t * .49f * u::rad / u::s;
    const auto hurry = scalar_value (f.paddle / paddle_time);
    const auto course = phase + .5f * PI * u::rad;
    const auto turn = libm::atan2 (libm::sin (f.escape - course),
                                   libm::cos (f.escape - course));
    const auto yaw = course + turn * smoothstep (0.f, .2f, hurry);
    const auto offset =
      along (bearing (phase), drift) + along (bearing (f.escape), dash * hurry);
    const auto tip = f.feeding && !f.returning
                       ? smoothstep (.71f,
                                     .93f,
                                     libm::sin (t * .72f * u::rad / u::s +
                                                i * 2.4f * u::rad)) *
                           (1.f - smoothstep (0.f, .2f, hurry))
                       : 0.f;
    return { f.seats[i] + as_move (offset),
             yaw,
             (-1.54f * tip + .032f * libm::sin (phase * 7.f)) * u::rad,
             .045f * libm::sin (phase * 9.f) * u::rad,
             {},
             {} };
  }

  void draw_wakes (render::DrawList& dl,
                   std::span<const Flock> flocks,
                   position_t eye,
                   plan_extent_t period,
                   play_time_t now,
                   const std::function<meters_t (position_t)>& level) {
    dl.state ().blend = true;
    dl.state ().cull = dl.state ().depth_write = false;
    dl.lit (true);
    dl.fogged (true);
    dl.normal (Vec3 (0, 1, 0));
    const auto t = seconds_between (now, play_time (0));
    for (const auto& f : flocks) {
      if (f.site != Site::afloat || f.lift > 2.f * u::s ||
          (terrain::nearest_image (f.centre, eye, period) - eye).magnitude () >
            55.f * u::m)
        continue;
      for (int i = 0; i < f.count; ++i) {
        const auto age = std::max (seconds_t {}, f.lift - i % 7 * .062f * u::s);
        const auto elapsed = seconds_value (age);
        if (elapsed > (f.returning ? .24f : 1.6f))
          continue;
        const auto p = f.returning ? pose (f, i, now) : swim (f, i, t, age);
        const auto at = terrain::nearest_image (p.feet, eye, period);
        const auto origin = at_height (plan (at), level (at) + .035f * u::m);
        const auto fade = 1.f - elapsed / (f.returning ? .24f : 1.6f);
        dl.push ();
        dl.translate (origin);
        dl.rotate (p.yaw, 0, 1, 0);
        dl.begin (render::Prim::Quads);
        for (auto side : { -1.f, 1.f }) {
          for (int j = 0; j < 14; ++j) {
            // The trough stays visible against bright sky reflections,
            // the crest against trees reflected in the same water.
            const auto edge = [&] (int k, bool lit, bool rim) {
              const auto u = k / 14.f;
              const auto ripple =
                libm::sin (k * 1.3f * u::rad - t * 6.f * u::rad / u::s);
              const auto x = .084f + .38f * u + .29f * elapsed + .012f * ripple;
              const auto hurry = scalar_value (f.paddle / paddle_time);
              const auto z = .065f - u * (.85f + .7f * hurry);
              const auto glint = fade * (1.f - u) * (.72f + .21f * ripple);
              if (lit)
                dl.color (.91f, .98f, 1.f, rim ? glint : 0.f);
              else
                dl.color (.06f, .14f, .2f, rim ? .72f * glint : 0.f);
              const auto width = lit ? .055f : -.04f;
              dl.vertex (
                side * (x + (rim ? 0.f : width)), rim ? 0.f : -.012f, z);
            };
            for (bool lit : { false, true }) {
              edge (j, lit, true);
              edge (j + 1, lit, true);
              edge (j + 1, lit, false);
              edge (j, lit, false);
            }
          }
        }
        if (elapsed > 0 && elapsed < .6f) {
          for (int j = 0; j < 36; ++j) {
            const auto a = j * 2.4f;
            const auto r = .09f + elapsed * (.5f + j % 5 * .34f);
            const auto h = elapsed * (1.4f + .19f * (j % 9) - 4.9f * elapsed);
            if (h <= 0)
              continue;
            const auto x = r * std::cos (a), z = r * std::sin (a);
            dl.color (.87f, .96f, 1.f, .85f);
            dl.vertex (x, h + .024f, z);
            dl.vertex (x + .019f, h, z + .01f);
            dl.vertex (x, h - .045f, z);
            dl.vertex (x - .019f, h, z - .01f);
          }
        }
        dl.end ();
        dl.pop ();
      }
    }
  }
}
