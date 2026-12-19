#include "access.hh"

#include <moppe/mov/character.hh>
#include <moppe/shared/irrigation.hh>
#include <moppe/shared/yard.hh>
#include <moppe/spatial/grid_steps.hh>

#include <algorithm>
#include <bit>
#include <cmath>

namespace moppe::garden {
  namespace {
    using spatial::compass_steps;
    using u::m;
    // Allow room for the shoulders and for points between grid centres.
    constexpr auto clearance = mov::Character::radius + .074f * m;
    int cells_between (meters_t a, meters_t b, meters_t spacing) {
      return int (std::floor (scalar_value ((a - b) / spacing)));
    }
  }

  plan_position_t Start::point (const Survey& s,
                                const game::Waterworks& w) const {
    namespace hose = game::irrigation;
    if (from == Station::gate)
      return s.parcel.gate ();
    if (from == Station::pin)
      return pin;
    if (from == Station::store && w.service.street_main) {
      auto frame = game::yard::threshold (s.yard, game::yard::store);
      return plan (frame.world (displacement ({}, {}, 1.58f * m)));
    }
    // Use the same footing as the Gardener when opening each tap.
    const auto tap = tap_index (from);
    if (tap >= w.taps ().size ())
      return s.parcel.gate ();
    for (const auto& t : hose::targets ({}, w))
      if (t.control == hose::Control { hose::Action::tap_on, tap })
        return plan (t.stand);
    return plan (w.taps ()[tap].base.at);
  }

  void Access::visit (plan_position_t a,
                      plan_position_t b,
                      meters_t pad,
                      const auto& apply) const {
    auto x = [&] (meters_t at) {
      return cells_between (at, x_of (m_first), pitch);
    };
    auto z = [&] (meters_t at) {
      return cells_between (at, z_of (m_first), pitch);
    };
    int x0 = std::max (0, x (std::min (x_of (a), x_of (b)) - pad));
    int z0 = std::max (0, z (std::min (z_of (a), z_of (b)) - pad));
    int x1 = std::min (m_nx - 1, x (std::max (x_of (a), x_of (b)) + pad));
    int z1 = std::min (m_nz - 1, z (std::max (z_of (a), z_of (b)) + pad));
    for (int j = z0; j <= z1; ++j)
      for (int i = x0; i <= x1; ++i) {
        auto n = j * m_nx + i;
        if (m_steps[n].inside)
          apply (n, plan (m_steps[n].point));
      }
  }

  void Access::layout (const Survey& site, const Plan& design) {
    m_root = -1;
    m_steps.clear ();
    m_nx = m_nz = 0;
    if (site.parcel.empty ())
      return;
    auto [lo, hi] = site.parcel.bounds ();
    m_first = lo + plan_displacement (pitch / 2, pitch / 2);
    m_nx = cells_between (x_of (hi), x_of (lo), pitch) + 1;
    m_nz = cells_between (z_of (hi), z_of (lo), pitch) + 1;
    m_steps.resize (m_nx * m_nz);
    for (int z = 0; z < m_nz; ++z)
      for (int x = 0; x < m_nx; ++x) {
        const auto p = m_first + plan_displacement (x * pitch, z * pitch);
        if (site.parcel.contains (p) && site.ground.back ().sample (p))
          m_steps[z * m_nx + x] = { site.on_ground (p), true };
      }

    // Rasterise each obstacle only over its bounding box. The site also
    // contains thousands of trees and walls in the surrounding district.
    for (const auto& tree : site.trees) {
      auto at = plan (tree.foot);
      auto radius = tree.trunk_radius + clearance + .03f * m;
      visit (at, at, radius, [&] (int i, auto p) {
        if (length (p - at) < radius)
          m_steps[i].blocked = true;
      });
    }
    auto wall = [&] (Segment seg) {
      auto radius = clearance + .03f * m;
      visit (seg.a, seg.b, radius, [&] (int i, auto p) {
        if (seg.touches (p, radius))
          m_steps[i].blocked = true;
      });
    };
    for (auto seg : site.walls)
      wall (seg);
    for (const auto& object : site.fittings) {
      auto shape = object.footprint ();
      visit (
        object.axis.a, object.axis.b, object.depth / 2, [&] (int i, auto p) {
          if (shape.contains (p))
            m_steps[i].blocked = true;
        });
    }
    for (auto edge : site.parcel.boundary ())
      wall (edge);
    visit_obstacles (site, design, [&] (const Proposal& item) {
      const auto foot = item.footprint ().expanded (clearance);
      const auto centre = foot.frame.at;
      const auto radius = length (foot.corners ()[0] - centre);
      visit (centre, centre, radius, [&] (int i, auto p) {
        if (foot.contains (p))
          m_steps[i].blocked = true;
      });
    });

    // A gate, the pin and every tap all see the same clearances.
    // Mark unavailable destinations from the obstacles, including two
    // cells of padding around the plot for the longest moves.
    for (int z = -2; z < m_nz + 2; ++z)
      for (int x = -2; x < m_nx + 2; ++x) {
        if (x >= 0 && z >= 0 && x < m_nx && z < m_nz) {
          auto& step = m_steps[z * m_nx + x];
          if (step.inside && !step.blocked)
            continue;
          step.ways = 0;
        }
        for (unsigned k = 0; k < compass_steps.size (); ++k) {
          const auto [dx, dz] = compass_steps[k];
          const int u = x - dx, v = z - dz;
          if (u >= 0 && v >= 0 && u < m_nx && v < m_nz)
            m_steps[v * m_nx + u].ways &= ~(1u << k);
        }
      }
    for (auto& step : m_steps)
      step.ways = spatial::clear_steps (step.ways);
  }

