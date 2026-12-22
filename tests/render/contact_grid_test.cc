#include <moppe/renderer/world/contact_grid.hh>
#include <moppe/renderer/world/scatter_grid.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace moppe::nhal::world {
  namespace {
    using ContactRow = std::array<float, 4>;
    struct ContactArena {
      std::vector<ContactRow> rows;

      Transient allocate (std::size_t n) {
        if (n % sizeof (ContactRow))
          throw std::logic_error ("ground contact stride");
        rows.assign (n / sizeof (ContactRow), { -1, -1, -1, -1 });
        return { rows.data (), 0, n };
      }
    };
  }

  MOPPE_TEST (ground_scatter_has_independent_chip_and_shrub_ranges) {
    using Grid = ScatterGrid;
    const auto reset = [] (bool enabled, bool shrubs) {
      std::vector<std::uint32_t> data (Grid::size (enabled, shrubs), 42);
      Grid::reset (data, enabled, shrubs);
      return data;
    };
    const auto empty = reset (false, true);
    MOPPE_CHECK (empty.size () == Grid::header);
    MOPPE_CHECK (std::ranges::all_of (empty, [] (auto n) { return !n; }));
    const auto chips = reset (true, false);
    MOPPE_CHECK (chips.size () == Grid::roots);
    MOPPE_CHECK (chips[0] * chips[0] + chips[3] == Grid::roots);
    MOPPE_CHECK (!chips[4] && !chips[5]);

    const auto both = reset (true, true);
    MOPPE_CHECK (both[5] && both[6] == Grid::roots);
    MOPPE_CHECK (both[6] + 2 * both[5] * both[5] == both.size ());
    MOPPE_CHECK (both[7] == 650);
    MOPPE_CHECK (std::ranges::all_of (
      std::span (both).subspan (both[3]), [] (auto n) { return !n; }));
  }

  MOPPE_TEST (nearest_planting_vertex_covers_every_stool_in_reach) {
    // At every possible eye phase the scatter and the four reads in
    // stool-contact must stay inside the same 80 x 80 frame window.
    constexpr auto pitch = ScatterGrid::pitch;
    constexpr int half = ScatterGrid::width / 2;
    for (int step = 0; step <= 100; ++step) {
      const auto phase = pitch * (step / 100.f);
      for (int sign : { -1, 1 }) {
        const auto p = phase + sign * 24.f * u::m;
        const int lo = half + int (std::floor (
                                (p / pitch).numerical_value_in (one) - .5f));
        MOPPE_CHECK (lo >= 0 && lo + 1 < 2 * half);
        // The closest excluded root sits 10% inside the next cell.
        const auto left = (float (lo - half) - .1f) * pitch;
        const auto right = (float (lo - half) + 2.1f) * pitch;
        MOPPE_CHECK (std::min (p - left, right - p) > .36f * u::m);
      }
    }
  }

  MOPPE_TEST (off_empty_and_distant_contacts_only_bind_a_zero_header) {
    ContactArena arena;
    render::FrameParams params;
    std::array feet { render::GroundContact { .radius = .052f * u::m } };
    params.contacts = feet;
    for (int i = 0; i < 3; ++i) {
      auto slice = contact_grid (arena, params);
      MOPPE_CHECK (slice.size == sizeof (ContactRow));
      MOPPE_CHECK (arena.rows[0] == ContactRow {});
      params.contact_view = render::ContactView::material;
      params.camera_pos = position (Vec3 (0, 0, 60));
      if (i)
        params.contacts = {};
    }
  }

  MOPPE_TEST (contact_field_reaches_loose_chips_without_a_parent) {
    ContactArena arena;
    render::FrameParams params;
    params.contact_view = render::ContactView::field;
    const auto slice = contact_grid (arena, params);
    MOPPE_CHECK (slice.size == sizeof (ContactRow));
    MOPPE_CHECK ((arena.rows[0] ==
                  ContactRow { float (render::ContactView::field), 0, 0, 0 }));
  }

  MOPPE_TEST (tyre_cells_keep_the_latest_passes_without_touching_solids) {
    ContactArena arena;
    render::FrameParams params;
    params.camera_pos =
      at_height (plan_position (79999.75f, 79999.75f), 93.f * u::m);
    const auto period = plan_extent (80000.f * u::m, 80000.f * u::m);
    const auto end = terrain::nearest_image (
      plan_position (.25f, 0), plan (params.camera_pos), period);
    std::array<render::TyreMark, 8> marks;
    for (unsigned i = 0; i < marks.size (); ++i) {
      marks[i] = { end - plan_displacement (.75f * u::m, meters_t {}),
                   end,
                   float (i) * u::m,
                   .065f * u::m,
                   .25f * proportion[one],
                   { .009f * u::m, .0036f * u::m },
                   { .011f * u::m, .0066f * u::m } };
    }
    params.tyre_marks = marks;
    std::uint32_t header = 0;
    contact_grid (arena, params, {}, {}, &header);
    const auto& rows = arena.rows;
    MOPPE_CHECK (header == 1 && rows[0] == ContactRow {});
    MOPPE_CHECK ((rows.at (header) == ContactRow { -1, 0, 2, 1 }));
    for (unsigned i = 1; i <= 2; ++i) {
      const auto cell = rows.at (header + i);
      MOPPE_CHECK (cell[1] == 6.f);
      for (unsigned k = 0; k < 6; ++k) {
        const auto j = unsigned (cell[0]) + 3 * k;
        MOPPE_CHECK ((rows.at (j) == ContactRow { -.25f, .25f, 1, 0 }));
        MOPPE_CHECK (
          (rows.at (j + 1) == ContactRow { .75f, float (7 - k), .065f, .25f }));
        MOPPE_CHECK (
          (rows.at (j + 2) == ContactRow { .009f, .0036f, .011f, .0066f }));
      }
    }
    std::array feet { render::GroundContact { .at = params.camera_pos,
                                              .radius = .1f * u::m } };
    params.contact_view = render::ContactView::material;
    params.contacts = feet;
    params.tyre_marks = {};
    contact_grid (arena, params, {}, {}, &header);
    MOPPE_CHECK (!header);
    const auto solid = rows;
    params.tyre_marks = marks;
    contact_grid (arena, params, {}, {}, &header);
    MOPPE_CHECK (header == solid.size ());
    MOPPE_CHECK (std::equal (solid.begin (), solid.end (), rows.begin ()));
    MOPPE_CHECK (rows.at (header + 1)[0] == float (header + 3));
    params.camera_pos =
      at_height (plan_position (79999.f, 79900.f), 93.f * u::m);
    contact_grid (arena, params, {}, {}, &header);
    MOPPE_CHECK (!header && rows.size () == 1);
  }

  MOPPE_TEST (tyre_grid_covers_both_berms_at_any_scale) {
    const render::RutSection berm { .016f * u::m, .009f * u::m };
    const std::array marks { render::TyreMark { .from = plan_position (0, 0),
                                                .to = plan_position (0, .5f),
                                                .half_width = .65f * u::m,
                                                .entry = berm,
                                                .exit = berm } };
    const auto rows = tyre_grid (marks, plan_position (0, 0), 1);
    MOPPE_CHECK ((rows.at (0) == ContactRow { -2, -2, 4, 4 }));
    // Both cells at 1.1 m from the centreline see the outer toe.
    for (unsigned cell : { 9u, 12u })
      MOPPE_CHECK (rows.at (cell)[1] == 1.f);
    const render::RutSection shallow { .001f * u::m, .0004f * u::m };
    const std::array small { render::TyreMark { .from =
                                                  plan_position (.1f, .05f),
                                                .to = plan_position (.9f, .05f),
                                                .half_width = .01f * u::m,
                                                .entry = shallow,
                                                .exit = shallow } };
    const auto near = tyre_grid (small, plan_position (0, 0), 1);
    MOPPE_CHECK ((near.at (0) == ContactRow { 0, 0, 1, 1 }));
  }

  MOPPE_TEST (contact_sections_overlap_across_both_seams_and_bins) {
    using Foot = render::GroundContact;
    const auto period = plan_extent (80000.f * u::m, 80000.f * u::m);
    const auto eye = position (Vec3 (79999.75f, 93.f, 79999.75f));
    const auto trunk =
      terrain::nearest_image (position (Vec3 (0, 91.f, 0)), eye, period);
    const auto axis = unit_direction (Vec3 (.6f, 0, .8f));
    std::array feet {
      Foot { Foot::Kind::bark, trunk, .14f * u::m },
      Foot { Foot::Kind::timber, eye, .08f * u::m, axis, .27f * u::m }
    };
    render::FrameParams params;
    params.camera_pos = eye;
    params.contact_view = render::ContactView::field;
    params.contacts = feet;
    ContactArena arena;
    const auto slice = contact_grid (arena, params);
    const auto& rows = arena.rows;
    const int side = int (rows[0][1]);
    MOPPE_CHECK (rows[0][0] == 2);
    MOPPE_CHECK (rows[0][2] == .5f && rows[0][3] == .6f);
    MOPPE_CHECK (slice.size == (1 + side * side + 16) * sizeof (ContactRow));
    for (int z = 0; z < side; ++z)
      for (int x = 0; x < side; ++x) {
        const auto& cell = rows.at (1 + z * side + x);
        if ((x != side / 2 && x != side / 2 - 1) ||
            (z != side / 2 && z != side / 2 - 1)) {
          MOPPE_CHECK (cell[1] == 0.f);
          continue;
        }
        MOPPE_CHECK (cell[1] == 2.f);
        const auto index = std::size_t (cell[0]);
        MOPPE_CHECK ((rows.at (index) == ContactRow { .25f, .25f, .14f, 1 }));
        MOPPE_CHECK (rows.at (index + 1)[2] == 0.f);
        MOPPE_CHECK (rows.at (index + 1)[3] == -2.f);
        MOPPE_CHECK ((rows.at (index + 2) == ContactRow { 0, 0, .08f, 2 }));
        MOPPE_CHECK ((rows.at (index + 3) == ContactRow { .6f, .8f, .27f, 0 }));
      }
  }

  MOPPE_TEST (a_large_stone_keeps_one_contour_across_the_field_handoff) {
    // At 35 metres the block in Temple 006 was outside the local
    // lighting window. Check both table addresses during the approach.
    const std::array<BoulderSeed, 2> seeds { {
      { { 35, 0, 0, 4.f }, { 0, 1, 0 }, 17u },
      { { 35, 0, 0, .4f }, { 0, 1, 0 }, 18u },
    } };
    BoulderWindow window;
    render::FrameParams params;
    params.contact_view = render::ContactView::material;
    ContactArena arena;
    const auto refresh = [&] (position_t eye) {
      params.camera_pos = eye;
      window.begin ();
      window.include (seeds, eye, {}, true);
      window.finish (true, true);
      contact_grid (arena, params, window.stones ());
    };
    refresh ({});
    MOPPE_CHECK (window.stones ().size () == 1);
    const auto& far = window.stones ().front ();
    MOPPE_CHECK (!far.field && !far.rays && far.coarse);
    const auto* cached = far.coarse.get ();
    MOPPE_CHECK (cached->side == BoulderWindow::coarse_cells);
    MOPPE_CHECK (far.coverage == 1.f * proportion[one]);
    const int side = int (arena.rows[0][1]);
    const auto bin = 1 + (side + 1) * (side / 2) + 17;
    MOPPE_CHECK (arena.rows.at (bin)[3] == 1.f);

    refresh (position ({ 9, 0, 0 }));
    const auto& mid = window.stones ().front ();
    MOPPE_CHECK (mid.field && mid.coarse.get () == cached);
    MOPPE_CHECK (mid.transition > blend_weight_t {} &&
                 mid.transition < 1.f * blend_weight[one]);
    const auto& span = arena.rows.at (1 + (side + 1) * (side / 2) + 13);
    const auto index = std::size_t (span[0]);
    MOPPE_CHECK (arena.rows.at (index)[3] > 4.f);
    const auto& axes = arena.rows.at (index + 1);
    const auto next = std::size_t (axes[0]) +
                      BoulderField::row_count (int (axes[1]));
    MOPPE_CHECK (arena.rows.at (next) == mid.coarse->rows.front ());
    MOPPE_CHECK (arena.rows.at (next + mid.coarse->rows.size () - 1) ==
                 mid.coarse->rows.back ());

    refresh (position ({ 18, 0, 0 }));
    const auto& near = window.stones ().front ();
    MOPPE_CHECK (near.field && !near.coarse && near.rays);
    MOPPE_CHECK (near.transition == blend_weight_t {});
    refresh (position ({ -24, 0, 0 }));
    MOPPE_CHECK (window.stones ().front ().coverage < 1.f * proportion[one]);
    refresh (position ({ -30, 0, 0 }));
    MOPPE_CHECK (window.stones ().empty ());
  }

  MOPPE_TEST (outcrop_budget_fades_the_last_admitted_block) {
    std::array<BoulderSeed, BoulderWindow::outcrop_count + 4> seeds {};
    for (unsigned i = 0; i < seeds.size (); ++i) {
      seeds[i] = { { 32.f + .5f * i, 0, 0, 1.f }, { 0, 1, 0 }, i };
    }
    BoulderWindow window;
    window.begin ();
    window.include (seeds, {}, {}, true);
    window.finish (false, true);
    const auto stones = window.stones ();
    constexpr auto last = BoulderWindow::outcrop_count - 1;
    MOPPE_CHECK (stones.front ().coverage == 1.f * proportion[one]);
    MOPPE_CHECK (stones[last].coverage > proportion_t {});
    MOPPE_CHECK (stones[last].coverage < stones[last - 1].coverage);
    MOPPE_CHECK (stones[last].coarse && !stones[last].field);
    MOPPE_CHECK (stones[last + 1].coverage == proportion_t {});
    MOPPE_CHECK (!stones[last + 1].primary ());
  }

  MOPPE_TEST (neighbouring_contact_cells_share_one_sculpted_volume) {
    const auto eye = position (Vec3 (79999.75f, 93.f, 79999.75f));
    const auto period = plan_extent (80000.f * u::m, 80000.f * u::m);
    const std::array<BoulderSeed, 1> stones {
      { { { .25f, 92.f, 0.f, .75f }, { 0, 1, 0 }, 17u } }
    };
    BoulderWindow window;
    window.begin ();
    window.include (stones, eye, period);
    window.finish (false, true);
    const auto nearby = window.stones ();
    const auto& field = *nearby.front ().field;
    render::FrameParams params;
    params.camera_pos = eye;
    params.contact_view = render::ContactView::field;
    ContactArena arena;
    contact_grid (arena, params, window.stones ());
    const auto& rows = arena.rows;
    const auto start = rows.size () - field.rows.size ();
    MOPPE_CHECK (std::equal (
      field.rows.begin (), field.rows.end (), rows.begin () + start));
    const int side = int (rows.at (0)[1]);
    int touched = 0;
    for (int i = 1; i <= side * side; ++i) {
      const auto& span = rows.at (i);
      if (!span[1])
        continue;
      ++touched;
      MOPPE_CHECK (span[1] == 1.f);
      const auto base = std::size_t (span[0]);
      MOPPE_CHECK (base + 1 < start);
      MOPPE_CHECK ((rows.at (base) ==
                    ContactRow { .5f, .25f, meters_value (field.bound), 4.f }));
      MOPPE_CHECK (
        (rows.at (base + 1) ==
         ContactRow { float (start), float (field.side), 1.f, -1.f }));
    }
    MOPPE_CHECK (touched >= 4);
    // Wood and bearing stones occupy the front of a cell's span.
    // The mirror starts on its last entry and reaches the very same
    // mesh from any side of the world seam.
    std::array posts { render::GroundContact {
      .kind = render::GroundContact::Kind::timber,
      .at = eye,
      .radius = .31f * u::m } };
    params.contacts = posts;
    contact_grid (arena, params, window.stones ());
    const auto& patches = BoulderField::reflection_patches ();
    const auto mirror =
      rows.size () - field.rows.size () - field.mirror.size ();
    MOPPE_CHECK (std::equal (
      field.mirror.begin (), field.mirror.end (), rows.begin () + mirror));
    for (int j : { -1, 0 })
      for (int i : { -1, 0 }) {
        const auto& cell = rows.at (1 + (side / 2 + j) * side + side / 2 + i);
        MOPPE_CHECK (cell[1] == 2 && cell[3] == 1);
        const auto first = std::size_t (cell[0] + 2 * (cell[1] - cell[3]));
        MOPPE_CHECK (rows.at (first)[3] == 4.f);
        MOPPE_CHECK (std::size_t (rows.at (first + 1)[0]) == mirror + 263);
        MOPPE_CHECK (std::size_t (cell[2]) + patches.size () == mirror);
        MOPPE_CHECK (std::equal (patches.begin (),
                                 patches.end (),
                                 rows.begin () + std::size_t (cell[2])));
      }
    params.contact_view = render::ContactView::off;
    contact_grid (arena, params, window.stones ());
    MOPPE_CHECK (arena.rows.size () == 1 && arena.rows[0] == ContactRow {});
  }

  MOPPE_TEST (root_section_preserves_the_taper_and_the_buried_tip) {
    // At x = 5.25 the crown of the branch goes underground.
    // Including its buried continuation would push the field further.
    render::TreeRoots tree {
      .radius = 1.f * u::m,
      .segments = {
        { position (Vec3 (1.5f, .5f, 0.f)),
          position (Vec3 (6.f, -.4f, 0.f)),
          .75f * u::m,
          .15f * u::m },
      },
    };
    const RootField field (tree);
    MOPPE_CHECK (field.rows.size () == 96 * 96 / 2);
    MOPPE_CHECK (std::abs (field.extent.numerical_value_in (one) - 8.f) <
                 .0001f);
    const auto sample = [&] (int x, int z, int dx, int dz) {
      auto pair =
        unsigned (field.rows.at (z * 48 + x / 2).at (2 * (x % 2) + dz));
      return float ((pair >> (dx * 12)) & 4095) / 256.f - 2.f;
    };
    MOPPE_CHECK (std::abs (sample (48, 48, 0, 0) + 1.32f) < .002f);
    MOPPE_CHECK (std::abs (sample (72, 48, 0, 0) + 5.f / 12) < .002f);
    MOPPE_CHECK (std::abs (sample (23, 47, 1, 1) - 2.68f) < .002f);
    MOPPE_CHECK (std::abs (sample (83, 47, 1, 1) - .5f) < .002f);
    for (int i = 1; i < field.side; ++i)
      for (int j = 1; j < field.side; ++j) {
        const auto d = sample (i, j, 0, 0);
        MOPPE_CHECK (d == sample (i - 1, j, 1, 0));
        MOPPE_CHECK (d == sample (i, j - 1, 0, 1));
      }
  }

  MOPPE_TEST (planted_trees_share_their_rotated_variant_only_once) {
    const auto library = render::build_tree_archetypes (3, 3);
    std::vector<RootField> roots;
    for (const auto& specimen : library.roots)
      roots.emplace_back (specimen);
    MOPPE_CHECK (roots.size () == 3 * render::forest_species_count);
    using Foot = render::GroundContact;
    const auto axis = unit_direction (Vec3 (.6f, 0, .8f));
    const auto planted = [&] (unsigned seed, float x) {
      return Foot {
        .kind = Foot::Kind::bark,
        .at = position (Vec3 (x, 0, .1f)),
        .radius = .23f * u::m,
        .along = axis,
        .tree = Foot::Tree { render::ForestSpecies::Conifer, seed },
      };
    };
    std::array feet { planted (5, .2f), planted (8, .9f), planted (4, 66.f) };
    render::FrameParams params;
    params.contact_view = render::ContactView::material;
    params.contacts = feet;
    ContactArena arena;
    contact_grid (arena, params, {}, roots);
    const auto& rows = arena.rows;
    const auto& variant = roots.at (5);
    MOPPE_CHECK (!variant.rows.empty ());
    const int side = int (rows.at (0)[1]);
    const auto last = rows.at (side * side);
    const auto table = std::size_t (last[0] + 2 * last[1]);
    MOPPE_CHECK (rows.size () == table + variant.rows.size ());
    MOPPE_CHECK (std::equal (
      variant.rows.begin (), variant.rows.end (), rows.begin () + table));
    const auto cell = rows.at (1 + (side + 1) * (side / 2));
    MOPPE_CHECK (cell[1] == 2.f);
    for (int i = 0; i < 2; ++i) {
      const auto turn = rows.at (std::size_t (cell[0]) + 2 * i + 1);
      MOPPE_CHECK ((
        turn ==
        ContactRow {
          .6f, .8f, -float (table), variant.extent.numerical_value_in (one) }));
    }
    params.contact_view = render::ContactView::off;
    contact_grid (arena, params, {}, roots);
    MOPPE_CHECK (arena.rows.size () == 1 && arena.rows[0] == ContactRow {});
  }
}
