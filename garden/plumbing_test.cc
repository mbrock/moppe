#include "access.hh"
#include "arrangement.hh"
#include "existing.hh"
#include "person.hh"
#include "print.hh"
#include "projects.hh"
#include "schedule.hh"
#include "test_project.hh"

#include <tests/test.hh>

#include <fstream>

#ifdef MOPPE_PROFILE_ALLOCATIONS
#include <nxtrt/alloc_trace.hpp>
#endif

namespace moppe::garden {
  namespace {
    using u::m;
    namespace flow = game::irrigation;
    using Act = flow::Action;

    MOPPE_TEST (local_plot_hose_chooses_a_reachable_coupling) {
      auto site = PlotForm {}.preview ();
      site.walls.push_back ({ plan_position (10, 0), plan_position (10, 32) });
      auto tap = Proposal::make (Kind::post, plan_position (8, 10));
      auto other = Proposal::make (Kind::post, plan_position (21, 10));
      auto bed = Proposal::make (Kind::bed, plan_position (12, 12));
      auto second = Proposal::make (Kind::bed, plan_position (4, 12));
      Plan layout { { tap, other, bed, second }, 7.f * m };
      auto w = installation (site, layout);
      Access paths;
      paths.layout (site, layout);
      MOPPE_CHECK (paths.measure_taps (site, w));
#ifdef MOPPE_PROFILE_ALLOCATIONS
      const auto before = nxtrt::alloc_trace::snapshot ();
      MOPPE_CHECK (paths.measure_taps (site, w));
      MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == before.calls);
#endif
      auto right = paths.to (bed.at, &bed);
      auto left = paths.to (second.at, &second);
      MOPPE_CHECK (right && right->tap == 1 && right->edge);
      MOPPE_CHECK (left && left->tap == 0 && left->edge);
      MOPPE_CHECK (x_of (right->line.front ()) > 20.f * m);
      MOPPE_CHECK (x_of (left->line.front ()) < 10.f * m);
      MOPPE_CHECK (*nearest_tap (w, bed.at) < w.service.reach ());
      MOPPE_CHECK (right->distance > w.service.reach ());
      Schedule report (site, {}, layout, w, bed.at);
      MOPPE_CHECK (report.rows.size () == 4);
      MOPPE_CHECK (report.rows[2].id == "3");
      MOPPE_CHECK (report.rows[2].tap == right->distance);
      MOPPE_CHECK (report.rows[3].tap == left->distance);
      MOPPE_CHECK (report.to_pin &&
                   report.rows[2].gate == report.to_pin->distance);
      MOPPE_CHECK (!report.rows[3].gate);
      MOPPE_CHECK (report.reach.covered == 1);
      auto study = paths.beds (site, {}, layout);
      study.assess (w.service);
      MOPPE_CHECK (study.beds.size () == 2 && study.covered == 1);
      MOPPE_CHECK (study.blocked == 0 && study.furthest == right->distance);
      auto fitting = study.fitting_length ();
      MOPPE_CHECK (fitting && *fitting > 7.f * m && *fitting <= 12.f * m);
      w.service.hose_length = *fitting - 1.f * m;
      study.assess (w.service);
      MOPPE_CHECK (study.covered == 1);
      w.service.hose_length = 12.f * m;
      study.assess (w.service);
      MOPPE_CHECK (study.covered == 2);
      w.service.sink = 1;
      MOPPE_CHECK (paths.measure_taps (site, w));
      MOPPE_CHECK (!paths.to (bed.at, &bed));
      study = paths.beds (site, {}, layout);
      study.assess (w.service);
      MOPPE_CHECK (study.covered == 1 && study.blocked == 1);
      MOPPE_CHECK (!study.fitting_length ());
      MOPPE_CHECK (!paths.measure_taps (site, {}));
      MOPPE_CHECK (!paths.start () && !paths.to (second.at, &second));
      MOPPE_CHECK (paths.measure (site.spawn ()));
      MOPPE_CHECK (paths.to (bed.at, &bed) && !paths.to (bed.at, &bed)->tap);
    }

