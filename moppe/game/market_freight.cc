#include <moppe/game/market_freight.hh>

#include <moppe/game/convivial_places.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_ride.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>

namespace moppe::game::market {
  namespace freight_yard {
    constexpr auto m = u::m;
    constexpr auto s = u::s;
    using Index = std::size_t;
    using Point = plan_position_t;

    // Have room at the tail as well as four supported wheels. Reject
    // a ditch, a wet edge or a position straddling a retaining wall.
    bool level_enough (const PlaceGround& land, const Levels& level, Kerb k) {
      auto low = level (k.frame.at).surface, high = low;
      for (int i = -1; i <= 1; ++i) {
        auto prev = low;
        for (int j = -4; j <= 3; ++j) {
          const auto q = terrain::wrap (
            k.frame.world (i * 1.12f * m, j * .785f * m), land.period);
          const auto h = level (q).surface;
          if (h < land.water (q).delta_from_zero () + .07f * m ||
              (j > -4 && abs (h - prev) > .198f * m))
            return false;
          low = std::min (low, h);
          high = std::max (high, h);
          prev = h;
        }
      }
      return high - low <= .74f * m;
    }

    struct Reach {
      Point at;
      Point clear;
      direction_t facing;
    };

    // An apron at each end of a shared journey. One person must be
    // able to do the whole job. Count the empty walks as well.
    struct Porter {
      const MarketDay& day;
      const ConvivialPlacesPlan& built;
      const PlacesPlan& places;
      const PlaceGround& land;

      std::optional<Handling>
      handle (const Haul& job, bool arrival, Kerb parking) const {
        const auto hall = arrival ? job.unload.hall : job.load.hall;
        const auto& h = day.halls[hall];
        const auto truck = parking.frame;
        const auto vehicle = SiteFrame::at_height (truck, {});
        const auto door = truck.world (1.642f * m, .34f * m);
        const Reach cab { door, door, -vehicle.across () };
        auto here = cab;
        Handling out { .hall = hall,
                       .parking = parking,
                       .passenger = {},
                       .ticket = {},
                       .legs = {} };
        auto clock = 1.24f * s;
        auto visit = [&] (Reach next) {
          const bool carry = out.legs.size () % 2;
          const auto near = [&] (Point q) {
            return terrain::nearest_image (q, truck.at, land.period);
          };
          next.at = near (next.at);
          next.clear = near (next.clear);
          auto path =
            yard_walk (day, built, places, land, truck, here.clear, next.clear);
          if (path.points.size () < 2)
            return false;
          if (here.at != here.clear)
            path.points.insert (path.points.begin (), here.at);
          if (next.at != next.clear)
            path.points.push_back (next.at);
          path.distance = {};
          std::vector<meters_t> stations { meters_t {} };
          for (Index i = 1; i < path.points.size (); ++i) {
            path.distance += length (path.points[i] - path.points[i - 1]);
            stations.push_back (path.distance);
          }
          const auto finish =
            clock + .8f * s + path.distance / ((carry ? 1.29f : 1.57f) * m / s);
          out.legs.push_back ({ std::move (path),
                                std::move (stations),
                                here.facing,
                                next.facing,
                                clock,
                                finish });
          // Room to turn to the shelf, lift or lower and turn back.
          clock = finish + (carry ? 3.68f : 3.41f) * s;
          here = next;
          return true;
        };

        for (auto k : job.errands) {
          const auto slot = day.errands[k].slot;
          const auto side =
            h.bay.side () > 0 ? h.frame.across () : -h.frame.across ();
          const auto edge = plan (shelf (h, slot));
          const Reach bench { edge - plan (along (side, .578f * m)),
                              edge - plan (along (side, .884f * m)),
                              side };
          const Reach bed { truck.world (bay_offset (slot), -2.926f * m),
                            truck.world (bay_offset (slot), -3.215f * m),
                            vehicle.forward };
          if (!visit (arrival ? bed : bench) || !visit (arrival ? bench : bed))
            return {};
        }
        if (!visit (cab))
          return {};

        const auto& run = day.traffic.runs[job.run];
        const auto duration = out.legs.back ().finish + .99f * s;
        if (arrival) {
          out.out = run.arrive + 1.7f * s;
          out.back = out.out + duration;
          // The next courier can collect as soon as the last load
          // is down. The driver may still be walking to the cab.
          if (out.out + out.legs[out.legs.size () - 2].finish + 2.8f * s >
              run.arrive + 90.f * s)
            return {};
        } else {
          out.back = run.depart - 6.4f * s;
          out.out = out.back - duration;
          for (auto k : job.errands)
            if (out.out < day.errands[k].arrive + 21.f * s)
              return {};
        }
        for (auto& leg : out.legs) {
          leg.start += out.out;
          leg.finish += out.out;
        }
        return out;
      }

