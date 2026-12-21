#include <moppe/game/market_arcade.hh>

#include <moppe/game/convivial_places.hh>
#include <moppe/game/market.hh>
#include <moppe/game/path_footing.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <optional>

namespace moppe::game::market {
  std::string_view Arcade::name (Way way) {
    using enum Way;
    switch (way) {
    case garden:
      return "garden";
    case fish:
      return "fisher";
    case hearth:
      return "keeper";
    case van:
      return "driver";
    case public_path:
      return "public way to the quay";
    }
    return {};
  }

  bool Arcade::covered (position_t at, plan_extent_t period) const {
    if (bents.empty ())
      return false;
    auto last = bents.front ().frame.local (at, period);
    if (abs (x_of (last)) + abs (z_of (last)) > length * 1.5f + 6.f * u::m)
      return false;
    for (std::size_t i = 1; i < bents.size (); ++i) {
      const auto& a = bents[i - 1];
      const auto& b = bents[i];
      const auto here = b.frame.local (at, period);
      // The two cross sections need not be parallel. Interpolate
      // between the feet of each pair of posts, including on a bend.
      const auto p = z_of (last), q = -z_of (here);
      if (p >= meters_t {} && q >= meters_t {} && p + q > meters_t {}) {
        const auto f = scalar_value (p / (p + q));
        const auto x = x_of (last) + (x_of (here) - x_of (last)) * f;
        const auto y = y_of (last) + (y_of (here) - y_of (last)) * f;
        const auto half = a.half_span + (b.half_span - a.half_span) * f;
        if (abs (x) < half + eaves && y >= -.65f * u::m &&
            y < a.spring + (b.spring - a.spring) * f)
          return true;
      }
      last = here;
    }
    return false;
  }

  std::optional<SiteFrame> Arcade::waypost (position_t stake,
                                            plan_extent_t period) const {
    constexpr auto m = u::m;
    // The survey height is sampled on the original verge, before
    // the path receives its final tread. Test at the painted band.
    if (bents.empty ())
      return {};
    const auto q0 = bents.front ().frame.local (stake, period);
    if (abs (x_of (q0)) + abs (z_of (q0)) > length * 1.5f + 6.f * m)
      return {};
    const auto paint = at_height (plan (stake), y_of (stake) + 1.28f * m);
    const bool inside = covered (paint, period);
    auto best = inside ? 4.f * m : .47f * m;
    std::optional<SiteFrame> chosen;
    for (const auto& b : bents) {
      const auto q = b.frame.local (paint, period);
      for (int i = 0; i < 2; ++i) {
        if (abs (y_of (q) - b.feet[i] - 1.28f * m) > 1.17f * m)
          continue;
        const auto side = i ? b.half_span : -b.half_span;
        const auto gap = hypot (x_of (q) - side, z_of (q));
        if (gap < best) {
          best = gap;
          chosen = SiteFrame { b.foot (i), b.frame.forward };
        }
      }
    }
    return chosen;
  }

  namespace passages {
    constexpr auto m = u::m;
    using Point = plan_position_t;
    using Way = Arcade::Way;
    using Bent = Arcade::Bent;

    struct Reach {
      Point a;
      plan_direction_t axis;
      meters_t span;
      Point nearest (Point p) const {
        const auto d = meters_t (dot (p - a, axis));
        return a + along (axis, std::clamp (d, meters_t {}, span));
      }
    };

    // Work in one continuous image, even for an approach from the
    // other side of the map. Read each walk outwards from its hall.
    struct Walk {
      Way way;
      std::vector<Reach> sections;
      meters_t travel {};

      void read (const SiteTrail& walk, Point start, plan_extent_t period) {
        const auto& pts = walk.points;
        if (pts.size () < 2)
          return;
        const auto far = [&] (Point a) {
          return length (terrain::torus_offset (start, a, period));
        };
        const bool reverse = far (pts.back ()) < far (pts.front ());
        const auto get = [&] (std::size_t i) {
          const auto q = pts[reverse ? pts.size () - 1 - i : i];
          return terrain::nearest_image (q, start, period);
        };
        auto a = get (0);
        for (std::size_t i = 1; i < pts.size () && travel < 96.f * m; ++i) {
          const auto b = get (i);
          const auto d = length (b - a);
          if (d < .01f * m)
            continue;
          sections.push_back ({ a, direction_of (b - a), d });
          travel += d;
          a = b;
        }
      }

      Point at (meters_t d) const {
        for (const auto& r : sections) {
          if (d <= r.span)
            return r.a + along (r.axis, std::max (d, meters_t {}));
          d -= r.span;
        }
        const auto& r = sections.back ();
        return r.a + along (r.axis, r.span);
      }

