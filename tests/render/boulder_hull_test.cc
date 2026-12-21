#include <moppe/renderer/world/boulder_hull.hh>
#include <moppe/renderer/world/river_rocks.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace moppe::nhal::world {
  MOPPE_TEST (all_three_boulder_meshes_are_closed_and_share_their_corners) {
    const auto& mesh = boulder_topology ();
    MOPPE_CHECK (mesh.corners.size () == 162);
    MOPPE_CHECK (mesh.indices.size () == 60 + 960);
    MOPPE_CHECK (mesh.medium.size () == 240);
    const auto closed = [&] (std::span<const std::uint16_t> tris,
                             std::size_t size) {
      std::map<std::pair<unsigned, unsigned>, int> edges;
      for (std::size_t i = 0; i < tris.size (); i += 3)
        for (int j = 0; j < 3; ++j) {
          const auto a = tris[i + j], b = tris[i + (j + 1) % 3];
          MOPPE_CHECK (a < size && a != b);
          ++edges[{ a, b }];
        }
      MOPPE_CHECK (edges.size () == tris.size ());
      for (auto [edge, n] : edges) {
        MOPPE_CHECK (n == 1);
        MOPPE_CHECK (edges.contains (std::pair { edge.second, edge.first }));
      }
    };
    closed (std::span (mesh.indices).first (60), 12);
    closed (mesh.medium, 42);
    closed (std::span (mesh.indices).subspan (60), 162);
  }

  MOPPE_TEST (boulder_refinements_start_on_their_own_parent_edges) {
    const auto& mesh = boulder_topology ();
    const auto check_split = [&] (std::span<const std::uint16_t> parent,
                                  std::span<const std::uint16_t> child,
                                  unsigned old_count) {
      MOPPE_CHECK (child.size () == 4 * parent.size ());
      for (std::size_t t = 0; t < parent.size (); t += 3) {
        const auto face = parent.subspan (t, 3);
        const auto patch = child.subspan (4 * t, 12);
        for (unsigned j = 0; j < 3; ++j) {
          const auto a = face[j], b = face[(j + 1) % 3];
          MOPPE_CHECK (patch[4 * j] == a);
          const auto mid = patch[9 + j];
          MOPPE_CHECK (mid >= old_count);
          MOPPE_CHECK (patch[3 * j + (j + 1) % 3] == mid);
          MOPPE_CHECK (patch[3 * ((j + 1) % 3) + j] == mid);
          const auto packed = unsigned (mesh.corners.at (mid)[3]);
          const auto u = packed % 256, v = packed / 256;
          MOPPE_CHECK ((u == a && v == b) || (u == b && v == a));
        }
      }
    };
    const auto draws = std::span (mesh.indices);
    check_split (draws.first (60), mesh.medium, 12);
    check_split (mesh.medium, draws.subspan (60), 42);
  }

  MOPPE_TEST (water_rays_have_the_same_320_faces_and_no_missing_tips) {
    const auto& patches = BoulderField::reflection_patches ();
    const auto faces = std::span (boulder_topology ().indices).subspan (60);
    render::BoulderInstance stone {};
    stone.radius = 1.18f * u::m;
    for (const auto seed : { 0u, 57u, 0x7fc08000u }) {
      stone.seed = seed;
      const BoulderHull hull (stone);
      const BoulderField field (hull, BoulderField::cells (stone.radius));
      const auto& rows = field.mirror;
      MOPPE_CHECK (rows.size () == 263);
      for (std::size_t k = 0; k < patches.size (); ++k) {
        const auto& ids = patches[k];
        const auto unpack = [&] (int i) {
          return std::pair { int (ids[i]) % 256, int (ids[i]) / 256 };
        };
        const auto [a, ab] = unpack (0);
        const auto [b, bc] = unpack (1);
        const auto [c, ca] = unpack (2);
        const std::array indices {
          a, ab, ca, ab, b, bc, ca, bc, c, ab, bc, ca
        };
        for (std::size_t j = 0; j < indices.size (); ++j) {
          const auto i = indices[j];
          MOPPE_CHECK (i == faces[k * 12 + j]);
          const auto& p = rows.at (100 + i);
          const auto vertex = displacement (Vec3 (p[0], p[1], p[2]));
          MOPPE_CHECK (vertex == hull.offsets.at (i));
          for (const auto& bound : { rows.at (k / 4), rows.at (20 + k) }) {
            const auto centre =
              displacement (Vec3 (bound[0], bound[1], bound[2]));
            MOPPE_CHECK ((vertex - centre).magnitude () <= bound[3] * u::m);
          }
        }
      }
    }
  }

  MOPPE_TEST (cleaved_stone_ray_mesh_keeps_its_buried_side_and_full_crown) {
    render::BoulderInstance stone {};
    stone.radius = 1.25f * u::m;
    for (const auto seed : { 0u, 57u, 123u, 0xffffffffu, 0x7fc08000u }) {
      stone.seed = seed;
      const BoulderHull hull (stone);
      const auto proxy = hull.proxy (false);
      MOPPE_CHECK (hull.proxy (true).size () == 320);
      MOPPE_CHECK (proxy.size () == 80);
      bool above = false, below = false;
      for (const auto& offset : hull.offsets) {
        const auto d = length (displacement_value (offset)) * u::m;
        MOPPE_CHECK (d > .1f * stone.radius && d < 2.1f * stone.radius);
        above |= y_of (offset) > .25f * stone.radius;
        below |= y_of (offset) < -.5f * stone.radius;
      }
      MOPPE_CHECK (above && below);
    }
  }

  MOPPE_TEST (forest_erratic_matches_the_metal_shadow_sculpt) {
    // GPU samples of offsets (before moss/snow) at the third view in
    // tools/stone.shots. Include the crown, cleaved face and buried skirt.
    const render::BoulderInstance stone {
      .ground_normal =
        Vec3 (.06704119f, .9976368f, .01504405f) * terrain::terrain_normal[one],
      .radius = 1.8668901f * u::m,
      .seed = 4263699554u
    };
    const BoulderHull hull (stone);
    const auto check = [&] (std::size_t i, displacement_t expected) {
      const auto error = hull.offsets[i] - expected;
      MOPPE_CHECK (length (displacement_value (error)) * u::m < .0001f * u::m);
    };
    check (0, displacement ({ -.649481f, 1.284678f, .960483f }));
    check (8, displacement ({ -1.408809f, -1.453207f, -.094029f }));
    check (35, displacement ({ 1.453930f, -.539662f, -.947919f }));
    check (62, displacement ({ -1.427708f, .318873f, 1.344385f }));
    check (143, displacement ({ -1.340274f, -1.137962f, -.582252f }));
  }

  MOPPE_TEST (current_uses_a_section_of_the_rendered_rock) {
    for (unsigned i = 0; i < 32; ++i) {
      const BoulderHull hull (render::BoulderInstance {
        .ground_normal = Vec3 (.6f, .8f, 0.f) * terrain::terrain_normal[one],
        .radius = 2.4f * u::m,
        .seed = i });
      const RiverRock rock (hull);
      const auto axis = plan_value (rock.axis);
      MOPPE_CHECK (abs (length (axis) - 1.f) < .0001f);
      const auto eps = .00001f * u::m;
      meters_t high {}, low {};
      for (const auto& p : hull.offsets) {
        const auto d = p - rock.centre;
        const auto a = x_of (d) * axis.x () + z_of (d) * axis.z ();
        const auto b = z_of (d) * axis.x () - x_of (d) * axis.z ();
        MOPPE_CHECK (abs (a) <= rock.major + eps);
        MOPPE_CHECK (abs (b) <= rock.minor + eps);
        high = std::max (high, y_of (d));
        low = std::min (low, y_of (d));
      }
      MOPPE_CHECK (abs (high - rock.height) < eps);
      MOPPE_CHECK (abs (low + rock.height) < eps);
    }
  }

  MOPPE_TEST (current_bins_follow_loaded_tiles_across_world_and_cell_seams) {
    RiverRocks grid;
    const auto period = plan_extent (80000.f * u::m, 80000.f * u::m);
    std::array<BoulderSeed, 3> rocks { {
      { { 1, 150, 79999, 1.2f }, { 0, 1, 0 }, 123u },
      { { .5f, 150, .25f, .03f }, { 0, 1, 0 }, 42u },
      { { 1, 250, 79999, 1.f }, { 0, 1, 0 }, 3u },
    } };
    auto sample = [&] (position_t eye) {
      grid.begin ();
      grid.include (rocks, eye, period);
      const auto table = grid.finish ();
      MOPPE_CHECK (table[0][0] == RiverRocks::side);
      const int s = RiverRocks::side;
      const int centre = 1 + s * (s / 2) + s / 2;
      const auto shape = table[std::size_t (table[centre][0])];
      MOPPE_CHECK (shape[3] > 0.f);
      for (int i = 1; i <= s * s; ++i) {
        const auto first = std::size_t (table[i][0]);
        const auto count = std::size_t (table[i][1]);
        MOPPE_CHECK (first >= 1 + s * s && first + 2 * count <= table.size ());
        MOPPE_CHECK (count <= 1);
        if (count)
          MOPPE_CHECK (table[first] == shape);
      }
      for (int cell : { centre, centre - 1, centre - s, centre - s - 1 })
        MOPPE_CHECK (table[cell][1] == 1.f);
      return shape;
    };
    const auto a = sample (position ({ 1, 151, -1 }));
    MOPPE_CHECK (a == sample (position ({ 80001, 151, 79999 })));
    rocks[0].centre_radius[3] *= 2.f;
    const auto b = sample (position ({ 1, 151, -1 }));
    MOPPE_CHECK (b[3] > a[3]);
    grid.begin ();
    const auto empty = grid.finish ();
    MOPPE_CHECK (empty.size () == 1 && empty[0][0] == 0.f);
  }

  MOPPE_TEST (stones_follow_the_eye_across_a_seam_without_rebuilding) {
    BoulderWindow window;
    const auto period = plan_extent (80000.f * u::m, 80000.f * u::m);
    std::array<BoulderSeed, 3> rocks { {
      { { 1, 150, 79999, 1.2f }, { 0, 1, 0 }, 123u },
      { { .5f, 150, .25f, .03f }, { 0, 1, 0 }, 42u },
      { { 1, 250, 79999, 1.f }, { 0, 1, 0 }, 3u },
    } };
    const auto refresh = [&] (const position_t& eye, bool trace) {
      window.begin ();
      window.include (rocks, eye, period);
      window.finish (trace);
      MOPPE_CHECK (window.stones ().size () == 1);
    };
    refresh (position ({ 79998, 151, 2 }), true);
    const auto& local = window.stones ().front ();
    MOPPE_CHECK (local.instance.centre == position ({ 80001, 150, -1 }));
    const auto* cached = local.hull.get ();
    MOPPE_CHECK (cached && local.rays && local.rays->size () == 320);
    core::RayGeometry scene;
    scene.begin (1, position ({ 79998, 151, 2 }));
    scene.add (*local.rays, { Mat4::identity (), local.instance.centre });
    scene.finish ();
    MOPPE_CHECK (scene.size () == 320);
    for (const auto lane : scene.positions ())
      MOPPE_CHECK (std::abs (lane) < 6.f);
    refresh (position ({ -2, 151, 80002 }), false);
    MOPPE_CHECK (window.stones ().front ().instance.centre ==
                 position ({ 1, 150, 79999 }));
    MOPPE_CHECK (window.stones ().front ().hull.get () == cached);
    MOPPE_CHECK (!window.stones ().front ().rays);
    const auto old = window.stones ().front ().hull->offsets[0];
    rocks[0].centre_radius[3] *= 2.f;
    refresh (position ({ -2, 151, 80002 }), true);
    const auto now = window.stones ().front ().hull->offsets[0];
    MOPPE_CHECK (now == 2.f * old);
    window.begin ();
    window.finish (true);
    MOPPE_CHECK (window.stones ().empty ());
  }

  MOPPE_TEST (a_bedded_block_turns_its_ray_hull_and_field_along_strike) {
    BoulderWindow window;
    std::array<BoulderSeed, 1> rocks {
      { { { 1, -1, 2, 4.5f }, { 0, 1, 0 }, 57u } }
    };
    const auto refresh = [&] (const Vec2& strike) {
      rocks.front ().bed = { plan_unit_direction (strike),
                             1.f * proportion[one] };
      window.begin ();
      window.include (rocks, {}, {});
      window.finish (true, true);
      MOPPE_CHECK (window.stones ().size () == 1);
      const auto& local = window.stones ().front ();
      MOPPE_CHECK (local.instance.bed == rocks.front ().bed);
      MOPPE_CHECK (local.field && local.rays && local.rays->size () == 320);
      return local.hull->offsets;
    };
    const auto east = refresh (Vec2 (1, 0));
    const auto south = refresh (Vec2 (0, 1));
    for (std::size_t i = 0; i < east.size (); ++i) {
      const auto p = displacement_value (east[i]);
      const auto q = displacement_value (south[i]);
      MOPPE_CHECK (length (q - Vec3 (-p[2], p[1], p[0])) < 1.e-4f);
    }
  }

  MOPPE_TEST (a_dense_bank_retains_whole_stones_within_the_ray_budget) {
    BoulderWindow window;
    std::vector<BoulderSeed> bank;
    for (unsigned i = 0; i < 160; ++i)
      bank.push_back (
        { { float (i % 16), 0, float (i / 16), .75f }, { 0, 1, 0 }, i });
    const auto visit = [&] {
      window.begin ();
      window.include (bank, {}, {});
      window.finish (true);
      MOPPE_CHECK (window.stones ().size () == BoulderWindow::capacity);
      std::vector<std::uint32_t> visible;
      std::size_t count = 0;
      for (const auto& s : window.stones ())
        if (s.rays) {
          visible.push_back (s.instance.seed);
          const auto faces = s.rays->size ();
          MOPPE_CHECK (faces == 80 || faces == 320);
          count += faces;
        }
      MOPPE_CHECK (count == BoulderWindow::ray_budget);
      MOPPE_CHECK (visible.size () == 15);
      MOPPE_CHECK (visible.front () == 0u);
      return visible;
    };
    const auto first = visit ();
    std::reverse (bank.begin (), bank.end ());
    MOPPE_CHECK (visit () == first);
  }

  namespace {
    // Read the four surrounding directions as in contact.lisp.
    meters_t signed_gap (const BoulderField& field,
                         const displacement_t& offset) {
      const auto p = displacement_value (offset);
      const auto m =
        std::max ({ std::abs (p[0]), std::abs (p[1]), std::abs (p[2]) });
      const int z = m == std::abs (p[0]) ? 0 : m == std::abs (p[1]) ? 1 : 2;
      const int face = 2 * z + (p[z] < 0.f);
      const auto axis = [&] (int i) {
        return .5f * field.side * (1.f + p[(z + i) % 3] / std::max (m, 1.e-6f));
      };
      const auto x = axis (1), y = axis (2);
      const auto i = std::clamp (int (x), 0, field.side - 1);
      const auto j = std::clamp (int (y), 0, field.side - 1);
      const auto sample = [&] (int k) {
        const auto line = [&] (int dy) {
          const int pitch = field.side + 1;
          const auto index = (face * pitch + j + dy) * pitch + i;
          return std::lerp (
            field.rows.at (index)[k], field.rows.at (index + 1)[k], x - i);
        };
        return std::lerp (line (0), line (1), y - j);
      };
      constexpr auto d = BoulderField::levels;
      const meters_t skin = sample (1) / sample (0) * u::m;
      const meters_t rim = 1.f / sample (2) * u::m;
      const meters_t edge =
        std::min (skin + d[1] / sample (0), skin + .6f * (rim - skin));
      const std::array<meters_t, 4> levels {
        skin, edge, rim, 1.f / sample (3) * u::m
      };
      const int k = m * u::m <= edge ? 1 : m * u::m <= rim ? 2 : 3;
      const auto t = (m * u::m - levels[k - 1]) / (levels[k] - levels[k - 1]);
      const meters_t gap = d[k - 1] + t * (d[k] - d[k - 1]);
      return std::max (gap, offset.magnitude () - field.bound);
    }
  }

  MOPPE_TEST (the_stone_field_follows_the_cut_faces_in_three_dimensions) {
    const auto faces = std::span (boulder_topology ().indices).subspan (60);
    for (const auto seed : { 1u, 57u, 0x7fc08000u }) {
      render::BoulderInstance rock {};
      rock.seed = seed;
      rock.radius = 1.5f * u::m;
      rock.ground_normal =
        Vec3 (.36f, .8f, -.48f) * terrain::terrain_normal[one];
      const BoulderHull hull (rock);
      const BoulderField field (hull, BoulderField::cells (rock.radius));
      MOPPE_CHECK (signed_gap (field, {}) < -.3f * u::m);
      for (const auto& row : field.rows) {
        for (const auto lane : row)
          MOPPE_CHECK (std::isfinite (lane) && lane > 0.f);
        MOPPE_CHECK (row[0] / row[1] > row[2] && row[2] > row[3]);
      }
      // A face centre should be on the zero set. Moving along its
      // outward normal changes the distance, including below the origin.
      meters_t sum {};
      int hits = 0;
      for (std::size_t k = 0; k < faces.size (); k += 3) {
        const auto& a = hull.offsets[faces[k]];
        const auto& b = hull.offsets[faces[k + 1]];
        const auto& c = hull.offsets[faces[k + 2]];
        const displacement_t p = (a + b + c) / 3.f;
        const auto normal = unit_direction (normalized (
          cross (displacement_value (b - a), displacement_value (c - a))));
        const displacement_t step = along (normal, .025f * u::m);
        sum += abs (signed_gap (field, p));
        if (signed_gap (field, p + step) > .015f * u::m &&
            signed_gap (field, p - step) < -.015f * u::m)
          ++hits;
      }
      MOPPE_CHECK (sum / 320.f < .002f * u::m);
      MOPPE_CHECK (hits >= 305);
      // At the support vertex the distance along the supporting
      // normal is exact, even when the vertex is a sharp corner.
      for (const auto& axis : { Vec3 (1, 0, 0),
                                Vec3 (0, 0, 1),
                                Vec3 (0, 1, 0),
                                Vec3 (0, -1, 0),
                                Vec3 (.36f, .8f, -.48f) }) {
        const auto dir = unit_direction (axis);
        const auto& tip = *std::max_element (
          hull.offsets.begin (),
          hull.offsets.end (),
          [&] (const displacement_t& a, const displacement_t& b) {
            return dot (a, dir) < dot (b, dir);
          });
        const meters_t reach = .45f * u::m;
        const auto gap = signed_gap (field, tip + along (dir, reach));
        MOPPE_CHECK (abs (gap - reach) < .045f * u::m);
      }
      // Crossing the cube seam must not step across a contact contour.
      for (const auto sign : { -1.f, 1.f }) {
        const auto p = displacement (Vec3 (sign, .13f, 1.f));
        const auto step = displacement (Vec3 (sign * .00001f, 0, 0));
        MOPPE_CHECK (abs (signed_gap (field, p + step) -
                          signed_gap (field, p - step)) < .0001f * u::m);
      }
    }
  }

  MOPPE_TEST (field_memory_is_bounded_and_independent_of_ray_availability) {
    BoulderWindow window;
    std::vector<BoulderSeed> bank;
    for (unsigned i = 0; i < 130; ++i)
      bank.push_back (
        { { float (i % 13) * 1.8f, 0, float (i / 13) * 1.8f, 1.9f },
          { 0, 1, 0 },
          i });
    const auto refresh = [&] (bool trace, bool fields) {
      window.begin ();
      window.include (bank, {}, {});
      window.finish (trace, fields);
    };
    refresh (false, true);
    const auto nearby = window.stones ();
    const auto* cached = nearby.front ().field.get ();
    MOPPE_CHECK (cached != nullptr);
    std::size_t rows = 0;
    for (const auto& stone : window.stones ()) {
      MOPPE_CHECK (!stone.rays);
      if (stone.field)
        rows += stone.field->rows.size ();
    }
    MOPPE_CHECK (rows <= BoulderWindow::field_rows);
    MOPPE_CHECK (rows + cached->rows.size () > BoulderWindow::field_rows);
    MOPPE_CHECK (!window.stones ().back ().field);
    refresh (true, true);
    MOPPE_CHECK (window.stones ().front ().field.get () == cached);
    MOPPE_CHECK (window.stones ().front ().rays.has_value ());
    refresh (true, false);
    for (const auto& stone : window.stones ())
      MOPPE_CHECK (!stone.field);
  }
}
