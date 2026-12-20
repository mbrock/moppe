#include <moppe/game/boatyard.hh>

#include <moppe/game/shore_plan.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

namespace moppe::game {
  namespace boat_supply {
    // A load on the shoulder, then a loaded skiff below planing speed.
    constexpr auto walk = 1.15f * u::m / u::s;
    constexpr auto motor = 4.f * u::m / u::s;
    constexpr auto change = 45.f * u::s;
    constexpr auto never = std::numeric_limits<float>::infinity () * u::s;
    constexpr auto stride = 8.f * u::m;
    constexpr int radius = 70;
    constexpr int width = radius * 2 + 1;
    constexpr int start = radius * width + radius;

    struct Plot {
      const PlaceGround& ground;
      const Jetty& client;
      terrain::SurfaceElevation lake;

      // In an alpine valley a wet sample and the next dry one can
      // return different water levels. Always compare to the known lake.
      meters_t high (plan_position_t p) const {
        return meters_t (ground.ground (terrain::wrap (p, ground.period)) -
                         lake);
      }
      bool dry (plan_position_t p) const {
        const auto q = terrain::wrap (p, ground.period);
        return ground.ground (q) >=
               std::max (lake, ground.water (q)) + .07f * u::m;
      }

      // A stand on the far side of the water cannot supply the farm.
      // Test cover at the end of a proven walk and across a little
      // patch beyond, so a single green sample cannot supply the yard.
      bool timber (plan_position_t p) const {
        if (!ground.forest)
          return false;
        const auto covered = [&] (plan_position_t q) {
          return ground.forest (terrain::wrap (q, ground.period))
                   .numerical_value_in (one) >= .55f;
        };
        if (!covered (p))
          return false;
        int trees = 0;
        for (int i = 0; i < 8; ++i) {
          const auto v = spatial::bearing (i * 45.f * u::deg);
          const auto q = p + plan (along (v, 16.f * u::m));
          if (dry (q) && covered (q))
            ++trees;
        }
        return trees >= 4;
      }

      // A loaded walk, passing between the occupied buildings. Probe
      // every two metres to catch streams between adjoining stations.
      seconds_t crossing (plan_position_t a, plan_position_t b) const {
        const auto distance = length (b - a);
        if (distance < .01f * u::m)
          return {};
        const int steps =
          int (std::ceil (scalar_value (distance / (2.f * u::m))));
        auto previous = high (a);
        meters_t rise {};
        for (int i = 1; i <= steps; ++i) {
          const auto q = a + (b - a) * (float (i) / steps);
          if (!dry (q))
            return never;
          const auto h = high (q);
          const auto grade = abs (h - previous);
          if (grade > distance / steps * .24f)
            return never;
          rise += grade;
          previous = h;
        }
        const auto q = terrain::wrap (b, ground.period);
        const auto brush =
          ground.forest ? ground.forest (q).numerical_value_in (one) : 0.f;
        return (distance * (1.f + .7f * brush) + rise * 4.f) / walk;
      }

      // Try the same axis from the dry workbench down the full length
      // of the pier. The workshop needs a dry bay above the bank, with
      // a clear line for carrying boards through it.
      std::optional<Jetty> slip (plan_position_t p, direction_t out) const {
        const auto offset = [&] (meters_t d) {
          return p + plan (along (out, d));
        };
        auto low = 7.f * u::m;
        auto high_end = 16.f * u::m;
        constexpr auto root = .19f * u::m;
        if (high (offset (low)) < root || high (offset (high_end)) > root)
          return std::nullopt;
        for (int i = 0; i < 9; ++i) {
          const auto mid = (low + high_end) / 2;
          (high (offset (mid)) < root ? high_end : low) = mid;
        }
        const auto at = terrain::wrap (offset (low), ground.period);
        const SiteFrame bay {
          terrain::at_elevation (at, lake + shore_freeboard), out
        };
        const auto point = [&] (meters_t x, meters_t z) {
          return plan (bay.world (displacement (x, {}, z)));
        };
        auto bottom = high (p), top = bottom;
        for (int i = 0; i <= 8; ++i)
          for (int k = -3; k <= 3; ++k) {
            const auto q = point (k * u::m, -(i + 3.f) * u::m);
            if (!dry (q))
              return std::nullopt;
            const auto h = high (q);
            bottom = std::min (bottom, h);
            top = std::max (top, h);
            if (top - bottom > .65f * u::m)
              return std::nullopt;
          }
        if (crossing (p, offset (low)) == never)
          return std::nullopt;
        for (int run = 1; run <= 30; ++run) {
          const auto d = run * u::m;
          for (auto x : { -.8f * u::m, meters_t {}, .8f * u::m })
            if (high (point (x, d)) > .24f * u::m)
              return std::nullopt;
          if (run < 8 || high (point ({}, d)) > -.55f * u::m)
            continue;
          Jetty pier { .root = bay.at,
                       .out = out,
                       .length = d,
                       .deck = lake + shore_freeboard,
                       .half_width = .9f * u::m };
          if (const auto skiff =
                freight_berth (pier, ground, Mooring::departure);
              skiff && abs (y_of (*skiff) -
                            meters_t (lake.delta_from_zero ())) < .05f * u::m)
            return pier;
        }
        return std::nullopt;
      }
    };
  }

