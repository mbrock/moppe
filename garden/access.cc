#include "access.hh"

#include <moppe/game/irrigation.hh>
#include <moppe/game/yard.hh>
#include <moppe/mov/character.hh>

#include <algorithm>
#include <cmath>
#include <queue>

namespace moppe::garden {
  namespace {
    using u::m;
    // Allow room for the shoulders and for points between grid centres.
    constexpr auto clearance = mov::Character::radius + .074f * m;
    int cells_between (meters_t a, meters_t b, meters_t spacing) {
      return int (std::floor (scalar_value ((a - b) / spacing)));
    }
  }

  std::string_view name (From from) {
    switch (from) {
    case From::gate:
      return "Gate";
    case From::kitchen:
      return "Kitchen";
    case From::container:
      return "Container";
    case From::beds:
      return "Bed tap";
    case From::bench:
      return "Rear tap";
    case From::pin:
      return "Pin";
    }
    return {};
  }

  plan_position_t Start::point (const Survey& s) const {
    namespace hose = game::irrigation;
    if (from == From::gate)
      return s.gate;
    if (from == From::pin)
      return pin;
    if (from == From::container) {
      auto frame = game::yard::threshold (s.yard, game::yard::store);
      return plan (frame.world (displacement ({}, {}, 1.58f * m)));
    }
    // Use the same footing as the Gardener when opening each tap.
    unsigned tap = from == From::beds ? 0 : from == From::bench ? 1 : 2;
    for (const auto& t : hose::targets ({}, s.yard.water))
      if (t.control == hose::Control { hose::Action::tap_on, tap })
        return plan (t.stand);
    return plan (s.yard.water.taps[tap].base.at);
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
    auto lo = site.parcel.front (), hi = lo;
    for (auto v : site.parcel) {
      lo = plan_position (std::min (x_of (lo), x_of (v)),
                          std::min (z_of (lo), z_of (v)));
      hi = plan_position (std::max (x_of (hi), x_of (v)),
                          std::max (z_of (hi), z_of (v)));
    }
    m_first = lo + plan_displacement (pitch / 2, pitch / 2);
    m_nx = cells_between (x_of (hi), x_of (lo), pitch) + 1;
    m_nz = cells_between (z_of (hi), z_of (lo), pitch) + 1;
    m_steps.resize (m_nx * m_nz);
    for (int z = 0; z < m_nz; ++z)
      for (int x = 0; x < m_nx; ++x) {
        const auto p = m_first + plan_displacement (x * pitch, z * pitch);
        if (site.contains (p) && site.ground.back ().sample (p))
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
    auto wall = [&] (Segment seg, bool fence) {
      auto radius = clearance + .03f * m;
      visit (seg.a, seg.b, radius, [&] (int i, auto p) {
        if ((!fence || length (p - site.gate) > 1.65f * m) &&
            seg.touches (p, radius))
          m_steps[i].blocked = true;
      });
    };
    for (auto seg : site.walls)
      wall (seg, false);
    for (const auto& object : site.fittings)
      visit (
        object.axis.a, object.axis.b, object.depth / 2, [&] (int i, auto p) {
          if (object.contains (p))
            m_steps[i].blocked = true;
        });
    auto prev = site.parcel.back ();
    for (auto p : site.parcel) {
      wall ({ prev, p }, true);
      prev = p;
    }
    for (const auto& item : design.items) {
      if (item.walkable () || item.existing)
        continue;
      auto foot = item.footprint ();
      foot.width += 2 * clearance;
      foot.depth += 2 * clearance;
      auto radius = length (foot.point (.5f, .5f) - foot.at);
      visit (foot.at, foot.at, radius, [&] (int i, auto p) {
        if (foot.contains (p))
          m_steps[i].blocked = true;
      });
    }
  }

  int Access::nearest (plan_position_t at,
                       meters_t radius,
                       const Plant* item) const {
    int result = -1;
    meters_t best {};
    std::optional<Plant> edge, footprint;
    if (item && !item->walkable ()) {
      edge = item->footprint ();
      footprint = edge;
      edge->width += 1.46f * m;
      edge->depth += 1.46f * m;
      at = edge->at;
      radius = length (edge->point (.5f, .5f) - at);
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
    for (auto& step : m_steps) {
      step.previous = -1;
      step.distance = {};
    }
    m_root = nearest (at, 1.4f * m, nullptr);
    if (m_root < 0)
      return false;
    m_steps[m_root].previous = m_root;
    using Entry = std::pair<meters_t, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> next;
    next.emplace (meters_t {}, m_root);
    auto open = [&] (int x, int z) {
      if (x < 0 || z < 0 || x >= m_nx || z >= m_nz)
        return false;
      const auto& cell = m_steps[z * m_nx + x];
      return cell.inside && !cell.blocked;
    };
    // Sixteen compass directions reduce the bias towards streets on the
    // grid axes. Every crossed cell must be free, including both sides
    // of an exact diagonal corner.
    while (!next.empty ()) {
      auto [cost, i] = next.top ();
      next.pop ();
      const auto& here = m_steps[i];
      if (here.distance < cost)
        continue;
      auto x = i % m_nx, z = i / m_nx;
      for (int dz = -2; dz <= 2; ++dz)
        for (int dx = -2; dx <= 2; ++dx) {
          if (!(dx % 2 || dz % 2) || !open (x + dx, z + dz))
            continue;
          if (dx && dz) {
            if (std::abs (dx) == 2) {
              if (!open (x + dx / 2, z) || !open (x + dx / 2, z + dz))
                continue;
            } else if (std::abs (dz) == 2) {
              if (!open (x, z + dz / 2) || !open (x + dx, z + dz / 2))
                continue;
            } else if (!open (x + dx, z) || !open (x, z + dz))
              continue;
          }
          auto j = i + dz * m_nx + dx;
          auto& there = m_steps[j];
          auto length = (there.point - here.point).magnitude ();
          if (abs (y_of (there.point) - y_of (here.point)) > length * .65f)
            continue;
          auto total = cost + length;
          if (there.previous >= 0 && total >= there.distance)
            continue;
          there.distance = total;
          there.previous = i;
          next.emplace (total, j);
        }
    }
    return true;
  }

  std::optional<plan_position_t> Access::start () const {
    if (m_root < 0)
      return {};
    return plan (m_steps[m_root].point);
  }

  std::optional<Trip> Access::to (plan_position_t at, const Plant* item) const {
    if (m_root < 0)
      return {};
    int end = nearest (at, .85f * m, item);
    if (end < 0 || m_steps[end].previous < 0)
      return {};
    Trip trip { .distance = m_steps[end].distance,
                .edge = item && !item->walkable () };
    auto last = 0;
    for (int i = end; i != m_root;) {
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
    trip.line.push_back (*start ());
    std::ranges::reverse (trip.line);
    return trip;
  }
}
