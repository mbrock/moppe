#include <moppe/nhal/pass_protocol.hh>
#include <moppe/nhal/pass_tracker.hh>

#include <tests/test.hh>

#include <array>

namespace moppe::nhal::test {
  namespace {
    Texture tex (std::uint32_t id) {
      return Texture { { id, 1 } };
    }

    Buffer buf (std::uint32_t id) {
      return Buffer { { id, 1 } };
    }
  }

  MOPPE_TEST (pass_hazard_tracker_disjoint_passes_need_no_barrier) {
    PassHazardTracker tracker;

    RenderPassDesc pass_a;
    pass_a.label = "a";
    pass_a.color_count = 1;
    pass_a.colors[0] = { tex (1), Load::clear, Store::store };
    pass_a.resources.declared = true;
    MOPPE_CHECK (tracker.plan_render_pass (pass_a) == queue_none);

    RenderPassDesc pass_b;
    pass_b.label = "b";
    pass_b.color_count = 1;
    pass_b.colors[0] = { tex (2), Load::clear, Store::store };
    pass_b.resources.declared = true;
    MOPPE_CHECK (tracker.plan_render_pass (pass_b) == queue_none);

    const std::array<BufferUse, 1> compute_buf { {
      { buf (1), BufferAccess::write },
    } };
    ComputePassDesc comp { "c", { {}, compute_buf, true }, true };
    MOPPE_CHECK (tracker.plan_compute_pass (comp) == queue_none);
  }

  MOPPE_TEST (pass_hazard_tracker_exact_producer_stages) {
    PassHazardTracker tracker;

    // Blit -> compute -> render -> compute chain.
    MOPPE_CHECK (tracker.plan_copy_to_buffer (buf (1)) == queue_none);

    const std::array<BufferUse, 2> cull_buf { {
      { buf (1), BufferAccess::read },
      { buf (2), BufferAccess::write },
    } };
    MOPPE_CHECK (tracker.plan_compute_pass (
                   { "cull", { {}, cull_buf, true } }) == queue_blit);

    const std::array<BufferUse, 1> draw_buf { {
      { buf (2), BufferAccess::indirect },
    } };
    RenderPassDesc scene;
    scene.label = "scene";
    scene.color_count = 1;
    scene.colors[0] = { tex (10), Load::clear, Store::store };
    scene.depth = { tex (11), Load::clear, Store::store, 0.0f };
    scene.resources = { {}, draw_buf, true };
    MOPPE_CHECK (tracker.plan_render_pass (scene) == queue_compute);

    const std::array<TextureUse, 1> hzb_tex { {
      { tex (11), TextureAccess::sampled },
    } };
    const std::array<BufferUse, 1> hzb_buf { {
      { buf (3), BufferAccess::write },
    } };
    MOPPE_CHECK (tracker.plan_compute_pass (
                   { "hzb", { hzb_tex, hzb_buf, true } }) == queue_render);

    // An undeclared pass conservatively waits on all prior stages and taints
    // subsequent passes until reset().
    RenderPassDesc legacy;
    legacy.label = "legacy";
    legacy.color_count = 1;
    legacy.colors[0] = { tex (12), Load::clear, Store::store };
    MOPPE_CHECK (tracker.plan_render_pass (legacy) == queue_all);

    RenderPassDesc after;
    after.label = "after";
    after.color_count = 1;
    after.colors[0] = { tex (99), Load::clear, Store::store };
    after.resources.declared = true;
    MOPPE_CHECK ((tracker.plan_render_pass (after) & queue_render) != 0);

    tracker.reset ();
    MOPPE_CHECK (tracker.plan_render_pass (after) == queue_none);
  }

