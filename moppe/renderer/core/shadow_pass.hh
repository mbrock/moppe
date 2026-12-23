// Sun shadow atlas: two-cascade depth texture, far-cascade caching, near
// cascade clear, and opaque baked-mesh shadow casters.
#ifndef MOPPE_RENDERER_CORE_SHADOW_PASS_HH
#define MOPPE_RENDERER_CORE_SHADOW_PASS_HH

#include <moppe/renderer/core/frame_context.hh>
#include <moppe/renderer/core/ray_geometry.hh>
#include <moppe/renderer/core/shadow_inset.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <nxt/function-ref.hpp>

namespace moppe::nhal::core {
  class ShadowPass {
  public:
    explicit ShadowPass (FrameContext& frame);

    Texture map () const {
      return m_map ? m_map : m_empty;
    }
    bool casting () const {
      return m_casting;
    }
    const RayGeometry& ray_geometry () const {
      return m_rays;
    }

    render::TrunkCasters* begin_shadow_casters ();
    void end_shadow_casters ();
    void record_caster (const NhalMesh* mesh,
                        const render::MeshTransform& model);
    void record_skin (const render::ShadowSkin& skin, const NhalMesh* topology);
    void record_proxy (const RayProxy& proxy,
                       const render::MeshTransform& model);
    void clear_casters ();
    void invalidate_far_cache ();
    void stream_changed () {
      m_stream_changed = true;
    }

    bool needs_far_refresh (const render::LocalShadowParams& params) const;

    // Invoke draw_cascade once per active tile with its viewport and
    // caster_block prepared. The final flag selects the inset run from
    // the same near cull and index.
    // Upload the matrices and inset crop when finished.
    void render_cascades (
      const render::LocalShadowParams& params,
      const ShadowInset& inset,
      proportion_t shadow_strength,
      bool refresh,
      nxt::function_ref<void (
        const render::ShadowCascade&, std::size_t, const Transient&, bool)>
        draw_cascade);

  private:
    // The lent meshes' opaque runs: what is blended or glows lets the sun
    // through.
    void draw_mesh_casters (const Transient& caster_block,
                            const Mat4& focus_light,
                            const position_t& focus,
                            const Mat4* inset);

    struct Caster {
      const NhalMesh* mesh;
      render::MeshTransform model;
    };

    struct Skin {
      const NhalMesh* topology;
      Transient positions;
      render::MeshTransform model;
      std::vector<render::DrawList::Run> runs;
    };

    FrameContext& m_frame;
    Pipeline m_mesh, m_clear;
    std::optional<render::ShadowCascade> m_cached_far;
    direction_t m_cached_sun {};
    std::uint32_t m_far_frame = 0;
    bool m_stream_changed = false;
    Texture m_map, m_empty;
    std::vector<Caster> m_casters;
    std::vector<Skin> m_skins;
    RayGeometry m_rays;
    bool m_casting = false;
  };
}

#endif