      bool obstructed (Point p) const {
        for (const auto& r : sections)
          if (length (r.nearest (p) - p) < 1.f * m)
            return true;
        return false;
      }
    };

    std::vector<Walk>
    approaches (const MarketDay& day, std::size_t index, plan_extent_t period) {
      const auto& hall = day.halls[index];
      const auto start = plan (hall.table ());
      std::vector<Walk> walks;
      const auto add = [&] (Way role, const SiteTrail& walk) {
        Walk line { role };
        line.read (walk, start, period);
        if (!line.sections.empty ())
          walks.push_back (std::move (line));
      };
      for (const auto& e : day.errands)
        if (e.hall == index)
          add (e.goods == Goods::greens ? Way::garden : Way::fish, e.walk);
      for (const auto& p : day.suppers)
        if (p.hall == index)
          add (Way::hearth, p.walk);
      for (const auto& job : day.hauls)
        for (const auto* stop : { &job.load, &job.unload })
          if (stop->hall == index)
            for (const auto& leg : stop->legs)
              add (Way::van, leg.walk);
      // The public route from the road to the landing already
      // existed before there was a market or a working timetable.
      for (const auto& port : day.ports)
        if (!port.walk.points.empty () &&
            length (terrain::torus_offset (
              start, port.walk.points.front (), period)) < 45.f * m)
          add (Way::public_path, port.walk);
      return walks;
    }

    struct Span {
      spatial::PlanFrame cross;
      meters_t separate;
    };

    // Find a common corridor, rather than a point of intersection.
    // Bisect the two directions and the strip between the walkers.
    std::optional<Span> agree (const Walk& one, const Walk& other, meters_t d) {
      const auto a = one.at (d);
      const auto travel = one.at (d + 1.24f * m) - one.at (d - 1.24f * m);
      if (length (travel) < 1.9f * m)
        return {};
      const auto f = direction_of (travel);
      std::optional<Span> span;
      auto limit = 2.58f * m;
      for (const auto& r : other.sections) {
        const auto b = r.nearest (a);
        const auto gap = length (b - a);
        if (gap > limit)
          continue;
        const auto cosine = dot (plan_value (f), plan_value (r.axis));
        if (std::abs (cosine) < .879f)
          continue;
        const auto axis = cosine > 0.f ? r.axis : -r.axis;
        const auto along_both =
          direction_of (along (f, 1.f * m) + along (axis, 1.f * m));
        span = Span { { a + (b - a) / 2, spatial::left_of (along_both) }, gap };
        limit = gap;
      }
      return span;
    }

    struct Claim {
      Point at;
      meters_t radius;
    };

    struct Street {
      const PlaceGround& land;
      const Levels& level;
      const std::vector<Walk>& walks;
      std::vector<Claim> clear;

      // Leave space for the building itself, the protecting eaves
      // and the walk around its corners. Do this after private lanes
      // and previously worn places have made their claims.
      void protect (const MarketDay& day,
                    const PlacesPlan& places,
                    const ConvivialPlacesPlan& built,
                    Point start) {
        const auto reserve = [&] (position_t p, meters_t radius) {
          const auto q = terrain::nearest_image (plan (p), start, land.period);
          if (length (q - start) < 86.f * m + radius)
            clear.push_back ({ q, radius });
        };
        for (const auto& h : day.halls)
          for (const auto& b : h.bay.bents)
            reserve (h.frame.world (displacement ({}, {}, b.station)),
                     3.48f * m);
        for (const auto& c : built.props)
          reserve (c.at, c.clearing_radius);
        for (const auto& farm : places.farms)
          for (const auto& b : farm.buildings)
            reserve (b.at,
                     length (plan_value (footing_half_size (b.kind))) * m);
        for (const auto& c : places.clearings)
          if (c.radius > 1.65f * m)
            reserve (c.centre, c.radius);
        for (const auto& h : day.ports)
          reserve (at_height (h.walk.post, {}), 1.02f * m);
        for (const auto& p : day.suppers)
          if (p.cupboard)
            reserve (p.cupboard->shelf.at, 1.46f * m);
      }

