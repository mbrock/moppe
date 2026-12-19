#include "digger.hh"
#include "person.hh"
#include "yard.hh"

#include <moppe/environment.hh>
#include <moppe/shared/avatar.hh>
#include <tests/recording_renderer.hh>
#include <tests/test.hh>

namespace moppe::garden {
  namespace {
    using u::m;
    using Key = platform::Key;
    using Lever = game::SandLever;
    using Mouse = platform::PointerButton;

    Survey sandpit () {
      Survey s;
      s.places = { "playhouse", "digger" };
      s.parcel = Parcel ({ plan_position (-10, -10),
                           plan_position (10, -10),
                           plan_position (10, 10),
                           plan_position (-10, 10) },
                         plan_position (0, 10));
      s.ground.push_back ({ plan_position (-16, -16),
                            1.f * m,
                            33,
                            33,
                            std::vector<float> (33 * 33, .71f) });
      // The unadjusted asset datum differs from this survey by a metre.
      s.yard.sand.at = s.on_ground (plan_position (1, -3), 1.f * m);
      // The fixed stand remains an obstacle when the toy swivels. Include
      // the same four faces that the survey loader gives the walker.
      const auto pivot = game::sand::seat ({}, s.yard);
      const auto base = [&] (int side, int end) {
        return plan (
          pivot.world (displacement (side * .169f * m, {}, end * .177f * m)));
      };
      for (int i : { -1, 1 }) {
        s.walls.push_back ({ base (i, -1), base (i, 1) });
        s.walls.push_back ({ base (-1, i), base (1, i) });
      }
      return s;
    }

    struct DiggerVisit {
      Survey s = sandpit ();
      Gardener g { s };
      Digger toy;
      View v;

      DiggerVisit () {
        v.go (s, Mode::garden);
        g.load (plan_position (1, -1), v.heading, {});
        toy.load (s);
      }

      void tick (int count) {
        constexpr auto dt = (1.f / 30.f) * u::s;
        for (int i = 0; i < count; ++i) {
          v.elapsed += dt;
          auto step = g.advance (dt, {});
          MOPPE_CHECK (!step.blocked && !step.placed);
          v.target = plan (g.feet ());
          toy.advance (dt, g);
        }
      }

      void ride () {
        MOPPE_CHECK (toy.approach (g));
        tick (165);
        MOPPE_CHECK (toy.mounted () && !g.busy ());
        MOPPE_CHECK (toy.sand ().active && toy.sand ().digger.riding);
      }
    };

    MOPPE_TEST (garden_digger_preserves_planning_and_older_surveys) {
      DiggerVisit d;
      MOPPE_CHECK (d.toy.nearby (d.g));
      MOPPE_CHECK (d.toy.available (d.v, {}, d.g));
      MOPPE_CHECK (!d.toy.available (d.v, { .measuring = true }, d.g));
      MOPPE_CHECK (!d.toy.available (d.v, { .placing = Proposal {} }, d.g));
      d.v.water = true;
      MOPPE_CHECK (!d.toy.available (d.v, {}, d.g));
      d.v.water = false;
      d.v.go (d.s, Mode::plan);
      MOPPE_CHECK (!d.toy.available (d.v, {}, d.g));
      d.s.places.erase ("digger");
      Digger old;
      old.load (d.s);
      MOPPE_CHECK (!old.approach (d.g) && old.sand ().depth.empty ());
      MOPPE_CHECK (d.toy.approach (d.g));
      d.toy.cancel_approach ();
      d.g.cancel ();
      d.tick (60);
      MOPPE_CHECK (!d.toy.mounted () && !d.g.busy ());
      auto bed = Proposal::make (Kind::bed, plan_position (4, 2));
      MOPPE_CHECK (d.g.place (bed));
      MOPPE_CHECK (!d.toy.approach (d.g) && d.g.pending ());
    }