  int Access::nearest (plan_position_t at,
                       meters_t radius,
                       const Proposal* item) const {
    int result = -1;
    meters_t best {};
    std::optional<spatial::Footprint> edge, footprint;
    if (item && !item->walkable ()) {
      footprint = item->footprint ();
      edge = footprint->expanded (.73f * m);
      at = edge->frame.at;
      radius = length (edge->corners ()[0] - at);
    }
    visit (at, at, radius, [&] (int i, auto p) {
      const auto& s = m_steps[i];
      if (s.blocked)
        return;
      auto cost = length (p - at);
      if (edge) {
        if (s.previous < 0 || !edge->contains (p) || footprint->contains (p))
          return;
        cost = s.distance;
      } else if (cost > radius)
        return;
      // Do not jump a wall to get a shorter route to an open point.
      if (result < 0 || cost < best) {
        result = i;
        best = cost;
      }
    });
    return result;
  }

  bool Access::measure (plan_position_t at) {
    const Origin start { at, std::nullopt };
    return measure_from ({ &start, 1 });
  }

  bool Access::measure_taps (const Survey& s, const game::Waterworks& w) {
    game::ActionList<Origin, game::Waterworks::max_taps> starts;
    for (unsigned tap = 0; tap < w.taps ().size (); ++tap)
      if (tap != w.service.sink)
        starts.push_back ({ Start { tap_station (tap) }.point (s, w),
                            tap,
                            plan (w.taps ()[tap].spout) });
    return measure_from (starts);
  }

