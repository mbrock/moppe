#include <moppe/game/camp.hh>
#include <moppe/game/dust.hh>
#include <moppe/game/effects_render.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/stars.hh>
#include <moppe/render/draw.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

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

  MOPPE_TEST (dust_draws_the_same_plume_across_a_seam_and_a_rewind) {
    struct Display : test::RecordingRenderer {
      std::vector<render::DrawList::Run> runs;
      std::vector<render::Vertex> vertices;
      int textures = 0;
      render::TexturePtr create_texture (const render::TextureDesc&,
                                         const void*) override {
        ++textures;
        return std::make_shared<render::Texture> ();
      }
      void draw_list (const render::DrawList& dl, std::uint64_t) override {
        MOPPE_CHECK (dl.runs ().size () == 1);
        runs.push_back (dl.runs ().front ());
        vertices.insert (
          vertices.end (), dl.vertices ().begin (), dl.vertices ().end ());
      }
    } display;
    Dust dust;
    render::DrawList scratch;
    FrameEnv frame {};
    frame.camera_pos = position (Vec3 (99, 2, 0));
    frame.cam_forward = unit_direction (Vec3 (0, 0, 1));
    frame.cam_right = unit_direction (Vec3 (1, 0, 0));
    frame.cam_up = frame.sun_dir = unit_direction (Vec3 (0, 1, 0));
    const auto period = plan_extent (100.f * u::m, 100.f * u::m);
    const auto draw = [&] {
      draw_dust (display, scratch, dust, frame, period);
    };
    const auto emit = [&] (meters_t z, Dust::Style style) {
      style.spread = magnitude_t {};
      dust.emit (at_height (plan_position (1.f * u::m, z), 2.f * u::m),
                 {},
                 2,
                 DisplayColor (1.f, .75f, .5f),
                 style);
    };
    emit (-10.f * u::m, {});
    emit (.07f * u::m, {});
    dust.update (.13f * u::s);
    draw ();
    MOPPE_CHECK (display.runs.empty ());
    emit (10.f * u::m, {});
    emit (10.f * u::m, {});
    emit (10.f * u::m, { .additive = true });
    emit (10.f * u::m, { .flake = true });
    emit (10.f * u::m, { .powder = true });
    dust.update (.15f * u::s);
    const auto saved = dust.state ();
    draw ();
    const auto& runs = display.runs;
    MOPPE_CHECK (runs.size () == 4 && display.textures == 2);
    for (const auto& run : runs) {
      MOPPE_CHECK (run.state.blend && run.state.depth_test);
      MOPPE_CHECK (!run.state.depth_write && !run.state.cull);
    }
    MOPPE_CHECK (!runs[0].texture && !runs[0].state.additive);
    MOPPE_CHECK (runs[1].texture && !runs[1].state.additive);
    MOPPE_CHECK (runs[2].texture && !runs[2].state.additive);
    MOPPE_CHECK (runs[1].texture != runs[2].texture);
    MOPPE_CHECK (runs[3].state.additive && runs[3].texture == runs[1].texture);
    MOPPE_CHECK (display.vertices.size () == 2 * 21 + 8 * 6);
    auto original = std::move (display.vertices);
    display.runs.clear ();
    dust.update (2.f * u::s);
    draw ();
    MOPPE_CHECK (display.runs.empty ());
    dust.restore (saved);
    draw ();
    MOPPE_CHECK (display.vertices.size () == original.size ());
    MOPPE_CHECK (display.textures == 2);
    for (std::size_t i = 0; i < original.size (); ++i) {
      const auto& v = display.vertices[i];
      MOPPE_CHECK (v.px > -1.f && v.px < 5.f);
      MOPPE_CHECK_NEAR (v.pz, 10.f, .001f);
      MOPPE_CHECK (v.px == original[i].px && v.py == original[i].py &&
                   v.pz == original[i].pz && v.color.a == original[i].color.a);
    }
  }

  MOPPE_TEST (beacon_fires_and_players_never_share_light_history) {
    struct Lights : test::RecordingRenderer {
      std::vector<std::uint64_t> ids;
      int textures = 0, fires = 0, beacons = 0;

      render::TexturePtr create_texture (const render::TextureDesc&,
                                         const void*) override {
        ++textures;
        return std::make_shared<render::Texture> ();
      }
      void draw_list (const render::DrawList& dl, std::uint64_t id) override {
        if (id) {
          MOPPE_CHECK (std::ranges::find (ids, id) == ids.end ());
          ids.push_back (id);
        }
        const auto& runs = dl.runs ();
        if (runs.size () == 3 && runs[0].state.additive &&
            runs[0].texture != runs[1].texture) {
          MOPPE_CHECK (id == 0 && runs[0].texture == runs[2].texture);
          MOPPE_CHECK (runs[1].state.additive && runs[2].state.additive);
          ++fires;
        }
        if (runs.size () == 2 && !runs[0].state.additive &&
            runs[1].state.additive) {
          MOPPE_CHECK (id == 0 && runs[0].texture == runs[1].texture);
          MOPPE_CHECK (!(dl.vertices ().front ().fogged & 1));
          MOPPE_CHECK (!(dl.vertices ().back ().fogged & 1));
          ++beacons;
        }
      }
    } renderer;
    const auto full = 1.f * proportion[one];
    FrameView frame {};
    frame.camera.position = position (Vec3 (0, 3, 10));
    frame.environment.time = 1.5f * u::s;
    frame.lighting.daylight = full;
    FleetEquip equip;
    equip.fire_truck.lights_on = true;
    equip.police_car.beacons = true;
    equip.harvester.lights_on = true;
    equip.rally_car.lights_on = true;
    const auto paint = [&] {
      for (std::uint32_t slot : { 0u, 1u, 2u }) {
        draw_player_glows (renderer,
                           frame,
                           { .owner_slot = slot,
                             .driven = Machine::rally_car,
                             .fleet = &frame.actors.fleet,
                             .equip = &equip,
                             .hearth_laid = true,
                             .hearth = position (Vec3 (4.f * slot, 0, 0)),
                             .fire_burn = full });
      }
      draw_beacon (renderer,
                   position (Vec3 (0, 0, 100)),
                   frame.camera.position,
                   full,
                   full,
                   frame.environment.time);
    };
    paint ();
    MOPPE_CHECK (renderer.ids.size () == 12);
    MOPPE_CHECK (renderer.fires >= 3 && renderer.beacons == 1);
    auto previous = renderer.ids;
    const int textures = renderer.textures;
    renderer.ids.clear ();
    frame.environment.time += .02f * u::s;
    paint ();
    MOPPE_CHECK (renderer.ids == previous && renderer.textures == textures);
    MOPPE_CHECK (renderer.beacons == 2);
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
    MOPPE_CHECK (display.run.state.sprite);
    MOPPE_CHECK (display.run.texture && !display.run.state.additive);
    MOPPE_CHECK (display.origin == eye);

    SpriteBatch glow (display);
    quad (glow.list ());
    glow.draw (0x3130);
    const auto& state = display.run.state;
    MOPPE_CHECK (state.sprite && state.blend && state.additive &&
                 state.depth_test);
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
