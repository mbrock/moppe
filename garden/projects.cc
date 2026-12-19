#include "projects.hh"
#include "existing.hh"
#include "names.hh"
#include "plot.hh"
#include "reference.hh"
#include "survey_source.hh"

#include <moppe/file_output.hh>
#include <moppe/platform/platform.hh>

#include <algorithm>
#include <chrono>
#include <random>
#include <sstream>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    // Prepare everything out of sight of the library, then reserve a new
    // folder. Renaming over that empty folder puts the whole project in
    // place together. A pre-existing folder, even an empty one, is safe.
    Survey create_project (const fs::path& folder,
                           std::string data,
                           const auto& populate,
                           const Survey* source = nullptr) {
      files::StagingDirectory temp (folder);
      const auto site = temp.path () / "site";
      if (source && !source->planar ())
        copy_survey (*source, site);
      std::istringstream input (data);
      auto survey = read_plot (input, site);
      if (!survey.planar ())
        check_survey_assets (survey);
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
      if (fs::is_regular_file (site / "survey.txt", ec))
        result.push_back ({ site, true, true });
      else if (fs::is_regular_file (site / "plot.txt", ec)) {
        std::ifstream in (site / "plot.txt");
        std::string header;
        std::getline (in, header);
        result.push_back ({ site, header.starts_with ("MOPPE_PLOT 2") });
      }
    }
    std::ranges::sort (result, {}, &Project::site);
    return result;
  }

  Survey PlotForm::create (const fs::path& root) const {
    return create_project (root / name, describe (new_id ()), [] (auto&) {});
  }

  fs::path sample_site () {
    return fs::path (
             platform::asset_path ("garden/examples/cottage/site/plot.txt"))
      .parent_path ();
  }

  LocalProject LocalProject::read (const fs::path& directory) {
    LocalProject result;
    auto& site = result.site;
    if (fs::exists (directory / "survey.txt")) {
      site = Survey::load (directory);
      result.plot = detached_plot (site);
    } else {
      std::ifstream input (directory / "plot.txt");
      std::ostringstream data;
      data << input.rdbuf ();
      if (!data || input.bad ())
        throw std::runtime_error ("Cannot read plot.txt");
      result.plot = std::move (data).str ();
      std::istringstream rows (result.plot);
      site = read_plot (rows, directory);
      result.features = Plan::read (site, existing_file (site));
      install_existing (site, result.features);
    }
    Layouts designs (directory.parent_path () / "design.garden");
    result.designs = designs.list (site);
    for (const auto& design : result.designs)
      if (!design.preview)
        throw std::runtime_error ("Cannot read layout " + design.title);
    return result;
  }

  std::vector<std::string> LocalProject::revisions () const {
    std::vector<std::string> result;
    auto root = site.directory / "surveys";
    if (!site.managed () || !fs::is_directory (fs::symlink_status (root)))
      return result;
    for (const auto& entry : fs::directory_iterator (root)) {
      auto name = entry.path ().filename ().string ();
      if (survey_key (name) && fs::is_directory (entry.symlink_status ()) &&
          fs::is_regular_file (
            fs::symlink_status (entry.path () / "survey.txt")))
        result.push_back (std::move (name));
    }
    std::ranges::sort (result);
    return result;
  }

  Survey LocalProject::duplicate (const fs::path& root,
                                  const std::string& name,
                                  size_t selected) const {
    check_name (name);
    if (selected >= designs.size ())
      throw std::invalid_argument ("Choose an opening layout.");

    auto copy = form ();
    copy.name = name;
    return create_project (
      root / name,
      copy.describe (new_id (), this),
      [&] (Survey& s) {
        if (!features.items.empty () || features.hose != meters_t {})
          features.save (s, existing_file (s));
        install_existing (s, features);
        if (auto map = Reference::read (site))
          map->save (s);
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
      },
      &site);
  }
}
