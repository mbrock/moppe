#include "scene.hh"

float lean (float time, const float4& root, float wind) {
  float travel = root.x * 0.021f + root.z * 0.013f;
  float gust = gpu_sin (time * 1.1f - travel) +
               0.35f * gpu_sin (time * 2.9f + travel * 2.7f) + 0.6f;
  return gust * (wind * (root.w * 0.012f));
}

bool inside (const float4& plane, const float3& centre, float radius) {
  return dot (rgb (plane), centre) + plane.w >= -radius;
}

void forest_wind_compute (Invocation<64> lane,
                          Uniform<FrameState, 0> frame,
                          Storage<float4, 1> instances,
                          RWStorage<float4, 2> animated,
                          RWStorage<unsigned, 3> draw,
                          RWStorage<unsigned, 4> shadow,
                          RWStorage<unsigned, 5> visible) {
  unsigned tree = lane.x;
  unsigned count = unsigned (frame.value.forest.y);
  if (tree < count) {
    float4 root = gpu_load (instances, tree * 2u);
    float4 shape = gpu_load (instances, tree * 2u + 1u);
    float wind = frame.value.forest.z;
    float now = lean (frame.value.camera_position.w, root, wind);
    float then = lean (frame.value.previous_position.w, root, wind);
    float4 sway = { now * 0.8f, then * 0.8f, now * 0.6f, then * 0.6f };
    gpu_store (animated, tree * 3u, root);
    gpu_store (animated, tree * 3u + 1u, shape);
    gpu_store (animated, tree * 3u + 2u, sway);

    float3 centre = rgb (root) + float3 { 0.0f, root.w * 0.5f, 0.0f };
    float radius = root.w * 0.55f + gpu_abs (now);
    if (inside (frame.value.frustum_left, centre, radius) &&
        inside (frame.value.frustum_right, centre, radius) &&
        inside (frame.value.frustum_top, centre, radius) &&
        inside (frame.value.frustum_bottom, centre, radius) &&
        inside (frame.value.frustum_near, centre, radius)) {
      unsigned slot = gpu_atomic_add (draw, 1u, 1u);
      gpu_store (visible, slot, tree);
    }
  }

  // The host clears draw[1] before dispatch. Offscreen trees cast shadows.
  if (tree == 0u) {
    unsigned indices = unsigned (frame.value.forest.x);
    gpu_store (draw, 0u, indices);
    gpu_store (shadow, 0u, indices);
    gpu_store (shadow, 1u, count);
    for (unsigned i = 2u; i < 5u; ++i) {
      gpu_store (draw, i, 0u);
      gpu_store (shadow, i, 0u);
    }
  }
}
