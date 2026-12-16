#include <moppe/game/world_survey.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <thread>

using namespace moppe;

namespace moppe::tests::survey {
  using namespace game;
  using Source = SurveyMap::Source;

  auto recipe (int side = 128) {
    return terrain::make_world_recipe (
      spatial_extent_in_metres (Vec3 (10000, 380, 10000)),
      side,
      { 123u },
      50.f * u::m,
      terrain::TerrainGenerationProfile::Research);
  }

  SurveyImage sheet (const WorldSurvey& bank,
                     int value,
                     Source source = Source::evolution) {
    return bank.record (source, [=] (auto out) {
      std::ranges::fill (out, terrain::surface_elevation_point (5.f * u::m));
      out.back () = terrain::surface_elevation_point (value * u::m);
    });
  }
}

MOPPE_TEST (the_survey_bank_skips_work_and_recycles_only_the_last_read) {
  using namespace moppe::tests::survey;
  WorldSurvey bank (recipe (4096));
  MOPPE_CHECK (bank.side () == 256);
  std::array<SurveyImage, 4> pinned;
  for (int i = 0; i < 4; ++i) {
    pinned[i] = sheet (bank, 120 + i);
    MOPPE_CHECK (pinned[i] != nullptr);
    MOPPE_CHECK (pinned[i]->heights.size () == 256 * 256);
    MOPPE_CHECK (pinned[i]->period == 10000.f * u::m);
    MOPPE_CHECK (pinned[i]->low == pinned[i]->heights.front ());
    MOPPE_CHECK (pinned[i]->high == pinned[i]->heights.back ());
  }
  bool read = false;
  MOPPE_CHECK (!bank.record (Source::evolution, [&] (auto) { read = true; }));
  MOPPE_CHECK (!read);
  auto extra = pinned[1];
  pinned[1].reset ();
  MOPPE_CHECK (!sheet (bank, 138));
  extra.reset ();
  auto fifth = sheet (bank, 138);
  MOPPE_CHECK (fifth && terrain::surface_elevation_value (fifth->high) == 138);
  MOPPE_CHECK (terrain::surface_elevation_value (pinned[3]->high) == 123);
}

MOPPE_TEST (a_survey_can_outlive_its_world_builder) {
  using namespace moppe::tests::survey;
  SurveyImage held;
  std::thread worker ([&] {
    WorldSurvey bank (recipe ());
    held = sheet (bank, 181);
  });
  worker.join ();
  MOPPE_CHECK (held->side == 128);
  MOPPE_CHECK (terrain::surface_elevation_value (held->heights.back ()) == 181);
  MOPPE_CHECK (held->high == held->heights.back ());
}

MOPPE_TEST (the_survey_skips_old_publications_but_finishes_the_current_blend) {
  using namespace moppe::tests::survey;
  WorldSurvey bank (recipe ());
  SurveyPlayback view;
  MOPPE_CHECK (view.frame ({}, {}).side == 0);
  auto coast = bank.sketch ();
  const auto a = view.frame (coast, {});
  MOPPE_CHECK (a.before.data () == a.after.data () && a.side == 128);
  const auto b = view.frame (sheet (bank, 440), .18f * u::s);
  MOPPE_CHECK (a.revision < b.revision && b.weight == blend_weight_t {});
  auto c = view.frame (sheet (bank, 700), .31f * u::s);
  MOPPE_CHECK (c.revision == b.revision);
  MOPPE_CHECK (c.after.data () == b.after.data ());
  MOPPE_CHECK_NEAR (c.weight.numerical_value_in (one), .5f, .001f);
  auto final = sheet (bank, 1200, Source::surface);
  const auto d = view.frame (final, .5f * u::s);
  MOPPE_CHECK (d.before.data () == b.after.data ());
  MOPPE_CHECK (d.after.data () == final->heights.data ());
  MOPPE_CHECK (d.revision > c.revision);
  const auto e = view.frame (final, 1.26f * u::s);
  MOPPE_CHECK (view.from == final && view.to == final);
  MOPPE_CHECK (e.weight == 1.f * blend_weight[one]);
  MOPPE_CHECK (e.revision == d.revision);
  MOPPE_CHECK (e.bearing != d.bearing);
  view = {};
  MOPPE_CHECK (!view.from && !view.to);
  const auto hit = view.frame (final, {});
  MOPPE_CHECK (hit.before.data () == hit.after.data ());
  MOPPE_CHECK (hit.weight == 1.f * blend_weight[one]);
}

MOPPE_TEST (survey_relief_does_not_overshoot_a_rising_mountain) {
  const render::Survey view { .before_gain = 8.f * scale_factor[one],
                              .after_gain = .25f * scale_factor[one],
                              .weight = .5f * blend_weight[one] };
  const auto relief = view.relief ();
  const auto weight = relief.weight.numerical_value_in (one);
  // One sheet exaggerates its 5 m coastline, one scales a 1200 m peak
  // down. Halfway between them the model must stand (40 + 300) / 2 m.
  const meters_t model = ((1.f - weight) * 5.f + weight * 1200.f) * u::m *
                         relief.gain.numerical_value_in (one);
  MOPPE_CHECK_NEAR (meters_value (model), 170.f, .001f);
}
