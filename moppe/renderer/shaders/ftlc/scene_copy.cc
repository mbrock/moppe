#include "fullscreen.hh"

Screen scene_copy_vertex (unsigned index) {
  return fullscreen (index);
}

struct SceneCopy {
  float4 color, depth;
};

// Save the two opaque targets before drawing water over them.
SceneCopy scene_copy_fragment (float2 uv,
                               FragCoord pixel,
                               Texture2D<16> scene,
                               Depth2D<17> scene_depth) {
  float2 at = gpu_floor (swizzle (pixel.value, 0, 1));
  float z = gpu_texel (scene_depth, at);
  return { gpu_texel (scene, at), { z, 0.0f, 0.0f, 1.0f } };
}
