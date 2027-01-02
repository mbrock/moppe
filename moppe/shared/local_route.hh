#ifndef MOPPE_GAME_LOCAL_ROUTE_HH
#define MOPPE_GAME_LOCAL_ROUTE_HH

#include <moppe/gfx/math.hh>
#include <moppe/spatial/search.hh>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace moppe::game {
  // A bounded local A* search. Only obstructed routes allocate a grid.
  // Never retain references to the living world between ticks. Use a
  // deterministic work limit rather than making replay depend on wall time.
  class LocalRoute {
  public:
    using Path = std::vector<position_t>;

    // Leave room for detours inside the 64 m grid and the rider's
    // nearby guardrails. Refresh both before following the next leg.
    static constexpr auto stride = .8f * u::m;
    static constexpr int range_steps = 70, leg_steps = 50;
    static constexpr auto local_range = range_steps * stride;

    // Try a few broad bends before the obstacle search. Rotate the fan
    // with the click so a gentle line needn't follow the A* grid axes.
    static Path terrain_line (position_t start,
                              position_t end,
                              auto&& sample,
                              const auto& roads,
                              auto&& clear,
                              const Path& previous,
                              bool direct_blocked = false) {
      constexpr auto minimum_run = 10.f * u::m;
      constexpr auto probe = 3.f * u::m;
      constexpr auto bend_cost = .45f * u::m;
      constexpr auto full_slant = .18f * grade[one];
      constexpr auto full_fold = .12f * grade[one];
      constexpr auto slant_cost = .58f * scale_factor[one];
      constexpr auto fold_saving = .18f * scale_factor[one];
      constexpr auto tread_cost = .74f * scale_factor[one];
      const auto delta = plan (end) - plan (start);
      const auto run = length (delta);
      if (run < minimum_run)
        return {};
      const auto normal = [] (plan_displacement_t d) {
        return direction_of (plan_displacement (-z_of (d), x_of (d)));
      };
      const auto cost = [&] (position_t a, position_t b) {
        const auto d = plan (b) - plan (a);
        const auto side = along (normal (d), probe);
        const auto step = length (d) / 4;
        meters_t sum {};
        auto last = a;
        for (int i = 0; i < 4; ++i) {
          const auto p = plan (a) + d * ((i + .5f) / 4);
          const auto next =
            i == 3 ? b : sample (plan (a) + d * ((i + 1) / 4.f));
          const auto rise = y_of (next) - y_of (last);
          last = next;
          const auto road = roads.nearest (p);
          if (road.found && abs (road.across) <= road.half_width) {
            sum += step * tread_cost.numerical_value_in (one);
            continue;
          }
          const auto h = y_of (sample (p));
          const auto left = y_of (sample (p - side)) - h;
          const auto right = y_of (sample (p + side)) - h;
          // Either component vanishes on a contour or the fall line.
          // Both shoulders above or both below mark a hollow or crest.
          const auto slant = quantity_cast<grade> (
            std::min (abs (rise) / step, abs (left - right) / (2 * probe)));
          const auto fold = quantity_cast<grade> (
            (abs (left + right) - abs (left - right)) / (2 * probe));
          const auto penalty =
            slant_cost * std::min (1.f, scalar_value (slant / full_slant));
          const auto relief =
            fold_saving *
            std::clamp (scalar_value (fold / full_fold), 0.f, 1.f);
          sum += step * (1.f + (penalty - relief).numerical_value_in (one));
        }
        return sum;
      };
      // A moving pin can tip a near tie back and forth. Charge for a
      // change of departure, never for moving the destination itself.
      const auto departure = [&] (position_t first) {
        constexpr auto continuity = 2.5f * u::m;
        if (previous.empty ())
          return meters_t {};
        const auto old = plan (previous.back ()) - plan (start);
        if (length (old) < 1.f * u::m)
          return meters_t {};
        const auto way = direction_of (plan (first) - plan (start));
        return length (along (way, continuity) -
                       along (direction_of (old), continuity));
      };
      // An impassable shortcut cannot win on price. Give the first
      // clear bend a chance even on perfectly level ground.
      auto best =
        direct_blocked ? meters_t::max () : cost (start, end) + departure (end);
      Path path;
      for (int lane : { -1, 1, -2, 2, -3, 3, -4, 4 }) {
        const auto offset = along (normal (delta), run * (lane / 8.f));
        const auto mid = sample (plan (start) + delta * .5f + offset);
        const auto score =
          cost (start, mid) + cost (mid, end) + bend_cost + departure (mid);
        if (score < best && clear (start, mid) && clear (mid, end)) {
          best = score;
          path = { end, mid };
        }
      }
      // A narrow trail can sit entirely between two spokes. Try joining
      // its centre and leaving it again, without acquiring road cruise.
      const auto join = [&] (plan_position_t p) -> std::optional<position_t> {
        const auto road = roads.nearest (p);
        if (!road.found || abs (road.across) > .2f * run)
          return {};
        const auto side = normal (along (road.direction, 1.f * u::m));
        return sample (p - along (side, road.across));
      };
      const auto a = join (plan (start) + delta * .25f);
      const auto b = join (plan (start) + delta * .75f);
      if (a && b &&
          cost (start, *a) + cost (*a, *b) + cost (*b, end) + 2 * bend_cost +
              departure (*a) <
            best &&
          clear (start, *a) && clear (*a, *b) && clear (*b, end))
        return { end, *b, *a };
      return path;
    }

    bool pending () const {
      return !m_open.empty () || !m_chain.empty ();
    }

    void cancel () {
      m_open.clear ();
      m_chain.clear ();
      m_path.clear ();
    }

    // Start after the direct sweep has failed. Keep the same grid storage
    // through subsequent drags, sampling only cells this search visits.
    void begin (position_t start,
                position_t end,
                meters_t radius,
                meters_t reach,
                meters_t spacing = stride) {
      cancel ();
      m_origin = start;
      m_end = end;
      const auto distance = length (plan (end) - plan (start));
      // The planner can walk a coarser grid before trees and rocks exist.
      // Keep the same space for detours and the same bounded work.
      m_spacing = spacing;
      m_remaining = distance > range_steps * spacing
                      ? distance - leg_steps * spacing
                      : meters_t {};
      m_radius = radius;
      m_reach = reach;
      m_steps = 0;
      if (++m_epoch == 0) {
        m_nodes.clear ();
        ++m_epoch;
      }
      m_nodes.resize (width * width);
      constexpr int root = half * width + half;
      m_nodes[root] = { .at = start, .cost = meters_t {}, .epoch = m_epoch };
      m_open.push ({ meters_t {}, root });
    }

    // nullopt while work remains. Empty on failure. As in play, the next
    // waypoint is last so the follower can pop it without moving the path.
    std::optional<Path> advance (auto&& sample, auto&& clear) {
      if (!m_chain.empty ())
        return straighten (clear);
      for (int i = 0; i < 16 && !m_open.empty ();) {
        const auto id = m_open.pop ().second;
        auto& current = m_nodes[id];
        if (current.closed)
          continue;
        current.closed = true;
        ++i;
        const auto here = current.at;
        const auto remaining = length (plan (here) - plan (m_end));
        // Aim at the real destination, not a fixed intermediate point
        // that might lie inside a rock or in the middle of a river.
        const bool onward = remaining <= m_remaining;
        if (onward || remaining <= m_reach ||
            (remaining <= m_spacing && clear (here, m_end, m_radius))) {
          if (!onward && remaining > m_reach)
            m_chain.push_back (m_end);
          for (int j = id; j >= 0; j = m_nodes[j].parent)
            m_chain.push_back (m_nodes[j].at);
          m_open.clear ();
          m_path.push_back (m_chain.front ());
          m_from = 0;
          m_far = m_chain.size () - 1;
          m_safe = 1;
          return {};
        }
        if (++m_steps == 1800) {
          cancel ();
          return Path {};
        }
        if (id % width == 0 || id % width == width - 1 || id < width ||
            id >= width * (width - 1))
          continue;
        for (int dz = -1; dz <= 1; ++dz)
          for (int dx = -1; dx <= 1; ++dx) {
            const int j = id + dx + dz * width;
            auto& next = m_nodes[j];
            if (next.epoch != m_epoch) {
              const auto p = plan (m_origin) +
                             plan_displacement ((j % width - half) * m_spacing,
                                                (j / width - half) * m_spacing);
              next = { .at = sample (p), .epoch = m_epoch };
            }
            if (next.closed)
              continue;
            const auto cost =
              current.cost + length (plan (next.at) - plan (here));
            if (cost >= next.cost || !clear (here, next.at, m_radius))
              continue;
            next.cost = cost;
            next.parent = id;
            // A slight bias toward the goal avoids exploring a large fan
            // of equally plausible cells for a single trunk in a clearing.
            m_open.push (
              { cost + 1.12f * length (plan (next.at) - plan (m_end)), j });
          }
      }
      if (m_open.empty ())
        return Path {};
      return {};
    }

  private:
    // The accepted grid edges are safe by construction. Try increasingly
    // long shortcuts by bisection. Every shortcut must pass the same
    // terrain and capsule sweep as an individual edge.
    std::optional<Path> straighten (auto&& clear) {
      const auto root = m_chain.size () - 1;
      for (int probes = 0; m_from < root;) {
        if (m_safe < m_far) {
          const auto j = (m_far + m_safe + 1) / 2;
          if (clear (m_chain[j], m_chain[m_from], m_radius))
            m_safe = j;
          else
            m_far = j - 1;
          if (++probes >= 6)
            return {};
        } else {
          m_from = m_safe;
          if (m_from != root)
            m_path.push_back (m_chain[m_from]);
          m_safe = m_from + 1;
          m_far = root;
        }
      }
      m_chain.clear ();
      return std::move (m_path);
    }

    static constexpr int half = 80, width = 2 * half + 1;
    struct Node {
      position_t at {};
      meters_t cost = 1000.f * u::m;
      int parent = -1;
      unsigned epoch = 0;
      bool closed = false;
    };
    using Entry = std::pair<meters_t, int>;
    spatial::MinHeap<Entry> m_open;
    std::vector<Node> m_nodes;
    unsigned m_epoch = 0;
    int m_steps = 0;
    position_t m_origin {}, m_end {};
    meters_t m_radius {}, m_reach {}, m_remaining {}, m_spacing {};
    Path m_chain, m_path;
    std::size_t m_from = 0, m_safe = 0, m_far = 0;
  };
}

#endif
