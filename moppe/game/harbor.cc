#include <moppe/game/harbor.hh>

#include <moppe/carpentry/brygga.hh>
#include <moppe/game/lake_route.hh>
#include <moppe/game/shore_plan.hh>
#include <moppe/shared/site_frame.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace moppe::game {
  namespace harbor {
    constexpr auto m = u::m;
    constexpr auto reach = 300.f * m;
    constexpr auto boots = 1.18f * m / u::s;
    constexpr auto handling = 3.5f * u::s / m;
    constexpr auto never = std::numeric_limits<float>::infinity () * u::s;

    struct Bank {
      const PlaceGround& land;
      const PlacesPlan& places;

      plan_position_t wrap (plan_position_t p) const {
        return terrain::wrap (p, land.period);
      }

      meters_t high (plan_position_t p) const {
        return meters_t (land.ground (wrap (p)) - land.sea_level);
      }

      bool on_sea (plan_position_t p) const {
        const auto q = wrap (p);
        return (!land.sea || land.sea (q)) &&
               abs (land.water (q) - land.sea_level) < .05f * m;
      }

      bool dry (plan_position_t p) const {
        const auto q = wrap (p);
        return land.ground (q) >=
               std::max (land.sea_level, land.water (q)) + .065f * m;
      }

      // Keep the place that receives a handcart off the carriageway.
      // Keep its working side and every pile clear of existing claims.
      bool room (plan_position_t at, meters_t radius) const {
        const auto q = wrap (at);
        if (land.roads) {
          const auto r = land.roads->nearest (q);
          if (r.found && r.kind == terrain::Road::Kind::Road &&
              abs (r.across) < r.half_width + r.shoulder + radius)
            return false;
        }
        for (const auto& c : places.clearings)
          if (length (terrain::torus_offset (q, plan (c.centre), land.period)) <
              radius + c.radius)
            return false;
        for (const auto& j : places.stages)
          if (length (terrain::torus_offset (q, plan (j.root), land.period)) <
              radius + j.length + 8.f * m)
            return false;
        return true;
      }

      // The path is not a grading operation. Reject a wet cut, a
      // steep step, or a proposed shortcut through a house.
      seconds_t walk (plan_position_t a, plan_position_t b) const {
        const auto run = length (b - a);
        if (run < .1f * m)
          return never;
        const auto dir = direction_of (b - a);
        for (const auto& farm : places.farms)
          for (const auto& house : farm.buildings) {
            const auto v =
              terrain::torus_offset (a, plan (house.at), land.period);
            const auto t =
              std::clamp (meters_t (dot (v, dir)), meters_t {}, run);
            if (length (v - along (dir, t)) <
                length (plan_value (footing_half_size (house.kind))) * m +
                  .6f * m)
              return never;
          }
        auto h = high (a);
        const int n = int (std::ceil (meters_value (run) / 2.f));
        meters_t brush {}, climb {};
        for (int i = 1; i <= n; ++i) {
          const auto p = a + along (dir, run * i / n);
          const auto z = high (p);
          if (!dry (p) || abs (z - h) > run / n * .24f)
            return never;
          if (land.forest)
            brush += run / n * land.forest (wrap (p)).numerical_value_in (one);
          climb += abs (z - h);
          h = z;
        }
        return (run + brush * .65f + climb * 4.f) / boots;
      }

      std::optional<Jetty> slip (plan_position_t at, direction_t out) const {
        const SiteFrame site { at_height (at, {}), out };
        const auto point = [&] (meters_t d, meters_t across = {}) {
          return plan (site.world (displacement (across, {}, d)));
        };
        // A little dry apron for weighing the catch. Its two sides
        // need not be at the same elevation. Stone feet take up the fall.
        meters_t lo = high (at), hi = lo;
        for (const auto d : { -2.f * m, -5.f * m, -8.f * m, -11.f * m })
          for (const auto x : { -3.2f * m, meters_t {}, 3.2f * m }) {
            const auto p = point (d, x);
            if (!dry (p))
              return std::nullopt;
            lo = std::min (lo, high (p));
            hi = std::max (hi, high (p));
            if (hi - lo > 1.38f * m)
              return std::nullopt;
          }

        const auto deck = land.sea_level + shore_freeboard;
        Jetty jetty { .root = terrain::at_elevation (wrap (at), deck),
                      .out = out,
                      .deck = deck,
                      .half_width = 1.05f * m };
        for (int i = 1; i <= 36; ++i) {
          const auto d = i * m;
          const auto mid = point (d);
          if (high (mid) > .25f * m)
            return std::nullopt;
          if (high (mid) < meters_t {}) {
            if (!on_sea (mid))
              return std::nullopt;
            if (land.current) {
              const auto drift =
                land.current (wrap (mid)).numerical_value_in (m / u::s);
              if (cr::hypot (drift[0], drift[2]) > .15f)
                return std::nullopt;
            }
          }
          if (d < 8.f * m || high (mid) > -.6f * m)
            continue;
          jetty.length = d;
          if (!freight_berth (jetty, land, Mooring::departure))
            continue;
          if (!room (point (-6.f * m), 5.8f * m) || !room (at, 2.4f * m))
            return std::nullopt;
          const auto fit =
            carpentry::fit_brygga (d,
                                   jetty.half_width,
                                   .78f * proportion[one],
                                   [&] (meters_t z, meters_t x) {
                                     const auto h = high (point (z, x));
                                     return carpentry::Sounding { h, h };
                                   });
          if (!fit)
            return std::nullopt;
          return jetty;
        }
        return std::nullopt;
      }
    };
  }

  std::optional<carpentry::Brygga> fit_wharf (Harbor& port,
                                              const carpentry::Soundings& bed,
                                              plan_extent_t period) {
    using namespace harbor;
    if (!bed || port.walk.points.size () < 2)
      return std::nullopt;
    auto& j = port.jetty;
    // Keep the seaward end in the channel we sounded. The last few
    // metres of the approach can lengthen or shorten on the fine mesh.
    const auto tip = bed (j.length, {});
    const auto depth = -std::max (tip.surface, tip.floor);
    if (depth < .36f * m)
      return std::nullopt;
    for (int i = 0; i <= 32; ++i) {
      const auto shift = ((i + 1) / 2) * (i % 2 ? -.25f : .25f) * m;
      const auto run = j.length - shift;
      if (run < 6.f * m)
        continue;
      const auto h = bed (shift, {});
      const auto high = std::max (h.surface, h.floor);
      const auto low = std::min (h.surface, h.floor);
      if (low < .065f * m || high > .45f * m || high - low > .088f * m)
        continue;
      auto last = h.floor;
      bool dry = true;
      for (auto z = shift - .5f * m; z >= -6.f * m; z -= .5f * m) {
        const auto here = bed (z, {});
        if (std::min (here.surface, here.floor) < .065f * m ||
            abs (here.floor - last) > .14f * m) {
          dry = false;
          break;
        }
        last = here.floor;
      }
      if (!dry)
        continue;
      auto fitted = carpentry::fit_brygga (
        run,
        j.half_width,
        .78f * proportion[one],
        [&] (meters_t z, meters_t x) { return bed (z + shift, x); });
      if (!fitted)
        continue;
      port.depth = depth;
      auto& end = port.walk.points.back ();
      end = end + plan (along (j.out, shift));
      port.walk.distance += shift;
      port.carry += shift / boots;
      j.root = terrain::at_elevation (terrain::wrap (end, period), j.deck);
      j.length = run;
      return fitted;
    }
    return std::nullopt;
  }

  std::optional<Harbor> survey_harbor (const terrain::RoutePlace& hub,
                                       const PlaceGround& land,
                                       const PlacesPlan& places) {
    using namespace harbor;
    if (hub.kind != terrain::PlaceKind::Harbor || hub.abandoned > age_t {} ||
        !land.water || !land.ground)
      return std::nullopt;
    const Bank bank { land, places };
    if (!bank.dry (hub.at))
      return std::nullopt;
    auto best = never;
    std::optional<Harbor> selected;
    // Intersect a fan of walks with the first water. Seek back to the
    // head of the pier, then test several ways of turning along shore.
    for (int ray = 0; ray < 96; ++ray) {
      const auto bearing = ray * 3.75f * u::deg;
      const auto ahead = spatial::bearing (bearing);
      const auto point = [&] (meters_t d) {
        return hub.at + plan (along (ahead, d));
      };
      auto end = 4.f * m;
      while (end <= reach && bank.high (point (end)) > meters_t {})
        end += 4.f * m;
      if (end > reach || !bank.on_sea (point (end)) || end / boots > best)
        continue;
      auto start = end - 4.f * m;
      while (start > 16.f * m && bank.high (point (start)) < .19f * m)
        start -= 4.f * m;
      if (start <= 16.f * m)
        continue;
      for (int i = 0; i < 10; ++i) {
        const auto mid = (start + end) / 2;
        (bank.high (point (mid)) < .19f * m ? end : start) = mid;
      }
      const auto root = point (start);
      for (const auto turn : { 0, -20, 20, -40, 40, -60, 60 }) {
        const auto out = spatial::bearing (bearing + turn * 1.f * u::deg);
        const auto elbow = root - plan (along (out, 11.f * m));
        const auto lower = length (elbow - hub.at) + 11.f * m;
        if (lower / boots + handling * (8.f * m) >= best)
          continue;
        auto jetty = bank.slip (root, out);
        if (!jetty)
          continue;
        const auto cost = bank.walk (hub.at, elbow) + bank.walk (elbow, root);
        const auto price = cost + jetty->length * handling;
        if (price >= best)
          continue;
        const auto tip = root + plan (along (out, jetty->length));
        selected = Harbor {
          .walk = { .points = { hub.at, elbow, root }, .distance = lower },
          .jetty = *jetty,
          .depth = -bank.high (tip),
          .carry = cost,
        };
        best = price;
      }
    }
    if (selected) {
      auto& path = selected->walk;
      path.place_post (land, direction_of (path.points[1] - path.points[0]));
      path.post = bank.wrap (path.post);
    }
    return selected;
  }
}
