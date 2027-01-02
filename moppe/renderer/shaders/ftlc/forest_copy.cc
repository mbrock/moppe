#include "gpu.hh"

// Keep all bits, including packed flags that would be NaNs as floats.
void forest_copy_compute (Invocation<256> lane,
                          Storage<uint4, 0> old_trees,
                          RWStorage<uint4, 1> new_trees) {
  gpu_store (new_trees, lane.x, gpu_load (old_trees, lane.x));
}
