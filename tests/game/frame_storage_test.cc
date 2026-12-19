#include <moppe/game/camp.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/dust.hh>
#include <moppe/game/effects_render.hh>
#include <moppe/game/hud.hh>
#include <moppe/game/map_vectors.hh>
#include <moppe/game/navigator.hh>
#include <moppe/game/sprites.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <memory>

#include <nxtrt/alloc_trace.hpp>

namespace moppe::game {
  MOPPE_TEST (a_warm_sign_and_its_moving_chart_reuse_their_storage) {
    test::TextRenderer renderer;
    Hud hud;
    hud.load (renderer);
    MOPPE_CHECK (hud.font ());

    // One board, a road, a stream and a walking circuit all straddle
    // the seam. Pan across it while the words and focus stay put.
    const auto lap = 10000.f * u::m;
    const terrain::TerrainDomain domain (16, 16, lap / 16.f, lap / 16.f);
    terrain::TrailNetwork trails { .domain = domain,
                                   .use = terrain::TrailUseMap (domain) };
    terrain::RoadNetwork roads;
    auto& way = roads.roads.emplace_back ();
    way.kind = terrain::Road::Kind::Road;
    way.points = { plan_position (9900, 0),
                   plan_position (0, 50),
                   plan_position (100, 0) };
    trails.alignment.points = way.points;
    terrain::RiverNetwork rivers {};
    auto& reach = rivers.reaches.emplace_back ();
    for (auto point : way.points)
      reach.alignment.points.push_back (
        { .place = point, .contributing_area = 100.f * u::m2 });
    MapCurveBounds bounds;
    bounds.build (rivers, roads, trails);
    MapPen pen;
    pen.reserve (bounds);
    MapViewTransform view {};
    view.period = plan_extent (lap, lap);
    view.span_x = view.span_z = 600.f * u::m;
    view.right_x = view.down_z = view.scale = (300.f * u::pt) / view.span_x;

    auto road = std::make_shared<PostedRoute> ();
    road->name = "Aspkrog via the high forest road";
    road->line.points = way.points;
    for (int i = 0; i < 2; ++i)
      road->sections.emplace_back (
        terrain::WayTier::Highway, false, false, false, true);
    auto page = std::make_shared<ActionSheet> ();
    page->form = ActionSheet::Form::notes;
    page->title = "Which way?";
    page->options = { { WheelAction::approach, road->name, road },
                      { WheelAction::back, "Leave" } };
    ActionWheel wheel;
    wheel.offer (page);
    render::DrawList dl;
    render::TextList text;
    render::CurveList curves;
    Navigator navigator;
    MapSheet sheet;
    Navigator::Frame frame {
      .width = 960.f * u::pt,
      .height = 540.f * u::pt,
      .page = page,
    };
    const auto paint = [&] (meters_t x) {
      dl.clear ();
      text.clear ();
      curves.clear ();
      view.center = plan_position (x, meters_t {});
      pen.networks (curves, view, rivers, trails, roads, false, false, bounds);
      MOPPE_CHECK (!curves.empty ());
      pen.route (curves, view, *road);
      hud.draw_sheet (dl, text, curves, 960.f * u::pt, 540.f * u::pt, wheel);
      MOPPE_CHECK (!text.empty ());
      frame.here = view.center;
      MOPPE_CHECK (navigator.frame (frame, view.period));
      navigator.overlay (dl, text, *hud.font (), sheet, frame, {});
      MOPPE_CHECK (navigator.offers (page, 0));
    };
    paint (meters_t {});
    const auto warm = nxtrt::alloc_trace::snapshot ();
    for (int i = -60; i <= 60; ++i)
      paint (float (i) * u::m);
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == warm.calls);
  }

  MOPPE_TEST (a_trail_of_individual_particles_fits_the_emission_budget) {
    Dust dust;
    const auto before = nxtrt::alloc_trace::snapshot ();
    for (int i = 0; i < 2; ++i) {
      dust.update (2.f * u::s);
      for (int j = 0; j < 501; ++j)
        dust.emit ({}, {}, 1, DisplayColor (1.f, .8f, .4f));
    }
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == before.calls);
    const auto saved = dust.state ();
    MOPPE_CHECK (saved.emissions.size () == 500 && saved.next_id == 1001);
  }

  MOPPE_TEST (a_full_dust_trail_reuses_the_renderers_sprite_storage) {
    test::RecordingRenderer renderer;
    Dust dust;
    render::DrawList scratch;
    FrameEnv frame {};
    frame.cam_forward = unit_direction (Vec3 (0, 0, 1));
    frame.cam_up = frame.sun_dir = unit_direction (Vec3 (0, 1, 0));
    frame.cam_right = unit_direction (Vec3 (1, 0, 0));
    const auto draw = [&] {
      dust.update (2.f * u::s);
      for (int j = 0; j < 500; ++j)
        dust.emit (position (Vec3 (0, 0, 10)),
                   {},
                   1,
                   {},
                   { .additive = j == 0, .flake = j == 1, .powder = j == 2 });
      dust.update (.16f * u::s);
      draw_dust (renderer, scratch, dust, frame, {});
    };
    draw ();
    const auto warm = nxtrt::alloc_trace::snapshot ();
    for (int i = 0; i < 10; ++i)
      draw ();
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == warm.calls);
  }

  MOPPE_TEST (a_pile_of_fires_and_the_beacon_smoke_reuse_one_recorder) {
    test::RecordingRenderer renderer;
    const auto paint = [&] {
      draw_beacon (renderer,
                   position (Vec3 (70000, 13, 42000)),
                   position (Vec3 (69920, 10, 42000)),
                   1.f * proportion[one],
                   .45f * proportion[one],
                   3.14f * u::s);
    };
    paint ();
    const auto warm = nxtrt::alloc_trace::snapshot ();
    for (int i = 0; i < 10; ++i)
      paint ();
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == warm.calls);
  }

  MOPPE_TEST (a_full_plume_can_trade_places_with_a_beacon_without_allocating) {
    test::RecordingRenderer renderer;
    const auto draw = [&] (Vapour kind) {
      draw_vapour (renderer,
                   kind,
                   position (Vec3 (0, 0, 10)),
                   {},
                   unit_direction (Vec3 (1, 0, 0)),
                   .8f * proportion[one],
                   .9f * u::s);
      SpriteBatch beacon (renderer);
      auto& dl = beacon.list ();
      dl.vertex (0, 0);
      dl.vertex (1, 0);
      dl.vertex (1, 1);
      dl.vertex (0, 1);
      beacon.draw ();
    };
    draw (Vapour::smoke);
    const auto warm = nxtrt::alloc_trace::snapshot ();
    for (int i = 0; i < 120; ++i)
      draw (i % 2 ? Vapour::smoke : Vapour::steam);
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == warm.calls);
  }
}
