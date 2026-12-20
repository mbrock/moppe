#include <moppe/game/guest_book.hh>

#include <moppe/game/market_motion.hh>
#include <moppe/game/places.hh>
#include <moppe/game/trail_bridges.hh>
#include <moppe/mov/road_top.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>

namespace moppe::game::market {
  namespace verge {
    using namespace company;

    // Project the old meeting back on today's walk. The table and
    // hearth may be the same even though the path has moved.
    std::optional<meters_t>
    locate (const Provisions& p, plan_position_t bend, plan_extent_t period) {
      auto best = 2.8f * m;
      std::optional<meters_t> station;
      const auto& path = p.walk.points;
      for (std::size_t k = 1; k < path.size (); ++k) {
        const auto step = path[k] - path[k - 1];
        if (length (step) < .01f * m)
          continue;
        const auto delta = terrain::torus_offset (path[k - 1], bend, period);
        const auto f = std::clamp (
          scalar_value (dot (step, delta) / dot (step, step)), 0.f, 1.f);
        const auto d = length (delta - step * f);
        if (d < best) {
          station = p.stations[k - 1] + length (step) * f;
          best = d;
        }
      }
      return station;
    }

    bool room (const PlacesPlan& places,
               const PlaceGround& land,
               plan_position_t site) {
      const auto gap = [&] (position_t p) {
        return length (terrain::torus_offset (site, plan (p), land.period));
      };
      for (const auto& farm : places.farms)
        for (const auto& b : farm.buildings)
          if (gap (b.at) <
              1.6f * m + length (plan_value (footing_half_size (b.kind))) * m)
            return false;
      for (const auto& c : places.clearings)
        if (c.radius > 1.2f * m && gap (c.centre) < c.radius + .9f * m)
          return false;
      if (land.roads) {
        const auto r = land.roads->nearest (site);
        if (r.found) {
          const bool motor = r.kind == terrain::Road::Kind::Road || r.bridge;
          const auto margin = motor ? r.shoulder + 1.82f * m : .365f * m;
          if (abs (r.across) < r.half_width + margin)
            return false;
        }
      }
      return true;
    }
  }

  std::optional<Cupboard> fit_cupboard (const Provisions& p,
                                        plan_position_t bend,
                                        const PlacesPlan& places,
                                        const PlaceGround& land,
                                        const Levels& level) {
    using namespace verge;
    if (!land.water || !level || p.stations.size () != p.walk.points.size () ||
        p.walk.distance < 54.f * m || p.at_table <= p.leave_fire + 8.f * s)
      return {};
    const auto at = locate (p, bend, land.period);
    if (!at)
      return {};
    const Track line { p.walk, p.stations, p.table.forward };
    const auto footing = [&] (plan_position_t q) {
      auto h = level (q);
      // A benched walking trail spans a lower bank. Take the upper
      // tread for both a post and a boot, even on the shoulder.
      if (land.roads && land.roads->nearest (q).benched) {
        const auto top = mov::road_top (land.roads, q, h.surface);
        h = { top, top };
      }
      return h;
    };
    // A few steps toward town let the laden walker set the parcel
    // down before the keeper arrives. Don't stake a claim on a span,
    // a traffic lane or a steep bank. Try both sides of the trail.
    constexpr auto inset = 1.388f * m;
    std::optional<Cupboard> best;
    auto cost = 100.f * m;
    for (int i = 0; i <= 20; ++i) {
      const auto d = *at - (2.f + .5f * i) * m;
      if (d < 22.f * m || d > p.walk.distance - 22.f * m)
        continue;
      const auto centre = line.point (d);
      if (places.footbridges && places.footbridges->floor (centre))
        continue;
      const auto normal = spatial::left_of (line.tangent (d));
      const auto foot = footing (centre).floor;
      for (const auto side : { normal, -normal }) {
        const auto site = centre + plan (along (side, inset));
        if (!room (places, land, site))
          continue;
        const SiteFrame shelf { at_height (site, foot + .96f * m), side };
        auto uneven = meters_t {};
        for (const auto x : { -.46f * m, meters_t {}, .46f * m })
          for (const auto z : { -.76f * m, -.26f * m, .32f * m }) {
            const auto q = shelf.ground ().world (x, z);
            const auto h = footing (q);
            const auto wet = meters_t (land.water (q).delta_from_zero ());
            if (std::min (h.surface, h.floor) < wet + .215f * m ||
                (places.footbridges && places.footbridges->floor (q)))
              uneven = 1.f * m;
            uneven = std::max (
              { uneven, abs (h.floor - foot), abs (h.surface - foot) });
          }
        if (uneven > .14f * m)
          continue;
        const auto penalty = uneven * 5 + abs (d - (*at - 6.5f * m)) * .041f;
        if (penalty >= cost)
          continue;
        // Beyond both ramps the integrated walk is linear. Start
        // braking half a coast time early to stop next to the shelf.
        const auto peak =
          p.walk.distance / (p.at_table - p.leave_fire - .91f * s);
        const auto meet =
          p.leave_fire + (.455f - .29f) * s + (p.walk.distance - d) / peak;
        if (meet < p.ready + 5.f * s)
          continue;
        cost = penalty;
        best = Cupboard { shelf, d, meet };
      }
    }
    return best;
  }
}
