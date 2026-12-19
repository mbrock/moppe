#ifndef MOPPE_GAME_MODEL_MESH_HH
#define MOPPE_GAME_MODEL_MESH_HH

#include <moppe/gfx/math.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/customization.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace moppe::game::model_mesh {
  // Optional material indices shared by all assemblies of a model.
  // Vehicles without authored slots use the original colour heuristics.
  struct PaintSlots {
    std::span<const unsigned> body;
    std::span<const unsigned> rim;
  };
  // One swatch per entry of the Blender paint palette. Assemblies
  // using none of those swatches can omit the atlas entirely.
  struct SurfaceSlots {
    std::span<const render::SurfaceDetail> paints;
  };

  // A rigid assembly modelled in Blender and exported by
  // tools/figure/export_model.py into compressed Arrow bundles under
  // data/models/<model>/{vertices,triangles,paints[,film]}.arrows.
  struct Mesh {
    std::string_view model;
    std::uint32_t first_vertex = 0;
    std::uint32_t vertex_count = 0;
    std::uint32_t first_triangle = 0;
    std::uint32_t triangle_count = 0;
    bool has_film = false;
    const PaintSlots* repaint = nullptr;
    const SurfaceSlots* surfaces = nullptr;
    bool operator== (const Mesh&) const = default;
  };

  enum class PaintTarget {
    Body,
    Wheel,
  };

  // Optional live repaint applied while recording or baking a vehicle mesh.
  struct PaintStyle {
    PaintTarget target = PaintTarget::Body;
    std::optional<DisplayColor> body_colour;
    PaintFinish finish = PaintFinish::Gloss;
    bool override_finish = false;
    RimStyle rims = RimStyle::Stock;
  };

  // Builds a PaintStyle for a body or wheel assembly from `custom`, or
  // std::nullopt when no visual override applies to `target`.
  std::optional<PaintStyle> paint_style_for (const VehiclePaint* custom,
                                             PaintTarget target) noexcept;

  // Scopes the active vehicle paint on the current thread while drawing one
  // machine of the local player's fleet (cleared for peers and shadow passes).
  struct ScopedVehicleStyle {
    explicit ScopedVehicleStyle (const VehiclePaint* style) noexcept;
    ~ScopedVehicleStyle () noexcept;
    ScopedVehicleStyle (const ScopedVehicleStyle&) = delete;
    ScopedVehicleStyle& operator= (const ScopedVehicleStyle&) = delete;

  private:
    const VehiclePaint* m_previous;
  };

  const VehiclePaint* active_vehicle_style () noexcept;

  // Caches stock baked meshes on `r` (released cleanly before the backend
  // device tears down) and re-bakes a separate customized copy only when
  // `style->revision` changes.
  template <typename T, typename Build>
  const T&
  styled_cache (render::Renderer& r, const VehiclePaint* style, Build&& build) {
    struct Entry {
      T stock {};
      T custom {};
      std::uint32_t custom_rev = 0;
      bool stock_ready = false;
      bool custom_ready = false;
    };
    static constexpr int key = 0;
    Entry& entry = r.cached_resource<Entry> (
      &key, [] (render::Renderer&) { return Entry {}; });
    if (!style || !style->has_visual_override ()) {
      if (!entry.stock_ready) {
        entry.stock = build (nullptr);
        entry.stock_ready = true;
      }
      return entry.stock;
    }
    if (!entry.custom_ready || entry.custom_rev != style->revision) {
      entry.custom = build (style);
      entry.custom_rev = style->revision;
      entry.custom_ready = true;
    }
    return entry.custom;
  }

  struct ReliefPaint {
    unsigned paint;
    const render::Texture* texture;
    // Longitudinal axis of directional materials, in assembly space.
    std::optional<direction_t> grain = std::nullopt;
  };

  // Repeating material UVs in the assembly frame. The first coordinate
  // follows the horizontal across a face, the second runs up its slope.
  inline constexpr meters_t material_repeat = 2.4f * u::m;
  void project_uv (render::DrawList& dl,
                   const displacement_t& p,
                   const direction_t& normal);

  // Appends the mesh's triangles to `dl` under its current transform.
  // `reversed` turns each face inside out (winding swapped, normals negated),
  // for panes seen from both sides. A dedicated relief tile or authored
  // weathering uses its own UVs in preference to the optional detail atlas.
  void record (render::DrawList& dl,
               const Mesh& mesh,
               bool reversed = false,
               const PaintStyle* style = nullptr,
               std::span<const ReliefPaint> textures = {},
               const render::Texture* atlas = nullptr);

  // Pack a standalone assembly for upload, keeping the source topology
  // and splitting vertices at paint boundaries. No device access.
  render::IndexedMesh prepare (const Mesh& mesh,
                               const PaintStyle* style = nullptr,
                               const render::Texture* atlas = nullptr);

  // The mesh recorded alone and retained by the renderer, to be replayed
  // with a model matrix. The machines and the animals bake their parts
  // once, the first time they are drawn.
  render::MeshPtr bake (render::Renderer& r,
                        const Mesh& mesh,
                        const PaintStyle* style = nullptr);

  render::MeshPtr
  bake_body (render::Renderer& r, const Mesh& mesh, const VehiclePaint* custom);

  render::MeshPtr bake_wheel (render::Renderer& r,
                              const Mesh& mesh,
                              const VehiclePaint* custom);

  // Decode actor bundles and pack their main assemblies during loading.
  // Never touches the renderer. First use can claim a job ahead of the
  // worker and still takes care of the device upload on the caller.
  void preload_actors (std::span<const Mesh> actor_models);

  // Releases unconsumed preloads and the last model used by adjacent parts.
  void clear_cache ();

  // Model space for a machine standing at `position`: x to its left, y
  // up, z along `forward`, squared up from `up`.
  Mat4 body_frame (const position_t& position,
                   const direction_t& forward,
                   const direction_t& up);
}

#endif
