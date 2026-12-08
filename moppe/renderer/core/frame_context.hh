// Frame lifecycle and shared GPU state for the core renderer: NHAL device
// ownership, dynamic resolution, scene/history targets, HZB occlusion
// pyramid, temporal resolve, exposure, and present pass orchestration.
#ifndef MOPPE_RENDERER_CORE_FRAME_CONTEXT_HH
#define MOPPE_RENDERER_CORE_FRAME_CONTEXT_HH

#include <moppe/render/dynamic_resolution.hh>
#include <moppe/renderer/core/resources.hh>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace moppe::nhal::core {
  // The cloud-shadow grid's cells a side, its span on the cloud base, and
  // the base's height (CLOUD-LIT and CLOUD-SHADOW-COMPUTE in the shaders).
  inline constexpr std::uint32_t cloud_shadow_cells = 256;
  inline constexpr float cloud_shadow_span_metres = 32000.0f;
  inline constexpr float cloud_base_metres = 1350.0f;

  class FrameContext {
  public:
    FrameContext (std::unique_ptr<Device> device,
                  const WorldShaders& shaders,
                  float scale);

    Device& device () {
      return *m_device;
    }
    const Device& device () const {
      return *m_device;
    }
    const std::shared_ptr<Device>& device_shared () const {
      return m_device;
    }
    const WorldShaders& shaders () const {
      return m_shaders;
    }
    bool first_vertex_counts () const {
      return m_first_vertex_counts;
    }

    Texture white () const {
      return m_white;
    }
    Texture black () const {
      return m_black;
    }
    Texture clear () const {
      return m_clear;
    }
    Texture gi_open () const {
      return m_gi_open;
    }
    Texture texture_or_white (const render::Texture* texture) const;
    Texture texture_or_white (const render::TexturePtr& texture) const;

    void set_world_lighting (const WorldLighting& lighting);
    void bind_world_gi (int sky_slot,
                        int ha_slot,
                        int hb_slot,
                        int closure_slot = -1);

    void offer_platform_drawable (void* drawable);

    bool begin_frame (const render::FrameParams& params,
                      const WorldLighting& lighting,
                      const std::function<void ()>& on_drawable_resize,
                      const std::function<void ()>& on_scene_resize);

    // Begins the frame's scene pass, or resumes it after a mid-scene break.
    void open_scene (const char* label = nullptr);
    // When MOPPE_NHAL_SCENE_BREAKDOWN=1 is set, splits the scene pass with a
    // dedicated label so MOPPE_NHAL_TIMINGS=1 reports each subsystem's GPU ms.
    bool split_scene_pass (const char* label);
    // Closes an open scene pass without marking the scene closed.
    void pause_scene ();
    // Flushes deferred scene draws, closes the scene pass, and builds HZB.
    void close_scene (const std::function<void ()>& on_before_close);
    // Resolves the jittered scene into the temporal history and updates
    // auto-exposure.
    void reconstruct_scene (const std::function<void ()>& on_before_close);
    // Opens the backbuffer present pass (tonemap + sun glare + bloom).
    void open_present (
      const std::function<void ()>& on_before_close,
      const std::array<float, 4>& sun_glare,
      const std::function<Texture (const shaders::present::Present&)>&
        run_bloom,
      Texture bloom_fallback);

    void set_sun_shadow (const Mat4& near_focus_view,
                         const Vec3& near_focus,
                         const Mat4& far_focus_view,
                         const Vec3& far_focus,
                         float strength,
                         float near_per_metre,
                         float far_per_metre);

    void swap_scene_color (Texture& other);
    void set_image (Texture image);
    void pause_dynamic_resolution ();

    void reset_temporal_state ();
    void set_aspect_limit (float maximum);
    void wait_fragment_before_vertex () {
      m_wait_fragment_before_vertex = true;
    }
    Stage vertex_wait_stages () const {
      return Stage::compute | Stage::copy |
             (m_wait_fragment_before_vertex ? Stage::fragment : Stage::none);
    }

    render::Viewport viewport_pixels () const;
    int width_pts () const;
    int height_pts () const;
    float scale_factor () const;

    // MOPPE_NHAL_TIMINGS=1 prints each pass's GPU time every two seconds.
    void report_timings ();

    const render::FrameParams& params () const {
      return m_params;
    }
    const FrameBlock& frame_values () const {
      return m_frame_values;
    }
    const Transient& frame_block () const {
      return m_frame_block;
    }
    const Mat4& scene_view_proj () const {
      return m_scene_view_proj;
    }
    const Mat4& scene_view_proj_rel () const {
      return m_scene_view_proj_rel;
    }
    const Vec3& scene_eye () const {
      return m_scene_eye;
    }
    Vec3 previous_camera () const {
      return { m_frame_values.previous_camera_position[0],
               m_frame_values.previous_camera_position[1],
               m_frame_values.previous_camera_position[2] };
    }
    std::uint32_t frame_index () const {
      return m_frame;
    }
    bool frame_reset () const {
      return m_frame_reset;
    }

    std::uint32_t width () const {
      return m_width;
    }
    std::uint32_t height () const {
      return m_height;
    }
    std::uint32_t scene_cap_w () const {
      return m_scene_cap_w;
    }
    std::uint32_t scene_cap_h () const {
      return m_scene_cap_h;
    }
    std::uint32_t scene_width () const {
      return m_scene_width;
    }
    std::uint32_t scene_height () const {
      return m_scene_height;
    }

    bool scene_open () const {
      return m_scene_open;
    }
    bool scene_begun () const {
      return m_scene_begun;
    }
    bool scene_closed () const {
      return m_scene_closed;
    }
    bool resolved () const {
      return m_resolved;
    }
    bool presented () const {
      return m_presented;
    }

    Texture scene_color () const {
      return m_scene_color;
    }
    Texture scene_motion () const {
      return m_scene_motion;
    }
    Texture scene_depth () const {
      return m_scene_depth;
    }
    Texture image () const {
      return m_image;
    }
    Buffer exposure_value () const {
      return m_exposure_value;
    }
    // The light the clouds let through to the ground, this frame's buffer
    // of the ring (see CLOUD-LIT in shaders/core/shared.lisp), and whether
    // the frame shows it, so it needs baking.
    Buffer cloud_shade () const {
      return m_cloud_shade[m_cloud_slot];
    }
    bool shows_cloud_shadow () const {
      return m_frame_values.cloud_shadow[3] > 0.0f;
    }
    void bind_cloud_shade (std::uint32_t slot) {
      m_device->set_buffer (slot, cloud_shade ());
    }
    Buffer hzb_pyramid () const {
      return m_hzb.pyramid;
    }

    template <typename Block>
    Block hzb_block (bool enable) const {
      Block b {};
      b.hzb_view = matrix (m_hzb.view_proj);
      b.hzb_eye = lanes (m_hzb.eye, (enable && m_hzb.valid) ? 1.0f : 0.0f);
      b.hzb_cull = m_hzb.cull;
      return b;
    }

  private:
    // Portable reversed-Z HZB occlusion pyramid (512x256 down to 2x1,
    // 174,762 floats) built at the end of the scene pass and queried in
    // the next frame's visibility culling passes.
    struct HzbState {
      Pipeline build, reduce;
      Buffer pyramid;
      Mat4 view_proj {};
      Vec3 eye {};
      std::array<float, 4> cull {};
      bool valid = false;
    };

    void make_pipelines ();
    std::array<float, 4> cloud_shadow_grid (const Vec3& camera,
                                            const Vec3& key,
                                            float cloud_cover) const;
    void upload_frame ();
    void build_hzb ();
    bool use_hzb () const;
    bool use_temporal_scaler () const;
    float scene_scale (const render::FrameParams& params) const;
    void hold_frame_rate (const render::FrameParams& params,
                          proportion_t minimum_share);
    void make_drawable_targets ();
    void make_scene_targets (std::uint32_t scene_width,
                             std::uint32_t scene_height);

    std::shared_ptr<Device> m_device;
    const WorldShaders& m_shaders;
    float m_scale;
    float m_aspect_limit = 0;
    bool m_first_vertex_counts;

    Pipeline m_exposure, m_resolve, m_neighbourhood, m_present;
    Buffer m_exposure_value;
    // One cloud-shade buffer for each frame the GPU may still be reading,
    // and one more, so a frame's bake never writes one in use.
    std::vector<Buffer> m_cloud_shade;
    std::uint32_t m_cloud_slot = 0;
    bool m_cloud_shadows = true;
    // m_clear is zero in every lane; m_gi_open is unoccluded open-sky GI.
    Texture m_white, m_black, m_clear, m_gi_open;

    std::uint32_t m_width = 0, m_height = 0;
    std::uint32_t m_scene_cap_w = 0, m_scene_cap_h = 0;
    std::uint32_t m_scene_width = 0, m_scene_height = 0;
    render::DynamicResolution m_dynamic;
    Texture m_scene_color, m_scene_motion, m_scene_depth, m_history[2];
    Texture m_bounds[2];
    Texture m_image;

    WorldLighting m_world_lighting {};
    render::FrameParams m_params {};
    FrameBlock m_frame_values {};
    Transient m_frame_block;
    Mat4 m_previous_view_proj_rel;
    Mat4 m_scene_view_proj;
    Mat4 m_scene_view_proj_rel;
    Vec3 m_scene_eye;
    Vec3 m_previous_camera;
    HzbState m_hzb;
    float m_previous_time = 0;
    std::uint32_t m_frame = 0;
    std::array<float, 2> m_frame_jitter { 0.0f, 0.0f };
    bool m_frame_reset = true;
    bool m_last_frame_used_fx = false;
    bool m_restart = true;
    bool m_scene_open = false, m_scene_begun = false, m_scene_closed = false,
         m_resolved = false, m_presented = false;
    bool m_wait_fragment_before_vertex = false;

    std::map<std::string, double> m_timing_sums;
    int m_timing_frames = 0;
  };
}

#endif
