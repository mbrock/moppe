#pragma once

#include "survey.hh"

#include <iosfwd>

namespace moppe::garden {
  // A local, editable property description, independent of GIS assets.
  Survey read_plot (const fs::path& directory);
  Survey read_plot (std::istream&, const fs::path& directory);
  // Extend the local slope for display only. Picking and simulation
  // always use actual ground samples.
  inline meters_t plane_rise (const direction_t& normal,
                              plan_displacement_t d) {
    const auto& n = direction_value (normal);
    return -(x_of (d) * n[0] + z_of (d) * n[2]) / n[1];
  }

  render::TexturePtr lawn_tile (render::Renderer&);
  enum class LandCover { grass, mapped, photo };
  render::IndexedMesh plot_land (const Survey&,
                                 const render::Texture*,
                                 std::size_t grid = 0,
                                 LandCover = LandCover::grass);
  render::IndexedMesh drape_picture (const Survey&,
                                     const spatial::Footprint&,
                                     opacity_t,
                                     const render::Texture*);
}
