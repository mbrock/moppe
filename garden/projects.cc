#include "projects.hh"
#include "names.hh"
#include "plot.hh"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <random>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    std::string new_id () {
      std::ostringstream value;
      value << "plot-" << std::hex
            << std::chrono::system_clock::now ().time_since_epoch ().count ()
            << '-' << std::random_device {}();
      return value.str ();
    }

    // Accept a decimal comma on keyboards where it is the default.
    float field (std::string text, std::string name, float lo, float hi) {
      std::ranges::replace (text, ',', '.');
      std::istringstream input (text);
      float value;
      std::string extra;
      if (!(input >> value) || input >> extra || !std::isfinite (value) ||
          value < lo || value > hi) {
        std::ostringstream message;
        message << name << " must be between " << lo << " and " << hi << '.';
        throw std::invalid_argument (message.str ());
      }
      return value;
    }
  }

  std::vector<Project> projects (const fs::path& root) {
    std::vector<Project> result;
    if (!fs::exists (root))
      return result;
    for (const auto& entry : fs::directory_iterator (root)) {
      if (entry.path ().filename ().string ().starts_with ('.'))
        continue;
      auto site = entry.path () / "site";
      std::error_code ec;
      const bool measured = fs::is_regular_file (site / "survey.txt", ec);
      if (measured || fs::is_regular_file (site / "plot.txt", ec))
        result.push_back ({ site, measured });
    }
    std::ranges::sort (result, {}, &Project::site);
    return result;
  }

  std::string NewPlot::describe (std::string_view id) const {
    if (!valid_title (name))
      throw std::invalid_argument (
        "Choose a short name without paths or dots at the ends.");
    using u::m;
    const auto w = field (width, "Width in metres", 4, 200) * m;
    const auto d = field (depth, "Depth in metres", 4, 200) * m;
    auto x = w / 2, z = d / 2;
    switch (gate) {
    case Side::south:
      z = d;
      break;
    case Side::north:
      z = {};
      break;
    case Side::east:
      x = w;
      break;
    case Side::west:
      x = {};
      break;
    }
    auto inside = [] (meters_t at, meters_t span) {
      auto step = std::min (3.f * m, span * .25f);
      return std::clamp (at, step, span - step);
    };
    std::ostringstream out;
    out << std::setprecision (std::numeric_limits<float>::max_digits10)
        << "MOPPE_PLOT 1\nid " << id << "\nname " << name << "\nlocation "
        << field (latitude, "Latitude", -90, 90) << ' '
        << field (longitude, "Longitude", -180, 180) << ' ';
    if (clock == "riga" || clock == "Riga")
      out << "riga";
    else
      out << field (clock, "UTC offset", -12, 14);
    out << "\nnorth " << field (north, "North angle", -180, 180) << "\nslope "
        << field (slope_x, "East grade", -25, 25) << ' '
        << field (slope_z, "South grade", -25, 25) << "\ncorner 0 0\ncorner "
        << meters_value (w) << " 0\ncorner " << meters_value (w) << ' '
        << meters_value (d) << "\ncorner 0 " << meters_value (d) << "\ngate "
        << meters_value (x) << ' ' << meters_value (z) << "\nstart "
        << meters_value (inside (x, w)) << ' ' << meters_value (inside (z, d))
        << '\n';
    return out.str ();
  }

  Survey NewPlot::preview () const {
    std::istringstream description (describe ("preview"));
    return read_plot (description, {});
  }

  Survey NewPlot::create (const fs::path& root) const {
    const auto data = describe (new_id ());
    const auto folder = root / name;
    const auto site = folder / "site";
    std::istringstream description (data);
    auto survey = read_plot (description, site);

    // Claim a fresh folder before writing anything. This also handles a
    // case-insensitive filesystem and two windows racing for the same name.
    fs::create_directories (root);
    if (!fs::create_directory (folder))
      throw std::runtime_error (
        "This folder already exists. Try another name.");
    const auto temporary = site / "plot.tmp";
    bool created = false;
    try {
      created = fs::create_directory (site);
      if (!created)
        throw std::runtime_error ("The site folder is already in use.");
      std::ofstream out (temporary);
      out << data;
      out.close ();
      if (!out)
        throw std::runtime_error ("Could not write plot.txt.");
      fs::rename (temporary, site / "plot.txt");
    } catch (...) {
      std::error_code ec;
      if (created) {
        fs::remove (temporary, ec);
        fs::remove (site, ec);
      }
      fs::remove (folder, ec);
      throw;
    }
    return survey;
  }
}
