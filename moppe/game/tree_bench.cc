#include <moppe/game/tree_bench.hh>

#include <moppe/render/forest_kinds.hh>
#include <moppe/shared/place_ground.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>

namespace moppe::game {
  direction_t TreeBench::radial (radians_t offset) const {
    return unit_direction (direction_value (opening) * moppe::cos (offset) +
                           direction_value (spatial::left_of (opening)) *
                             moppe::sin (offset));
  }

  direction_t TreeBench::at (int joint) const {
    return radial (joint * 10.f * u::deg);
  }

  position_t TreeBench::seat (int joint) const {
    return spatial::moved (root, at (joint), inner () + .20f * u::m);
  }

  std::optional<TreeBench>
  fit_tree_bench (const Glade& glade,
                  std::span<const plan_position_t> trail,
                  std::span<const mov::Trunk> stand,
                  const PlaceGround& ground) {
    if (trail.size () < 2)
      return std::nullopt;
    const auto period = ground.period;
    const auto path_offset = [&] (plan_position_t p) {
      auto nearest = terrain::torus_offset (p, trail.front (), period);
      for (std::size_t i = 1; i < trail.size (); ++i) {
        const auto a = terrain::torus_offset (p, trail[i - 1], period);
        const auto d = terrain::torus_offset (trail[i - 1], trail[i], period);
        if (length (d) < .01f * u::m)
          continue;
        const auto t =
          std::clamp (-scalar_value (dot (a, d) / dot (d, d)), 0.f, 1.f);
        const auto step = a + d * t;
        if (dot (step, step) < dot (nearest, nearest))
          nearest = step;
      }
      return nearest;
    };

    std::optional<TreeBench> best;
    auto cost = 100.f * u::m;
    for (const auto& tree : stand) {
      if (tree.tree_index == mov::Trunk::no_tree ||
          tree.species == std::uint8_t (render::ForestSpecies::Snag) ||
          tree.radius < .06f * u::m || tree.height < 4.f * u::m ||
          tree.clear < 2.1f * u::m)
        continue;
      const auto root = terrain::wrap (plan (tree.root), period);
      const auto rim =
        abs (length (terrain::torus_offset (root, glade.center, period)) -
             glade.radius);
      if (rim > 32.f * u::m || rim >= cost ||
          length (terrain::torus_offset (root, trail.back (), period)) <
            40.f * u::m)
        continue;
      const auto path = path_offset (root);
      const auto walk = length (path);
      if (walk < 1.8f * u::m || walk > 10.f * u::m || rim + walk >= cost)
        continue;
      const auto base = ground.ground (root);
      TreeBench bench {
        .root = terrain::at_elevation (root, base),
        .bark = tree.radius,
        .opening = unit_direction (lift (plan_value (direction_of (path)))),
      };

      // Test a section through the two offsets from the bark, then
      // room for feet and for standing up. Leave the tread undisturbed.
      const auto clear = [&] (direction_t out) {
        for (auto r :
             { bench.inner (), bench.outer (), bench.outer () + .65f * u::m }) {
          const auto p =
            terrain::wrap (plan (spatial::moved (bench.root, out, r)), period);
          const auto y = ground.ground (p);
          if (y <= ground.water (p) || abs (y - base) > .13f * u::m)
            return false;
          if (r <= bench.outer () && length (path_offset (p)) < 1.7f * u::m)
            return false;
          for (const auto& other : stand)
            if (&other != &tree &&
                length (terrain::torus_offset (p, plan (other.root), period)) <
                  other.radius + .50f * u::m)
              return false;
        }
        return true;
      };
      // Keep a single continuous arc. Even a very distant path gets
      // a sixty-degree opening, with no board spanning a rejected ray.
      constexpr int lip = 3;
      int start = lip;
      for (int j = lip; j <= TreeBench::turn - lip; ++j) {
        if (!clear (bench.at (j))) {
          start = j + 1;
          continue;
        }
        if (j - start > bench.last - bench.first) {
          bench.first = start;
          bench.last = j;
        }
      }
      if (bench.last - bench.first < TreeBench::turn / 3)
        continue;
      const auto toward = terrain::torus_offset (root, glade.cove, period);
      const auto gaze = lift (plan_value (direction_of (toward)));
      bench.outlook = bench.first + TreeBench::elbow;
      for (int j = bench.outlook + 1; j <= bench.last - TreeBench::elbow; ++j) {
        if (dot (direction_value (bench.at (j)), gaze) >
            dot (direction_value (bench.at (bench.outlook)), gaze))
          bench.outlook = j;
      }
      best = bench;
      cost = rim + walk;
    }
    return best;
  }
}
