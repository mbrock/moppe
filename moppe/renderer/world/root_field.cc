#include <moppe/renderer/world/root_field.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::nhal::world {
  namespace {
    // Work in the specimen's own metres. Each branch is a line of
    // discs whose radius changes along its axis.
    struct Taper {
      meters_t x, z;
      magnitude_t dx, dz;
      meters_t base, tip, length;
      magnitude_t shift;

      meters_t gap (meters_t px, meters_t pz) const {
        const auto u = px - x, v = pz - z;
        const auto along = u * dx + v * dz;
        const auto across = mp_units::abs (v * dx - u * dz);
        // Minimise distance to the centre line minus the radius. The
        // nearest disc lies towards the wide end of the taper.
        const auto at =
          std::clamp (along + shift * across, meters_t {}, length);
        const auto h = along - at;
        return mp_units::sqrt (h * h + across * across) -
               (base + (tip - base) * (at / length));
      }
    };
  }

  RootField::RootField (const render::TreeRoots& roots) {
    if (roots.segments.empty ())
      return;
    std::vector<Taper> branches;
    const meters_t collar = roots.radius * 1.32f;
    meters_t radius = collar;
    for (const auto& branch : roots.segments) {
      // The centre line continues underneath the ground. End the
      // projection where the highest point of the root disappears.
      const meters_t a = branch.base, b = branch.tip;
      const meters_t top = y_of (branch.start) + a;
      const meters_t end = y_of (branch.end) + b;
      if (top <= meters_t {})
        continue;
      const magnitude_t t = end < meters_t {} ? top / (top - end) : 1.f * one;
      const meters_t x = x_of (branch.start);
      const meters_t z = z_of (branch.start);
      const meters_t dx = (x_of (branch.end) - x) * t;
      const meters_t dz = (z_of (branch.end) - z) * t;
      const meters_t length = mp_units::sqrt (dx * dx + dz * dz);
      const meters_t tip = a + (b - a) * t;
      if (length <= mp_units::abs (tip - a))
        continue;
      const magnitude_t k = (tip - a) / length;
      branches.push_back ({ x,
                            z,
                            dx / length,
                            dz / length,
                            a,
                            tip,
                            length,
                            k / mp_units::sqrt (1.f * one - k * k) });
      const meters_t far =
        mp_units::sqrt ((x + dx) * (x + dx) + (z + dz) * (z + dz));
      radius =
        std::max ({ radius, mp_units::sqrt (x * x + z * z) + a, far + tip });
    }
    const meters_t width = radius + roots.radius * 2.5f;
    reach =
      (radius / roots.radius).numerical_value_in (one) * scale_factor[one];
    extent =
      (width / roots.radius).numerical_value_in (one) * scale_factor[one];
    // Two adjacent cells per float4. Store two 12-bit fixed-point
    // distances in each lane. A fragment needs just one table read
    // for the four neighbours, without half support or float bit casts.
    rows.resize (side * side / 2);
    using Line = std::array<float, side + 1>;
    Line last {}, line {};
    for (int j = 0; j <= side; ++j) {
      const meters_t z = width * (float (j) / (side / 2) - 1.f);
      for (int i = 0; i <= side; ++i) {
        const meters_t x = width * (float (i) / (side / 2) - 1.f);
        meters_t d = mp_units::sqrt (x * x + z * z) - collar;
        for (const auto& branch : branches)
          d = std::min (d, branch.gap (x, z));
        const auto ratio = (d / roots.radius).numerical_value_in (one);
        line[i] = std::clamp (std::round ((ratio + 2.f) * 256.f), 0.f, 4095.f);
      }
      if (j) {
        for (int i = 0; i < side; ++i) {
          auto& pair = rows[((j - 1) * side + i) / 2];
          pair[2 * (i % 2)] = last[i] + 4096.f * last[i + 1];
          pair[2 * (i % 2) + 1] = line[i] + 4096.f * line[i + 1];
        }
      }
      last = line;
    }
  }
}