    MOPPE_TEST (local_plot_hose_does_not_count_sowings_as_new_beds) {
      auto site = PlotForm {}.preview ();
      auto tap = Proposal::make (Kind::post, plan_position (4, 8));
      Bed bed {
        site.on_ground (plan_position (8, 8), .5f * m), 2.f * m, 1.f * m, {}
      };
      auto crop = Proposal::measured (site, bed);
      crop.crop = Crop::tomatoes;
      Plan layout { { tap, crop } };
      auto w = installation (site, layout);
      Access paths;
      paths.layout (site, layout);
      MOPPE_CHECK (paths.measure_taps (site, w));
      auto study = paths.beds (site, { &bed, 1 }, layout);
      study.assess (w.service);
      MOPPE_CHECK (study.beds.size () == 1 && study.covered == 1);
      MOPPE_CHECK (study.beds.front ().soil == bed.soil);
      w.service.hose_length = study.furthest + .5f * m;
      study.assess (w.service);
      MOPPE_CHECK (!study.covered && !study.blocked);
    }

    MOPPE_TEST (local_plot_fixed_and_layout_hose_posts_share_one_service) {
      ScratchLayouts root;
      auto base = PlotForm {}.create (root.directory);
      const auto design = base.directory.parent_path () / "design.garden";
      auto tap = Proposal::make (Kind::post, plan_position (10, 4));
      tap.angle = 90.f * u::deg;
      tap.label = "North wall";
      Plan shared { { tap }, 12.f * m };
      shared.save (base, existing_file (base));
      auto site = Survey::load (base.directory);
      MOPPE_CHECK (!site.yard.water.installed ());
      auto fixed = installation (site, {});
      MOPPE_CHECK (fixed.taps ().size () == 1 && fixed.installed ());
      MOPPE_CHECK (fixed.service.hose_length == 12.f * m);
      MOPPE_CHECK (!fixed.service.street_main && !fixed.service.sink);
      MOPPE_CHECK (departures (fixed).size () == 2);
      MOPPE_CHECK (fixtures (fixed, false).size () == 2);
      auto start = Start { Station::tap_a }.point (site, fixed);
      MOPPE_CHECK (x_of (start) < 9.3f * m);
      MOPPE_CHECK (z_of (start) > 4.2f * m);
      MOPPE_CHECK (nearest_tap (fixed, plan (fixed.taps ()[0].spout)) ==
                   meters_t {});

      Plan trial;
      trial.hose = 30.f * m;
      for (int i = 0; i < 3; ++i)
        trial.items.push_back (
          tap.placed (plan_position ((6 + 4 * i) * m, 14.f * m), false));
      MOPPE_CHECK (trial.valid_service (site));
      MOPPE_CHECK (trial.accepts (site, trial.items[1], 1));
      MOPPE_CHECK (
        !trial.accepts (site, tap.placed (plan_position (4, 17), false)));
      auto w = installation (site, trial);
      MOPPE_CHECK (w.taps ().size () == 4 && w.rack.at == fixed.rack.at);
      MOPPE_CHECK (w.service.hose_length == 30.f * m);
      MOPPE_CHECK (departures (w).size () == 5);
      trial.save (site, design);
      MOPPE_CHECK (Plan::read (site, design) == trial);
      auto copy = LocalProject::read (site.directory)
                    .duplicate (root.directory, "Copied pipes", 0);
      auto loaded =
        Plan::read (copy, copy.directory.parent_path () / "design.garden");
      MOPPE_CHECK (same_installation (installation (copy, loaded), w));

      auto extra = tap.placed (plan_position (5, 6), false);
      auto changed = base;
      shared.items.push_back (extra);
      install_existing (changed, shared);
      MOPPE_CHECK (new_conflict (base, changed, trial));
      MOPPE_CHECK (!trial.valid_service (changed));
      History history;
      Arrangement line (Kind::post);
      line.preview (site, trial, tap, plan_position (3, 3));
      MOPPE_CHECK (!line.pin ());
      MOPPE_CHECK (!line.apply (site, trial, tap, history));

      trial.hose = 4.f * m;
      bool refused = false;
      try {
        trial.save (site, design);
      } catch (const std::runtime_error&) {
        refused = true;
      }
      MOPPE_CHECK (refused && Plan::read (site, design).hose == 30.f * m);
    }

