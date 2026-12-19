#include "levels.hh"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    // All three families of edges in Grid::sample: x, z, and the SW to NE
    // diagonal, x + z. A linear section changes grade only on those edges.
    void crossings (std::vector<proportion_t>& stops, float a, float b) {
      auto [lo, hi] = std::minmax (a, b);
      for (int i = int (std::floor (lo)) + 1; i < hi; ++i)
        stops.push_back (((i - a) / (b - a)) * proportion[one]);
    }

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
    result.low = result.high = s.level (a) + s.datum;
    result.points.push_back ({ a, {}, result.low });
    if (result.run < .0001f * u::m)
      return result;
    std::vector<proportion_t> stops;
    for (const auto& g : s.ground) {
      const auto p = plan_value (a - g.first) / meters_value (g.spacing);
      const auto q = plan_value (b - g.first) / meters_value (g.spacing);
      crossings (stops, p.x (), q.x ());
      crossings (stops, p.z (), q.z ());
      crossings (stops, p.x () + p.z (), q.x () + q.z ());
      if (g.sample (a) && g.sample (b))
        break;
    }
    std::ranges::sort (stops);
    auto sample = [&] (plan_position_t at, meters_t d) {
      const auto h = s.level (at) + s.datum;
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
    fs::create_directories (directory);
    auto name = directory / "section.csv";
    for (int i = 2; fs::exists (name); ++i)
      name = directory / ("section-" + std::to_string (i) + ".csv");
    std::ofstream out (name);
    out.imbue (std::locale::classic ());
    out
      << (s.local_plot ()
            ? "distance_m,elevation_m,east_m,north_m\n"
            : "distance_m,elevation_m_LAS_2000_5,easting_3059,northing_3059\n")
      << std::fixed << std::setprecision (5);
    for (const auto& [p, d, h] : points)
      out << meters_value (d) << ',' << meters_value (h) << ','
          << (s.east + x_of (p)).numerical_value_in (si::metre) << ','
          << (s.north - z_of (p)).numerical_value_in (si::metre) << '\n';
    out.close ();
    if (!out)
      throw std::runtime_error ("Could not write ground section");
    return name;
  }

  std::vector<Contour> contours (const Survey& s) {
    std::vector<Contour> lines;
    const auto& g = s.ground.front ();
    auto vertex = [&] (int x, int z) {
      return at_height (g.point (x, z), g.samples[z * g.width + x] * u::m);
    };
    for (int z = 0; z + 1 < g.height; ++z) {
      auto a = vertex (0, z), c = vertex (0, z + 1);
      for (int x = 1; x < g.width; ++x) {
        auto b = vertex (x, z), d = vertex (x, z + 1);
        intersect (lines, s, { a, b, c });
        intersect (lines, s, { b, d, c });
        a = b;
        c = d;
      }
    }
    return lines;
  }
}
