#include <moppe/renderer/world/boulder_field.hh>
#include <moppe/renderer/world/boulder_hull.hh>

#include <algorithm>
#include <cmath>
#include <span>
#include <stdexcept>

namespace moppe::nhal::world {
  namespace {
    // All coordinates here are divided by the enclosing radius. In this
    // frame a direction on a cube face has one coordinate equal to ±1.
    // The projected triangle on each face is small. Only visit its box.
    // Test the three oriented edges in 3D so two faces agree on the rim.
    void project_triangle (const displacement_t& pa,
                           const displacement_t& pb,
                           const displacement_t& pc,
                           meters_t bound,
                           int side,
                           std::span<BoulderField::Lane> image) {
      const auto a = displacement_value (pa) / meters_value (bound);
      const auto b = displacement_value (pb) / meters_value (bound);
      const auto c = displacement_value (pc) / meters_value (bound);
      const auto ab = cross (a, b);
      const auto bc = cross (b, c);
      const auto ca = cross (c, a);
      const auto area = cross (b - a, c - a);
      const auto volume = dot (area, a);
      if (volume <= 0.f)
        return;
      const auto normal = normalized (area);
      const meters_t intercept = dot (a, normal) * bound;
      const int pitch = side + 1;
      constexpr auto epsilon = 1.e-6f;
      for (int face = 0; face < 6; ++face) {
        const int z = face / 2, x = (z + 1) % 3, y = (z + 2) % 3;
        const auto sign = face % 2 ? -1.f : 1.f;
        const auto az = sign * a[z], bz = sign * b[z], cz = sign * c[z];
        const auto far = std::max ({ az, bz, cz });
        if (far <= 0.f)
          continue;
        const auto outside = [&] (int i) {
          return std::min ({ a[i], b[i], c[i] }) > far + epsilon ||
                 std::max ({ a[i], b[i], c[i] }) < -far - epsilon;
        };
        if (outside (x) || outside (y))
          continue;
        const auto span = [&] (int i) -> std::pair<int, int> {
          if (std::min ({ az, bz, cz }) <= 0.f)
            return { 0, side };
          const auto qa = a[i] / az, qb = b[i] / bz, qc = c[i] / cz;
          const auto low = std::max (-1.f, std::min ({ qa, qb, qc }) - epsilon);
          const auto high = std::min (1.f, std::max ({ qa, qb, qc }) + epsilon);
          if (low > high)
            return { 1, 0 };
          return { int (std::ceil ((low + 1.f) * (.5f * side))),
                   int (std::floor ((high + 1.f) * (.5f * side))) };
        };
        const auto [x0, x1] = span (x);
        const auto [y0, y1] = span (y);
        Vec3 ray {};
        ray[z] = sign;
        for (int j = y0; j <= y1; ++j) {
          ray[y] = float (2 * j - side) / side;
          for (int i = x0; i <= x1; ++i) {
            ray[x] = float (2 * i - side) / side;
            if (dot (ray, ab) < -epsilon || dot (ray, bc) < -epsilon ||
                dot (ray, ca) < -epsilon)
              continue;
            const auto slope = dot (normal, ray);
            if (slope <= 0.f)
              continue;
            auto& at = image[(face * pitch + j) * pitch + i];
            // Use the outer exit if a sharp cut has folded over.
            if (at[0] == 0.f ||
                meters_value (intercept) * at[0] > at[1] * slope) {
              at[0] = slope;
              at[1] = meters_value (intercept);
            }
          }
        }
      }
    }

