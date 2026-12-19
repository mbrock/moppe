#include "levels.hh"

#include <moppe/file_output.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    // Only the last triangle at the boundary needs trimming. Keep the end
    // of the line on the measured property, including at a diagonal fence.
    plan_position_t
    trim (const Survey& s, plan_position_t a, plan_position_t b) {
      for (int i = 0; i < 12; ++i) {
        const auto mid = a + (b - a) * .5f;
        (s.parcel.contains (mid) ? a : b) = mid;
      }
      return a;
    }

    void intersect (std::vector<Contour>& lines,
                    const Survey& s,
                    std::array<position_t, 3> triangle) {
      const auto [low, high] = std::minmax_element (
        triangle.begin (), triangle.end (), [] (auto a, auto b) {
          return y_of (a) < y_of (b);
        });
      const int first = int (std::floor (scalar_value ((y_of (*low) + s.datum) /
                                                       contour_step))) +
                        1;
      const int last = int (
        std::floor (scalar_value ((y_of (*high) + s.datum) / contour_step)));
      for (int i = first; i <= last; ++i) {
        const auto height = i * contour_step;
        // A vertex belongs to the high side. This avoids triple crossings
        // and never divides by the height of a horizontal edge.
        std::array<plan_position_t, 2> hits;
        int n = 0;
        auto a = triangle.back ();
        for (auto b : triangle) {
          const auto ha = y_of (a) + s.datum, hb = y_of (b) + s.datum;
          if ((ha < height) != (hb < height)) {
            const auto t = scalar_value ((height - ha) / (hb - ha));
            hits[n++] = plan (a) + (plan (b) - plan (a)) * t;
          }
          a = b;
        }
        if (n != 2)
          continue;
        auto [p, q] = hits;
        const bool pin = s.parcel.contains (p), qin = s.parcel.contains (q);
        if (!pin && !qin)
          continue;
        if (!pin)
          p = trim (s, q, p);
        if (!qin)
          q = trim (s, p, q);
        if (length (q - p) > .0002f * u::m)
          lines.push_back ({ p, q, height, i % 2 == 0 });
      }
    }
  }

  Section section (const Survey& s, plan_position_t a, plan_position_t b) {
    Section result;
    result.run = length (b - a);
    result.low = result.high = s.elevation (a);
    result.points.push_back ({ a, {}, result.low });
    if (result.run < .0001f * u::m)
      return result;
    const auto stops = s.crossings (a, b);
    auto sample = [&] (plan_position_t at, meters_t d) {
      const auto h = s.elevation (at);
      const auto& prev = result.points.back ();
      result.surface += std::hypot (meters_value (d - prev.offset),
                                    meters_value (h - prev.elevation)) *
                        u::m;
      result.low = std::min (result.low, h);
      result.high = std::max (result.high, h);
      result.points.push_back ({ at, d, h });
    };
    const auto epsilon = .00001f * u::m;
    for (auto stop : stops) {
      auto t = stop.numerical_value_in (one);
      auto d = result.run * t;
      if (d > result.points.back ().offset + epsilon &&
          d < result.run - epsilon)
        sample (a + (b - a) * t, d);
    }
    sample (b, result.run);
    result.rise =
      result.points.back ().elevation - result.points.front ().elevation;
    result.slope = scalar_value (result.rise / result.run) * grade[one];
    return result;
  }

  fs::path Section::save (const Survey& s, const fs::path& directory) const {
    auto name = directory / "section.csv";
    for (int i = 2; fs::exists (name); ++i)
      name = directory / ("section-" + std::to_string (i) + ".csv");
    files::AtomicOutput output (name);
    auto& out = output.stream ();
    out.imbue (std::locale::classic ());
    out << "distance_m," << s.source.level_column ("elevation") << ','
        << s.source.grid_columns () << '\n'
        << std::fixed << std::setprecision (5);
    for (const auto& [p, d, h] : points) {
      auto [east, north] = s.coordinates (p);
      out << meters_value (d) << ',' << meters_value (h) << ','
          << east.numerical_value_in (u::m) << ','
          << north.numerical_value_in (u::m) << '\n';
    }
    output.publish ();
    return name;
  }

  std::vector<Contour> contours (const Survey& s) {
    std::vector<Contour> lines;
    const auto& g = s.ground.front ();
    const auto [l, t, r, btm] = g.cells (s.parcel.bounds ());
    for (int z = t; z < btm; ++z) {
      auto a = g.vertex (l, z), c = g.vertex (l, z + 1);
      for (int x = l + 1; x <= r; ++x) {
        auto b = g.vertex (x, z), d = g.vertex (x, z + 1);
        intersect (lines, s, { a, b, c });
        intersect (lines, s, { b, d, c });
        a = b;
        c = d;
      }
    }
    return lines;
  }
}
