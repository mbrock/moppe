#include <atelier/flight/trail.hh>

#include <moppe/game/figure.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

namespace moppe::flight::test {
  namespace {
    terrain::SurfaceElevation level (plan_position_t) {
      return terrain::surface_elevation_point (5.0f * u::m);
    }
  }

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
}