    // A sharp tip may fall between all four directions. Grow a sphere
    // around each vertex into nearby samples. A surface at a given
    // distance must enclose these balls at the same radius.
    void preserve_tips (const BoulderHull& hull,
                        int n,
                        meters_t radius,
                        std::span<meters_t> image) {
      const auto spacing = 2.f / float (n);
      const int pitch = n + 1;
      for (const displacement_t& pt : hull.offsets) {
        const auto p = displacement_value (pt);
        const auto m =
          std::max ({ std::abs (p[0]), std::abs (p[1]), std::abs (p[2]) });
        if (!(m > 0.f))
          continue;
        const int z = m == std::abs (p[0]) ? 0 : m == std::abs (p[1]) ? 1 : 2;
        const int face = z * 2 + (p[z] < 0.f);
        const auto u = p[(z + 1) % 3], v = p[(z + 2) % 3];
        const int i = std::clamp (int (.5f * n * (u / m + 1.f)), 0, n - 1);
        const int j = std::clamp (int (.5f * n * (v / m + 1.f)), 0, n - 1);
        const auto c =
          dot (p, p) - meters_value (radius) * meters_value (radius);
        for (int y = std::max (0, j - 1); y <= std::min (n, j + 2); ++y)
          for (int x = std::max (0, i - 1); x <= std::min (n, i + 2); ++x) {
            const auto a = x * spacing - 1.f, b = y * spacing - 1.f;
            const auto centre =
              (m + a * u + b * v) / std::sqrt (1.f + a * a + b * b);
            const auto det = centre * centre - c;
            if (det > 0.f) {
              auto& r = image[(face * pitch + y) * pitch + x];
              r = std::max (r, (centre + std::sqrt (det)) * u::m);
            }
          }
      }
    }

    // Propagate the radius of a constant-distance surface. For radial
    // distance r on the unit sphere an outward step ds along the normal
    // advances r by ds sqrt(1 + |grad r|^2/r^2). A rock corner rounds
    // with distance instead of projecting its tangent plane forever.
    // Use upwind differences towards the larger neighbouring radii.
    void advance_front (std::span<const meters_t> old,
                        std::span<meters_t> next,
                        int n,
                        meters_t step) {
      const auto uphill = [] (meters_t left, meters_t here, meters_t right) {
        const auto rise = std::max (meters_t {}, std::max (left, right) - here);
        return left > right ? -rise : rise;
      };
      const int pitch = n + 1;
      for (int line = 0; line < 6 * pitch; ++line) {
        const auto y = line % pitch;
        const auto v = float (2 * y - n) / n;
        for (int x = 0; x <= n; ++x) {
          const auto u = float (2 * x - n) / n;
          const auto i = line * pitch + x;
          const meters_t r = old[i];
          const auto a = uphill (old[i - (x > 0)], r, old[i + (x < n)]);
          const auto b =
            uphill (old[i - (y > 0) * pitch], r, old[i + (y < n) * pitch]);
          // Inverse metric of normalize(u,v,1), and grid spacing 2/n.
          const auto c = u * a + v * b;
          const auto norm2 =
            ((a * a + b * b + c * c) / (r * r)).numerical_value_in (one);
          const auto g2 = .25f * n * n * (1.f + u * u + v * v) * norm2;
          next[i] = r + step * std::sqrt (1.f + g2);
        }
      }
    }

    void join_faces (std::span<meters_t> next, int n) {
      const int pitch = n + 1;
      // A face in cyclic order (z,x,y) meets the next (x,y,z) on
      // column ±1 of the first and row ±1 of the second, without a flip.
      // Visit the corners a second time to join all three charts.
      for (int z = 0; z < 6; ++z)
        for (int x = 0; x < 2; ++x) {
          const int a = (z % 3) * 2;
          const int b = ((z + 1) % 3) * 2;
          for (int y = 0; y < 2; ++y)
            for (int i = 0; i <= n; i += z < 3 ? 1 : n) {
              auto& r = next[((a + x) * pitch + i) * pitch + (1 - y) * n];
              auto& s = next[((b + y) * pitch + (1 - x) * n) * pitch + i];
              r = s = std::max (r, s);
            }
        }
    }
  }

  const BoulderField::Patches& BoulderField::reflection_patches () {
    // Pack the corners A, B, C with their succeeding midpoints AB,
    // BC, CA. Each number is two unsigned bytes, exact in a float.
    static const auto table = [] {
      const auto fine = std::span (boulder_topology ().indices).subspan (60);
      Patches result {};
      for (int k = 0; k < patches; ++k) {
        const auto f = fine.subspan (12 * k, 12);
        result[k] = { float (f[0] + 256 * f[1]),
                      float (f[4] + 256 * f[5]),
                      float (f[8] + 256 * f[2]),
                      0.f };
      }
      return result;
    }();
    return table;
  }

