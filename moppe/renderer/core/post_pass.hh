// Core post-processing passes: GTAO ambient occlusion and sun light shafts
// before temporal resolve, plus motion blur, sun glare, and quarter-res
// bloom over the resolved image.
#ifndef MOPPE_RENDERER_CORE_POST_PASS_HH
#define MOPPE_RENDERER_CORE_POST_PASS_HH

#include <moppe/renderer/core/shadow_pass.hh>

#include <array>
#include <cstdint>
#include <functional>

namespace moppe::nhal::core {
  class PostPass {
  public:
    PostPass (FrameContext& frame, ShadowPass& shadow);

    void on_drawable_resize ();
    void on_scene_resize ();
    void update_half_dimensions ();
    quantity<isq::attenuation[one / u::m]> mist_at_eye () const;

    // Occlusion over the scene's depth, multiplied into its colour before
    // the resolve, so that the history accumulates it with the rest of the
    // jittered scene it was computed from.
    void apply_gtao (const render::OpaqueLighting& params);

    // What standing water reflects of the scene, over the scene.
    void mirror_puddles (const render::OpaqueLighting& params);

    // Sun shafts marched through the shadow map, added to the scene before
    // the resolve, as the occlusion is.
    void apply_light_shafts (const render::LightShaftParams& params,
                             const std::function<void ()>& close_scene);

    // Photographic depth of field over the resolved HDR scene into a separate
    // target so temporal history stays sharp.
    void apply_depth_of_field (const render::DepthOfFieldParams& params,
                               const std::function<void ()>& reconstruct_scene);

    // The resolved image smeared along the scene's motion into a target of
    // its own, which the present pass then shows: the history stays sharp.
    void apply_motion_blur (float strength,
                            const std::function<void ()>& reconstruct_scene);

    // Where the sun sits on screen and how much of it the camera sees,
    // fading as it nears the frame's edge: the present pass's glare.
    std::array<float, 4> sun_glare () const;

    // The exposed scene's bright parts at a quarter of the drawable's size,
    // blurred across and then down, ending in m_bloom[0].
    Texture bloom (const shaders::present::Present& present);

    Texture bloom_texture () const {
      return m_bloom[0];
    }

  private:
    shaders::gtao::Post post_block () const;

    FrameContext& m_frame;
    ShadowPass& m_shadow;

    Pipeline m_gtao, m_gtao_apply, m_shafts, m_shafts_apply;
    Pipeline m_puddles, m_puddles_apply;
    Pipeline m_bloom_bright, m_bloom_blur, m_depth_of_field, m_motion_blur;
    shaders::gtao::Post m_block {};
    Texture m_ao;
    Texture m_shafts_half;
    Texture m_mirrored;
    std::uint32_t m_half_width = 1, m_half_height = 1;
    std::uint32_t m_half_cap_w = 1, m_half_cap_h = 1;
    Texture m_bloom[2];
    std::uint32_t m_bloom_width = 1, m_bloom_height = 1;
    Texture m_dof_image;
    Texture m_blurred;
  };
}

#endif