  SiteFrame Boatyard::waterline () const {
    return { at_height (plan (jetty.root), crossing.level), jetty.out };
  }

  bool Boatyard::covered (position_t at, plan_extent_t period) const {
    if (!workshop)
      return false;
    const auto p = waterline ().local (at, period);
    const auto& roof = *workshop;
    return abs (x_of (p)) < roof.span / 2 + roof.overhang &&
           z_of (p) > roof.back () - roof.overhang &&
           z_of (p) < roof.front + roof.apron && y_of (p) >= meters_t {} &&
           y_of (p) < roof.tie;
  }

  seconds_t Boatyard::travel_time () const {
    return carry + boat_supply::change + crossing.distance / boat_supply::motor;
  }

  namespace boat_supply {
    struct Prospect {
      std::size_t farm;
      bool mill;
      SiteTrail walk;
      Jetty pier;
      seconds_t carry;
      seconds_t estimate;
      SiteTrail woodlot;
    };

    // Run once from the front door, pricing many possible landings at
    // once. The last part of the walk can follow the bearing of a slip.
    void bank (std::vector<Prospect>& offers,
               const PlacesPlan& places,
               const Plot& plot,
               std::size_t index) {
      const auto& farm = places.farms[index];
      if (!farm.kept || farm.ruined)
        return;
      using Kind = Building::Kind;
      const auto home =
        std::ranges::find (farm.buildings, Kind::house, &Building::kind);
      if (home == farm.buildings.end ())
        return;
      const auto period = plot.ground.period;
      const auto door =
        plan (spatial::moved (home->at, home->forward, 5.f * u::m));
      const auto near = [&] (plan_position_t a, plan_position_t b) {
        return length (terrain::torus_offset (a, b, period));
      };
      if (near (door, plan (plot.client.root)) > 4500.f * u::m ||
          !plot.dry (door) || plot.high (door) > 85.f * u::m)
        return;
      const bool mill =
        std::ranges::find (farm.buildings, Kind::mill, &Building::kind) !=
        farm.buildings.end ();
      if (!mill && !plot.ground.forest)
        return;

      std::vector<std::pair<plan_position_t, meters_t>> walls;
      for (const auto& neighbor : places.farms)
        for (const auto& b : neighbor.buildings)
          if (near (door, plan (b.at)) < 680.f * u::m)
            walls.emplace_back (
              terrain::nearest_image (plan (b.at), door, period),
              b.kind == Kind::barn ? 8.f * u::m : 4.9f * u::m);
      const auto clear = [&] (plan_position_t a, plan_position_t b) {
        for (const auto& [p, r] : walls) {
          const auto v = b - a;
          const auto t =
            std::clamp (scalar_value (dot (p - a, v) / dot (v, v)), 0.f, 1.f);
          if (length (a + v * t - p) < r)
            return false;
        }
        return true;
      };
      const auto point = [&] (int i) {
        return door + plan_displacement ((i % width - radius) * stride,
                                         (i / width - radius) * stride);
      };
      struct Step {
        seconds_t time = never;
        int prev = -1;
      };
      std::vector<Step> path (width * width);
      using Visit = std::pair<seconds_t, int>;
      std::priority_queue<Visit, std::vector<Visit>, std::greater<>> queue;
      path[start].time = {};
      queue.emplace (seconds_t {}, start);
      auto finish = never;
      const auto first = offers.size ();
      int wood = -1;
      const auto trace = [&] (int i) {
        SiteTrail trail;
        auto& line = trail.points;
        for (int j = i; j != -1; j = path[j].prev) {
          const auto p = point (j);
          if (!line.empty ())
            trail.distance += length (p - line.back ());
          line.push_back (p);
        }
        std::ranges::reverse (line);
        return trail;
      };
      while (!queue.empty ()) {
        const auto [time, i] = queue.top ();
        queue.pop ();
        if ((time > finish && (wood >= 0 || mill)) || time > 720.f * u::s)
          break;
        if (path[i].time != time || i % width == 0 || i % width == width - 1 ||
            i / width == 0 || i / width == width - 1)
          continue;
        const auto p = point (i);
        if (!mill && wood < 0 && length (p - door) >= 32.f * u::m &&
            plot.timber (p))
          wood = i;
        if (time <= finish && length (p - door) > 24.f * u::m &&
            plot.high (p) > .2f * u::m && plot.high (p) < 1.8f * u::m) {
          for (int k = 0; k < 16; ++k) {
            const auto out = spatial::bearing (k * 22.5f * u::deg);
            const auto pier = plot.slip (p, out);
            if (!pier)
              continue;
            const auto root =
              terrain::nearest_image (plan (pier->root), p, period);
            if (!clear (p, root))
              continue;
            const auto carry = time + plot.crossing (p, root);
            const auto sailing = near (root, plan (plot.client.root)) / motor;
            // Each extra bay adds labour. Keep the nearer site in a
            // tie, then the earlier compass bearing.
            const auto estimate = carry + sailing + 3.f * pier->length / walk;
            finish = std::min (finish, time + 98.f * u::s);
            auto trail = trace (i);
            trail.distance += length (root - p);
            trail.points.push_back (root);
            offers.push_back (
              { index, mill, std::move (trail), *pier, carry, estimate, {} });
          }
        }

        for (int di : { -width,
                        -1,
                        1,
                        width,
                        -width - 1,
                        -width + 1,
                        width - 1,
                        width + 1 }) {
          const int j = i + di;
          const auto q = point (j);
          if (path[j].time <= time + stride / walk || !clear (p, q))
            continue;
          const auto cost = time + plot.crossing (p, q);
          if (cost < path[j].time) {
            path[j] = { cost, i };
            queue.emplace (cost, j);
          }
        }
      }
      if (!mill) {
        if (wood < 0) {
          offers.resize (first);
          return;
        }
        const auto lot = trace (wood);
        for (std::size_t n = first; n < offers.size (); ++n) {
          offers[n].woodlot = lot;
          offers[n].carry += path[wood].time;
          offers[n].estimate += path[wood].time;
        }
      }
    }
  }

