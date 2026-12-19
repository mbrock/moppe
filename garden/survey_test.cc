#include "existing.hh"
#include "levels.hh"
#include "person.hh"
#include "plot.hh"
#include "print_site.hh"
#include "projects.hh"
#include "rain.hh"
#include "test_project.hh"
#include "view.hh"
#include "yard.hh"

#include <tests/test.hh>

#include <cmath>
#include <fstream>

namespace moppe::garden {
  namespace {
    using u::m;

    // An asymmetric ridge in the middle of a small, otherwise flat tile.
    // These are the same little-endian records as survey/source.py.
    void ridge_file (fs::path file, int side, meters_t pitch, meters_t height) {
      std::ofstream out (file, std::ios::binary);
      auto write = [&] (auto value) {
        out.write (reinterpret_cast<const char*> (&value), sizeof value);
      };
      write (side);
      write (side);
      write (meters_value (12.f * m - (side / 2) * pitch));
      write (meters_value (16.f * m - (side / 2) * pitch));
      write (meters_value (pitch));
      for (int z = 0; z < side; ++z)
        for (int x = 0; x < side; ++x)
          write (x == side / 2 && z == side / 2 ? meters_value (height) : 0.f);
    }

    fs::path terrain_pack (const Survey& site,
                           std::string name,
                           meters_t height = 2.f * m,
                           int east = 123000,
                           std::string vertical = "RH 2000") {
      const auto dir = site.directory / "surveys" / name;
      fs::create_directories (dir);
      std::ofstream (dir / "survey.txt")
        << "MOPPE_SURVEY 1\norigin " << east
        << " 6500000 40.5\n"
           "grid close\ngrid far\nepsg 3011\nhorizontal SWEREF 99 18 00\n"
           "vertical "
        << vertical << "\ncredit Field team\nnote Prior to grading\n";
      ridge_file (dir / "close.height", 41, 1.f * m, height);
      ridge_file (dir / "far.height", 31, 2.f * m, {});
      return dir;
    }

    MOPPE_TEST (a_long_sightline_needs_ground_past_every_edge) {
      ScratchLayouts root;
      auto s = PlotForm {}.create (root.directory);
      View v { .mode = Mode::walk };
      const auto small = v.haze (s);
      const auto centre = s.parcel.bounds ().centre ();
      s.ground.emplace_back (
        Grid { .first = centre - plan_displacement (3200.f * m, 3800.f * m),
               .spacing = 20.f * m,
               .width = 361,
               .height = 381 });
      MOPPE_CHECK (v.haze (s) == 1.75f / (3200.f * m));
      s.ground.back ().height = 221;
      MOPPE_CHECK (v.haze (s) == small);
      v.mode = Mode::plan;
      MOPPE_CHECK (v.haze (s) == attenuation_t {});
      v.mode = Mode::orbit;
      v.distance = 500.f * m;
      MOPPE_CHECK (v.haze (s) < small);
    }

    MOPPE_TEST (wide_gardens_use_the_long_axis_of_the_sheet) {
      Survey s;
      auto frame = [&] (int w, int d) {
        s.parcel = Parcel ({ plan_position (0, 0),
                             plan_position (w, 0),
                             plan_position (w, d),
                             plan_position (0, d) },
                           plan_position (3, 0));
        return sheets::Plot (s);
      };
      auto wide = frame (62, 46);
      MOPPE_CHECK (wide.north_right && wide.denominator == 250);
      auto p = wide.at (plan_position (31, 23));
      auto east = wide.at (plan_position (32, 23));
      auto north = wide.at (plan_position (31, 22));
      MOPPE_CHECK (north.x == p.x + 4 && north.y == p.y);
      MOPPE_CHECK (east.x == p.x && east.y == p.y + 4);
      auto narrow = frame (46, 62);
      MOPPE_CHECK (!narrow.north_right && narrow.denominator == 250);
      MOPPE_CHECK (!frame (32, 28).north_right);
    }