  MOPPE_TEST (nhal_protocol_clean_declared_frame) {
    protocol::Validator v;
    v.frame_begin (1);

    const std::array<TextureUse, 1> reads { {
      { tex (2), TextureAccess::sampled },
    } };
    const std::array<BufferUse, 1> bufs { {
      { buf (1), BufferAccess::read },
    } };
    RenderPassDesc pass;
    pass.label = "tonemap";
    pass.color_count = 1;
    pass.colors[0] = { tex (1), Load::discard, Store::store };
    pass.resources = { reads, bufs, true };

    v.render_pass_begin (pass);
    v.bind_texture (tex (2), false);
    v.bind_buffer (buf (1), false);
    v.pass_end ();
    v.frame_end (1);
    v.frame_retired (1);
    v.destroy_texture (tex (2));
    v.destroy_buffer (buf (1));

    MOPPE_CHECK (v.violations ().empty ());
  }

  MOPPE_TEST (nhal_protocol_catches_access_hazards_and_lifetimes) {
    protocol::Validator v;
    v.frame_begin (1);

    const std::array<TextureUse, 1> declared_tex { {
      { tex (2), TextureAccess::sampled },
    } };
    RenderPassDesc pass;
    pass.label = "post";
    pass.color_count = 1;
    pass.colors[0] = { tex (1), Load::discard, Store::store };
    pass.resources = { declared_tex, {}, true };

    v.render_pass_begin (pass);
    // Undeclared texture read.
    v.bind_texture (tex (3), false);
    // Undeclared write to a read-only declared texture.
    v.bind_texture (tex (2), true);
    // Binding active color attachment as a shader texture.
    v.bind_texture (tex (1), false);
    // Undeclared buffer binding.
    v.bind_buffer (buf (7), false);
    v.pass_end ();
    v.frame_end (1);

    // Premature destruction before frame 1 retires.
    v.destroy_texture (tex (2));
    v.destroy_buffer (buf (7));

    // After retirement, destruction is safe.
    v.frame_retired (1);
    v.destroy_texture (tex (1));

    const auto& log = v.violations ();
    auto count = [&] (protocol::ViolationKind kind) {
      std::size_t n = 0;
      for (const auto& item : log)
        if (item.kind == kind)
          ++n;
      return n;
    };
    // tex(3) + tex(2) write + tex(1) (also undeclared) = 3 undeclared_texture.
    MOPPE_CHECK (count (protocol::ViolationKind::undeclared_texture) == 3);
    MOPPE_CHECK (count (protocol::ViolationKind::attachment_read_hazard) == 1);
    MOPPE_CHECK (count (protocol::ViolationKind::undeclared_buffer) == 1);
    MOPPE_CHECK (count (protocol::ViolationKind::premature_texture_destroy) ==
                 1);
    MOPPE_CHECK (count (protocol::ViolationKind::premature_buffer_destroy) ==
                 1);
    MOPPE_CHECK (count (protocol::ViolationKind::invalid_nesting) == 0);
  }

  MOPPE_TEST (nhal_protocol_removing_one_rule_removes_only_its_invariant) {
    protocol::RuleSet rules;
    rules.attachment_hazard = false;
    protocol::Validator v (rules);

    v.frame_begin (1);
    RenderPassDesc pass;
    pass.label = "post";
    pass.color_count = 1;
    pass.colors[0] = { tex (1), Load::discard, Store::store };
    const std::array<TextureUse, 1> declared_tex { {
      { tex (1), TextureAccess::sampled },
    } };
    pass.resources = { declared_tex, {}, true };

    v.render_pass_begin (pass);
    // Would trigger attachment_read_hazard if enabled, but that rule is off.
    v.bind_texture (tex (1), false);
    // Nesting violation: opening a second pass without ending the first.
    v.compute_pass_begin ({ "nested" });
    v.pass_end ();
    v.frame_end (1);

    // Lifetime rule is still active.
    v.destroy_texture (tex (1));

    bool saw_attachment = false;
    bool saw_nesting = false;
    bool saw_lifetime = false;
    for (const auto& item : v.violations ()) {
      saw_attachment |=
        item.kind == protocol::ViolationKind::attachment_read_hazard;
      saw_nesting |= item.kind == protocol::ViolationKind::invalid_nesting;
      saw_lifetime |=
        item.kind == protocol::ViolationKind::premature_texture_destroy;
    }
    MOPPE_CHECK (!saw_attachment);
    MOPPE_CHECK (saw_nesting);
    MOPPE_CHECK (saw_lifetime);
  }
}
