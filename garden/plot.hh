#pragma once

#include "survey.hh"

#include <iosfwd>

namespace moppe::garden {
  // A local, editable property description, independent of GIS assets.
  Survey read_plot (const fs::path& directory);
  Survey read_plot (std::istream&, const fs::path& directory);
  render::TexturePtr lawn_tile (render::Renderer&);
  render::IndexedMesh plot_land (const Survey&, const render::Texture*);
}
