#pragma once

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include <nxt/function-ref.hpp>

namespace moppe::terrain {
  struct ContourMesh {
    std::vector<displacement_t> vertices;
    std::vector<std::uint32_t> indices;
  };

  // Negative inside, zero outside. The field must extend 1% of a step
  // beyond the lattice for central differences. Boundary cells contribute
  // vertices but only edges surrounded by four cells generate triangles.
  inline ContourMesh
  dual_contour (displacement_t lower,
                std::array<int, 3> cells,
                meters_t step,
                nxt::function_ref<meters_t (displacement_t)> field) {
    using Grid = std::array<int, 3>;
    if (!(step > meters_t::zero ()) || !std::isfinite (meters_value (step)))
      throw std::invalid_argument ("Invalid contour spacing");
    std::size_t count = 1;
    for (int n : cells) {
      if (n <= 0)
        return {};
      if (count > UINT32_MAX / (std::size_t (n) + 1))
        throw std::length_error ("Contour lattice too large");
      count *= std::size_t (n) + 1;
    }

    // Accumulate the normal equations of the tangent planes in cell units.
    // A small penalty toward the mean crossing fixes the unconstrained
    // directions on planes and creases and makes every pivot positive.
    struct Fit {
      Grid cell;
      std::array<std::array<double, 4>, 3> rows {};
      displacement_t sum {};
      int crossings = 0;

      void add (displacement_t offset, meters_t spacing, direction_t n) {
        const auto p = displacement_value (offset) / meters_value (spacing);
        const auto& normal = direction_value (n);
        constexpr auto bias = 1e-5;
        const auto distance = double (p[0]) * normal[0] +
                              double (p[1]) * normal[1] +
                              double (p[2]) * normal[2];
        sum += offset;
        ++crossings;
        for (int i = 0; i < 3; ++i) {
          for (int j = 0; j < 3; ++j)
            rows[i][j] += double (normal[i]) * normal[j];
          rows[i][i] += bias;
          rows[i][3] += double (normal[i]) * distance + bias * p[i];
        }
      }

      displacement_t solve (meters_t spacing) {
        for (int i = 0; i < 3; ++i) {
          for (int j = i + 1; j < 4; ++j)
            rows[i][j] /= rows[i][i];
          for (int k = 0; k < 3; ++k)
            if (k != i)
              for (int j = i + 1; j < 4; ++j)
                rows[k][j] -= rows[k][i] * rows[i][j];
        }
        // On curved beds the tangent planes can meet far outside the
        // cell. Clamping each axis separately folds neighbouring faces
        // onto a corner. Fall back to a point on the crossing polygon.
        const bool outside = std::ranges::any_of (
          rows, [] (const auto& row) { return row[3] < 0.0 || row[3] > 1.0; });
        auto coordinate = [&] (int i) {
          if (outside)
            return cell[i] * spacing +
                   displacement_value (sum)[i] * u::m / float (crossings);
          return (cell[i] + float (rows[i][3])) * spacing;
        };
        return displacement (coordinate (0), coordinate (1), coordinate (2));
      }
    };

    const auto [nx, ny, nz] = cells;
    const std::array<std::size_t, 3> stride {
      1, std::size_t (nx) + 1, (std::size_t (nx) + 1) * (ny + 1u)
    };
    auto index = [&] (Grid g) {
      return g[0] + g[1] * stride[1] + g[2] * stride[2];
    };
    auto point = [&] (Grid g) {
      return lower + displacement (g[0] * step, g[1] * step, g[2] * step);
    };
    std::vector<meters_t> samples (count);
    for (int z = 0; z <= nz; ++z)
      for (int y = 0; y <= ny; ++y)
        for (int x = 0; x <= nx; ++x)
          samples[index ({ x, y, z })] = field (point ({ x, y, z }));

    ContourMesh mesh;
    std::vector<Fit> fits;
    std::vector<std::uint32_t> ids (count, UINT32_MAX);
    const auto zero = meters_t::zero ();
    auto edge = [&] (Grid g, int axis) {
      const auto start = index (g);
      meters_t a = samples[start], b = samples[start + stride[axis]];
      const bool inside = a < zero;
      if (inside == (b < zero))
        return;

      // A corner can change which face is nearest along this edge.
      // Narrow the bracket before interpolating across the zero.
      const displacement_t base = point (g);
      auto along_edge = [&] (meters_t t) {
        return base + displacement (axis == 0 ? t : zero,
                                    axis == 1 ? t : zero,
                                    axis == 2 ? t : zero);
      };
      meters_t lo = zero, hi = step;
      for (int i = 0; i < 7 && a != zero && b != zero; ++i) {
        const meters_t mid = (lo + hi) * 0.5f;
        const meters_t value = field (along_edge (mid));
        if ((value < zero) == inside) {
          lo = mid;
          a = value;
        } else {
          hi = mid;
          b = value;
        }
      }
      const meters_t t = lo + (hi - lo) * (a / (a - b));
      const displacement_t p = along_edge (t);
      auto difference = [&] (displacement_t d) {
        return field (p + d) - field (p - d);
      };
      const meters_t h = step * 0.01f;
      const displacement_t gradient =
        displacement (difference (displacement (h, zero, zero)),
                      difference (displacement (zero, h, zero)),
                      difference (displacement (zero, zero, h)));
      const auto& delta = displacement_value (gradient);
      // A flat stencil still contributes to the mean crossing.
      const direction_t normal =
        length2 (delta) > 0 ? direction_of (gradient) : direction_t::zero ();

      // Cyclic axes give a positive-facing ring. Reverse it when entering.
      const int u = (axis + 1) % 3, v = (axis + 2) % 3;
      std::array<std::uint32_t, 4> ring;
      int size = 0;
      for (int i = 0; i < 4; ++i) {
        Grid c = g;
        c[u] -= i == 0 || i == 3;
        c[v] -= i < 2;
        if (c[u] < 0 || c[u] >= cells[u] || c[v] < 0 || c[v] >= cells[v])
          continue;
        auto& id = ids[index (c)];
        if (id == UINT32_MAX) {
          id = static_cast<std::uint32_t> (fits.size ());
          fits.push_back ({ c });
        }
        const displacement_t local =
          displacement (axis == 0 ? t : (g[0] - c[0]) * step,
                        axis == 1 ? t : (g[1] - c[1]) * step,
                        axis == 2 ? t : (g[2] - c[2]) * step);
        fits[id].add (local, step, normal);
        ring[size++] = id;
      }
      if (size == 4) {
        if (!inside)
          std::swap (ring[1], ring[3]);
        const auto [a0, a1, a2, a3] = ring;
        mesh.indices.insert (mesh.indices.end (), { a0, a1, a2, a0, a2, a3 });
      }
    };
    for (int z = 0; z <= nz; ++z)
      for (int y = 0; y <= ny; ++y)
        for (int x = 0; x <= nx; ++x) {
          if (x < nx)
            edge ({ x, y, z }, 0);
          if (y < ny)
            edge ({ x, y, z }, 1);
          if (z < nz)
            edge ({ x, y, z }, 2);
        }
    mesh.vertices.reserve (fits.size ());
    for (auto& fit : fits)
      mesh.vertices.push_back (lower + fit.solve (step));
    return mesh;
  }
}
