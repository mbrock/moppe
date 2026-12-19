// Behavioral-thread protocol validator for NHAL frames, passes, and resource
// lifetimes. Composes independent nxtrt::bthread rules so each safety
// invariant (pass nesting, declared pass access, attachment-read hazards,
// and in-flight resource retirement) can be added or removed independently.
#ifndef MOPPE_NHAL_PASS_PROTOCOL_HH
#define MOPPE_NHAL_PASS_PROTOCOL_HH

#include <moppe/nhal/nhal.hh>
#include <moppe/runtime/process.hh>

#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace moppe::nhal::protocol {
  enum class EventKind : std::uint8_t {
    frame_begin,
    render_pass_begin,
    compute_pass_begin,
    bind_texture,
    bind_buffer,
    pass_end,
    frame_end,
    frame_retired,
    destroy_texture,
    destroy_buffer,
    violation,
    quit,
  };

  enum class ViolationKind : std::uint8_t {
    none,
    invalid_nesting,
    undeclared_texture,
    undeclared_buffer,
    attachment_read_hazard,
    premature_texture_destroy,
    premature_buffer_destroy,
  };

  struct Event {
    EventKind kind = EventKind::quit;
    std::uint64_t serial = 0;
    Texture texture {};
    Buffer buffer {};
    bool write_access = false;
    bool declared = false;
    const char* label = nullptr;
    // Snapshotted pass declarations (valid on render_pass_begin /
    // compute_pass_begin).
    std::vector<Texture> attachments {};
    std::vector<TextureUse> textures {};
    std::vector<BufferUse> buffers {};
    ViolationKind violation = ViolationKind::none;

    bool operator== (const Event&) const = default;
  };

  constexpr EventKind event_kind (const Event& e) {
    return e.kind;
  }

  struct RuleSet {
    bool nesting = true;
    bool declared_access = true;
    bool attachment_hazard = true;
    bool resource_lifetime = true;
  };

  struct Violation {
    ViolationKind kind = ViolationKind::none;
    std::string detail;
  };

  class Validator {
  public:
    explicit Validator (RuleSet enabled = {})
        : m_process ([this, enabled] { return run (enabled); }) {}

    ~Validator () {
      send (Event { .kind = EventKind::quit });
      m_process.pump ();
    }

    void frame_begin (std::uint64_t serial) {
      step (Event { .kind = EventKind::frame_begin, .serial = serial });
    }

    void render_pass_begin (const RenderPassDesc& desc) {
      Event e { .kind = EventKind::render_pass_begin,
                .declared = desc.resources.declared,
                .label = desc.label };
      for (std::uint32_t i = 0; i < desc.color_count; ++i) {
        if (desc.colors[i].texture)
          e.attachments.push_back (desc.colors[i].texture);
        if (desc.colors[i].resolve)
          e.attachments.push_back (desc.colors[i].resolve);
      }
      if (desc.depth.texture)
        e.attachments.push_back (desc.depth.texture);
      e.textures.assign (desc.resources.textures.begin (),
                         desc.resources.textures.end ());
      e.buffers.assign (desc.resources.buffers.begin (),
                        desc.resources.buffers.end ());
      step (std::move (e));
    }

    void compute_pass_begin (const ComputePassDesc& desc) {
      Event e { .kind = EventKind::compute_pass_begin,
                .declared = desc.resources.declared,
                .label = desc.label };
      e.textures.assign (desc.resources.textures.begin (),
                         desc.resources.textures.end ());
      e.buffers.assign (desc.resources.buffers.begin (),
                        desc.resources.buffers.end ());
      step (std::move (e));
    }

    void bind_texture (Texture handle, bool storage_write = false) {
      step (Event { .kind = EventKind::bind_texture,
                    .texture = handle,
                    .write_access = storage_write });
    }

    void bind_buffer (Buffer handle, bool write = false) {
      step (Event { .kind = EventKind::bind_buffer,
                    .buffer = handle,
                    .write_access = write });
    }

    void pass_end () {
      step (Event { .kind = EventKind::pass_end });
    }

    void frame_end (std::uint64_t serial) {
      step (Event { .kind = EventKind::frame_end, .serial = serial });
    }

    void frame_retired (std::uint64_t serial) {
      step (Event { .kind = EventKind::frame_retired, .serial = serial });
    }

    void destroy_texture (Texture handle) {
      step (Event { .kind = EventKind::destroy_texture, .texture = handle });
    }

    void destroy_buffer (Buffer handle) {
      step (Event { .kind = EventKind::destroy_buffer, .buffer = handle });
    }

    const std::vector<Violation>& violations () const {
      return m_violations;
    }

    void clear_violations () {
      m_violations.clear ();
    }

  private:
    using Rule = nxtrt::bthread<Event>;
    using Sync = nxtrt::sync_spec<Event>;

    void send (Event e) {
      if (!m_input.try_send (std::move (e)))
        throw std::logic_error ("NHAL protocol: unconsumed event");
    }

    void step (Event e) {
      send (std::move (e));
      m_process.require_running ();
    }

    Rule listen () {
      for (;;) {
        const Event e = co_yield Sync { .input = &m_input };
        if (e.kind == EventKind::quit)
          co_return;
      }
    }

    Rule record_violations () {
      for (;;) {
        const Event e =
          co_yield Sync { .wait = nxtrt::kinds (EventKind::violation,
                                                EventKind::quit) };
        if (e.kind == EventKind::quit)
          co_return;
        m_violations.push_back (
          { e.violation, e.label ? std::string (e.label) : std::string () });
      }
    }

    // Rule 1: enforces frame -> pass -> pass_end -> frame_end nesting.
    Rule nesting_rule () {
      bool in_frame = false;
      bool in_pass = false;
      for (;;) {
        const Event e =
          co_yield Sync { .wait = nxtrt::kinds (EventKind::frame_begin,
                                                EventKind::render_pass_begin,
                                                EventKind::compute_pass_begin,
                                                EventKind::pass_end,
                                                EventKind::frame_end,
                                                EventKind::quit) };
        if (e.kind == EventKind::quit)
          co_return;
        bool ok = true;
        switch (e.kind) {
        case EventKind::frame_begin:
          ok = !in_frame;
          in_frame = true;
          break;
        case EventKind::render_pass_begin:
        case EventKind::compute_pass_begin:
          ok = in_frame && !in_pass;
          in_pass = true;
          break;
        case EventKind::pass_end:
          ok = in_frame && in_pass;
          in_pass = false;
          break;
        case EventKind::frame_end:
          ok = in_frame && !in_pass;
          in_frame = false;
          break;
        default:
          break;
        }
        if (!ok)
          co_yield Event { .kind = EventKind::violation,
                           .label = e.label,
                           .violation = ViolationKind::invalid_nesting };
      }
    }

    // Rule 2: inside a declared pass, every bound texture/buffer must appear
    // in the pass declaration with compatible access.
    Rule declared_access_rule () {
      bool active = false;
      const char* pass_label = nullptr;
      std::vector<TextureUse> textures;
      std::vector<BufferUse> buffers;
      for (;;) {
        const Event e =
          co_yield Sync { .wait = nxtrt::kinds (EventKind::render_pass_begin,
                                                EventKind::compute_pass_begin,
                                                EventKind::bind_texture,
                                                EventKind::bind_buffer,
                                                EventKind::pass_end,
                                                EventKind::quit) };
        if (e.kind == EventKind::quit)
          co_return;
        if (e.kind == EventKind::render_pass_begin ||
            e.kind == EventKind::compute_pass_begin) {
          active = e.declared;
          pass_label = e.label;
          textures = e.textures;
          buffers = e.buffers;
          continue;
        }
        if (e.kind == EventKind::pass_end) {
          active = false;
          textures.clear ();
          buffers.clear ();
          continue;
        }
        if (!active)
          continue;
        if (e.kind == EventKind::bind_texture && e.texture) {
          const bool ok = std::any_of (
            textures.begin (), textures.end (), [&] (const TextureUse& u) {
              if (u.texture != e.texture)
                return false;
              return !e.write_access ||
                     u.access == TextureAccess::storage_write;
            });
          if (!ok)
            co_yield Event { .kind = EventKind::violation,
                             .texture = e.texture,
                             .label = pass_label,
                             .violation = ViolationKind::undeclared_texture };
        } else if (e.kind == EventKind::bind_buffer && e.buffer) {
          const bool ok = std::any_of (
            buffers.begin (), buffers.end (), [&] (const BufferUse& u) {
              if (u.buffer != e.buffer)
                return false;
              return !e.write_access || u.access == BufferAccess::write;
            });
          if (!ok)
            co_yield Event { .kind = EventKind::violation,
                             .buffer = e.buffer,
                             .label = pass_label,
                             .violation = ViolationKind::undeclared_buffer };
        }
      }
    }

    // Rule 3: forbids binding an active render-pass attachment as a shader
    // texture or storage texture in the same pass.
    Rule attachment_hazard_rule () {
      const char* pass_label = nullptr;
      std::vector<Texture> attachments;
      for (;;) {
        const Event e =
          co_yield Sync { .wait = nxtrt::kinds (EventKind::render_pass_begin,
                                                EventKind::bind_texture,
                                                EventKind::pass_end,
                                                EventKind::quit) };
        if (e.kind == EventKind::quit)
          co_return;
        if (e.kind == EventKind::render_pass_begin) {
          pass_label = e.label;
          attachments = e.attachments;
        } else if (e.kind == EventKind::pass_end) {
          attachments.clear ();
        } else if (e.kind == EventKind::bind_texture && e.texture) {
          if (std::find (attachments.begin (), attachments.end (), e.texture) !=
              attachments.end ())
            co_yield Event { .kind = EventKind::violation,
                             .texture = e.texture,
                             .label = pass_label,
                             .violation =
                               ViolationKind::attachment_read_hazard };
        }
      }
    }

    // Rule 4: tracks the latest frame serial that touched each resource and
    // flags premature destruction before that frame retires.
    Rule resource_lifetime_rule () {
      std::uint64_t current = 0;
      std::uint64_t retired = 0;
      std::vector<std::pair<Texture, std::uint64_t>> tex_last;
      std::vector<std::pair<Buffer, std::uint64_t>> buf_last;
      auto touch_tex = [&] (Texture h) {
        if (!h || !current)
          return;
        for (auto& [t, s] : tex_last)
          if (t == h) {
            s = std::max (s, current);
            return;
          }
        tex_last.emplace_back (h, current);
      };
      auto touch_buf = [&] (Buffer h) {
        if (!h || !current)
          return;
        for (auto& [b, s] : buf_last)
          if (b == h) {
            s = std::max (s, current);
            return;
          }
        buf_last.emplace_back (h, current);
      };
      for (;;) {
        const Event e =
          co_yield Sync { .wait = nxtrt::kinds (EventKind::frame_begin,
                                                EventKind::render_pass_begin,
                                                EventKind::compute_pass_begin,
                                                EventKind::bind_texture,
                                                EventKind::bind_buffer,
                                                EventKind::frame_retired,
                                                EventKind::destroy_texture,
                                                EventKind::destroy_buffer,
                                                EventKind::quit) };
        if (e.kind == EventKind::quit)
          co_return;
        switch (e.kind) {
        case EventKind::frame_begin:
          current = e.serial;
          break;
        case EventKind::render_pass_begin:
          for (Texture t : e.attachments)
            touch_tex (t);
          for (const TextureUse& u : e.textures)
            touch_tex (u.texture);
          for (const BufferUse& u : e.buffers)
            touch_buf (u.buffer);
          break;
        case EventKind::compute_pass_begin:
          for (const TextureUse& u : e.textures)
            touch_tex (u.texture);
          for (const BufferUse& u : e.buffers)
            touch_buf (u.buffer);
          break;
        case EventKind::bind_texture:
          touch_tex (e.texture);
          break;
        case EventKind::bind_buffer:
          touch_buf (e.buffer);
          break;
        case EventKind::frame_retired:
          retired = std::max (retired, e.serial);
          break;
        case EventKind::destroy_texture:
          for (const auto& [t, s] : tex_last)
            if (t == e.texture && s > retired) {
              co_yield Event { .kind = EventKind::violation,
                               .texture = e.texture,
                               .violation =
                                 ViolationKind::premature_texture_destroy };
              break;
            }
          break;
        case EventKind::destroy_buffer:
          for (const auto& [b, s] : buf_last)
            if (b == e.buffer && s > retired) {
              co_yield Event { .kind = EventKind::violation,
                               .buffer = e.buffer,
                               .violation =
                                 ViolationKind::premature_buffer_destroy };
              break;
            }
          break;
        default:
          break;
        }
      }
    }

    nxtrt::task<void> run (RuleSet enabled) {
      nxtrt::game<Event> game;
      game.add (listen ());
      game.add (record_violations ());
      if (enabled.nesting)
        game.add (nesting_rule ());
      if (enabled.declared_access)
        game.add (declared_access_rule ());
      if (enabled.attachment_hazard)
        game.add (attachment_hazard_rule ());
      if (enabled.resource_lifetime)
        game.add (resource_lifetime_rule ());
      co_await game.run ();
    }

    nxtrt::inbox<Event> m_input;
    std::vector<Violation> m_violations;
    runtime::Process m_process;
  };
}

#endif
