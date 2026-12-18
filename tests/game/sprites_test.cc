#include <moppe/game/sprites.hh>
#include <moppe/render/draw.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cstdint>
#include <memory>
#include <stdexcept>

namespace moppe::game {
  MOPPE_TEST (sprite_loans_are_exclusive_to_their_renderer_and_end_at_draw) {
    struct Display : test::RecordingRenderer {
      int draws = 0, textures = 0;
      std::uint64_t motion = 0;
      render::DrawList::Run run {};
      position_t origin {};

      render::TexturePtr create_texture (const render::TextureDesc&,
                                         const void*) override {
        ++textures;
        return std::make_shared<render::Texture> ();
      }

      void draw_list (const render::DrawList& dl, std::uint64_t id) override {
        MOPPE_CHECK (dl.runs ().size () == 1 && dl.vertices ().size () == 6);
        run = dl.runs ().front ();
        origin = dl.origin ();
        motion = id;
        ++draws;
      }
    } display, other;

    const auto quad = [] (render::DrawList& dl) {
      dl.vertex (0, 0);
      dl.vertex (0, 1);
      dl.vertex (1, 1);
      dl.vertex (1, 0);
    };

    bool refused = false;
    try {
      SpriteBatch unfinished (display);
      quad (unfinished.list ());
      SpriteBatch independent (other);
      quad (independent.list ());
      independent.draw ();
      SpriteBatch nested (display);
    } catch (const std::logic_error&) {
      refused = true;
    }
    MOPPE_CHECK (refused && !display.draws && other.draws == 1);

    const auto eye = position (Vec3 (70100, 8, 24));
    SpriteBatch smoke (display, SpriteBatch::Kind::smoke, eye);
    quad (smoke.list ());
    smoke.draw ();
    MOPPE_CHECK (display.run.texture && !display.run.state.additive);
    MOPPE_CHECK (display.origin == eye);

    SpriteBatch glow (display);
    quad (glow.list ());
    glow.draw (0x3130);
    const auto& state = display.run.state;
    MOPPE_CHECK (state.blend && state.additive && state.depth_test);
    MOPPE_CHECK (!state.depth_write && !state.cull);
    MOPPE_CHECK (display.run.texture && display.motion == 0x3130);
    MOPPE_CHECK (display.origin == position_t {});

    SpriteBatch pane (display, SpriteBatch::Kind::pane);
    quad (pane.list ());
    pane.draw ();
    MOPPE_CHECK (!display.run.texture && display.run.state.additive);
    SpriteBatch empty (display);
    empty.draw (0x3200);
    MOPPE_CHECK (display.draws == 3 && display.textures == 1);
  }
}