    MOPPE_TEST (garden_digger_walks_in_and_remounts_after_a_full_turn) {
      const auto* path = environment ("MOPPE_GARDEN_TEST_SITE");
      auto s = path ? Survey::load (path) : sandpit ();
      if (path) {
        Shade shade;
        yard (s, shade, nullptr);
      }
      Gardener g (s);
      View v;
      v.go (s, Mode::garden);
      g.load (path ? v.target : s.parcel.gate (), v.heading, {});
      Digger toy;
      toy.load (s);
      if (!s.places.contains ("digger")) {
        MOPPE_CHECK (!toy.approach (g));
        return;
      }
      const auto tick = [&] {
        constexpr auto dt = (1.f / 30.f) * u::s;
        MOPPE_CHECK (!g.advance (dt, {}).blocked);
        toy.advance (dt, g);
      };
      for (auto k : { Key::Left, Key::Right, Key::Left }) {
        MOPPE_CHECK (toy.approach (g));
        for (int i = 0; i < 36 * 30 && toy.approaching (); ++i)
          tick ();
        MOPPE_CHECK (toy.mounted ());
        for (int i = 0; i < 36; ++i)
          tick ();
        const auto yaw = toy.sand ().digger.yaw;
        toy.key (k, true);
        for (int i = 0; i < 48; ++i)
          tick ();
        MOPPE_CHECK (abs (toy.sand ().digger.yaw - yaw) > .6f * u::rad);
        toy.leave ();
        for (int i = 0; i < 36; ++i)
          tick ();
        MOPPE_CHECK (!toy.mounted ());
      }
    }

    MOPPE_TEST (garden_digger_seats_on_actual_terrain_and_returns_to_walk) {
      DiggerVisit d;
      d.v.heading = 170.f * u::deg;
      MOPPE_CHECK (d.toy.approach (d.g));
      for (int i = 0; i < 145; ++i) {
        d.tick (1);
        if (!d.toy.mounted ())
          continue;
        const auto frame = d.toy.camera (d.v.frame (d.s, 1280, 720));
        MOPPE_CHECK_NEAR (length2 (frame.forward), 1.f, .0001f);
        MOPPE_CHECK_NEAR (dot (frame.forward, frame.up), 0.f, .0001f);
        auto actor = d.g.pose ();
        game::AvatarSkeleton body;
        d.toy.pose (d.g, d.v.elapsed, actor, body);
        MOPPE_CHECK (y_of (actor.position) > .99f * m &&
                     y_of (actor.position) < 1.1f * m);
        MOPPE_CHECK (y_of (body.head) > .43f * m);
        MOPPE_CHECK (y_of (body.ankle[0]) > -.34f * m);
      }
      MOPPE_CHECK (d.toy.mounted ());
      const auto feet = d.g.feet ();
      const auto before = d.v.frame (d.s, 1280, 720);
      d.toy.key (Key::Escape, true);
      d.tick (42);
      const auto back = d.toy.camera (d.v.frame (d.s, 1280, 720));
      MOPPE_CHECK (!d.toy.mounted () && !d.toy.sand ().active);
      MOPPE_CHECK ((feet - d.g.feet ()).magnitude () < .005f * m);
      MOPPE_CHECK ((before.eye - back.eye).magnitude () < .005f * m);
      MOPPE_CHECK (d.g.walk (plan_position (3, 0)));
    }

