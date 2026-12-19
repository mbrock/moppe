#pragma once

#include "outline.hh"
#include "survey.hh"

namespace moppe::garden {
  struct Project {
    fs::path site;
    bool measured;
    std::string folder () const {
      return site.parent_path ().filename ().string ();
    }
  };

  // Each property has a site, a design and its own named layouts.
  // Browsing never loads the terrain or writes to the filesystem.
  std::vector<Project> projects (const fs::path& root);

  // The text fields retain incomplete input while the user is typing.
  // Both preview and create pass through the normal plot reader.
  struct NewPlot {
    enum class Side { south, west, north, east };
    std::string name = "My garden";
    std::string width = "24", depth = "32";
    std::string latitude = "56.95", longitude = "24.1", clock = "riga";
    std::string north = "0", slope_x = "0", slope_z = "0";
    Side gate = Side::south;
    bool fenced = true;
    std::string opening = "3";

    std::optional<PlotOutline> shape;

    PlotOutline outline () const;
    Perimeter perimeter () const;
    Survey preview () const;
    Survey create (const fs::path& root) const;

  private:
    std::string describe (std::string_view id) const;
  };
}
