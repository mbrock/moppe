#include "diffuse_trace.hh"

void diffuse_rays_compute (Invocation<8, 8> lane,
                           Uniform<Frame, 0> frame,
                           Uniform<Bounce, 1> bounce,
                           RWStorage<float4, 2> queries,
                           Storage<float4, 11> light_data,
                           Depth2D<17> scene_depth,
                           Texture2D<18> normal_rough) {
  float4 gather = bounce.value.gather;
  unsigned width = unsigned (gather.x);
  unsigned height = unsigned (gather.y);
  if (lane.x < width && lane.y < height) {
    unsigned key = lane.x + width * lane.y;
    float2 centre = 2.0f * float2 { float (lane.x), float (lane.y) };
    float depth = bounce_depth (scene_depth, centre, bounce.value.planes);
    float3 point = bounce_point (frame, centre, depth);
    float3 normal = rgb (gpu_texel (normal_rough, centre));
    float4 choice = { 0.0f, 0.0f, 0.0f, 0.0f };
    float4 travel = { 0.0f, 1.0f, 0.0f, 0.0f };
    if (depth < 80.0f && dot (normal, normal) > 0.5f) {
      choice =
        bounce_choice (frame, light_data, centre, gather.w, normal, point);
      travel = bounce_reach (choice);
    }
    // Hardware reads the first 2N records. Keep the chosen paths after
    // them so the gather shades exactly the rays that were traced.
    gpu_store (queries, 2u * key, bounce_origin (point, normal, choice));
    gpu_store (queries, 1u + 2u * key, travel);
    gpu_store (queries, width * height + key + width * height, choice);
  }
}
