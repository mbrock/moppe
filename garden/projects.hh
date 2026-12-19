#pragma once

#include "layouts.hh"
#include "outline.hh"

namespace moppe::garden {
  struct Project {
    fs::path site;
    bool measured;
    bool detached = false;
    std::string folder () const {
      return site.parent_path ().filename ().string ();
    }
  };

  // Each property has a site, a design and its own named layouts.
  // Listing folders never loads the terrain or writes to the filesystem.
  std::vector<Project> projects (const fs::path& root);
  std::string detached_plot (const Survey&);

  // A snapshot of just the working files of a local property. A duplicate
  // has an independent identity and can never write to the source files.
  struct PlotForm;
  struct LocalProject {
    Survey site;
    std::string plot;
    Plan features;
    std::vector<LayoutFile> designs;

    static LocalProject read (const fs::path& site);
    PlotForm form () const;
    std::vector<std::string> revisions () const;
    plan_position_t start_on (const Property&) const;
    Survey preview (const PlotForm&) const;
    Survey revise (const PlotForm&) const;
    Survey use_survey (std::string_view revision) const;
    Survey duplicate (const fs::path& root,
                      const std::string& name,
                      size_t selected = 0) const;
  };

  fs::path sample_site ();

  // The text fields retain incomplete input while the user is typing.
  // Both preview and create pass through the normal plot reader.
  struct PlotForm {
    enum class Side { south, west, north, east };
    std::string name = "My garden";
    std::string width = "24", depth = "32";
    std::string latitude = "56.95", longitude = "24.1", clock = "riga";
    std::string north = "0", slope_x = "0", slope_z = "0";
    std::string revision;
    Side gate = Side::south;
    bool fenced = true;
    std::string opening = "3";
    meters_t rail_height = .9f * u::m;

    std::optional<PlotOutline> shape;

    PlotOutline outline () const;
    Perimeter perimeter () const;
    Survey preview () const;
    Survey create (const fs::path& root) const;

  private:
    friend struct LocalProject;
    std::string describe (std::string_view id,
                          const LocalProject* source = nullptr) const;
  };
}
