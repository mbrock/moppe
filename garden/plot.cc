#include "plot.hh"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    using u::m;

    // Keep diagnostics attached to the original row, including errors
    // detected after the property has been assembled.
    struct Row {
      int line;
      std::istringstream input;

      [[noreturn]] void fail (std::string reason) const {
        throw std::runtime_error ("plot.txt line " + std::to_string (line) +
                                  " — " + reason);
      }

      float number (float lo, float hi) {
        float v;
        if (!(input >> v) || !std::isfinite (v) || v < lo || v > hi)
          fail ("expected a number between " + std::to_string (lo) + " and " +
                std::to_string (hi));
        return v;
      }

      plan_position_t point () {
        const auto x = number (-1000, 1000);
        return plan_position (x, number (-1000, 1000));
      }

      std::string text () {
        std::string value;
        std::getline (input >> std::ws, value);
        auto end = value.find_last_not_of (" \t\r");
        if (end == std::string::npos || end >= 80)
          fail ("expected a short name");
        return value.substr (0, end + 1);
      }
    };

    // An outline must be simple. In particular a bow tie does not
    // describe a consistent inside for area, paths and placement.
    void validate (const Survey& s) {
      auto& p = s.parcel;
      auto n = p.size ();
      if (n < 3 || n > 256)
        throw std::runtime_error ("Use 3 to 256 corners in plot.txt");
      auto box = s.bounds ();
      if (box.width () > 200 * m || box.depth () > 200 * m)
        throw std::runtime_error ("Plot exceeds 200 m in width or depth");
      auto cross = [] (auto a, auto b) {
        return x_of (a) * z_of (b) - z_of (a) * x_of (b);
      };
      square_meters_t area {};
      for (size_t i = 0; i < n; ++i) {
        auto a = p[i], b = p[(i + 1) % n];
        if (length (b - a) < .05f * m)
          throw std::runtime_error ("Repeated or very close plot corners");
        area += cross (a - box.lo, b - box.lo);
        for (size_t j = 0; j < n; ++j) {
          auto c = p[j], d = p[(j + 1) % n];
          if (j != i && j != (i + 1) % n &&
              Segment { a, b }.touches (c, .001f * m))
            throw std::runtime_error ("Overlapping plot edges");
          if (j <= i + 1 || (j + 1) % n == i)
            continue;
          auto opposite = [&] (auto x, auto y, auto u, auto v) {
            auto f = cross (y - x, u - x), g = cross (y - x, v - x);
            return (f > square_meters_t {} && g < square_meters_t {}) ||
                   (f < square_meters_t {} && g > square_meters_t {});
          };
          if (opposite (a, b, c, d) && opposite (c, d, a, b))
            throw std::runtime_error ("Crossed plot edges");
        }
      }
      if (abs (area) < 8 * u::m2)
        throw std::runtime_error ("Plot must cover at least 4 square metres");
      if (!s.contains (s.rear))
        throw std::runtime_error ("Put the starting point inside the plot");
      auto prev = p.back ();
      for (auto v : p) {
        if (Segment { prev, v }.touches (s.gate, .5f * m))
          return;
        prev = v;
      }
      throw std::runtime_error ("Put the gate on the plot boundary");
    }

    Grid slope (ParcelBounds bounds, grade_t east, grade_t south) {
      // A regular grid preserves the same interpolation, contour and
      // picking paths as an imported survey. Extend it for the camera.
      Grid g;
      const auto pad = 80.f * m;
      g.first = bounds.lo - plan_displacement (pad, pad);
      g.spacing = 2.f * m;
      auto count = [&] (meters_t span) {
        return 1 +
               int (std::ceil (scalar_value ((span + 2 * pad) / g.spacing)));
      };
      g.width = count (bounds.width ());
      g.height = count (bounds.depth ());
      g.samples.reserve (g.width * g.height);
      for (int j = 0; j < g.height; ++j)
        for (int i = 0; i < g.width; ++i) {
          auto p = g.point (i, j);
          g.samples.push_back (
            meters_value (x_of (p) * east.numerical_value_in (one) +
                          z_of (p) * south.numerical_value_in (one)));
        }
      return g;
    }
  }

  Survey read_plot (const fs::path& directory) {
    std::ifstream file (directory / "plot.txt");
    return read_plot (file, directory);
  }

  Survey read_plot (std::istream& file, const fs::path& directory) {
    Survey s;
    s.directory = directory;
    std::string line;
    if (!std::getline (file, line) ||
        (line != "MOPPE_PLOT 1" && line != "MOPPE_PLOT 1\r"))
      throw std::runtime_error ("Expected MOPPE_PLOT 1 in plot.txt");
    grade_t east {}, south {};
    std::set<std::string> seen;
    int index = 1;
    while (std::getline (file, line)) {
      Row row { ++index, std::istringstream (line) };
      std::string key;
      if (!(row.input >> key) || key.starts_with ('#'))
        continue;
      if (key != "corner" && key != "tree" && key != "mark" &&
          key != "building" && !seen.insert (key).second)
        row.fail ("duplicate " + key);
      if (key == "id") {
        s.plot_id = row.text ();
        if (s.plot_id.find_first_not_of (
              "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
              "0123456789_-") != std::string::npos)
          row.fail ("use letters, digits, - or _ in the property id");
      } else if (key == "name")
        s.name = row.text ();
      else if (key == "location") {
        s.latitude = row.number (-90, 90) * u::deg;
        s.longitude = row.number (-180, 180) * u::deg;
        row.input >> std::ws;
        if (row.input.peek () == 'r') {
          if (row.text () != "riga")
            row.fail ("use riga or hours east of UTC");
        } else
          s.clock.fixed_offset = row.number (-12, 14) * si::hour;
      } else if (key == "north")
        s.convergence = row.number (-180, 180) * u::deg;
      else if (key == "slope") {
        east = row.number (-25, 25) * .01f * grade[one];
        south = row.number (-25, 25) * .01f * grade[one];
      } else if (key == "corner")
        s.parcel.push_back (row.point ());
      else if (key == "gate")
        s.gate = row.point ();
      else if (key == "start")
        s.rear = row.point ();
      else if (key == "mark")
        s.marks.push_back ({ row.point (), row.text () });
      else if (key == "tree") {
        Tree t;
        t.foot = at_height (row.point (), {});
        t.height = row.number (.5f, 60) * m;
        t.east_radius = row.number (.1f, 15) * m;
        t.north_radius = row.number (.1f, 15) * m;
        t.trunk_radius = row.number (.01f, 2) * m;
        t.kind = row.text ();
        t.local = true;
        s.trees.push_back (t);
      } else if (key == "building") {
        Building b;
        b.frame.at = at_height (row.point (), {});
        b.width = row.number (1, 80) * m;
        b.depth = row.number (1, 80) * m;
        b.eaves = row.number (1, 40) * m;
        b.rise = row.number (0, 12) * m;
        const auto a = radians_in (radians_t (row.number (-360, 360) * u::deg));
        b.frame.forward =
          unit_direction (Vec3 (-std::sin (a), 0, std::cos (a)));
        b.name = row.text ();
        s.buildings.push_back (b);
      } else
        row.fail ("unknown property field " + key);
      std::string extra;
      if (row.input >> extra)
        row.fail ("unexpected value " + extra);
      if (s.parcel.size () > 256 || s.trees.size () > 256 ||
          s.buildings.size () > 128 || s.marks.size () > 256)
        row.fail ("too many plot features");
    }
    if (file.bad ())
      throw std::runtime_error ("Cannot read plot.txt");
    for (auto key : { "id", "name", "location", "gate", "start" })
      if (!seen.contains (key))
        throw std::runtime_error (std::string ("Missing plot field ") + key);
    validate (s);
    s.ground.push_back (slope (s.bounds (), east, south));
    auto ground = [&] (plan_position_t p) {
      if (!s.ground.front ().sample (p))
        throw std::runtime_error ("Feature too far from the plot");
      return s.on_ground (p);
    };
    for (const auto& mark : s.marks)
      ground (mark.at);
    for (auto& t : s.trees) {
      t.foot = ground (plan (t.foot));
      for (int sign : { -1, 1 })
        ground (plan (t.foot) + plan_displacement (sign * 20.f * m, {}));
    }
    for (auto& b : s.buildings) {
      b.frame.at = ground (plan (b.frame.at));
      s.marks.push_back ({ plan (b.frame.at), b.name });
      auto base = y_of (b.frame.at);
      b.bottom = base;
      for (int i : { -1, 1 })
        for (int j : { -1, 1 }) {
          auto v =
            b.frame.world (displacement (i * b.width / 2, {}, j * b.depth / 2));
          b.bottom = std::min (b.bottom, y_of (ground (plan (v))));
        }
      b.bottom -= .1f * m;
      auto end = [&] (int sign) {
        return plan (b.frame.world (displacement (sign * b.width / 2, {}, {})));
      };
      s.add_solid (
        { { end (-1), end (1) }, b.depth, b.bottom, base + b.eaves });
    }
    if (!s.clear (s.rear, .4f * m))
      throw std::runtime_error ("Choose a clear starting point");
    return s;
  }
}