    MOPPE_TEST (survey_project_keeps_plans_features_and_registration) {
      ScratchLayouts root;
      auto bare = PlotForm { .clock = "stockholm" }.create (root.directory);
      auto post = Proposal::make (Kind::post, plan_position (6, 8));
      Plan { { post } }.save (bare, existing_file (bare));
      auto plan_file = bare.directory.parent_path () / "design.garden";
      auto bed = Proposal::make (Kind::bed, plan_position (12, 16));
      Plan { { bed } }.save (bare, plan_file);
      auto original = LocalProject::read (bare.directory);
      auto dir = terrain_pack (bare, "early");
      std::ofstream (dir / "notes.txt") << "Not a model file";
      std::ofstream (dir / "sources.txt") << "Derived from a field survey";
      std::ofstream (dir / "features.txt") << "7 13 Orchid bank\n";
      std::ofstream (dir / "trees.txt") << "9 7 11 2 3 .3 spruce 1\n";
      std::ofstream (dir / "catchments.txt") << "8 12 6 4 3.2 0 Cabin\n";
      const auto site = original.use_survey ("early");
      MOPPE_CHECK (site.plot_id == bare.plot_id);
      MOPPE_CHECK (site.managed () && !site.planar ());
      MOPPE_CHECK (site.assets () == dir && site.ground.size () == 2);
      MOPPE_CHECK (site.source.note == "Prior to grading");
      MOPPE_CHECK (site.source.grid_columns () == "easting_3011,northing_3011");
      MOPPE_CHECK (site.source.level_column ("soil") == "soil_m_RH_2000");
      MOPPE_CHECK (site.level (bed.at) == 2.f * m);
      MOPPE_CHECK (site.elevation (bed.at) == 42.5f * m);
      auto at = site.coordinates (bed.at);
      MOPPE_CHECK (at.east == 123012. * m && at.north == 6499984. * m);
      MOPPE_CHECK (Plan::read (site, plan_file).items[0] == bed);
      MOPPE_CHECK (site.hardscape.size () == 1 && site.hardscape[0] == post);
      MOPPE_CHECK (site.trees.size () == 1 && site.trees[0].evergreen ());
      MOPPE_CHECK (site.marks[0].name == "Orchid bank");
      MOPPE_CHECK (roof_count (site, {}) == 1 && site.buildings.empty ());
      auto butt = Proposal::make (Kind::barrel, plan_position (9, 15));
      auto rain = catchment (site, butt, {});
      MOPPE_CHECK (rain.roof == "Cabin" && rain.area == 24 * u::m2);
      MOPPE_CHECK (rain.run == 1 * m && y_of (rain.eave) == 3.2f * m);
      auto first = LocalProject::read (site.directory);
      MOPPE_CHECK (!first.plot.contains ("slope"));
      auto other = first.duplicate (root.directory, "Cottage");
      MOPPE_CHECK (other.source.revision == "early");
      MOPPE_CHECK (!fs::exists (other.assets () / "notes.txt"));
      MOPPE_CHECK (fs::exists (other.assets () / "sources.txt"));
      MOPPE_CHECK (other.plot_id != site.plot_id);
      auto form = first.form ();
      form.name = "A hillside";
      first.revise (form);
      terrain_pack (site, "late", 1.25f * m);
      auto next = LocalProject::read (site.directory).use_survey ("late");
      MOPPE_CHECK (next.level (bed.at) == 1.25f * m);
      MOPPE_CHECK (next.name == form.name && next.plot_id == bare.plot_id);
      MOPPE_CHECK (Plan::read (next, plan_file).items[0] == bed);
      MOPPE_CHECK (fs::exists (dir / "close.height"));
      MOPPE_CHECK (Survey::load (other.directory).level (bed.at) == 2.f * m);
    }

