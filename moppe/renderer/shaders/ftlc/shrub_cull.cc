#include "plant_cull.hh"

// Complete both mesh transitions before the terminal fade so no plant
// needs three meshes, even under a long lens on a small viewport.
float2 shrub_transition (float distance,
                         float focal,
                         float growth,
                         float lod,
                         float span,
                         float pixels,
                         float lens) {
  float size = growth * (0.89f + 0.22f * lod);
  float edge =
    gpu_max (distance / (0.69f * span), 2.30f / gpu_max (0.01f, pixels));
  float relative = distance / size;
  float metres = gpu_max (relative / lens, 57.0f * edge);
  float px = focal / gpu_max (0.5f, relative);
  float fine = gpu_smoothstep (6.2f, 9.4f, metres) *
               gpu_max (1.0f - gpu_smoothstep (48.0f, 71.0f, px),
                        gpu_smoothstep (11.0f, 17.0f, metres));
  float fold = gpu_smoothstep (19.0f, 30.0f, metres) *
               gpu_max (1.0f - gpu_smoothstep (13.0f, 22.0f, px),
                        gpu_smoothstep (36.0f, 57.0f, metres));
  return { fine, fold };
}

unsigned stool_pack (float a, float b) {
  return unsigned (gpu_floor (32768.5f + a * 1000.0f)) +
         65536u * unsigned (gpu_floor (32768.5f + b * 1000.0f));
}

