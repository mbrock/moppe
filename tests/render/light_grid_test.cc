#include <moppe/renderer/core/light_grid.hh>

#include <tests/test.hh>

#include <array>
#include <cstddef>
#include <stdexcept>

namespace moppe::nhal::core {
  namespace {
    using LightLane = std::array<float, 4>;

    struct LightArena {
      std::array<LightLane, 1024 + 6 + 3> rows;
      unsigned calls = 0;

      Transient allocate (std::size_t n) {
        if (n > sizeof (rows) || ++calls != 1)
          throw std::logic_error ("light table exceeded its slice");
        rows.fill ({ -1, -1, -1, -1 });
        return { rows.data (), 0, n };
      }
    };
  }

  MOPPE_TEST (empty_light_grid_still_binds_one_zero_row) {
    LightArena arena;
    LightLane grid { 1, 2, 3, 4 };
    const auto slice = light_grid (arena, {}, grid);
    MOPPE_CHECK (slice.size == sizeof (LightLane));
    MOPPE_CHECK (grid == LightLane {});
    MOPPE_CHECK (arena.rows[0] == LightLane {});
  }

  MOPPE_TEST (shaded_lamps_keep_their_axis_and_are_distinct_from_fire) {
    using Lamp = render::LocalLight;
    const auto down = unit_direction (Vec3 (0, -1, 0));
    std::array bulbs { Lamp { .source = position (Vec3 (8, 3, 8)),
                              .axis = down,
                              .reach = 5.f * u::m,
                              .color = { 1, 1, 1 },
                              .shape = Lamp::Shape::pendant },
                       Lamp { .source = position (Vec3 (8, 1, 3)),
                              .axis = down,
                              .reach = 2.f * u::m,
                              .color = { 1, 0, 0 },
                              .shape = Lamp::Shape::fire } };
    render::FrameParams params {};
    params.lights = bulbs;
    LightArena arena;
    LightLane grid;
    light_grid (arena, params, grid);
    MOPPE_CHECK ((arena.rows[1025] == LightLane { 0, -1, 0, -2 }));
    MOPPE_CHECK ((arena.rows[1028] == LightLane { 0, -1, 0, -1 }));
  }

  MOPPE_TEST (vault_lights_reach_the_road_but_not_open_air) {
    using Lamp = render::LocalLight;
    const auto wall = unit_direction (Vec3 (1, 0, 0));
    std::array bulbs { Lamp { .source = position (Vec3 (8, 5, 8)),
                              .axis = wall,
                              .reach = 6.f * u::m,
                              .color = { 1, .7f, .4f },
                              .shape = Lamp::Shape::tunnel },
                       Lamp { .source = position (Vec3 (8, 2, 8)),
                              .axis = unit_direction (Vec3 (0, 0, 1)),
                              .reach = 4.f * u::m,
                              .color = { 1, 1, 1 },
                              .shape = Lamp::Shape::dipped } };
    render::FrameParams params {};
    params.lights = bulbs;
    LightArena arena;
    LightLane grid;
    light_grid (arena, params, grid);
    MOPPE_CHECK (grid[2] == 1);
    MOPPE_CHECK (arena.rows[16 * 32 + 16][1] == 2);
    MOPPE_CHECK ((arena.rows[1025] == LightLane { 0, 0, 1, 1 }));
    MOPPE_CHECK ((arena.rows[1028] == LightLane { 1, 0, 0, -3 }));
  }

  MOPPE_TEST (light_cells_borrow_the_projector_first_table_at_world_scale) {
    using Lamp = render::LocalLight;
    const auto ahead = unit_direction (Vec3 (0, 0, 1));
    // The spill ends just short of the seam. Rounding its true position
    // to the nearest float in world space would also put it in cell 17.
    std::array lamps { Lamp { .source = position (Vec3 (70015, 2, 5)),
                              .axis = ahead,
                              .reach = 1.f * u::m,
                              .color = { 0, 1, 0 },
                              .shape = Lamp::Shape::spill,
                              .residual = displacement (Vec3 (-.0002f, 0, 0)) },
                       Lamp { .source = position (Vec3 (70016, 2, 5)),
                              .axis = ahead,
                              .reach = 1.f * u::m,
                              .color = { 1, 0, 0 },
                              .shape = Lamp::Shape::full } };
    render::FrameParams params {};
    params.camera_pos = position (Vec3 (70000, 1, 0));
    params.lights = lamps;
    params.rain = .5f * scale_factor[one];
    LightArena arena;
    LightLane grid;
    const auto slice = light_grid (arena, params, grid);
    MOPPE_CHECK (slice.size == sizeof (arena.rows));
    MOPPE_CHECK ((grid == LightLane { 32, 1.f / 16, 1, .5f }));
    const auto& rows = arena.rows;
    constexpr int here = 16 * 32 + 16;
    MOPPE_CHECK (rows[here][0] == 1030 && rows[here][1] == 2);
    MOPPE_CHECK (rows[here + 1][0] == 1032 && rows[here + 1][1] == 1);
    MOPPE_CHECK (rows[here + 2][0] == 1033 && rows[here + 2][1] == 0);
    MOPPE_CHECK ((rows[1024] == LightLane { 16, 1, 5, 1 }));
    MOPPE_CHECK (rows[1027][0] == 15.f - .0002f);
    MOPPE_CHECK ((rows[1030] == LightLane { 1024, 0, 0, 0 }));
    MOPPE_CHECK ((rows[1031] == LightLane { 1027, 0, 0, 0 }));
    MOPPE_CHECK ((rows[1032] == LightLane { 1024, 0, 0, 0 }));
  }
}
