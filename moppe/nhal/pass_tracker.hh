// Zero-allocation intra-frame hazard tracker for NHAL backends.
//
// Tracks which GPU stage last wrote each Texture or Buffer within the
// current frame. When a pass sets `resources.declared = true`, the tracker
// computes the exact subset of prior producer stages that must complete
// before the pass begins—often zero when a pass touches disjoint resources.
// Undeclared passes fall back conservatively to `stage_all`.
#ifndef MOPPE_NHAL_PASS_TRACKER_HH
#define MOPPE_NHAL_PASS_TRACKER_HH

#include <moppe/nhal/nhal.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace moppe::nhal {
  using QueueStageMask = std::uint8_t;
  inline constexpr QueueStageMask queue_none = 0;
  inline constexpr QueueStageMask queue_render = 1 << 0;
  inline constexpr QueueStageMask queue_compute = 1 << 1;
  inline constexpr QueueStageMask queue_blit = 1 << 2;
  inline constexpr QueueStageMask queue_all =
    queue_render | queue_compute | queue_blit;

  class PassHazardTracker {
  public:
    static constexpr std::size_t capacity = 128;

    void reset () {
      m_tex_count = 0;
      m_buf_count = 0;
      m_unknown_writes = queue_none;
    }

    // Call for operations whose written resources are not tracked individually
    // (hardware temporal scalers, ray-query AS builds, undeclared passes).
    void note_unknown_write (QueueStageMask stages) {
      m_unknown_writes |= stages;
    }

    QueueStageMask plan_render_pass (const RenderPassDesc& desc) {
      if (!desc.resources.declared) {
        const QueueStageMask wait = any_prior_writes ();
        m_unknown_writes |= queue_render;
        return wait;
      }

      QueueStageMask wait = m_unknown_writes;
      for (std::uint32_t i = 0; i < desc.color_count; ++i) {
        wait |= read_texture (desc.colors[i].texture);
        if (desc.colors[i].resolve)
          wait |= read_texture (desc.colors[i].resolve);
      }
      if (desc.depth.texture)
        wait |= read_texture (desc.depth.texture);

      for (const TextureUse& use : desc.resources.textures)
        wait |= read_texture (use.texture);
      for (const BufferUse& use : desc.resources.buffers)
        wait |= read_buffer (use.buffer);

      // Record this pass's writes for subsequent passes in the same frame.
      for (std::uint32_t i = 0; i < desc.color_count; ++i) {
        record_texture_write (desc.colors[i].texture, queue_render);
        if (desc.colors[i].resolve)
          record_texture_write (desc.colors[i].resolve, queue_render);
      }
      if (desc.depth.texture)
        record_texture_write (desc.depth.texture, queue_render);
      for (const TextureUse& use : desc.resources.textures)
        if (use.access == TextureAccess::storage_write)
          record_texture_write (use.texture, queue_render);
      for (const BufferUse& use : desc.resources.buffers)
        if (use.access == BufferAccess::write)
          record_buffer_write (use.buffer, queue_render);

      return wait;
    }

    QueueStageMask plan_compute_pass (const ComputePassDesc& desc) {
      if (!desc.resources.declared) {
        const QueueStageMask wait = any_prior_writes ();
        m_unknown_writes |= queue_compute;
        return wait;
      }

      QueueStageMask wait = m_unknown_writes;
      for (const TextureUse& use : desc.resources.textures)
        wait |= read_texture (use.texture);
      for (const BufferUse& use : desc.resources.buffers)
        wait |= read_buffer (use.buffer);

      for (const TextureUse& use : desc.resources.textures)
        if (use.access == TextureAccess::storage_write)
          record_texture_write (use.texture, queue_compute);
      for (const BufferUse& use : desc.resources.buffers)
        if (use.access == BufferAccess::write)
          record_buffer_write (use.buffer, queue_compute);

      return wait;
    }

    QueueStageMask plan_copy_to_buffer (Buffer target) {
      const QueueStageMask wait = m_unknown_writes | read_buffer (target);
      record_buffer_write (target, queue_blit);
      return wait;
    }

    QueueStageMask any_prior_writes () const {
      QueueStageMask mask = m_unknown_writes;
      for (std::size_t i = 0; i < m_tex_count; ++i)
        mask |= m_textures[i].writer;
      for (std::size_t i = 0; i < m_buf_count; ++i)
        mask |= m_buffers[i].writer;
      return mask;
    }

  private:
    struct TextureEntry {
      Texture handle;
      QueueStageMask writer = queue_none;
    };
    struct BufferEntry {
      Buffer handle;
      QueueStageMask writer = queue_none;
    };

    QueueStageMask read_texture (Texture handle) const {
      if (!handle)
        return queue_none;
      for (std::size_t i = 0; i < m_tex_count; ++i)
        if (m_textures[i].handle == handle)
          return m_textures[i].writer;
      return queue_none;
    }

    QueueStageMask read_buffer (Buffer handle) const {
      if (!handle)
        return queue_none;
      for (std::size_t i = 0; i < m_buf_count; ++i)
        if (m_buffers[i].handle == handle)
          return m_buffers[i].writer;
      return queue_none;
    }

    void record_texture_write (Texture handle, QueueStageMask stage) {
      if (!handle)
        return;
      for (std::size_t i = 0; i < m_tex_count; ++i) {
        if (m_textures[i].handle == handle) {
          m_textures[i].writer = stage;
          return;
        }
      }
      if (m_tex_count < capacity)
        m_textures[m_tex_count++] = { handle, stage };
      else
        m_unknown_writes |= stage;
    }

    void record_buffer_write (Buffer handle, QueueStageMask stage) {
      if (!handle)
        return;
      for (std::size_t i = 0; i < m_buf_count; ++i) {
        if (m_buffers[i].handle == handle) {
          m_buffers[i].writer = stage;
          return;
        }
      }
      if (m_buf_count < capacity)
        m_buffers[m_buf_count++] = { handle, stage };
      else
        m_unknown_writes |= stage;
    }

    std::array<TextureEntry, capacity> m_textures {};
    std::array<BufferEntry, capacity> m_buffers {};
    std::size_t m_tex_count = 0;
    std::size_t m_buf_count = 0;
    QueueStageMask m_unknown_writes = queue_none;
  };
}

#endif