    MOPPE_TEST (survey_awnings_lift_for_the_cursor_and_travel_with_a_copy) {
      ScratchLayouts root;
      auto s = PlotForm {}.create (root.directory);
      auto path = terrain_pack (s, "porch");
      auto panel = [&] (const char* file, meters_t y) {
        std::ofstream out (path / file, std::ios::binary);
        auto write = [&] (auto value) {
          out.write (reinterpret_cast<const char*> (&value), sizeof value);
        };
        write (3u);
        write (3u);
        for (auto v : { plan_position (6, 6),
                        plan_position (8, 6),
                        plan_position (6, 8) }) {
          render::Vertex vertex {};
          vertex.px = meters_value (x_of (v));
          vertex.py = meters_value (y);
          vertex.pz = meters_value (z_of (v));
          vertex.ny = 1;
          out.write (reinterpret_cast<const char*> (&vertex),
                     offsetof (render::Vertex, lit));
        }
        for (unsigned i = 0; i < 3; ++i)
          write (i);
      };
      panel ("places-roof.mesh", 3.f * m);
      panel ("places-cloth.mesh", 3.25f * m);
      panel ("places-summer.mesh", 3.5f * m);
      {
        std::ofstream rgb (path / "street.rgb", std::ios::binary);
        const char pixel[11] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 2, 3 };
        rgb.write (pixel, sizeof pixel);
      }
      auto site = LocalProject::read (s.directory).use_survey ("porch");
      MOPPE_CHECK (site.source.can_lift_roofs () && site.places.empty ());
      MOPPE_CHECK (site.source.atlas == "street");
      Shade world;
      auto parts = prepare_site (site, world);
      MOPPE_CHECK (parts.size () == 2 && parts[0].roof);
      MOPPE_CHECK (parts[1].mesh.runs.front ().state.glass);
      auto here = plan_position (6.5f, 6.5f);
      const auto down = unit_direction (Vec3 (0, -1, 0));
      auto high = at_height (here, 5.f * m);
      MOPPE_CHECK (world.pick (high, down).distance == 2.f * m);
      MOPPE_CHECK (world.pick (high, down, { .lift_roofs = true }).kind ==
                   Block::clear);
      MOPPE_CHECK (!world.lit (
        at_height (here, 1.f * m), unit_direction (Vec3 (0, 1, 0)), {}));
      auto replica = LocalProject::read (s.directory)
                       .duplicate (root.directory, "Porch copy");
      MOPPE_CHECK (fs::exists (replica.assets () / "places-summer.mesh"));
      MOPPE_CHECK (fs::exists (replica.assets () / "street.rgb"));
      MOPPE_CHECK (yard_meshes (replica).size () == parts.size ());
      fs::rename (path / "street.rgb", path / "places.rgb");
      MOPPE_CHECK (Survey::load (s.directory).source.atlas == "places");
    }

    MOPPE_TEST (survey_project_rejects_bad_or_incompatible_revisions) {
      ScratchLayouts root;
      auto s = PlotForm {}.create (root.directory);
      terrain_pack (s, "base");
      LocalProject::read (s.directory).use_survey ("base");
      auto source = LocalProject::read (s.directory);
      auto rejects = [&] (std::string name) {
        try {
          source.use_survey (name);
        } catch (const std::exception&) {
          return LocalProject::read (s.directory).plot == source.plot;
        }
        return false;
      };
      MOPPE_CHECK (rejects ("../base") && rejects ("absent"));
      auto reserved = terrain_pack (s, "reserved");
      std::ofstream (reserved / "survey.txt", std::ios::app) << "grid Drone\n";
      fs::copy_file (reserved / "far.height", reserved / "Drone.height");
      MOPPE_CHECK (rejects ("reserved"));
      terrain_pack (s, "shifted", 2.f * m, 123001);
      MOPPE_CHECK (rejects ("shifted"));
      terrain_pack (s, "datum", 2.f * m, 123000, "RH 70");
      MOPPE_CHECK (rejects ("datum"));
      auto dir = terrain_pack (s, "truncated");
      std::ofstream (dir / "close.height") << "invalid";
      MOPPE_CHECK (rejects ("truncated"));
      dir = terrain_pack (s, "hole");
      ridge_file (dir / "close.height", 19, 1.f * m, {});
      MOPPE_CHECK (rejects ("hole"));
      dir = terrain_pack (s, "seam");
      {
        std::fstream grid (dir / "close.height",
                           std::ios::in | std::ios::out | std::ios::binary);
        const float mismatch = .12f;
        grid.seekp (20 + 4 * 3);
        grid.write (reinterpret_cast<const char*> (&mismatch), sizeof mismatch);
      }
      MOPPE_CHECK (rejects ("seam"));
      dir = terrain_pack (s, "ratio");
      ridge_file (dir / "close.height", 31, 4.f * m / 3, 1.f * m);
      MOPPE_CHECK (rejects ("ratio"));
      dir = terrain_pack (s, "mesh");
      std::ofstream (dir / "street.mesh") << "invalid";
      MOPPE_CHECK (rejects ("mesh"));
      dir = terrain_pack (s, "doorway");
      std::ofstream (dir / "places.txt") << "door 7 9 8 9 0 2 0 2 Hall\n";
      MOPPE_CHECK (rejects ("doorway"));
      dir = terrain_pack (s, "missing-leaf");
      std::ofstream (dir / "places.txt") << "door 7 9 8 9 0 2 -90 1 Hall\n";
      MOPPE_CHECK (rejects ("missing-leaf"));
      dir = terrain_pack (s, "stairs");
      std::ofstream (dir / "places.txt")
        << "room 6 8 14 8 6 0\nloft 6 8 14 8 6 3\n"
           "stairs 8 8 10 8 2 0 2 8.5 6 9.5 6\n";
      MOPPE_CHECK (rejects ("stairs"));
      dir = terrain_pack (s, "untextured");
      std::ofstream (dir / "places-roof.mesh");
      MOPPE_CHECK (rejects ("untextured"));
      dir = terrain_pack (s, "mask");
      std::ofstream (dir / "turf.mask") << "bad size";
      MOPPE_CHECK (rejects ("mask"));
      dir = terrain_pack (s, "offsite");
      std::ofstream (dir / "places.txt") << "floor 10 5 12 5 82 0.3\n";
      MOPPE_CHECK (rejects ("offsite"));
      dir = terrain_pack (s, "design");
      std::ofstream (dir / "places.txt") << "solid 2 6 10 6 4 0 3\n";
      auto bed = Proposal::make (Kind::bed, plan_position (6, 6));
      Layouts layouts (s.directory.parent_path () / "design.garden");
      layouts.create (source.site, { { bed } }, "Spring");
      MOPPE_CHECK (rejects ("design"));
    }

