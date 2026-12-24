#include "calendar.hh"
#include "projects.hh"
#include "view.hh"

#include <tests/test.hh>

namespace moppe::garden {
  namespace {
    MOPPE_TEST (stockholm_clock_tracks_the_local_transition_hours) {
      PlotForm form;
      form.clock = "Stockholm";
      const auto s = form.preview ();
      MOPPE_CHECK (clock_label (s.clock) == "Stockholm time");
      MOPPE_CHECK (clock_name (s.clock) == "stockholm");
      auto check = [&] (const char* day, hours_t hour, hours_t expected) {
        MOPPE_CHECK (s.clock.offset (date_from (day), hour) == expected);
      };
      check ("2026-03-29", 1.99f * si::hour, 1.f * si::hour);
      check ("2026-03-29", 2.f * si::hour, 2.f * si::hour);
      check ("2026-06-21", 12.f * si::hour, 2.f * si::hour);
      check ("2026-10-25", 2.99f * si::hour, 2.f * si::hour);
      check ("2026-10-25", 3.f * si::hour, 1.f * si::hour);
      check ("2026-12-24", 12.f * si::hour, 1.f * si::hour);
      MOPPE_CHECK (clock_name (civil_clock ("-3,5")) == "-3.5");
    }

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

    MOPPE_TEST (changing_seasons_on_foot_keeps_the_clock_and_restores_snow) {
      PlotForm form;
      form.latitude = "59.7";
      const auto site = form.preview ();
      View view;
      view.mode = Mode::garden;
      view.christmas = true;
      view.hour = 16.f * si::hour;
      for (const auto month : { 12u, 4u, 6u, 10u, 12u }) {
        view.date (site, study_date (view.day, month));
        MOPPE_CHECK (view.hour == 16.f * si::hour);
        MOPPE_CHECK (view.snow (Season (view.day, site.latitude).month ()) ==
                     (month == 12));
        MOPPE_CHECK (view.visibility.foliage == (month == 6 || month == 10));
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
