#include "projects.hh"
#include "existing.hh"
#include "names.hh"
#include "number.hh"
#include "plot.hh"

#include <moppe/file_output.hh>
#include <moppe/platform/platform.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <random>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    void check_name (const std::string& name) {
      if (!valid_title (name))
        throw std::invalid_argument (
          "Choose a short name without paths or dots at the ends.");
    }

    // Prepare everything out of sight of the library, then reserve a new
    // folder. Renaming over that empty folder puts the whole project in
    // place together. A pre-existing folder, even an empty one, is safe.
    Survey create_project (const fs::path& folder,
                           std::string data,
                           const auto& populate) {
      files::StagingDirectory temp (folder);
      const auto site = temp.path () / "site";
      std::istringstream input (data);
      auto survey = read_plot (input, site);
      {
        files::AtomicOutput output (site / "plot.txt");
        output.stream () << data;
        output.publish ();
      }
      populate (survey);
      if (!fs::create_directory (folder))
        throw std::runtime_error (
          "This folder already exists. Try another name.");
      try {
        fs::rename (temp.path (), folder);
        temp.keep ();
      } catch (...) {
        std::error_code ec;
        fs::remove (folder, ec);
        throw;
      }
      survey.directory = folder / "site";
      return survey;
    }

    std::string new_id () {
      std::ostringstream value;
      value << "plot-" << std::hex
            << std::chrono::system_clock::now ().time_since_epoch ().count ()
            << '-' << std::random_device {}();
      return value.str ();
    }

    template <class Q>
    Q field (std::string text, std::string_view name, Q lo, Q hi) {
      auto value = decimal (std::move (text));
      if (!value || *value * Q::reference < lo || *value * Q::reference > hi)
        throw std::invalid_argument (
          std::format ("{} must be between {} and {}.",
                       name,
                       lo.numerical_value_in (Q::unit),
                       hi.numerical_value_in (Q::unit)));
      return *value * Q::reference;
    }

    degrees_t angle (const std::string& value,
                     std::string_view name,
                     degrees_t limit = 180.f * u::deg) {
      return field (value, name, -limit, limit);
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
    const meters_t w =
      field (width, "Width in metres", 4.f * u::m, 200.f * u::m);
    const meters_t d =
      field (depth, "Depth in metres", 4.f * u::m, 200.f * u::m);
    if (shape)
      return shape->resized (w, d);
    return PlotOutline::rectangle (w, d, (size_t (gate) + 2) % 4);
  }

  Perimeter NewPlot::perimeter () const {
    if (!fenced)
      return { {}, {} };
    return { .opening =
               field (opening, "Gate width", .9f * u::m, 10.f * u::m) };
  }

  std::string NewPlot::describe (std::string_view id) const {
    check_name (name);
    auto [parcel, start] = outline ().property (perimeter ());
    auto coordinates = [] (plan_position_t p) {
      return std::format (
        "{} {}", meters_value (x_of (p)), meters_value (z_of (p)));
    };
    std::string offset = "riga";
    if (clock != "riga" && clock != "Riga") {
      const hours_t local =
        field (clock, "UTC offset", -12.f * si::hour, 14.f * si::hour);
      offset = std::format ("{}", local.numerical_value_in (si::hour));
    }
    const auto slope = [] (const auto& text, std::string_view name) {
      constexpr auto limit = 25.f * grade[mp_units::percent];
      return field (text, name, -limit, limit)
        .numerical_value_in (mp_units::percent);
    };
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
      angle (latitude, "Latitude", 90.f * u::deg).numerical_value_in (u::deg),
      angle (longitude, "Longitude").numerical_value_in (u::deg),
      offset,
      angle (north, "North angle").numerical_value_in (u::deg),
      slope (slope_x, "East grade"),
      slope (slope_z, "South grade"),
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
    return create_project (root / name, describe (new_id ()), [] (auto&) {});
  }

  fs::path sample_site () {
    return fs::path (
             platform::asset_path ("garden/examples/cottage/site/plot.txt"))
      .parent_path ();
  }

  LocalProject LocalProject::read (const fs::path& directory) {
    if (fs::exists (directory / "survey.txt"))
      throw std::invalid_argument ("Only local plots can be copied.");
    LocalProject result;
    std::ifstream input (directory / "plot.txt");
    std::ostringstream data;
    data << input.rdbuf ();
    if (!data || input.bad ())
      throw std::runtime_error ("Cannot read plot.txt");
    result.plot = std::move (data).str ();
    std::istringstream rows (result.plot);
    auto& site = result.site;
    site = read_plot (rows, directory);
    result.features = Plan::read (site, existing_file (site));
    install_existing (site, result.features);
    Layouts designs (directory.parent_path () / "design.garden");
    result.designs = designs.list (site);
    for (const auto& design : result.designs)
      if (!design.preview)
        throw std::runtime_error ("Cannot read layout " + design.title);
    return result;
  }

  Survey LocalProject::duplicate (const fs::path& root,
                                  const std::string& name,
                                  size_t selected) const {
    check_name (name);
    if (selected >= designs.size ())
      throw std::invalid_argument ("Choose an opening layout.");

    // Keep source comments, measurements, landmarks and imported objects.
    std::istringstream input (plot);
    std::ostringstream data;
    std::string line;
    while (std::getline (input, line)) {
      std::istringstream fields (line);
      std::string key;
      fields >> key;
      if (key == "id")
        line = "id " + new_id ();
      if (key == "name")
        line = "name " + name;
      data << line << '\n';
    }
    return create_project (
      root / name, std::move (data).str (), [&] (Survey& s) {
        install_existing (s, features);
        if (!features.items.empty ())
          features.save (s, existing_file (s));
        const auto destination = s.directory.parent_path ();
        const auto home = destination / "design.garden";
        Layouts copies (home, true);
        for (size_t i = 0; i < designs.size (); ++i) {
          const auto& design = designs[i];
          const auto folder = design.example ? "Examples" : "Layouts";
          const auto file =
            i == 0 ? home : destination / folder / design.file.filename ();
          design.preview->save (s, file);
          if (i == selected && i != 0)
            copies.open (s, { file, design.title, design.example, {} });
        }
      });
  }
}
