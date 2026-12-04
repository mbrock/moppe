// Forest pass: botanical tree archetypes, stand canopy/litter rasters,
// compute visibility culling for camera and sun cascades, tree drawing,
// shadow casting, and falling autumn leaves.
#ifndef MOPPE_RENDERER_WORLD_FOREST_PASS_HH
#define MOPPE_RENDERER_WORLD_FOREST_PASS_HH

#include <moppe/renderer/core/shadow_pass.hh>
#include <moppe/renderer/world/forest_grid.hh>
#include <moppe/renderer/world/terrain_pass.hh>

#include <tree_steps.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  constexpr std::uint32_t forest_species = tree_steps::species;
  constexpr std::uint32_t forest_variants = tree_steps::variants;
  constexpr std::uint32_t forest_tiers = tree_steps::tiers;
  constexpr std::uint32_t forest_shadow_classes =
    forest_species * forest_variants;
  constexpr std::uint32_t forest_classes = forest_shadow_classes * forest_tiers;
  // Indices of the far cascade's stand-in for a tree: a double cone.
  constexpr std::uint32_t far_tree_indices = 36;

  struct ForestCullJob {
    shaders::forest_cull::Forest forest {};
    Transient ranges {};
    Buffer candidates {};
    Buffer visible {};
    Buffer arguments {};
    std::uint32_t groups = 0;
    bool active = false;
  };

  class ForestPass {
  public:
    ForestPass (core::FrameContext& frame, core::ShadowPass& shadow);

    // Returns true when stand rasters changed and terrain GI/cache should
    // re-bake.
    bool set_forest (const render::ForestSetup& setup,
                     std::span<const render::ForestInstance> instances);

    // Returns true when an instance slot was queued for removal.
    bool remove_forest_tree (std::uint32_t instance_index);

    ForestCullJob prepare_cull (const Mat4& view,
                                const Vec3& eye,
                                float height,
                                bool shadow,
                                std::size_t cascade = 0);
    void dispatch_cull_pass (const ForestCullJob& job, int pass);

    void draw_forest ();
    void draw_falling_leaves (const TerrainPass& terrain);
    void draw_shadow_cascade (std::size_t index, const Transient& caster_block);

    void bind_stand ();
    TerrainStandInfo stand_info () const;
    std::array<float, 4> stand_field () const;

    bool has_trees () const {
      return m_count > 0;
    }
    Texture closure () const {
      return m_closure;
    }
    void log_cull_lanes () const;

  private:
    std::vector<float>
    spread_stand (const render::ForestSetup& setup,
                  std::span<const render::ForestInstance> instances,
                  const Vec3& period,
                  bool& stand_updated);

    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    detail::ForestGrid m_grid;
    Buffer m_classified;
    std::size_t m_scratch_capacity = 0;
    std::array<std::size_t, 3> m_capacity {}, m_lanes {};

    Pipeline m_draw, m_cull, m_shadow_pipeline, m_far_shadow, m_leaves;
    Buffer m_far_indices;
    Buffer m_records, m_candidates, m_visible, m_arguments, m_vertices,
      m_indices;
    std::uint32_t m_count = 0;
    std::uint32_t m_class_first[forest_classes] {};
    std::uint32_t m_class_count[forest_classes] {};
    Transient m_block;
    std::array<Buffer, 2> m_shadow_candidates, m_shadow_visible,
      m_shadow_arguments;
    std::array<Transient, 2> m_shadow_block;
    Texture m_closure, m_litter;
    std::array<float, 2> m_stand_inverse_period {};
    std::vector<std::uint32_t> m_slot_of_instance;
    std::vector<std::uint32_t> m_pending_removals;
  };
}

#endif