void shrub_cull_compute (Invocation<64> lane,
                         Uniform<Frame, 0> frame,
                         Uniform<Grass, 1> grass,
                         RWStorage<float4, 2> instances,
                         RWStorage<unsigned, 3> arguments,
                         Uniform<Terrain, 4> terrain,
                         Storage<float4, 5> road_segments,
                         Storage<unsigned, 6> road_index,
                         Storage<float, 7> sites,
                         RWStorage<unsigned, 8> scatter,
                         Storage<float4, 12> contacts,
                         Texture2D<16> heights,
                         Texture2D<17> normals,
                         Texture2D<18> fine_heights,
                         Texture2D<30> water_levels,
                         Sampler<49> linear_repeat) {
  float4 window = grass.value.window;
  unsigned side = unsigned (window.z);
  ShrubCell id = shrub_cell (window, lane.x);
  float site = gpu_load (sites, id.address);
  if (lane.x < side * side && site > 0.0f) {
    float4 lattice = grass.value.lattice;
    float4 habitat = grass.value.habitat;
    float4 interaction = grass.value.interaction;
    float2 centre = (id.cell + 0.5f) * window.w;
    float3 eye = rgb (frame.value.camera_position);
    float2 grid = centre * swizzle (lattice, 0, 1);
    float h = ground_height_between (heights,
                                     fine_heights,
                                     grid,
                                     float2 { lattice.w, lattice.w },
                                     terrain.value.fine_window,
                                     terrain.value.fine_mask) *
              lattice.z;
    float3 offset = float3 { centre.x, h + 0.8f, centre.y } - eye;
    float dist = gpu_sqrt (dot (offset, offset));
    float4 clip = frame.value.view_proj * rgba (offset, 1.0f);
    bool draw = plant_in_view (clip, 4.2f, interaction);
    bool cast = interaction.z > 0.0f && dist < 212.0f &&
                plant_in_view (clip, 12.0f, interaction);
    if (dist < habitat.x && (draw || cast)) {
      unsigned kind = unsigned (gpu_floor (site));
      float growth = 4.0f * gpu_fract (site);
      float hue = plant_hash (id.x, id.z, 6u);
      float lod = plant_hash (id.x, id.z, 8u);
      float height = kind == 21u   ? 2.19f
                     : kind == 20u ? 0.59f + 1.22f * hue
                     : kind == 22u ? 1.37f
                                   : 1.15f;
      float px = growth * height * habitat.z / gpu_max (dist, 0.5f);
      float span = habitat.x * (0.87f + 0.13f * lod);
      float visible = gpu_smoothstep (0.68f, 2.30f, px) *
                      (1.0f - gpu_smoothstep (span * 0.69f, span, dist));
      float4 road =
        planting_road (centre, h, terrain, road_segments, road_index);
      float dry = dry_shoots (heights,
                              water_levels,
                              grid,
                              swizzle (terrain.value.size, 0, 1),
                              terrain.value.scale.y,
                              h);
      float open = yard_cover (centre, grass) *
                   (1.0f - gpu_max (road.x, road.y)) * (1.0f - road.z) * dry;
      float woody = gpu_smoothstep (0.82f, 0.99f, open) *
                    (1.0f - gpu_smoothstep (0.04f, 0.32f, road.w));
      if (visible > 0.0f && plant_hash (id.x, id.z, 48u) < woody) {
        float2 jitter = { plant_hash (id.x, id.z, 2u),
                          plant_hash (id.x, id.z, 3u) };
        float2 xz = id.cell * window.w + (0.1f + jitter * 0.8f) * window.w;
        float y = survey_plane (xz,
                                swizzle (eye, 0, 2),
                                terrain,
                                road_segments,
                                road_index,
                                heights,
                                fine_heights)
                    .x;
        float3 root = { xz.x, y, xz.y };
        float3 d = root - eye;
        if (contact_cover (contacts, d) > 0.5f) {
          // A mesh handoff still has only one root. Decode the pitch
          // from millimetres exactly as the scatter reader does.
          unsigned width = gpu_load (scatter, 5u);
          if (width > 0u && dot (d, d) < 625.0f) {
            float pitch = 0.001f * float (gpu_load (scatter, 7u));
            float2 origin =
              gpu_floor (swizzle (eye, 0, 2) / pitch) - 0.5f * float (width);
            float2 local = id.cell - origin;
            unsigned i = gpu_load (scatter, 6u) +
                         2u * (unsigned (local.x) + width * unsigned (local.y));
            float spread = kind == 21u   ? 0.116f
                           : kind == 20u ? placement_mix (0.165f, 0.085f, hue)
                           : kind == 22u ? 0.052f
                                         : 0.081f;
            float radius = gpu_clamp (spread * growth, 0.035f, 0.17f);
            gpu_store (scatter, i, stool_pack (d.x, d.z));
            gpu_store (scatter, i + 1u, stool_pack (d.y, radius));
          }
          float2 uv = field_uv (centre, lattice) + 0.5f / lattice.w;
          float3 g = normalize (normal_at (normals, linear_repeat, uv));
          float yaw = 6.2831853f * plant_hash (id.x, id.z, 5u);
          float4 pose = rgba (root, growth);
          float3 motion = { yaw,
                            shoot_wind (xz, frame.value.camera_position.w, g.x),
                            shoot_wind (xz, frame.value.relief.z, g.z) };
          unsigned mid = kind + 7u;
          unsigned far = kind - 16u + 32u;
          float2 weights = shrub_transition (
            dist, habitat.w, growth, lod, span, px, interaction.w);
          float fine = weights.x;
          float fold = weights.y;
          // Shadow, fine, middle and folded crown, in that order. A
          // negative share selects the other side of the same mask.
          for (unsigned k = 0u; k < 4u; ++k) {
            bool emit = k == 0u
                          ? cast
                          : draw && (k == 1u   ? fine < 1.0f
                                     : k == 2u ? fine > 0.0f && fold < 1.0f
                                               : fold > 0.0f);
            if (emit) {
              unsigned slice = k == 0u   ? far + 5u
                               : k == 1u ? kind
                               : k == 2u ? mid
                                         : far;
              float share = k == 0u   ? 1.0f
                            : k == 1u ? 1.0f - fine
                            : k == 2u
                              ? (fine < 1.0f ? fine - 1.0f : 1.0f - fold)
                              : (fold < 1.0f ? fold - 1.0f : visible);
              // Reservations follow 44 five-word indirect draws. Only
              // successful reservations increment the draw count.
              unsigned slot = gpu_atomic_add (arguments, 220u + slice, 1u);
              unsigned limit = slice >= 32u && slice < 39u ? 32768u : 8192u;
              if (slot < limit) {
                unsigned dst = (botanical_base (slice) + slot) * 2u;
                gpu_atomic_add (arguments, slice * 5u + 1u, 1u);
                gpu_store (instances, dst, pose);
                gpu_store (instances,
                           dst + 1u,
                           rgba (motion, pack_plant_fade (hue, share)));
              }
            }
          }
        }
      }
    }
  }
}