    MOPPE_TEST (survey_edit_preview_is_read_only_until_saved) {
      ScratchLayouts root;
      auto s = PlotForm {}.create (root.directory);
      auto initial = LocalProject::read (s.directory);
      MOPPE_CHECK (initial.revisions ().empty ());
      terrain_pack (s, "spring");
      terrain_pack (s, ".staging");
      fs::create_directory (s.directory / "surveys" / "empty");
      terrain_pack (s, "autumn", 1.65f * m);
      auto choices = initial.revisions ();
      MOPPE_CHECK (choices.size () == 2 && choices.front () == "autumn" &&
                   choices.back () == "spring");
      auto form = initial.form ();
      form.revision = choices.front ();
      auto next = initial.preview (form);
      MOPPE_CHECK (next.level (plan_position (12, 16)) == 1.65f * m);
      MOPPE_CHECK (Survey::load (s.directory).planar ());
      form.name = "Hill";
      initial.revise (form);
      auto project = LocalProject::read (s.directory);
      MOPPE_CHECK (project.site.name == form.name);
      MOPPE_CHECK (project.form ().revision == form.revision);
      form.revision = "spring";
      auto trial = project.preview (form);
      MOPPE_CHECK (trial.level (plan_position (12, 16)) == 2.f * m);
      MOPPE_CHECK (LocalProject::read (s.directory).plot == project.plot);
      project.revise (form);
      MOPPE_CHECK (Survey::load (s.directory).source.revision == "spring");
    }

    MOPPE_TEST (survey_deck_carries_the_walker_and_preserves_soil) {
      ScratchLayouts root;
      auto s = PlotForm {}.create (root.directory);
      auto dir = terrain_pack (s, "house");
      std::ofstream (dir / "places.txt") << "floor 4 5 12 5 4 0.18\n";
      std::ofstream (dir / "trees.txt") << "4 17 20 3 2 .3 pine 0\n";
      std::string mask (41 * 41, '\1');
      mask[9 * 41 + 16] = '\0';
      mask[8 * 41 + 16] = '\2';
      mask[7 * 41 + 16] = '\3';
      std::ofstream (dir / "turf.mask", std::ios::binary) << mask;
      std::ofstream (s.directory / "plot.txt", std::ios::app)
        << "arrival -17 -7 12.5\n";
      s = LocalProject::read (s.directory).use_survey ("house");
      const auto centre = plan_position (8, 5);
      MOPPE_CHECK (s.level (centre) == meters_t {});
      MOPPE_CHECK (s.walking_level (centre) == .18f * m);
      MOPPE_CHECK (s.clear (centre, .4f * m));
      using Grass = game::lawn::Cover;
      MOPPE_CHECK (s.grass (centre) == Grass::bare);
      MOPPE_CHECK (s.grass (plan_position (8, 4)) == Grass::rough);
      MOPPE_CHECK (s.grass (plan_position (8, 3)) == Grass::stubble);
      MOPPE_CHECK (s.grass (plan_position (8, 2)) == Grass::lawn);
      MOPPE_CHECK (s.grass (plan_position (-11, 5)) == Grass::bare);
      MOPPE_CHECK (!Proposal::make (Kind::bed, centre).on_clear_ground (s));
      const auto& pine = s.trees.at (0);
      MOPPE_CHECK (pine.evergreen ());
      const auto low = crowns (pine).front ();
      MOPPE_CHECK (y_of (low.centre) - y_of (low.radii) > 10.f * m);
      View view;
      view.go (s, Mode::garden);
      MOPPE_CHECK (view.heading == -17.f * u::deg &&
                   view.distance == 12.5f * m);
      MOPPE_CHECK (view.pitch == -7.f * u::deg && view.target == s.start);
      view.go (s, Mode::walk);
      view.target = centre;
      auto frame = view.frame (s, 900, 600);
      MOPPE_CHECK_NEAR (meters_value (y_of (frame.eye)), 1.8f, .001f);
      Gardener walker (s);
      walker.load (plan_position (8, 10), {}, {});
      MOPPE_CHECK (walker.walk (centre));
      for (int i = 0; i < 480; ++i)
        walker.advance (1.f / 60 * u::s, {});
      MOPPE_CHECK (length (plan (walker.feet ()) - centre) < .35f * m);
      MOPPE_CHECK_NEAR (meters_value (y_of (walker.feet ())), .18f, .015f);
      auto other =
        LocalProject::read (s.directory).duplicate (root.directory, "Deck");
      MOPPE_CHECK (other.arrival && other.turf == s.turf);
      MOPPE_CHECK (other.walking_level (centre) == s.walking_level (centre));
    }

