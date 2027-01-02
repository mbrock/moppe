#include "grass_vertex.hh"
#include "ground_height.hh"
#include "hzb_cull.hh"

void sward_cells_compute (Invocation<64> lane,
                          Uniform<Frame, 0> frame,
                          Uniform<Grass, 1> grass,
                          RWStorage<unsigned, 2> marks,
                          RWStorage<unsigned, 3> arguments,
                          Texture2D<16> heights,
                          Shared<unsigned, 64> seen) {
  unsigned index = lane.x;
  float4 window = grass.value.window;
  unsigned side = unsigned (window.z);
  unsigned cells = side * side;
  float2 cell = swizzle (window, 0, 1) +
                float2 { float (index % side), float (index / side) };
  float2 centre = (cell + 0.5f) * window.w;
  float radius = 0.72f * window.w + 1.0f;
  float3 eye = rgb (frame.value.camera_position);
  float2 across = centre - swizzle (eye, 0, 2);
  float4 lattice = grass.value.lattice;
  float2 grid = centre * swizzle (lattice, 0, 1);
  float2 base = gpu_floor (grid);
  float2 extent = { lattice.w, lattice.w };
  float height = bilinear_height (heights,
                                  wrap_grid (base, extent),
                                  wrap_grid (base + 1.0f, extent),
                                  gpu_fract (grid)) *
                 lattice.z;
  float3 position = { centre.x, height + 0.3f, centre.y };
  float4 clip = frame.value.view_proj * rgba (position - eye, 1.0f);
  bool visible =
    index < cells &&
    gpu_sqrt (dot (across, across)) < grass.value.habitat.x + radius &&
    in_frustum (clip, radius, grass.value.interaction);
  unsigned mark = visible ? 1u : 0u;

  // Padded lanes contribute zero. Group totals follow the per-cell marks.
  gpu_store (seen, lane.local, mark);
  gpu_barrier ();
  if (index < cells)
    gpu_store (marks, index, mark);
  if (lane.local == 0u) {
    unsigned count = 0u;
    for (unsigned i = 0u; i < 64u; ++i)
      count += gpu_load (seen, i);
    gpu_store (marks, cells + index / 64u, count);
    gpu_atomic_add (arguments, 1u, count);
  }
}
