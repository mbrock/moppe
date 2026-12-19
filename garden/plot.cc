#include "plot.hh"
#include "calendar.hh"
#include "structures.hh"
#include "survey_source.hh"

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
    std::getline (file, line);
    if (line.ends_with ('\r'))
      line.pop_back ();
    const bool surveyed = line == "MOPPE_PLOT 2";
    if (!surveyed && line != "MOPPE_PLOT 1")
      throw std::runtime_error ("Expected MOPPE_PLOT 1 or 2 in plot.txt");
    std::vector<plan_position_t> corners;
    std::vector<Building> houses;
    plan_position_t gate {};
    Perimeter fence { .height = {} };
    grade_t east {}, south {};
    std::set<std::string> seen;
    int index = 1;
    while (std::getline (file, line)) {
      Row row { ++index, std::istringstream (line) };
      std::string key;
      if (!(row.input >> key) || key.starts_with ('#'))
        continue;
      if (key != "corner" && key != "tree" && key != "mark" &&
          key != "landmark" && key != "building" && !seen.insert (key).second)
        row.fail ("duplicate " + key);
      if (key == "id") {
        s.plot_id = row.text ();
        if (!survey_key (s.plot_id))
          row.fail ("use letters, digits, - or _ in the property id");
      } else if (surveyed && key == "survey") {
        s.source.revision = row.text ();
        if (!survey_key (s.source.revision))
          row.fail ("use letters, digits, - or _ in the survey revision");
      } else if (key == "name")
        s.name = row.text ();
      else if (key == "location") {
        s.latitude = row.number (-90, 90) * u::deg;
        s.longitude = row.number (-180, 180) * u::deg;
        try {
          s.clock = civil_clock (row.text ());
        } catch (const std::invalid_argument& e) {
          row.fail (e.what ());
        }
      } else if (key == "north")
        s.convergence = row.number (-180, 180) * u::deg;
      else if (key == "slope") {
        east = row.number (-25, 25) * .01f * grade[one];
        south = row.number (-25, 25) * .01f * grade[one];
      } else if (key == "corner")
        corners.push_back (row.point ());
      else if (key == "gate")
        gate = row.point ();
      else if (key == "opening")
        fence.opening = row.number (.9f, 10.f) * m;
      else if (key == "fence")
        fence.height = row.number (.3f, 2.5f) * m;
      else if (key == "start")
        s.start = row.point ();
      else if (key == "arrival")
        s.arrival = Survey::Arrival { row.number (-360, 360) * u::deg,
                                      row.number (-89.5f, -4) * u::deg,
                                      row.number (2.5f, 34) * m };
      else if (key == "mark")
        s.marks.push_back ({ row.point (), row.text () });
      else if (key == "landmark")
        s.landmarks.push_back ({ row.point (), row.text () });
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
        const auto direction = row.number (-360, 360) * u::deg;
        b.frame = game::SiteFrame::at_height (
          spatial::PlanFrame::rotated (plan (b.frame.at), direction), {});
        b.name = row.text ();
        houses.push_back (std::move (b));
      } else
        row.fail ("unknown property field " + key);
      std::string extra;
      if (row.input >> extra)
        row.fail ("unexpected value " + extra);
      if (corners.size () > 256 || s.trees.size () > 256 ||
          houses.size () > 128 || s.marks.size () + s.landmarks.size () > 256)
        row.fail ("too many plot features");
    }
    if (file.bad ())
      throw std::runtime_error ("Cannot read plot.txt");
    for (auto key : { "id", "name", "location", "gate", "start" })
      if (!seen.contains (key))
        throw std::runtime_error (std::string ("Missing plot field ") + key);
    if (surveyed && (s.source.revision.empty () || seen.contains ("slope")))
      throw std::runtime_error ("Choose a survey revision instead of a slope");
    s.parcel = Parcel (std::move (corners), gate, fence);
    s.parcel.validate (surveyed ? 1.65f * m : .5f * m);
    if (!s.parcel.contains (s.start))
      throw std::runtime_error ("Put the starting point inside the plot");
    const auto planted = s.trees.size ();
    if (surveyed)
      read_survey (s);
    else
      s.ground.push_back (slope (s.parcel.bounds (), east, south));
    auto ground = [&] (plan_position_t p) {
      if (!s.ground.back ().sample (p))
        throw std::runtime_error ("Feature too far from the plot");
      return s.on_ground (p);
    };
    for (const auto& mark : s.marks)
      ground (mark.at);
    for (const auto& mark : s.landmarks)
      ground (mark.at);
    for (size_t i = 0; i < planted; ++i)
      s.trees[i].foot = ground (plan (s.trees[i].foot));
    for (auto& b : houses)
      s.add_building (seat_building (s, std::move (b)));
    if (!s.clear (s.start, .4f * m))
      throw std::runtime_error ("Choose a clear starting point");
    return s;
  }
}