      std::optional<Bent> build (const Span& span) const {
        const auto& cross = span.cross;
        for (const auto& c : clear)
          if (length (c.at - cross.at) < c.radius + .9f * m)
            return {};
        const auto q = terrain::wrap (cross.at, land.period);
        const auto base = path_footing (land.roads, q, level (q)).surface;
        const auto dry = [&] (Point p, meters_t h, bool post) {
          if (h < land.water (p).delta_from_zero () + .17f * m)
            return false;
          if (!land.roads)
            return true;
          const auto lane = land.roads->nearest (p);
          if (!lane.found)
            return true;
          if (lane.bridge || lane.kind == terrain::Road::Kind::Road)
            return abs (lane.across) >
                   lane.half_width + lane.shoulder + .78f * m;
          return !post || abs (lane.across) > lane.half_width + .25f * m;
        };
        if (!dry (q, base, false))
          return {};
        for (auto width : { 1.61f, 1.93f, 2.25f, 2.57f }) {
          const auto half = width * m;
          if (half < span.separate / 2 + 1.08f * m)
            continue;
          Bent b { SiteFrame::at_height (cross, base), half };
          b.spring = 2.32f * m;
          const auto post = [&] (int i) {
            const auto toe = cross.world (i ? half : -half, {});
            for (const auto& line : walks)
              if (line.obstructed (toe))
                return false;
            for (const auto& c : clear)
              if (length (c.at - toe) < c.radius + .76f * m)
                return false;
            const auto at = terrain::wrap (toe, land.period);
            const auto h = path_footing (land.roads, at, level (at));
            if (!dry (at, h.surface, true) ||
                abs (h.surface - h.floor) > .27f * m ||
                abs (h.surface - base) > .64f * m)
              return false;
            b.feet[i] = std::min (h.surface, h.floor) - base;
            b.spring = std::max (b.spring, h.surface - base + 2.21f * m);
            return true;
          };
          if (post (0) && post (1))
            return b;
        }
        return {};
      }
    };

    // Both eave plates must still fit a single bay. Rule out the
    // inside of a hairpin, a sudden crest, or an end turned back on
    // itself by a much shorter public way.
    meters_t connect (const Bent& a, const Bent& b) {
      const auto d = b.frame.at - a.frame.at;
      const auto len = length (plan (d));
      if (len < 1.96f * m || len > 3.02f * m ||
          abs (y_of (d) + b.spring - a.spring) > .49f * m ||
          z_of (a.frame.ground ().local (plan (b.frame.at))) < .93f * len ||
          z_of (b.frame.ground ().local (plan (a.frame.at))) > -.93f * len)
        return {};
      for (int i = 0; i < 2; ++i) {
        const auto eave = length (plan (a.foot (i) - b.foot (i)));
        if (eave < 1.74f * m || eave > 3.26f * m)
          return {};
      }
      return len;
    }
  }

  std::optional<Arcade> arcade_for (std::size_t index,
                                    const MarketDay& day,
                                    const ConvivialPlacesPlan& built,
                                    const PlacesPlan& places,
                                    const PlaceGround& land,
                                    const Levels& level) {
    using namespace passages;
    if (!land.water || !level || index >= day.halls.size ())
      return {};
    const auto walks = approaches (day, index, land.period);
    if (walks.size () < 2)
      return {};
    const auto& hall = day.halls[index];
    const auto origin = plan (hall.table ());
    Street street { land, level, walks };
    street.protect (day, places, built, origin);

    auto score = meters_t {};
    std::optional<Arcade> best;
    const auto limit =
      4 + std::min<std::size_t> (hall.stop.transfers.size (), 7);
    for (std::size_t i = 0; i < walks.size (); ++i)
      for (std::size_t j = i + 1; j < walks.size (); ++j) {
        const auto& a = walks[i];
        const auto& b = walks[j];
        // Several walks by one driver do not make a street.
        if (a.way == b.way || a.way == Way::public_path)
          continue;
        for (const auto lead : { 1.25f, 2.5f }) {
          Arcade run { a.way, b.way };
          for (auto d = lead * m;
               d <= std::min (75.f * m, a.travel - 1.25f * m);
               d += 2.5f * m) {
            auto shared = agree (a, b, d);
            auto next = shared ? street.build (*shared) : std::nullopt;
            const auto gap = next && !run.bents.empty ()
                               ? connect (run.bents.back (), *next)
                               : meters_t {};
            if (gap == meters_t {}) {
              run.bents.clear ();
              run.length = {};
            }
            if (!next)
              continue;
            run.bents.push_back (*next);
            run.length += gap;
            if (run.bents.size () > limit + 1) {
              run.length -= connect (run.bents[0], run.bents[1]);
              run.bents.erase (run.bents.begin ());
            }
            if (run.bents.size () < 4)
              continue;
            const auto near =
              length (plan (run.bents.front ().frame.at) - origin);
            const auto value =
              run.length * (b.way == Way::public_path ? .72f : 1.f) -
              near * .052f;
            if (value > score) {
              best = run;
              score = value;
            }
          }
        }
      }
    return best;
  }
}
