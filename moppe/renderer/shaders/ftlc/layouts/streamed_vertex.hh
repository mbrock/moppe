#pragma once

// Word offsets shared by vertex upload and shader fetches.
namespace moppe::nhal::streamed_vertex {
  inline constexpr unsigned stride = 11, history = 3;
  inline constexpr unsigned px = 0, py = 1, pz = 2;
  inline constexpr unsigned nx = 3, ny = 4, nz = 5;
  inline constexpr unsigned u = 6, v = 7, color = 8, lit = 9, surface = 10;
}
