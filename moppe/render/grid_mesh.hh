#pragma once

#include "draw.hh"

#include <limits>
#include <stdexcept>

namespace moppe::render {
  // Share each lattice point among its incident triangles. A row runs
  // east, the next is south. Split along the southwest-northeast diagonal
  // so a terrain probe and a draped surface can use the same interpolation.
  struct AllCells {
    bool operator() (int, int) const {
      return true;
    }
  };

  // The optional predicate receives the north-west corner of each cell.
  // Nested terrain patches omit the cells drawn by their finer neighbour.
  template <class Fill, class Include = AllCells>
  IndexedMesh grid_mesh (int columns,
                         int rows,
                         const DrawState& state,
                         const Texture* tile,
                         Fill fill,
                         Include include = {}) {
    if (columns < 2 || rows < 2)
      throw std::invalid_argument ("A mesh needs at least one grid cell");
    const auto cells = std::uint64_t (columns - 1) * (rows - 1);
    if (cells > std::numeric_limits<std::uint32_t>::max () / 6)
      throw std::length_error ("Too many triangles for a grid mesh");
    IndexedMesh mesh;
    mesh.vertices.reserve (std::size_t (columns) * rows);
    mesh.indices.reserve (6 * cells);
    for (int j = 0; j < rows; ++j)
      for (int i = 0; i < columns; ++i) {
        const auto k = std::uint32_t (mesh.vertices.size ());
        fill (mesh.vertices.emplace_back (), i, j);
        if (i && j && include (i - 1, j - 1)) {
          const auto a = k - columns;
          mesh.indices.insert (mesh.indices.end (),
                               { a - 1, k - 1, a, a, k - 1, k });
        }
      }
    mesh.runs.push_back (
      { state, tile, 0, std::uint32_t (mesh.indices.size ()) });
    return mesh;
  }
}
