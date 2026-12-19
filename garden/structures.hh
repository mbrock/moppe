#pragma once

#include "survey.hh"

#include <moppe/shared/building_materials.hh>

namespace moppe::garden {
  struct Proposal;

  void draw_structure (render::DrawList&,
                       const Survey&,
                       const Proposal&,
                       const game::BuildingMaterials& = {});
  std::vector<Triangle> structure_triangles (const Survey&, const Proposal&);

  // Fixed buildings and editable ones share the same foundation, roof
  // profile and geometry for drawing, printing and sunlight.
  Building seat_building (const Survey&, Building);
  void draw_building (render::DrawList&,
                      const Building&,
                      const game::BuildingMaterials& = {});
  std::vector<Triangle> fixed_triangles (const Survey&);
  render::IndexedMesh fixed_structures (const Survey&,
                                        const game::BuildingMaterials& = {});
}