    MOPPE_TEST (local_plot_walk_to_a_new_post_and_water_an_actual_bed) {
      auto site = PlotForm {}.preview ();
      auto post = Proposal::make (Kind::post, plan_position (10, 16));
      auto bed = Proposal::make (Kind::bed, plan_position (10, 10));
      bed.crop = Crop::tomatoes;
      Plan plan { { post, bed }, 10.f * m };
      Shade world;
      world.surroundings (site);
      world.index ();
      auto proposed = plan.shadows (site);
      Gardener g (site);
      g.load (plan_position (10, 19), {}, {});
      MOPPE_CHECK (g.tasks ().empty ());
      g.proposals (plan);
      g.plantings (plan);
      MOPPE_CHECK (g.tasks ().size () == 2);
      const auto tick = [&] (flow::Input aim = {}) {
        constexpr auto dt = (1.f / 30) * u::s;
        auto move = g.advance (dt, {});
        g.flow (dt, aim, world, proposed);
        return !move.blocked;
      };
      auto visit = [&] (Act action) {
        auto id = flow::Control { action }.id ();
        if (!g.use (int (id)))
          return false;
        for (int i = 0; i < 360 && g.busy (); ++i)
          if (!tick ())
            return false;
        return !g.busy ();
      };
      MOPPE_CHECK (!visit (Act::raise_lid));
      MOPPE_CHECK (visit (Act::take_coil) && visit (Act::connect));
      MOPPE_CHECK (visit (Act::tap_on));
      MOPPE_CHECK (g.water ().armed () && g.water ().supply_open);
      MOPPE_CHECK (g.within_hose (bed.at));
      MOPPE_CHECK (!g.within_hose (plan_position (10, 2)));
      auto target = proposed.bed_at (bed.at);
      MOPPE_CHECK (target);
      for (int i = 0; i < 90; ++i)
        MOPPE_CHECK (tick ({ .aim = target->soil, .spray = true }));
      MOPPE_CHECK (g.watering ().on (*target) > .3f * Watering::litre);
      MOPPE_CHECK (g.planting (bed.at)->care () == Care::growing);
      plan.items[1].height = .42f * m;
      g.proposals (plan);
      MOPPE_CHECK (g.water ().armed ());
      plan.items[0].angle = 60.f * u::deg;
      g.proposals (plan);
      MOPPE_CHECK (!g.water ().carrying () && g.water ().drops.empty ());
      g.proposals ({});
      MOPPE_CHECK (!g.supply ().installed () && g.tasks ().empty ());
    }

    MOPPE_TEST (local_plot_prints_only_installed_taps) {
      ScratchLayouts root;
      auto site = PlotForm {}.preview ();
      Shade world;
      world.surroundings (site);
      world.index ();
      Plan plan;
      for (int i = 0; i <= 4; ++i) {
        if (i)
          plan.items.push_back (Proposal::make (
            Kind::post, plan_position (4.f * m, (4.f * i) * m)));
        if (i == 2 || i == 3)
          continue;
        auto sheets = print_design (site,
                                    world,
                                    plan,
                                    date_from ("2026-06-21"),
                                    {},
                                    "Water and walking",
                                    root.directory,
                                    fs::path (MOPPE_TEST_SOURCE_DIR) / "fonts");
        for (auto file : { sheets.a3, sheets.a4 }) {
          std::ifstream input (file, std::ios::binary);
          std::string bytes { std::istreambuf_iterator<char> (input), {} };
          MOPPE_CHECK (bytes.find (i ? "/Count 4 /Kids" : "/Count 3 /Kids") !=
                       std::string::npos);
        }
      }
    }
  }
}
