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
}
