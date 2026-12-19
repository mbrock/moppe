#include "projects.hh"
#include "names.hh"
#include "number.hh"
#include "plot.hh"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <fstream>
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

    float field (std::string text, std::string name, float lo, float hi) {
      auto value = decimal (std::move (text));
      if (!value || *value < lo || *value > hi) {
        std::ostringstream message;
        message << name << " must be between " << lo << " and " << hi << '.';
        throw std::invalid_argument (message.str ());
      }
      return *value;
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

  PlotOutline NewPlot::outline () const {
    auto w = field (width, "Width in metres", 4, 200) * u::m;
    auto d = field (depth, "Depth in metres", 4, 200) * u::m;
    if (shape)
      return shape->resized (w, d);
    return PlotOutline::rectangle (w, d, (size_t (gate) + 2) % 4);
  }

  Perimeter NewPlot::perimeter () const {
    if (!fenced)
      return { {}, {} };
    return { .opening = field (opening, "Gate width", .9f, 10.f) * u::m };
  }

  std::string NewPlot::describe (std::string_view id) const {
    if (!valid_title (name))
      throw std::invalid_argument (
        "Choose a short name without paths or dots at the ends.");
    auto [parcel, start] = outline ().property (perimeter ());
    auto coordinates = [] (plan_position_t p) {
      return std::format (
        "{} {}", meters_value (x_of (p)), meters_value (z_of (p)));
    };
    const auto offset =
      clock == "riga" || clock == "Riga"
        ? "riga"
        : std::format ("{}", field (clock, "UTC offset", -12, 14));
    std::string corners;
    for (auto v : parcel.corners ())
      corners += "corner " + coordinates (v) + "\n";
    std::string fence;
    if (fenced)
      fence = std::format ("fence {}\nopening {}\n",
                           meters_value (parcel.fence ().height),
                           meters_value (parcel.fence ().opening));
    return std::format (
      "MOPPE_PLOT 1\nid {}\nname {}\nlocation {} {} {}\nnorth {}\n"
      "slope {} {}\n{}gate {}\nstart {}\n{}",
      id,
      name,
      field (latitude, "Latitude", -90, 90),
      field (longitude, "Longitude", -180, 180),
      offset,
      field (north, "North angle", -180, 180),
      field (slope_x, "East grade", -25, 25),
      field (slope_z, "South grade", -25, 25),
      corners,
      coordinates (parcel.gate ()),
      coordinates (start),
      fence);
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
