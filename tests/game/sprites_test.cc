#include <moppe/game/effects_render.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/stars.hh>
#include <moppe/render/draw.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <cstdint>
#include <memory>
#include <stdexcept>

namespace moppe::game {
  MOPPE_TEST (pickup_meshes_belong_to_their_renderer_across_replays) {
    test::RecordingRenderer first, second;
    Stars stars;
    FrameEnv frame {};
    draw_stars (first, stars, frame);
    MOPPE_CHECK (first.baked_vertex_counts.empty ());
    map::SurfaceGeometry land (terrain::TerrainDomain (
      17, 17, spatial_extent_in_metres (Vec3 (100, 0, 100))));
    std::ranges::fill (spatial::get<terrain::surface_elevation> (land),
                       terrain::surface_elevation_point (60.f * u::m));
    map::rebuild_geometry (land);
    stars.generate (land, WorldParams {}, 4);
    auto saved = stars.state ();
    MOPPE_CHECK (saved.count == 4);
    draw_stars (first, stars, frame);
    MOPPE_CHECK (first.baked_vertex_counts.size () == 2);
    MOPPE_CHECK (first.meshes_drawn == 8);
    auto during = saved;
    during.stars[2].respawn = 1.f * u::s;
    stars.restore (during);
    draw_stars (first, stars, frame);
    MOPPE_CHECK (first.meshes_drawn == 14);
    draw_stars (second, stars, frame);
    MOPPE_CHECK (second.baked_vertex_counts.size () == 2);
    MOPPE_CHECK (second.meshes_drawn == 6);
    stars.restore (saved);
    draw_stars (first, stars, frame);
    MOPPE_CHECK (first.baked_vertex_counts.size () == 2);
    MOPPE_CHECK (first.meshes_drawn == 22);
    MOPPE_CHECK (stars.stars ()[2].respawn == seconds_t {});
  }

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
