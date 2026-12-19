#include <atelier/flight/trail.hh>

#include <moppe/shared/figure.hh>

#include <tests/test.hh>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#ifdef MOPPE_PROFILE_ALLOCATIONS
#include <nxtrt/alloc_trace.hpp>
#endif

namespace moppe::flight::test {
  namespace {
    terrain::SurfaceElevation level (plan_position_t) {
      return terrain::surface_elevation_point (5.0f * u::m);
    }

    // Let the OS deliver a loopback packet without spending a tick.
    // Count state transitions rather than assuming a particular poll
    // will succeed under load.
    void pump_until (Trail& trail, auto predicate) {
      const auto limit =
        std::chrono::steady_clock::now () + std::chrono::milliseconds (500);
      while (!predicate (trail.steps ())) {
        MOPPE_CHECK (std::chrono::steady_clock::now () < limit);
        trail.advance ({}, {});
        std::this_thread::yield ();
      }
    }

    void wait_for_packet (Trail& trail) {
      pump_until (trail, [] (Steps s) { return s.held == 1; });
    }
  }

#ifdef MOPPE_PROFILE_ALLOCATIONS
  MOPPE_TEST (walking_uphill_reuses_the_movers_decision_storage) {
    const auto slope = [] (plan_position_t at) {
      return terrain::surface_elevation_point (5.f * u::m + .05f * z_of (at));
    };
    Trail trail (walking_ground (slope), {}, {});
    Controls walk;
    walk.forward = 1.f * control_signal[one];
    trail.advance (seconds (1.f / 120.f), walk);
    const auto warm = nxtrt::alloc_trace::snapshot ();
    trail.advance (8.f * u::s, walk);
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == warm.calls);
    MOPPE_CHECK (trail.steps ().ticks == 961);
    MOPPE_CHECK (y_of (trail.walkers ()[0].position) > 5.f * u::m);
  }
