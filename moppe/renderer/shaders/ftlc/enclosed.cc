#include "enclosed.hh"
#include "uber_vertex.hh"

MeshVertex enclosed_vertex (unsigned index,
                            Uniform<Frame, 0> frame,
                            Storage<unsigned, 1> vertices,
                            Uniform<Draw, 2> draw,
                            Storage<unsigned, 3> history) {
  return mesh_vertex (index, frame, vertices, draw, history);
}

SceneOut enclosed_fragment (float3 relative,
                            float3 surface_normal,
                            float2 uv,
                            float4 tint,
                            float4 shading,
                            float4 here,
                            float4 then,
                            float4 made,
                            float3 finish_extra,
                            Uniform<Frame, 0> frame,
                            Storage<float, 10> cloud_shade,
                            Storage<float4, 11> light_data,
                            Texture2D<16> picture,
                            Depth2D<24> shadow_map,
                            Sampler<49> linear_repeat,
                            Sampler<51> shadow_compare) {
  GuidedOut surface = enclosed_surface (relative,
                                        surface_normal,
                                        uv,
                                        tint,
                                        shading,
                                        here,
                                        then,
                                        made,
                                        finish_extra.y,
                                        frame,
                                        cloud_shade,
                                        light_data,
                                        picture,
                                        shadow_map,
                                        linear_repeat,
                                        shadow_compare);
  return { surface.color, surface.motion };
}
