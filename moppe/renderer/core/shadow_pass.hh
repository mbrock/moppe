// Sun shadow atlas: two-cascade depth texture, far-cascade caching, near
// cascade clear, and opaque baked-mesh shadow casters.
#ifndef MOPPE_RENDERER_CORE_SHADOW_PASS_HH
#define MOPPE_RENDERER_CORE_SHADOW_PASS_HH

#include <moppe/renderer/core/frame_context.hh>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace moppe::nhal::core {
  class ShadowPass {
  public:
    explicit ShadowPass (FrameContext& frame);

    Texture map () const {
      return m_map;
    }
    bool casting () const {
      return m_casting;
    }

    void begin_shadow_casters ();
    void end_shadow_casters ();
    void record_caster (const NhalMesh* mesh, const Mat4& model);
    void clear_casters ();
    void invalidate_far_cache ();

    bool needs_far_refresh (const render::LocalShadowParams& params) const;

    // Runs the two-cascade shadow render pass, invoking `draw_cascade` for
    // each active cascade with its viewport already bound and `caster_block`
    // uploaded at binding 0's layout. Updates FrameContext's sun shadow
    // matrices when finished.
    void render_cascades (
      const render::LocalShadowParams& params,
      proportion_t shadow_strength,
      bool refresh,
      const std::function<void (const render::ShadowCascade&,
                                std::size_t,
                                const Transient&)>& draw_cascade);

    // The lent meshes' opaque runs: what is blended or glows lets the sun
    // through.
    void draw_mesh_casters (const Transient& caster_block,
                            const Mat4& focus_light,
                            const Vec3& focus);

  private:
    struct Caster {
      const NhalMesh* mesh;
      Mat4 model;
    };

    FrameContext& m_frame;
    Pipeline m_mesh, m_clear;
    std::optional<render::ShadowCascade> m_cached_far;
    direction_t m_cached_sun {};
    std::uint32_t m_far_frame = 0;
    Texture m_map;
    std::vector<Caster> m_casters;
    bool m_casting = false;
  };
}

#endif