  bool Access::measure_from (std::span<const Origin> starts) {
    for (auto& step : m_steps) {
      step.previous = -1;
      step.distance = {};
    }
    m_root = -1;
    m_taps.fill (-1);
    m_open.clear ();
    for (auto& origin : starts) {
      // Only seed a coupling from its working side. A distant snap can
      // put the source behind a thin wall or outside the gardener's reach.
      auto i = nearest (origin.at, (origin.tap ? .4f : 1.4f) * m, nullptr);
      if (i < 0)
        continue;
      auto& root = m_steps[i];
      auto run =
        origin.tap ? length (plan (root.point) - origin.spout) : meters_t {};
      if (root.previous >= 0 && root.distance <= run)
        continue;
      if (origin.tap) {
        for (auto& cell : m_taps)
          if (cell == i)
            cell = -1;
        m_taps[*origin.tap] = i;
      }
      if (m_root < 0)
        m_root = i;
      root.previous = i;
      root.distance = run;
      m_open.push ({ run, i });
    }
    if (m_root < 0)
      return false;
    std::array<int, compass_steps.size ()> delta {};
    for (unsigned k = 0; k < delta.size (); ++k)
      delta[k] = compass_steps[k][1] * m_nx + compass_steps[k][0];
    while (!m_open.empty ()) {
      const auto [cost, i] = m_open.pop ();
      const auto& here = m_steps[i];
      if (here.distance < cost)
        continue;
      for (auto ways = here.ways; ways; ways &= ways - 1) {
        const auto j = i + delta[std::countr_zero (ways)];
        auto& there = m_steps[j];
        if (there.previous >= 0 && there.distance <= cost)
          continue;
        const auto run = (there.point - here.point).magnitude ();
        const auto total = cost + run;
        if (there.previous >= 0 && total >= there.distance)
          continue;
        if (abs (y_of (there.point) - y_of (here.point)) > run * .65f)
          continue;
        there.distance = total;
        there.previous = i;
        m_open.push ({ total, j });
      }
    }
    return true;
  }

  std::optional<plan_position_t> Access::start () const {
    if (m_root < 0)
      return {};
    return plan (m_steps[m_root].point);
  }

  std::optional<Trip> Access::to (plan_position_t at,
                                  const Survey& s,
                                  const Plan& design,
                                  const Shade& world) const {
    if (auto i = design.find (at))
      return to (at, &design.items[*i]);
    if (auto bed = world.bed_at (at)) {
      auto measured = Proposal::measured (s, *bed);
      return to (at, &measured);
    }
    return to (at);
  }

  std::optional<meters_t> Access::distance (const Proposal& item) const {
    const auto i = nearest (item.at, .85f * m, &item);
    if (i < 0 || m_steps[i].previous < 0)
      return {};
    return m_steps[i].distance;
  }

  std::optional<Trip> Access::to (plan_position_t at,
                                  const Proposal* item) const {
    if (m_root < 0)
      return {};
    int end = nearest (at, .85f * m, item);
    if (end < 0 || m_steps[end].previous < 0)
      return {};
    Trip trip { .distance = m_steps[end].distance,
                .edge = item && !item->walkable () };
    auto last = 0;
    int i = end;
    while (m_steps[i].previous != i) {
      const auto& step = m_steps[i];
      auto prev = step.previous;
      if (i - prev != last)
        trip.line.push_back (plan (step.point));
      last = i - prev;
      auto rise = y_of (step.point) - y_of (m_steps[prev].point);
      if (rise > meters_t {})
        trip.climb += rise;
      i = prev;
    }
    for (unsigned tap = 0; tap < m_taps.size (); ++tap)
      if (m_taps[tap] == i)
        trip.tap = tap;
    trip.line.push_back (plan (m_steps[i].point));
    std::ranges::reverse (trip.line);
    return trip;
  }

  HoseStudy Access::beds (const Survey& s,
                          std::span<const Bed> existing,
                          const Plan& layout) const {
    HoseStudy result;
    auto add = [&] (const Proposal& item, position_t soil) {
      result.beds.push_back ({ soil, distance (item) });
    };
    for (auto& bed : existing)
      add (Proposal::measured (s, bed), bed.soil);
    for (auto& item : layout.items)
      if (item.kind == Kind::bed && !item.existing)
        add (item, s.on_ground (item.at, item.height));
    return result;
  }

  std::optional<meters_t> HoseStudy::fitting_length () const {
    using Service = game::WaterService;
    if (beds.empty () || blocked)
      return {};
    auto needed = std::ceil (meters_value (furthest + Service::allowance)) * m;
    auto length = std::max (Service::shortest, needed);
    return Service::valid_length (length) ? std::optional { length }
                                          : std::nullopt;
  }

  void HoseStudy::assess (game::WaterService service) {
    covered = blocked = 0;
    furthest = {};
    for (const auto& bed : beds)
      if (bed.route) {
        if (*bed.route <= service.reach ())
          ++covered;
        furthest = std::max (furthest, *bed.route);
      } else
        ++blocked;
  }
}
