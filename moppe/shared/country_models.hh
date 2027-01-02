#pragma once

#include <moppe/shared/model_mesh.hh>

namespace moppe::game::country {
  // Mesh references must be the static assemblies from export_model.py.
  // The garden editor and geometry tests can still record without a device.
  void model (render::DrawList& dl,
              render::Renderer* renderer,
              const model_mesh::Mesh& mesh);
}
