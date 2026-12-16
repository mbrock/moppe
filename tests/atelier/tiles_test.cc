#include <atelier/flight/tiles.hh>

#include <tests/test.hh>

#include <algorithm>
#include <bitset>
#include <cmath>

namespace moppe::flight::test {
  namespace {
    terrain::SurfaceElevation test_field (plan_position_t p) {
      const auto grid = plan_value (p);
      return terrain::surface_elevation_point (
        ((grid[0] * grid[0] + grid[1] * grid[1]) / 256.0f) * u::m);
    }
  }

  MOPPE_TEST (flight_neighbours_share_their_normals_and_parent_diagonal) {
    Upload a, b, parent;
    sample_tile (test_field, { -2, 0, 0 }, a);
    sample_tile (test_field, { -1, 0, 0 }, b);
    sample_tile (test_field, { -1, 0, 1 }, parent);
    for (int z = 0; z < side; ++z) {
      const auto& left = a.vertices[z * side + cells];
      const auto& right = b.vertices[z * side];
      MOPPE_CHECK (left.fine == right.fine);
      MOPPE_CHECK (left.parent == right.parent);
      for (int x = 0; x < side; ++x) {
        const auto& v = a.vertices[z * side + x];
        const auto& p = parent.vertices[(z / 2) * side + x / 2];
        const auto& q = parent.vertices[((z + 1) / 2) * side + (x + 1) / 2];
        for (int i = 0; i < 4; ++i)
          MOPPE_CHECK (v.parent[i] == 0.5f * (p.fine[i] + q.fine[i]));
      }
    }
  }

  MOPPE_TEST (flight_stream_replaces_only_the_exposed_strips) {
    Tiles tiles (test_field);
    const auto here = plan_position (0, 0);
    MOPPE_CHECK (tiles.follow (here, false).size () == cover);
    MOPPE_CHECK (tiles.follow (here, false).empty ());
    const auto scroll = tiles.follow (plan_position (65, 0), true);
    MOPPE_CHECK (scroll.size () == 20);
    const auto back = tiles.follow (here, true);
    MOPPE_CHECK (back.size () == 16);
    MOPPE_CHECK (tiles.patches ().size () == cover);
  }

  MOPPE_TEST (flight_clip_rings_cover_the_outer_square_exactly_once) {
    Tiles tiles (test_field);
    for (const int x : { -2048, -65, -64, 0, 63, 64, 3002 }) {
      const auto p = plan_position (x, -2 * x);
      tiles.follow (p, true);
      MOPPE_CHECK (tiles.focus (p) == p);
      std::bitset<capacity> slots;
      // Rasterize each patch into a mask in finest-tile coordinates.
      constexpr int extent = across << (rings - 1);
      std::bitset<extent * extent> mask;
      for (const auto& patch : tiles.patches ()) {
        const Tile t = patch.tile;
        MOPPE_CHECK (!slots.test (t.slot ()));
        slots.set (t.slot ());
        const int size = 1 << t.level;
        for (int z = 0; z < size; ++z)
          for (int i = 0; i < size; ++i) {
            const int a = (t.x * size + i) & (extent - 1);
            const int b = (t.z * size + z) & (extent - 1);
            MOPPE_CHECK (!mask.test (b * extent + a));
            mask.set (b * extent + a);
          }
      }
      MOPPE_CHECK (slots.count () == cover && mask.all ());
    }
  }

  MOPPE_TEST (flight_camera_cut_overtakes_a_pending_scroll) {
    Tiles tiles (test_field);
    tiles.follow (plan_position (0, 0), true);
    tiles.follow (plan_position (65, 0), false);
    const auto jump = plan_position (-8326, 7114);
    tiles.follow (jump, true);
    MOPPE_CHECK (!tiles.streaming () && tiles.focus (jump) == jump);
    MOPPE_CHECK (tiles.follow (jump, false).empty ());
  }
}