    MOPPE_TEST (garden_digger_keys_and_mouse_pads_share_controls) {
      DiggerVisit d;
      d.ride ();
      const auto& sand = d.toy.sand ();
      const auto& arm = sand.digger;
      const auto fresh = sand.depth;
      d.toy.lever (Lever::scoop);
      d.toy.button (Mouse::Primary, false);
      d.tick (90);
      MOPPE_CHECK (arm.load > .05f * Watering::litre);
      MOPPE_CHECK (sand.depth != fresh);
      const auto yaw = arm.yaw;
      d.toy.key (Key::D, true);
      d.toy.key (Key::Right, true);
      d.toy.key (Key::D, false);
      d.tick (13);
      MOPPE_CHECK (arm.levers[int (Lever::right)]);
      MOPPE_CHECK (abs (arm.yaw - yaw) > .1f * u::rad);
      d.toy.key (Key::Right, false);
      d.toy.key (Key::R, true);
      d.toy.key (Key::R, false);
      d.tick (100);
      MOPPE_CHECK (arm.tipped > .05f * Watering::litre);
      MOPPE_CHECK (arm.load == cubic_meters_t {} && sand.falling.empty ());
      d.toy.key (Key::Mount, true);
      d.tick (90);
      const auto settled = sand.depth;
      d.ride ();
      MOPPE_CHECK (settled == sand.depth && settled != fresh);
    }

    MOPPE_TEST (garden_digger_reuses_settled_surface_and_honours_walls) {
      DiggerVisit d;
      test::RecordingRenderer r;
      render::DrawList dl;
      d.toy.prepare (r);
      d.toy.draw (r, dl, true);
      d.toy.prepare (r);
      d.toy.draw (r, dl, false);
      MOPPE_CHECK (dl.empty () && r.meshes_drawn == 2);
      MOPPE_CHECK (r.baked_vertex_counts.size () == 1);
      MOPPE_CHECK (r.baked_vertex_counts.front () > 1000);
      d.v.target = plan (d.g.feet ());
      const auto frame = d.v.frame (d.s, 1280, 720);
      auto yard = d.s.yard;
      yard.sand.at = d.s.on_ground (plan (yard.sand.at));
      const auto seat = game::sand::seat (d.toy.sand (), yard);
      const auto q = frame.screen (seat.at);
      MOPPE_CHECK (q.has_value ());
      Shade wall;
      wall.triangle ({ Vec3 (-9, 0, -2), Vec3 (10, 0, -2), Vec3 (0, 9, -2) },
                     Block::structure);
      wall.index ();
      MOPPE_CHECK (d.toy.hit (
        frame, display_points (q->x ()), display_points (q->z ()), {}, {}, {}));
      MOPPE_CHECK (!d.toy.hit (frame,
                               display_points (q->x ()),
                               display_points (q->z ()),
                               wall,
                               {},
                               {}));
      d.ride ();
      d.toy.prepare (r);
      d.toy.draw (r, dl, false);
      MOPPE_CHECK (!dl.empty () && r.meshes_drawn == 2);
      d.toy.leave ();
      d.tick (65);
      d.toy.prepare (r);
      MOPPE_CHECK (r.baked_vertex_counts.size () == 2);
    }

    MOPPE_TEST (garden_digger_mouse_tracks_the_seated_view_after_resize) {
      DiggerVisit d;
      d.ride ();
      const auto& sand = d.toy.sand ();
      auto k = d.s.yard;
      k.sand.at = d.s.on_ground (plan (k.sand.at));
      const auto tray = game::sand::frame (k);
      const auto mouse = [&] (int w, int h, meters_t z) {
        const auto frame = d.toy.camera (d.v.frame (d.s, w, h));
        const auto q =
          frame.screen (tray.world (displacement (.07f * m, .061f * m, z)));
        MOPPE_CHECK (q && q->x () > 0 && q->x () < w && q->z () > 0 &&
                     q->z () < h);
        d.toy.pointer (
          frame, display_points (q->x ()), display_points (q->z ()));
        MOPPE_CHECK (abs (z_of (sand.cursor) - z) < .080f * m);
      };
      mouse (800, 1120, .20f * m);
      d.toy.button (Mouse::Primary, true);
      d.tick (16);
      mouse (1280, 720, -.44f * m);
      d.toy.button (Mouse::Primary, false);
      d.tick (150);
      MOPPE_CHECK (sand.digger.tipped > .05f * Watering::litre);
      MOPPE_CHECK (sand.digger.load == cubic_meters_t {});
    }
  }
}
