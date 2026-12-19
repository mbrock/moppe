#include <moppe/gfx/math.hh>
#include <moppe/spatial/grid_steps.hh>
#include <moppe/spatial/search.hh>
#include <tests/test.hh>

#include <algorithm>
#include <functional>
#include <queue>
#include <utility>

#ifdef MOPPE_PROFILE_ALLOCATIONS
#include <nxtrt/alloc_trace.hpp>
#endif

namespace moppe::spatial {
  MOPPE_TEST (search_grid_checks_every_crossed_cell_in_every_neighbourhood) {
    for (unsigned open = 0; open < 65536; ++open) {
      bool free[5][5] {};
      for (unsigned k = 0; k < compass_steps.size (); ++k) {
        const auto [x, z] = compass_steps[k];
        free[x + 2][z + 2] = open & (1u << k);
      }
      unsigned expected = 0;
      for (unsigned k = 0; k < compass_steps.size (); ++k) {
        const auto [x, z] = compass_steps[k];
        if (!free[x + 2][z + 2])
          continue;
        // A knight crosses both cells halfway along its long axis.
        // A diagonal instead touches the two axial cells.
        if (x * x == 4) {
          if (!free[2 + x / 2][2 + z] || !free[2 + x / 2][2])
            continue;
        } else if (z * z == 4) {
          if (!free[2 + x][2 + z / 2] || !free[2][2 + z / 2])
            continue;
        } else if (x && z && (!free[2 + x][2] || !free[2][2 + z]))
          continue;
        expected |= 1u << k;
      }
      MOPPE_CHECK (clear_steps (open) == expected);
    }
  }

  MOPPE_TEST (search_frontier_matches_lexical_ties_and_repeated_visits) {
    using Visit = Estimate<meters_t, unsigned>;
    MinHeap<Visit> open;
    std::priority_queue<Visit, std::vector<Visit>, std::greater<>> expected;
    for (unsigned i = 0; i < 2048; ++i) {
      const auto cost = (i * 73 % 23) * u::m;
      const Visit visit { cost + (i * 31 % 17) * u::m, cost, i % 53 };
      expected.push (visit);
      open.push (visit);
      if (i % 3 == 0) {
        MOPPE_CHECK (open.pop () == expected.top ());
        expected.pop ();
      }
    }
    while (!expected.empty ()) {
      MOPPE_CHECK (!open.empty ());
      MOPPE_CHECK (open.pop () == expected.top ());
      expected.pop ();
    }
    MOPPE_CHECK (open.empty ());
  }

  MOPPE_TEST (search_frontier_reuses_storage_after_a_partial_search) {
    MinHeap<std::pair<meters_t, int>> open;
    open.reserve (512);
#ifdef MOPPE_PROFILE_ALLOCATIONS
    const auto before = nxtrt::alloc_trace::snapshot ();
#endif
    for (int round = 0; round < 4; ++round) {
      open.clear ();
      MOPPE_CHECK (open.empty ());
      for (int i = 511; i >= 0; --i)
        open.push ({ (i / 4) * u::m, i });
      for (int i = 0; i < 290; ++i)
        MOPPE_CHECK (open.pop ().second == i);
    }
#ifdef MOPPE_PROFILE_ALLOCATIONS
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == before.calls);
#endif
  }
}