  std::optional<Boatyard> plan_boatyard (const PlacesPlan& places,
                                         const PlaceGround& ground,
                                         const Jetty& client) {
    const auto berth = freight_berth (client, ground, Mooring::arrival);
    if (!berth)
      return std::nullopt;
    const boat_supply::Plot plot {
      ground, client, terrain::surface_elevation_point (y_of (*berth))
    };
    std::vector<boat_supply::Prospect> offers;
    for (std::size_t i = 0; i < places.farms.size (); ++i)
      boat_supply::bank (offers, places, plot, i);
    std::ranges::stable_sort (offers, {}, &boat_supply::Prospect::estimate);
    // Check a few distinct banks. A long spit can make a farther
    // workshop a shorter boat trip. Keep the unsupplied case possible.
    std::vector<plan_position_t> tried;
    std::optional<Boatyard> best;
    auto price = boat_supply::never;
    for (auto& offer : offers) {
      const auto at = plan (offer.pier.root);
      if (std::ranges::any_of (tried, [&] (auto p) {
            return length (terrain::torus_offset (p, at, ground.period)) <
                   16.f * u::m;
          }))
        continue;
      tried.push_back (at);
      if (auto route = sound_crossing (offer.pier, client, ground)) {
        const auto cost = offer.carry + route->distance / boat_supply::motor +
                          3.f * offer.pier.length / boat_supply::walk;
        if (cost < price) {
          price = cost;
          auto& path = offer.walk;
          const auto forward = direction_of (path.points[1] - path.points[0]);
          path.place_post (ground, forward);
          best = Boatyard { .farm = offer.farm,
                            .mill = offer.mill,
                            .woodlot = std::move (offer.woodlot),
                            .path = std::move (path),
                            .jetty = offer.pier,
                            .crossing = std::move (*route),
                            .carry = offer.carry };
        }
      }
      if (tried.size () == 8)
        break;
    }
    return best;
  }
}
