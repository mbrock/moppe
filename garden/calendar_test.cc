#include "calendar.hh"
#include "projects.hh"
#include "view.hh"

#include <tests/test.hh>

namespace moppe::garden {
  namespace {
    MOPPE_TEST (local_plot_growing_season_handles_short_months) {
      auto phase = [] (const char* civil) {
        return iso (Season (date_from (civil), -38.f * u::deg).phase);
      };
      MOPPE_CHECK (phase ("2023-08-31") == "2024-02-29");
      MOPPE_CHECK (phase ("2024-08-31") == "2025-02-28");
      MOPPE_CHECK (phase ("2024-02-29") == "2024-08-29");
      MOPPE_CHECK (phase ("2024-12-31") == "2025-06-30");
      MOPPE_CHECK (phase ("2024-11-01") == "2025-05-01");
      const auto date = date_from ("2024-08-31");
      MOPPE_CHECK (Season (date, 52.f * u::deg).phase == date);
    }

    MOPPE_TEST (local_plot_southern_calendar_keeps_civil_sun) {
      PlotForm draft;
      draft.latitude = "-35.2";
      draft.longitude = "149.4";
      draft.clock = "10";
      const auto s = draft.preview ();
      const auto june = date_from ("2026-06-21");
      const auto december = date_from ("2026-12-21");
      View view;
      view.date (s, june);
      MOPPE_CHECK (!view.visibility.foliage && view.day == june);
      view.date (s, december);
      MOPPE_CHECK (view.visibility.foliage && view.day == december);
      MOPPE_CHECK (SunDay (s, june).daylight () <
                   SunDay (s, december).daylight ());
      const auto tree = Plan {
        { Proposal::make (Kind::fruit, plan_position (10, 10)) }
      }.shadows (s);
      Shade world;
      const auto study = study_light (
        s, world, tree, plan_position (10.62f, 10), view.day, view.visibility);
      MOPPE_CHECK (study.today.sky == study.months[11].sky);
      for (unsigned m = 1; m <= 12; ++m) {
        const auto day = study_date (june, m);
        const SunDay rays (s, day);
        const bool leaves = m <= 4 || m >= 11;
        MOPPE_CHECK (Season (day, s.latitude).in_leaf () == leaves);
        MOPPE_CHECK (
          study.months[m - 1].direct () ==
          rays.at (world, study.sensor, { .foliage = leaves }, &tree));
      }
    }

    MOPPE_TEST (local_plot_fixed_clock_label) {
      MOPPE_CHECK (clock_label ({}) == "Rīga time");
      MOPPE_CHECK (clock_label ({ 0.f * si::hour }) == "UTC");
      MOPPE_CHECK (clock_label ({ 5.75f * si::hour }) == "UTC+05:45");
      MOPPE_CHECK (clock_label ({ -.5f * si::hour }) == "UTC-00:30");
      MOPPE_CHECK (clock_label ({ 10.f * si::hour }) == "UTC+10:00");
    }
  }
}