#endif

  MOPPE_TEST (trail_uses_the_movers_buffered_jump_and_its_landing) {
    Trail trail (walking_ground (level), {}, {});
    Controls controls;
    controls.jump = true;
    trail.advance (seconds (.003f), controls);
    MOPPE_CHECK (trail.steps ().ticks == 0);
    trail.advance (seconds (.006f), {});
    MOPPE_CHECK (trail.steps ().ticks == 1 && trail.steps ().jumps == 1);
    MOPPE_CHECK (!trail.walkers ()[0].grounded);
    trail.advance (seconds (.28f), {});
    MOPPE_CHECK (y_of (trail.walkers ()[0].position) > 5.7f * u::m);
    trail.advance (seconds (.70f), {});
    MOPPE_CHECK (trail.steps ().landings == 1);
    MOPPE_CHECK (trail.walkers ()[0].grounded);
    MOPPE_CHECK (y_of (trail.walkers ()[0].position) == 5.f * u::m);
  }

  MOPPE_TEST (trail_follows_both_triangles_and_wraps_negative_tile_indices) {
    const auto field = [] (plan_position_t p) {
      const auto x = x_of (p), z = z_of (p);
      return terrain::surface_elevation_point (5.f * u::m +
                                               (x * z + z * z) / (20.f * u::m));
    };
    const auto ground = walking_ground (field);
    for (const Tile tile :
         { Tile { -1, -1, 0 }, Tile { 0, 0, 0 }, Tile { -1, 0, 0 } }) {
      Upload data;
      sample_tile (field, tile, data);
      for (int j = 0; j < cells; ++j)
        for (int i = 0; i < cells; ++i) {
          const auto* v = &data.vertices[j * side + i];
          const auto a = v[0].fine[0], b = v[1].fine[0], c = v[side].fine[0],
                     d = v[side + 1].fine[0];
          for (int q = 0; q <= 2; ++q) {
            const auto x = .25f + q * .25f, z = 1.f - x;
            const auto p =
              tile.origin () + plan_displacement ((i + x) * tile.spacing (),
                                                  (j + z) * tile.spacing ());
            const auto expected = x > z ? a * (1 - x) + b * (x - z) + d * z
                                        : a * (1 - z) + c * (z - x) + d * x;
            const auto hit = ground.contact (p);
            MOPPE_CHECK_NEAR (meters_value (hit.height), expected, .0001f);
            MOPPE_CHECK (hit.height == ground.height (p));
            MOPPE_CHECK (direction_value (hit.normal)[1] > 0);
          }
        }
    }
  }

  MOPPE_TEST (trail_pose_is_independent_of_draw_frequency) {
    Trail a (walking_ground (level), {}, {});
    Trail b (walking_ground (level), {}, {});
    a.tour (seconds (6.f));
    for (int i = 0; i < 360; ++i)
      b.tour ((1.f / 60) * u::s);
    MOPPE_CHECK (a.steps ().ticks == 720 && b.steps ().ticks == 720);
    MOPPE_CHECK (a.steps ().jumps == 1 && a.steps ().landings == 1);
    const auto& x = a.walkers ()[0];
    const auto& y = b.walkers ()[0];
    MOPPE_CHECK (length (plan (x.position) - plan (y.position)) == meters_t {});
    MOPPE_CHECK (x.stride_phase == y.stride_phase &&
                 x.stride_speed == y.stride_speed);
    MOPPE_CHECK (x_of (x.position) > 1.f * u::m &&
                 z_of (x.position) > 20.f * u::m);
  }

  MOPPE_TEST (trail_wading_becomes_swimming_and_vetoes_jump) {
    View view {};
    view.sea = 9.f * u::m;
    Trail a (walking_ground (level), {}, view);
    a.advance (.4f * u::s, {});
    MOPPE_CHECK (a.walkers ()[0].swimming);
    Controls swim;
    swim.jump = true;
    swim.forward = 1.f * control_signal[one];
    a.advance (.5f * u::s, swim);
    MOPPE_CHECK (!a.walkers ()[0].grounded && a.steps ().jumps == 0);
    MOPPE_CHECK (a.steps ().strokes >= 60);
  }

  MOPPE_TEST (trail_streams_the_indexed_rig_on_a_standalone_host) {
    struct Sink final : render::DeformedRenderer {
      int meshes = 0;
      bool draw_deformed (const render::DeformedMesh& mesh,
                          std::uint64_t) override {
        MOPPE_CHECK (!mesh.runs.empty () && mesh.vertices.size () > 6000);
        for (const auto& run : mesh.runs) {
          MOPPE_CHECK (run.count && run.count % 3 == 0);
          const auto triangles = mesh.indices.subspan (run.first, run.count);
          for (const auto index : triangles) {
            MOPPE_CHECK (index < mesh.vertices.size ());
            MOPPE_CHECK (std::isfinite (mesh.vertices[index].py));
          }
        }
        ++meshes;
        return true;
      }
    } sink;
    Trail a (walking_ground (level), {}, {});
    a.tour (1.f * u::s);
    const auto k =
      game::pose_on_ground (a.walkers ()[0], 1.f * u::s, false, &a.ground ());
    render::DrawList dl;
    const game::figure::ScopedStream stream (sink, 0);
    game::figure::draw (dl, k);
    MOPPE_CHECK (sink.meshes == 1 && dl.empty ());
  }

  MOPPE_TEST (trail_holds_a_loopback_packet_until_the_next_tick) {
    Trail a (walking_ground (level), {}, {}, Peer { .world = 77 });
    Trail b (walking_ground (level),
             plan_position (1.5f * u::m, 0.f * u::m),
             {},
             Peer { .remote = a.port (), .world = 77 });
    a.join (b.port ());
    constexpr auto tick = (1.f / Trail::frequency) * u::s;
    a.advance (4 * tick, {});
    MOPPE_CHECK (a.steps ().sent == 1);
    // Harvest the real UDP completion, then withhold the simulation clock.
    // The pending choice owns its bytes across arbitrary render polls.
    wait_for_packet (b);
    for (int i = 0; i < 10; ++i)
      b.advance ({}, {});
    MOPPE_CHECK (b.steps ().held == 1 && b.steps ().received == 0);
    MOPPE_CHECK (b.walkers ().size () == 1);
    b.advance (tick, {});
    MOPPE_CHECK (b.steps ().held == 0 && b.steps ().received == 1);
    MOPPE_CHECK (b.walkers ().size () == 2);
    MOPPE_CHECK (x_of (b.walkers ()[1].position) == 0.f * u::m);
    // Let both simulations progress, even as the draw cadence changes.
    // Fix delivery relative to the clocks for this latency measurement.
    for (int i = 0; i < 105; ++i) {
      b.tour (2 * tick);
      if (b.steps ().sent > a.steps ().received)
        wait_for_packet (a);
      a.tour (tick);
      a.tour (tick);
      if (a.steps ().sent > b.steps ().received)
        wait_for_packet (b);
    }
    MOPPE_CHECK (a.steps ().received == 52 && b.steps ().received == 53);
    MOPPE_CHECK (a.steps ().rejected == 0 && b.steps ().rejected == 0);
    MOPPE_CHECK (a.walkers ().size () == 2);
    const auto behind =
      z_of (b.walkers ()[0].position) - z_of (a.walkers ()[1].position);
    MOPPE_CHECK (behind >= meters_t {} && behind < .35f * u::m);
    b.advance (1.2f * u::s, {});
    MOPPE_CHECK (b.walkers ().size () == 1);
    // Close with a held offer on the other side. Its loan must be
    // dropped before the socket and its storage disappear.
    wait_for_packet (a);
  }

  MOPPE_TEST (trail_discards_another_world_and_continues_walking) {
    Trail a (walking_ground (level), {}, {}, Peer { .world = 1 });
    Trail b (
      walking_ground (level), {}, {}, Peer { .remote = a.port (), .world = 2 });
    a.join (b.port ());
    a.advance (.04f * u::s, {});
    wait_for_packet (b);
    b.tour (1.f * u::s);
    MOPPE_CHECK (b.steps ().received == 0 && b.steps ().rejected == 1);
    MOPPE_CHECK (b.steps ().held == 0 && b.walkers ().size () == 1);
    MOPPE_CHECK (z_of (b.walkers ()[0].position) > 1.f * u::m);
  }

  MOPPE_TEST (trail_plays_the_same_stride_through_loopback_jitter) {
    const auto observe = [] (bool jitter) {
      constexpr auto tick = (1.f / Trail::frequency) * u::s;
      const auto origin = plan_position (1.5f * u::m, 0.f * u::m);
      Trail a (walking_ground (level), {}, {}, Peer { .shared_clock = true });
      Trail b (walking_ground (level),
               origin,
               {},
               Peer { .remote = a.port (), .shared_clock = true });
      a.join (b.port ());
      const auto seated = [] (Steps s) { return s.received == 1; };
      pump_until (b, seated);
      pump_until (a, seated);
      MOPPE_CHECK (a.steps ().ticks == 0 && b.steps ().ticks == 0);
      MOPPE_CHECK (a.walkers ().size () == 2 && b.walkers ().size () == 2);
      MOPPE_CHECK (plan (a.walkers ()[1].position) == origin);
      // Shift each delivery by zero to three ticks. Playback between
      // reports at 172 and 176 must land on the same instant at 180.
      for (int i = 0; i < 45; ++i) {
        const auto delay = jitter ? (i * 3) % 4 : 0;
        b.tour (delay * tick);
        a.tour (4 * tick);
        wait_for_packet (b);
        b.tour ((4 - delay) * tick);
      }
      MOPPE_CHECK (b.steps ().ticks == 180 && b.steps ().received == 46);
      MOPPE_CHECK (b.walkers ().size () == 2);
      return b.walkers ()[1];
    };
    const auto regular = observe (false), jittery = observe (true);
    MOPPE_CHECK (z_of (regular.position) > 2.f * u::m);
    MOPPE_CHECK (regular.position == jittery.position);
    MOPPE_CHECK (regular.stride_phase == jittery.stride_phase);
  }
}