      std::optional<Handling> stop (const Haul& job,
                                    const Alignment& route,
                                    bool arrival,
                                    const Levels& level) const {
        // The mouth of the way, right shoulder first. Avoid the
        // turning circle, bridges and through lane. A short walk is
        // valuable at the far end, where unloading has less slack.
        for (int i = 0; i < 5; ++i) {
          const auto d = (6.3f + 2.42f * i) * m;
          const auto centre = route.lay_by (arrival, d, {});
          auto width = 3.f * m;
          if (land.roads) {
            const auto rd = land.roads->nearest (
              terrain::wrap (centre.frame.at, land.period));
            if (!rd.found || rd.bridge || rd.kind != terrain::Road::Kind::Road)
              continue;
            width = rd.half_width;
          }
          for (int sign : { -1, 1 }) {
            const auto k = route.lay_by (arrival, d, sign * (width + .46f * m));
            if (!level_enough (land, level, k))
              continue;
            if (auto result = handle (job, arrival, k))
              return result;
          }
        }
        return {};
      }
    };
  }

  std::vector<Haul> freight (const MarketDay& day,
                             const terrain::RouteGraph& graph,
                             const ConvivialPlacesPlan& built,
                             const PlacesPlan& places,
                             const PlaceGround& land,
                             const Survey& survey) {
    using namespace freight_yard;
    std::vector<Haul> result;
    if (!land.water || !land.ground || !survey)
      return result;
    Porter porter { day, built, places, land };
    for (Index i = 0; i < day.halls.size (); ++i) {
      const auto& stop = day.halls[i].stop;
      const auto& run = day.traffic.runs[stop.run];
      if (stop.node != run.from || run.from == run.to)
        continue;
      // Use the service the two halls independently put on their
      // gables. This also keeps two vans off the same apron.
      const auto match =
        std::ranges::find_if (day.halls, [&] (const Hall& other) {
          return other.stop.node == run.to && other.stop.run == stop.run;
        });
      if (match == day.halls.end ())
        continue;
      Haul job;
      job.run = stop.run;
      job.load.hall = i;
      job.unload.hall = Index (match - day.halls.begin ());
      for (Index k = 0; k < day.errands.size (); ++k)
        if (day.errands[k].hall == i)
          job.errands.push_back (k);
      if (job.errands.empty ())
        continue;
      const auto route = trace_run (run, day.traffic, graph);
      if (!route)
        continue;
      auto load =
        porter.stop (job, *route, false, survey (graph.nodes[run.from].at));
      if (!load)
        continue;
      auto unload =
        porter.stop (job, *route, true, survey (graph.nodes[run.to].at));
      if (!unload)
        continue;
      auto road =
        route->join (load->parking, unload->parking, run.arrive - run.depart);
      if (!road)
        continue;
      job.road = std::move (*road);
      // The public walk goes round the other side of the cab. The
      // full truck envelope protects this path even before it arrives.
      for (auto* stop : { &*load, &*unload }) {
        const auto& h = day.halls[stop->hall];
        const auto table =
          h.frame.ground ().world (h.bay.side () * .68f * m, h.bay.bench_z);
        const auto frame = stop->parking.frame;
        stop->passenger =
          yard_walk (day, built, places, land, frame, door (frame), table);
      }
      load->ticket = "Pickup to " + day.halls[unload->hall].name;
      unload->ticket = "Pickup from " + day.halls[load->hall].name;
      for (const auto& p : route->route)
        job.itinerary.push_back (p.at);
      job.load = std::move (*load);
      job.unload = std::move (*unload);
      result.push_back (std::move (job));
    }
    return result;
  }

  bool stock_shelf (const MarketDay& day, const Hall& h, std::size_t slot) {
    const auto here = [&] (std::size_t index) {
      return &h == &day.halls[index];
    };
    for (const auto& e : day.errands)
      if (here (e.hall) && e.slot == slot)
        return false;
    for (const auto& job : day.hauls)
      if (here (job.unload.hall))
        for (auto k : job.errands)
          if (day.errands[k].slot == slot)
            return false;
    return slot == 0 ? h.stop.greens > 0 : h.stop.fish > 0;
  }
}
