#include <moppe/game/trail_bridges.hh>

#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  std::optional<meters_t> TrailBridge::support (plan_position_t p) const {
    // At a bend use the nearest stringer. Extending an uphill bay
    // backwards by the width of the deck would give every joint a lip.
    std::optional<meters_t> result;
    auto nearest = half_width * half_width;
    for (const auto& b : bays) {
      const auto axis = b.to - b.from;
      const auto offset = p - b.from;
      const auto t = std::clamp (
        scalar_value (dot (offset, axis) / dot (axis, axis)), 0.f, 1.f);
      const auto d = offset - axis * t;
      const auto gap = dot (d, d);
      if (gap > nearest)
        continue;
      nearest = gap;
      result = b.first + (b.last - b.first) * t + half_thickness;
    }
    return result;
  }

  TrailBridges::TrailBridges (plan_extent_t period) : m_period (period) {
    m_rows.resize (std::max (1, int (meters_value (z_of (period)) / 64.f)));
  }

  std::size_t TrailBridges::row (meters_t z) const {
    const auto period = z_of (m_period);
    if (period <= meters_t {})
      return 0;
    const auto x = scalar_value (z / period);
    return std::min (std::size_t ((x - std::floor (x)) * m_rows.size ()),
                     m_rows.size () - 1);
  }

  std::optional<terrain::SurfaceElevation>
  TrailBridges::floor (plan_position_t p) const {
    std::optional<meters_t> best;
    for (const auto k : m_rows[row (z_of (p))]) {
      const auto& span = m_spans[k];
      const auto start = span.bays.front ().from;
      const auto q = terrain::nearest_image (p, start, m_period);
      if (abs (x_of (q) - x_of (start)) > span.length + TrailBridge::half_width)
        continue;
      if (const auto h = span.support (q))
        if (!best || *h > *best)
          best = h;
    }
    if (!best)
      return std::nullopt;
    return terrain::surface_elevation_point (*best);
  }

  std::span<const TrailBridge> TrailBridges::lay (const terrain::Road& road,
                                                  const Ground& bank,
                                                  const Water& stream) {
    constexpr auto m = u::m;
    const auto begin = m_spans.size ();
    const auto& path = road.points;
    const auto known = [&] (std::size_t i) {
      return std::ranges::any_of (road.bridges, [=] (const auto& b) {
        return b.first <= i && i <= b.last;
      });
    };
    if (!stream || !bank)
      return {};
    std::size_t i = 0;
    while (i + 1 < path.size ()) {
      const auto first = i;
      meters_t peak = -1.e9f * m;
      while (i + 1 < path.size () && !known (i)) {
        const auto water = stream (terrain::wrap (path[i], m_period));
        if (!water)
          break;
        peak = std::max (peak, *water);
        ++i;
      }
      if (first == i) {
        ++i;
        continue;
      }

      // Meet both banks rather than ending the level span a full
      // step above the lower one. An ordinary timber footbridge can
      // slope on the approaches and retain an arch across the stream.
      const auto a = first > 0 ? first - 1 : first;
      const auto b = i;
      TrailBridge span;
      for (auto k = a; k < b; ++k)
        span.length += length (path[k + 1] - path[k]);
      if (span.length < 3.f * m || span.length > 95.f * m)
        continue;
      const auto left = bank (terrain::wrap (path[a], m_period)) + .074f * m;
      const auto right = bank (terrain::wrap (path[b], m_period)) + .074f * m;
      span.crest = std::max ({ peak + .68f * m, left, right });
      const auto deck = [&] (meters_t walked) {
        const auto f =
          std::clamp (scalar_value (walked / span.length), 0.f, 1.f);
        const auto chord = left + (right - left) * f;
        const auto arch = span.crest + 4.f * f * (1.f - f) * .28f * m;
        return std::max (chord,
                         std::min ({ arch,
                                     left + .19f * walked,
                                     right + .19f * (span.length - walked) }));
      };

      meters_t walked {};
      for (auto k = a; k < b; ++k) {
        const auto d = path[k + 1] - path[k];
        const auto len = length (d);
        if (len < .02f * m)
          continue;
        const int cuts =
          std::max (1, int (std::ceil (meters_value (len) / 1.5f)));
        for (int j = 0; j < cuts; ++j) {
          const auto from = path[k] + d * j / cuts;
          const auto to = path[k] + d * (j + 1) / cuts;
          if (from != to)
            span.bays.push_back ({ from,
                                   to,
                                   len / cuts,
                                   deck (walked),
                                   deck (walked + len / cuts) });
          walked += len / cuts;
        }
      }
      if (span.bays.empty ())
        continue;
      const auto k = m_spans.size ();
      for (const auto& bay : span.bays) {
        for (auto dz : { -TrailBridge::half_width, TrailBridge::half_width }) {
          for (auto q : { bay.from, bay.to }) {
            auto& bin = m_rows[row (z_of (q) + dz)];
            if (bin.empty () || bin.back () != k)
              bin.push_back (k);
          }
        }
      }
      m_spans.push_back (std::move (span));
    }
    return std::span<const TrailBridge> (m_spans).subspan (begin);
  }
}
