#include <moppe/renderer/world/contact_grid.hh>
#include <moppe/terrain/torus.hh>

#include <tests/test.hh>

#include <array>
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
    params.contact_view = render::ContactView::off;
    contact_grid (arena, params, window.stones ());
    MOPPE_CHECK (arena.rows.size () == 1 && arena.rows[0] == ContactRow {});
  }
}
