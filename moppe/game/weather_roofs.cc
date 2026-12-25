#include <moppe/game/weather_roofs.hh>

#include <moppe/game/boatyard.hh>
#include <moppe/game/convivial_places.hh>
#include <moppe/game/market.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/shared/play_season.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/roads.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>

namespace moppe::game {
  render::RainRoofs weather_roofs (const PlacesPlan& sites,
                                   position_t eye,
                                   const terrain::RoadSurface* roads,
                                   const TrailheadBasePlan* base,
                                   const HolaSite* park,
                                   const ConvivialPlacesPlan* camps) {
    constexpr auto m = u::m;
    render::RainRoofs roofs;
    std::array<meters_t, roofs.size ()> nearest;
    nearest.fill (24.f * m);
    const auto add = [&] (SiteFrame top,
                          meters_t radius,
                          meters_t length,
                          meters_t drop,
                          std::optional<render::FlagstoneBond> paving = {}) {
      const auto p = top.local (eye, sites.period);
      if (abs (y_of (p)) > 20.f * m ||
          abs (z_of (p)) > length + nearest.back () ||
          abs (x_of (p)) > radius + nearest.back ())
        return;
      const auto distance =
        hypot (std::max (abs (x_of (p)) - radius, meters_t {}),
               std::max (abs (z_of (p)) - length, meters_t {}));
      if (distance >= nearest.back ())
        return;
      auto i = roofs.size () - 1;
      while (i && distance < nearest[i - 1]) {
        roofs[i] = roofs[i - 1];
        nearest[i] = nearest[i - 1];
        --i;
      }
      nearest[i] = distance;
      roofs[i] = { terrain::nearest_image (top.at, eye, sites.period) - eye,
                   top.across (),
                   radius,
                   length,
                   drop,
                   paving };
    };

    // The main gable runs across the cottage. The porch has its own
    // narrower roof, facing out over the steps (tools/figure/farm.py).
    const auto building = [&] (const Building& b) {
      const SiteFrame site { b.at, b.forward };
      if (b.kind == Building::Kind::house) {
        add ({ site.world (displacement ({}, 5.26f * m, {})), site.across () },
             3.17f * m,
             3.98f * m,
             2.34f * m);
        add ({ site.world (displacement (-.9f * m, 5.12f * m, 2.035f * m)),
               b.forward },
             1.53f * m,
             1.925f * m,
             2.14f * m);
      } else if (b.kind == Building::Kind::barn)
        add ({ site.world (displacement ({}, 7.32f * m, {})), site.across () },
             4.5f * m,
             6.4f * m,
             3.375f * m);
      else
        add ({ site.world (displacement ({}, 5.45f * m, {})), b.forward },
             2.5f * m,
             2.75f * m,
             2.05f * m);
    };
    for (const auto& farm : sites.farms)
      if (!farm.ruined)
        for (const auto& b : farm.buildings)
          building (b);
    if (base) {
      if (base->house.valid)
        building (base->house.building);
      const auto garage = [&] (const auto& g, meters_t w, meters_t d) {
        if (g.valid)
          add ({ at_height (plan (g.at), y_of (g.at) + 4.8f * m), g.forward },
               w,
               d,
               {});
      };
      garage (base->garage, garage_half_width, garage_half_depth);
      garage (base->vehicle_garage,
              vehicle_garage_half_width,
              vehicle_garage_half_depth);
    }

    if (park)
      add ({ park->plot.world (displacement (-5.f * m, 14.6f * m, -5.7f * m)),
             park->plot.forward },
           10.8f * m,
           7.f * m,
           {});
    if (camps && play_season () == Season::Winter)
      for (const auto& p : camps->props)
        if (p.kind == ConvivialPropKind::Campsite) {
          const SiteFrame site { p.at, p.forward };
          add ({ site.world (displacement ({}, 2.87f * m, -2.52f * m)),
                 p.forward },
               1.94f * m,
               1.48f * m,
               {});
          break;
        }
    const auto bay = [&] (SiteFrame site, const carpentry::WorkBay& b) {
      if (b.bents.empty ())
        return;
      const auto a = b.back () - b.overhang, z = b.front + b.apron;
      site.at = site.world (displacement ({}, b.tie + 1.54f * m, (a + z) / 2));
      add (site, b.span / 2 + b.overhang, (z - a) / 2, 1.26f * m);
    };
    if (const auto& yard = sites.boatyard; yard && yard->workshop)
      bay (yard->waterline (), *yard->workshop);
    // Rock tunnels shelter their entire bore from rain and snow too.
    if (roads && roads->has_tunnels ()) {
      std::vector<terrain::RoadSurface::TunnelPiece> pieces;
      for (const auto s : roads->tunnel_segments_near (plan (eye), 48.0f * m))
        roads->append_tunnel (pieces, s, plan (eye));
      for (const auto& piece : pieces) {
        const auto d = piece.deck.b - piece.deck.a;
        const auto along = length (plan (d));
        if (along < 0.1f * m)
          continue;
        const auto centre = piece.deck.a + d * 0.5f;
        const auto ridge =
          at_height (plan (centre),
                     y_of (centre) + terrain::RoadSurface::tunnel_crown_height +
                       0.35f * m);
        add ({ ridge, spatial::level_dir (d) },
             piece.deck.half_width + 0.5f * m,
             0.5f * along + 0.6f * m,
             terrain::RoadSurface::tunnel_arch_rise);
      }
    }
    if (!sites.market)
      return roofs;
    for (const auto& pair : sites.market->neighbours)
      if (pair.bench && pair.roof) {
        const auto& roof = *pair.roof;
        const auto ridge =
          pair.bench->world (displacement ({}, roof.height, roof.middle ()));
        add ({ ridge, pair.bench->forward },
             roof.half_width,
             roof.depth () / 2,
             roof.rise);
      }
    for (const auto& hall : sites.market->halls) {
      bay (hall.frame, hall.bay);
      if (!hall.arcade)
        continue;
      // Use successive pairs of bays. Sharing the end planes lets the
      // rain follow changes in height and bearing down a long street.
      const auto& row = hall.arcade->bents;
      if (row.size () < 2)
        continue;
      const auto& start = row.front ().frame;
      const render::FlagstoneBond bond {
        terrain::torus_offset (plan (eye), plan (start.at), sites.period),
        start.across ()
      };
      for (std::size_t k = 0; k + 1 < row.size (); k += 2) {
        const auto& a = row[k];
        const auto& b = row[std::min (k + 2, row.size () - 1)];
        const auto d = b.frame.at - a.frame.at;
        const auto along = length (plan (d));
        if (along < .1f * m)
          continue;
        const auto cap =
          (a.spring + b.spring) / 2 + market::Arcade::crown + .26f * m;
        const auto centre = a.frame.at + d / 2;
        const auto ridge = at_height (plan (centre), y_of (centre) + cap);
        const auto half = (a.half_span + b.half_span) / 2;
        const auto width = half + market::Arcade::eaves;
        const auto scale = scalar_value (width / half);
        add ({ ridge, spatial::level_dir (d) },
             width,
             along / 2 + .196f * m,
             market::Arcade::crown * scale * scale,
             bond);
      }
    }
    return roofs;
  }
}
