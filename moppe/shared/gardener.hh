#pragma once

#include <moppe/shared/customization.hh>
#include <moppe/shared/figure_rig.hh>

namespace moppe::game::gardener {
  std::span<const figure::Vertex> vertices ();
  std::span<const figure::Triangle> triangles ();
  void skin (const AvatarSkeleton& k,
             std::vector<position_t>& points,
             std::vector<direction_t>& normals);

  // The head and collar are a suffix so the driver's lap and arms can
  // stream in their original slots without uploading any facial geometry.
  using Pieces = std::array<const model_mesh::Mesh*, 13>;
  struct Model {
    Pieces parts;
    std::span<const char* const> names;
    std::span<const render::SurfaceDetail> surfaces;
    figure::rig::Body mesh;
    std::vector<DisplayColor> casual;
    std::size_t skin;
  };
  const Model& model_for (Portrait portrait);
  const figure::rig::Body& mesh ();
  Pieces pieces (const AvatarSkeleton&,
                 bool headless,
                 const AvatarCustomization& style = {});

  struct Posed {
    displacement_t point;
    direction_t normal;
  };
  // Pelvis-relative vertices shared by the colour and silhouette passes.
  // Borrowed until the next pose on this thread. Hidden slots are unused.
  std::span<const Posed> deform (const AvatarSkeleton&,
                                 const Pieces&,
                                 Portrait portrait = Portrait::Ieva);
}