    MOPPE_TEST (survey_heights_match_picking_profiles_shade_and_mesh) {
      ScratchLayouts root;
      auto s = PlotForm {}.create (root.directory);
      terrain_pack (s, "test");
      s = LocalProject::read (s.directory).use_survey ("test");
      const auto ridge = plan_position (12, 16);
      auto at = plan_position (12.25f, 16.25f);
      MOPPE_CHECK (s.level (at) == 1.f * m);
      auto profile =
        section (s, plan_position (-4, 16), plan_position (22, 16));
      MOPPE_CHECK (profile.high == s.elevation (ridge));
      auto eye = at_height (plan_position (-80, 16), 1.5f * m);
      auto ray = unit_direction (Vec3 (1, 0, 0));
      auto first = s.pick (eye, ray);
      MOPPE_CHECK (first && length (plan (*first) -
                                    plan_position (11.75f, 16)) < .0001f * m);
      MOPPE_CHECK (!s.pick (eye, -ray));
      auto from = at_height (plan_position (-120, -110), 220.f * m);
      auto hit = s.pick (from, direction_of (s.on_ground (ridge) - from));
      MOPPE_CHECK (hit && length (plan (*hit) - ridge) < .001f * m);
      auto tile = plot_land (s, nullptr, 0, LandCover::mapped);
      auto ring = plot_land (s, nullptr, 1);
      MOPPE_CHECK (tile.indices.size () == 40 * 40 * 6);
      MOPPE_CHECK (ring.indices.size () == (30 * 30 - 20 * 20) * 6);
      MOPPE_CHECK (tile.vertices[20 * 41 + 20].py == 2.f);
      MOPPE_CHECK (tile.vertices.front ().px == -8.f);
      MOPPE_CHECK (tile.vertices.back ().u == 1.f);
      Shade shade;
      shade.surroundings (s);
      shade.index ();
      auto light = unit_direction (normalized (Vec3 (1, .15f, 0)));
      auto sensor = s.on_ground (plan_position (9, 16.2f), .35f * m);
      auto block = shade.first (sensor, light, {});
      MOPPE_CHECK (block.kind == Block::ground);
      auto shadow = s.pick (sensor, light);
      auto expected = moved (sensor, along (light, block.distance));
      MOPPE_CHECK (shadow &&
                   length (plan (*shadow) - plan (expected)) < .0001f * m);
      spatial::Footprint area {
        spatial::PlanFrame::rotated (ridge, 27.f * u::deg), 5.f * m, 3.f * m
      };
      auto mesh = drape_picture (s, area, .75f * opacity[one], nullptr);
      MOPPE_CHECK (!mesh.indices.empty () && mesh.runs.front ().state.blend);
      MOPPE_CHECK (!mesh.runs.front ().state.depth_write);
      for (auto v : mesh.vertices) {
        MOPPE_CHECK (v.u >= 0 && v.u <= 1 && v.v >= 0 && v.v <= 1);
        auto p = plan_position (v.px, v.pz);
        MOPPE_CHECK_NEAR (v.py, meters_value (s.level (p)) + .008f, .0001f);
      }
    }
  }
}