  int BoulderField::cells (meters_t radius) {
    // Angular interpolation error grows with radius and decreases roughly
    // quadratically with resolution. Keep the table fixed as the eye moves.
    const auto r = (radius / (1.f * u::m)).numerical_value_in (one);
    return std::clamp (int (std::round (24.f * std::sqrt (r))), 8, 36);
  }

  BoulderField::BoulderField (const BoulderHull& hull, int cells)
      : side (cells), rows (row_count (cells)) {
    for (const auto& p : hull.offsets)
      bound = std::max (bound, p.magnitude ());
    if (side <= 0 || !(bound > meters_t {}))
      throw std::invalid_argument ("empty stone contact field");
    const int pitch = side + 1;
    std::vector<meters_t> image (rows.size ()), next (rows.size ());
    const auto faces = std::span (boulder_topology ().indices).subspan (60);
    // Bound a group after sculpting. A sharply cut face can leave
    // the cone of its original patch. The sphere contains every corner
    // and therefore all the triangles between them.
    const auto sphere = [&] (std::span<const std::uint16_t> group) {
      displacement_t centre {};
      for (const auto i : group)
        centre += hull.offsets[i];
      centre /= float (group.size ());
      meters_t r {};
      for (const auto i : group)
        r = std::max (r, (hull.offsets[i] - centre).magnitude ());
      const auto p = displacement_value (centre);
      return Lane { p[0], p[1], p[2], meters_value (r + .00002f * u::m) };
    };
    for (int k = 0; k < parents; ++k)
      mirror[k] = sphere (faces.subspan (48 * k, 48));
    for (int k = 0; k < patches; ++k)
      mirror[parents + k] = sphere (faces.subspan (12 * k, 12));
    for (int k = 0; k < vertices; ++k) {
      const auto p = displacement_value (hull.offsets[k]);
      mirror[parents + patches + k] = { p[0], p[1], p[2], 0.f };
    }
    const auto tint = hull.tint;
    mirror.back () = { tint.r / 255.f, tint.g / 255.f, tint.b / 255.f, 1.f };
    for (std::size_t k = 0; k < faces.size (); k += 3)
      project_triangle (hull.offsets[faces[k]],
                        hull.offsets[faces[k + 1]],
                        hull.offsets[faces[k + 2]],
                        bound,
                        side,
                        rows);
    // The first two lanes represent slope * projected depth - intercept
    // in metres, so the distance on a single facet is exact. Convert to
    // a true radial length before propagating the outer fronts.
    for (int j = 0; j < pitch; ++j)
      for (int i = 0; i < pitch; ++i) {
        const auto x = float (2 * i - side) / side;
        const auto y = float (2 * j - side) / side;
        const auto length = std::sqrt (1.f + x * x + y * y);
        for (int face = 0; face < 6; ++face) {
          const auto k = (face * pitch + j) * pitch + i;
          auto& plane = rows[k];
          if (plane[0] <= 0.f) {
            plane[0] = length;
            plane[1] = .5f * meters_value (bound);
          }
          image[k] = std::min (bound, (plane[1] * length / plane[0]) * u::m);
        }
      }
    meters_t distance {};
    // Take about one angular cell per step. The physical stride grows
    // with the advancing surface. Join all twelve seams on every step.
    for (int layer = 2; layer < 4; ++layer) {
      const auto target = levels[layer];
      while (distance < target) {
        const meters_t step =
          std::min (target - distance, (.7f * bound + distance) / float (side));
        advance_front (image, next, side, step);
        if (step == target - distance)
          preserve_tips (hull, side, target, next);
        join_faces (next, side);
        image.swap (next);
        distance += step;
      }
      // Projected inverse depth interpolates linearly on a plane.
      for (std::size_t k = 0; k < rows.size (); ++k) {
        const int i = int (k) % pitch, j = (int (k) / pitch) % pitch;
        const auto x = float (2 * i - side) / side;
        const auto y = float (2 * j - side) / side;
        rows[k][layer] =
          std::sqrt (1.f + x * x + y * y) / meters_value (image[k]);
      }
    }
  }
}
