#ifndef MOPPE_GAME_LOCAL_ROUTE_HH
#define MOPPE_GAME_LOCAL_ROUTE_HH

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <functional>
#include <optional>
#include <queue>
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
    static constexpr auto local_range = 70 * stride;
    static constexpr auto leg = 50 * stride;

    bool pending () const {
      return !m_open.empty () || !m_chain.empty ();
    }

    void cancel () {
      m_open = {};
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
      m_remaining =
        distance > 70 * spacing ? distance - 50 * spacing : meters_t {};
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
      m_open.emplace (meters_t {}, root);
    }

    // nullopt while work remains. Empty on failure. As in play, the next
    // waypoint is last so the follower can pop it without moving the path.
    std::optional<Path> advance (auto&& sample, auto&& clear) {
      if (!m_chain.empty ())
        return straighten (clear);
      for (int i = 0; i < 16 && !m_open.empty ();) {
        const auto id = m_open.top ().second;
        m_open.pop ();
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
          m_open = {};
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
            m_open.emplace (
              cost + 1.12f * length (plan (next.at) - plan (m_end)), j);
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
    std::priority_queue<Entry, std::vector<Entry>, std::greater<>> m_open;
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
