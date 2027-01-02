#include "scree.hh"

namespace scree {
  struct Fan {
    float4 fan_grid, fan_options;
  };

  unsigned tree_mix (unsigned seed) {
    unsigned a = (seed ^ (seed >> 16u)) * 0x7feb352du;
    unsigned b = (a ^ (a >> 15u)) * 0x846ca68bu;
    return b ^ (b >> 16u);
  }

  float2 left (const float2& d) {
    return { -d.y, d.x };
  }

  // Stamp a disc into all touched bins. Spare shapes share the tail of the
  // grid when a full bin would otherwise lose a chip's contact shadow.
  void occupy (const float3& rel,
               float radius,
               const float4& grid,
               RWStorage<float4, 3> chips,
               RWStorage<unsigned, 9> counts) {
    float2 p = swizzle (rel, 0, 2) * (grid.x / 15.0f) + 0.5f * grid.x;
    float reach = (radius < 0.125f ? 2.8f : 1.5f) * radius * (grid.x / 15.0f);
    float2 lo = gpu_floor (p - reach);
    float2 hi = gpu_floor (p + reach);
    float4 shape = rgba (rel, 1.0f / (radius * radius));
    unsigned limit = unsigned (grid.y);
    unsigned side = unsigned (grid.x);
    for (float y = lo.y; y <= hi.y; y += 1.0f) {
      for (float x = lo.x; x <= hi.x; x += 1.0f) {
        float2 gap =
          gpu_max (gpu_abs (p - float2 { x + 0.5f, y + 0.5f }) - 0.5f, 0.0f);
        if (dot (gap, gap) < reach * reach) {
          unsigned cell = unsigned (x + grid.x * y);
          unsigned n = gpu_atomic_add (counts, unsigned (grid.w) + cell, 1u);
          unsigned offset = cell * limit + n;
          if (n >= limit) {
            unsigned extra = gpu_atomic_add (counts, 4u, 1u);
            offset = side * side * limit + extra;
          }
          gpu_store (chips, unsigned (grid.z) + offset, shape);
        }
      }
    }
  }

  void drop_chip (const float2& xz,
                  const float3& fit,
                  float r,
                  float lift,
                  unsigned seed,
                  float damp,
                  const float3& eye,
                  unsigned capacity,
                  const Uniform<Fan, 10>& fan,
                  const Uniform<Terrain, 6>& terrain,
                  const Texture2D<16>& heights,
                  const Texture2D<29>& water,
                  RWStorage<float4, 3> chips,
                  RWStorage<unsigned, 4> arguments,
                  RWStorage<unsigned, 9> counts) {
    unsigned slot = gpu_atomic_add (arguments, 5u, 1u);
    if (slot < capacity) {
      unsigned dst = slot * 3u;
      float3 n = normalize (float3 { -fit.y, 1.0f, -fit.z });
      float3 pos = { xz.x, fit.x + lift, xz.y };
      float3 rel = pos - eye;
      float wet = 0.0f;
      if (fan.value.fan_options.x > 0.5f && dot (rel, rel) < 49.0f) {
        if (fan.value.fan_options.y > 0.5f)
          wet = stone_water_depth (xz, fit.x, terrain, heights, water);
        occupy (rel, r, fan.value.fan_grid, chips, counts);
      }
      gpu_atomic_add (arguments, 1u, 1u);
      gpu_store (chips, dst, rgba (pos, r));
      gpu_store (chips, dst + 1u, rgba (n, damp));
      gpu_store (chips,
                 dst + 2u,
                 float4 { gpu_as_float (seed),
                          lift * n.y,
                          lift - wet,
                          gpu_smoothstep (0.0f, 0.055f, wet) });
    }
  }

  // The paint search also needs the closest private turn-in, even if the
  // through road wins the bucket. Return its swept area and tyre pressure.
  float2 drive_sweep (Storage<float4, 7> segments,
                      Storage<unsigned, 8> index,
                      const float2& p,
                      const float2& period,
                      const float4& roads,
                      const RoadBucket& bucket) {
    float2 gate = { 1.0e6f, 0.0f };
    for (unsigned k = 0u; k < bucket.count; ++k) {
      unsigned s = gpu_load (index, bucket.start + k);
      float4 more = gpu_load (segments, 3u * s + 1u);
      if (more.w == 1.0f && more.z == 0.0f) {
        float4 ends = gpu_load (segments, 3u * s);
        float2 pa = road_seam (p - swizzle (ends, 0, 1), period);
        float drive =
          0.03125f * float (gpu_load (index, road_data (roads, s) + 3u) >> 24u);
        if (dot (pa, pa) < 121.0f && drive > 0.0f) {
          float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
          float2 unit = dir / gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
          float shift = gpu_clamp (drive - 2.12f, -1.75f, 4.0f);
          float2 here = { dot (left (unit), pa), dot (unit, pa) - shift };
          if (dot (here, here) < dot (gate, gate))
            gate = here;
        }
      }
    }
    float2 turn = { 0.0f, 0.0f };
    if (dot (gate, gate) < 56.0f) {
      float x = gpu_abs (gate.x);
      float z = gate.y;
      float a = gpu_max (0.0f, 4.2f - x);
      float b = gpu_max (0.0f, 4.2f - z);
      float near = gpu_sqrt (a * a + b * b) - 4.2f;
      float far = gpu_sqrt ((4.2f + x) * (4.2f + x) + b * b) - 4.2f;
      float rut =
        gpu_min (gpu_abs (gpu_abs (near) - 0.80f), gpu_abs (far - 0.80f));
      float wide = gpu_smoothstep (-1.32f, 0.78f, z) *
                   (1.0f - gpu_smoothstep (2.85f, 4.92f, x)) *
                   (1.0f - gpu_smoothstep (2.85f, 5.2f, z));
      turn =
        float2 { wide * (1.0f - gpu_smoothstep (1.38f, 1.96f, gpu_abs (near))),
                 1.0f - gpu_smoothstep (0.064f, 0.55f, rut) };
    }
    return turn;
  }

  struct Way {
    float4 land, cover;
    float2 passage, slope;
    float style, level;
    unsigned link;
    bool path, bench, paved;
  };

  Way read_way (const RoadPoint& road,
                unsigned s,
                unsigned data,
                const float4& shape,
                Storage<float4, 7> segments,
                Storage<unsigned, 8> index) {
    unsigned link = gpu_load (index, data + 2u);
    unsigned record = gpu_load (index, data + 3u);
    bool bench = road.kind == 1.0f && link > 0u;
    bool lap = bench && road.half > 2.0f;
    bool path = road.kind == 1.0f && (!bench || lap);
    float2 tilts = apron_pair (link);
    float tilt = placement_mix (tilts.x, tilts.y, road.share);
    float level =
      road.centre + tilt * gpu_clamp (road.across, -road.half, road.half);
    float d = gpu_abs (road.across);
    float crossfall =
      d < road.half ? (road.across < 0.0f ? shape.z : -shape.z) : 0.0f;
    if (bench)
      crossfall = tilt;
    if (lap) {
      float rim = d - 1.1f;
      float t = gpu_clamp (gpu_abs (rim) / 0.6f, 0.0f, 1.0f);
      level += -0.065f * (1.0f - gpu_smoothstep (0.0f, 0.6f, gpu_abs (rim)));
      crossfall +=
        0.65f * t * (1.0f - t) * (road.across * rim >= 0.0f ? 1.0f : -1.0f);
    }
    float4 ends = gpu_load (segments, s * 3u);
    float4 more = gpu_load (segments, s * 3u + 1u);
    float2 dir = swizzle (ends, 2, 3) - swizzle (ends, 0, 1);
    float len = gpu_sqrt (gpu_max (dot (dir, dir), 1.0e-6f));
    float grade = (more.y - more.x) / len;
    float2 grades = apron_pair (gpu_load (index, data + 1u));
    float dist = len * gpu_min (road.share, 1.0f - road.share);
    float weight =
      1.0f - gpu_smoothstep (0.0f, gpu_min (4.0f, 0.5f * len), dist);
    grade =
      placement_mix (grade, road.share < 0.5f ? grades.x : grades.y, weight);
    float4 land = { 0.0f, 0.0f, 0.0f, 0.0f };
    float4 cover = land;
    if (!path && road.kind != 3.0f) {
      land = bed_reading (index, data + 4u, road.share);
      cover = bed_reading (index, data + 5u, road.share);
    }
    return { land,
             cover,
             swizzle (bed_word (record), 0, 1),
             road.dir * grade + left (road.dir) * crossfall,
             float ((record >> 16u) & 255u),
             level,
             link,
             path,
             bench,
             road.kind == 3.0f };
  }

  // The scatter needs the worn edge and loose fraction of roadbed-at,
  // which aren't part of the shadow mesh's height/roots/grit result.
  float2 carriage_stones (const RoadPoint& road, const Way& way, float radius) {
    float along = road.along;
    float across = road.across;
    float half = road.half;
    float track = 1.0f - gpu_smoothstep (2.0f, 2.8f, half);
    float foot = 1.0f - gpu_smoothstep (0.95f, 1.65f, half);
    float x = across - wheel_drift (along) * (1.0f + 0.35f * foot);
    float lateral = mix (across, x, foot);
    float damp =
      gpu_clamp (way.land.x + 0.42f * (bed_wander (0.019f * along, 57u) - 0.5f),
                 0.0f,
                 1.0f);
    float stone =
      gpu_clamp (way.land.y + 0.46f * (bed_wander (0.027f * along, 58u) - 0.5f),
                 0.0f,
                 1.0f);
    float graded =
      (1.0f - 0.5f * track) * (1.0f - 0.5f * foot) *
      gpu_smoothstep (0.66f,
                      0.97f,
                      way.land.z +
                        0.40f * (bed_wander (0.007f * along, 59u) - 0.5f));
    float wheel = mix (0.95f, 0.78f, track) * (1.0f - foot);
    float2 loc = { along, across };
    float clod = bed_noise (loc * float2 { 2.3f, 2.9f }, 44u) - 0.5f;
    float crumb = bed_noise (loc * float2 { 5.3f, 6.1f }, 55u) - 0.5f;
    float crust = bed_noise (loc * float2 { 12.0f, 13.0f }, 56u) - 0.5f;
    float broad = bed_noise (loc * float2 { 0.61f, 0.97f }, 43u) - 0.5f;
    float rock = way.cover.x * mix (mix (0.50f, 0.57f, track), 1.0f, foot) *
                 (1.0f - 0.6f * graded);
    float slab =
      gpu_smoothstep (0.48f, 0.62f, rock + 0.70f * broad + 0.22f * clod);
    float offset = gpu_abs (gpu_abs (x) - wheel);
    float d = offset + 0.09f * clod + 0.09f * crumb + 0.05f * crust;
    float trough =
      1.0f - gpu_smoothstep (
               mix (0.10f + 0.06f * damp, half * (0.24f + 0.10f * damp), foot),
               mix (0.28f + 0.09f * damp, half * (0.74f + 0.14f * damp), foot),
               d);
    float berm = bed_heap ((d - mix (0.45f, 0.98f * half, foot)) /
                           mix (0.21f, 0.28f * half, foot));
    float barren = gpu_smoothstep (0.62f, 1.0f, stone) * (1.0f - damp);
    float skirt = 0.34f * foot * half * gpu_smoothstep (0.50f, 0.95f, damp);
    float creep = mix (bed_wander (0.17f * along, 49u),
                       bed_wander (0.17f * along, 50u),
                       gpu_smoothstep (-0.3f, 0.3f, across));
    float ragged = bed_noise (loc * float2 { 1.25f, 1.7f }, 51u) - 0.5f;
    float v = gpu_abs (lateral) - half - skirt +
              mix (0.30f, 0.0f, track) * (1.0f - 0.8f * graded) +
              mix (mix (0.62f, 0.25f, track), 0.12f, foot) * creep *
                (1.0f - 0.75f * graded) +
              mix (0.46f, 0.28f, foot) * ragged + 0.13f * crumb +
              mix (-0.48f, -0.20f, foot) * barren;
    float edge = v - 1.5f * slab;
    float turf = (1.0f - slab) * gpu_smoothstep (-0.045f, 0.085f, v);
    float quiet = gpu_smoothstep (
      0.36f,
      0.62f,
      bed_wander (0.043f * along, 54u) + 0.17f * track +
        0.60f * (0.72f - way.land.z) - 0.80f * graded - 0.40f * barren);
    float median =
      gpu_smoothstep (0.22f, 0.52f, 0.80f * quiet + 0.62f * ragged) *
      (1.0f - foot) * (1.0f - slab) *
      (1.0f -
       gpu_smoothstep (-0.06f, 0.09f, gpu_abs (x) - (0.37f + 0.26f * ragged)));
    float tussock =
      foot * (1.0f - slab) * gpu_smoothstep (0.45f, 0.85f, damp) *
      gpu_smoothstep (
        0.13f, 0.56f, 0.55f * broad + clod + 0.30f * crumb + 0.10f * crust);
    float woods = way.cover.y * mix (0.42f * track, 0.95f, foot) *
                  (1.0f - 0.8f * graded) *
                  (0.25f + 0.85f * bed_wander (0.11f * along, 63u));
    float bark =
      (1.0f - slab) * gpu_max (bed_root (along, x, half, woods, 0.625f, 61u).x,
                               bed_root (along, x, half, woods, 0.43f, 62u).x);
    float sod =
      gpu_max (gpu_max (turf, median), gpu_smoothstep (0.22f, 0.55f, tussock)) *
      (1.0f - 0.8f * gpu_smoothstep (0.2f, 0.5f, bark));
    float loose =
      (1.0f - 0.75f * slab) * (1.0f - 0.5f * foot * (1.0f - stone)) *
      gpu_clamp (0.75f * berm + bed_heap ((v + 0.36f) / 0.42f) +
                   0.55f * (1.0f - foot) *
                     (1.0f - gpu_smoothstep (0.10f, 0.50f, gpu_abs (x))),
                 0.0f,
                 1.0f);
    float heap = bed_heap ((edge + 0.10f) / 0.40f);
    float small = (0.11f + 0.88f * loose + 0.70f * heap) *
                  (1.0f - 0.86f * trough) * (1.0f - 0.75f * sod);
    float clear = gpu_smoothstep (
      mix (0.36f, 0.30f * half, foot), mix (0.60f, 0.62f * half, foot), offset);
    float heavy =
      clear *
      (0.05f + 2.1f * stone * stone + 0.9f * heap * stone + 0.25f * heap) *
      (1.0f - 0.8f * graded * (1.0f - heap));
    float density = mix (small * (0.35f + 1.3f * stone),
                         heavy,
                         gpu_smoothstep (0.034f, 0.060f, radius)) *
                    mix (1.0f,
                         gpu_smoothstep (0.45f, 0.75f, stone),
                         gpu_smoothstep (0.13f, 0.17f, radius)) *
                    gpu_smoothstep (radius,
                                    2.0f * radius,
                                    half + road.shoulder - gpu_abs (across));
    return { density, edge };
  }

  float wayside_density (const RoadPoint& road,
                         const Way& way,
                         const float2& spot,
                         float radius) {
    float ac = road.across;
    float hw = road.half;
    float d = gpu_abs (ac);
    float held =
      way.path && !way.bench
        ? 1.0f
        : gpu_smoothstep (radius, 2.0f * radius, hw + road.shoulder - d);
    float loose = 1.0f - 0.32f * way.passage.y;
    float density = 0.0f;
    if (way.paved) {
      float outer = d - hw;
      float span = 0.71f * road.shoulder;
      float band =
        1.0f - gpu_smoothstep (
                 0.36f * span, span, gpu_abs (outer - 0.29f * road.shoulder));
      float in = 0.052f + radius + 21.0f * radius * radius;
      density =
        0.82f * gpu_smoothstep (in, in + 0.11f, outer) * band * held * loose;
    } else if (way.path) {
      float edge = path_margin (spot, ac, road.along, hw, way.passage) +
                   gpu_min (0.085f, 0.12f * hw);
      float span = gpu_min (0.55f, 0.64f * hw);
      float band = 1.0f - gpu_smoothstep (0.36f * span, span, gpu_abs (edge));
      float off = ac - track_axis (road.along, hw);
      float line =
        gpu_abs (way.style > 1.5f ? gpu_abs (off) - 0.80f
                                  : (hw > 2.01f ? off - 1.10f : off));
      float peeking = 0.12f * gpu_smoothstep (-0.75f, -0.37f, edge) *
                      (1.0f - gpu_smoothstep (-0.36f, -0.16f, edge));
      float middle = way.style > 1.5f && hw < 2.01f && hw > 1.38f && d < 0.70f
                       ? 0.78f * gpu_smoothstep (0.19f, 0.40f, line) *
                           (1.0f - gpu_smoothstep (0.025f, 0.060f, radius))
                       : 0.0f;
      density = gpu_max (middle, gpu_max (peeking, band)) *
                gpu_smoothstep (0.12f, 0.45f, line) * held *
                mix (0.45f, 1.0f, way.passage.x) * loose;
    } else {
      density = carriage_stones (road, way, radius).x;
    }
    return density;
  }

  float3 cart_strip (const RoadPoint& road, float style) {
    float3 strip = { 0.0f, 0.0f, 0.0f };
    if (style > 1.5f && road.half > 1.38f && road.half < 2.01f &&
        gpu_abs (road.across) < 0.72f) {
      float on = road.along;
      float off = road.across - track_axis (on, road.half);
      float pass = value_noise (float2 { 0.47f * on, 7.3f });
      float clumps = value_noise (float2 { 2.26f * on, 5.1f });
      float growth =
        gpu_smoothstep (2.45f, 5.85f, on) *
        gpu_smoothstep (0.21f, 0.67f, 0.64f * pass + 0.46f * clumps);
      float width = 0.245f + 0.21f * pass + 0.12f * clumps;
      float u = off / width;
      float h = gpu_max (0.0f, 1.0f - u * u);
      float layer = growth * (0.011f + 0.013f * clumps);
      strip = float3 { h * h * growth,
                       layer * h * h,
                       -4.0f * layer * (u / width) * h };
    }
    return strip;
  }

  float way_relief (const float2& spot,
                    float ac,
                    float on,
                    const RoadPoint& road,
                    const Way& way) {
    float h = 0.0f;
    if (way.path) {
      float margin = path_margin (spot, ac, on, road.half, way.passage);
      h = bank_height (spot, road.half, way.passage.x, margin);
    } else {
      h = roadbed (on, ac, road.half, road.shoulder, way.land, way.cover).x;
    }
    return h;
  }

  float2 wayside_slope (const float2& spot,
                        const RoadPoint& road,
                        const Way& way,
                        float radius) {
    float span = gpu_max (0.046875f, radius);
    float2 change = { 0.0f, 0.0f };
    for (unsigned i = 0u; i < 4u; ++i) {
      float side = i % 2u == 0u ? 1.0f : -1.0f;
      float2 axis = i < 2u ? float2 { side, 0.0f } : float2 { 0.0f, side };
      float2 dx = span * axis;
      float h = way_relief (spot + dx,
                            road.across + dot (dx, left (road.dir)),
                            road.along + dot (dx, road.dir),
                            road,
                            way);
      change = change + axis * h;
    }
    return change / (2.0f * span);
  }

  float2 ramp_section (float p, float span) {
    float t = p / gpu_sqrt (p * p + span * span);
    return { p * t, t * (2.0f - t * t) };
  }

  // Unlike the ribbon itself a chip needs both derivatives of the apron,
  // including the fade of the profile across the verge and along each arm.
  float4 graded_plane (const float2& point,
                       const float2& period,
                       const RoadPoint& road,
                       const Way& way,
                       const float4& roads,
                       const float4& shape,
                       Storage<float4, 7> segments,
                       Storage<unsigned, 8> index) {
    float ac = road.across;
    float d = gpu_abs (ac);
    float surface = 0.0f;
    if (way.paved)
      surface = paved_section (road.along, ac, road.half, road.shoulder);
    else
      surface =
        roadbed (road.along, ac, road.half, road.shoulder, way.land, way.cover)
          .x;
    float raw = road.centre - shape.z * gpu_min (d, road.half) + surface;
    float2 slope = way.slope;
    float change = 0.0f;
    float flare = 0.0f;
    float outer_edge = road.half + road.shoulder;
    if (way.link > 0u && d < outer_edge + 1.5f) {
      float edge = gpu_clamp ((d - outer_edge) / 1.5f, 0.0f, 1.0f);
      float hold = 1.0f - gpu_smoothstep (0.0f, 1.0f, edge);
      unsigned flags = way.link >> 30u;
      if (flags > 0u) {
        float2 dist = road.end_distance;
        float span = gpu_clamp (dist.x + dist.y, 0.01f, 4.0f);
        float run =
          flags == 3u
            ? 0.0f
            : gpu_clamp ((flags == 1u ? dist.x : dist.y) / span, 0.0f, 1.0f);
        float rim =
          gpu_clamp ((d - road.half - road.shoulder) / shape.w, 0.0f, 1.0f);
        float flat = 1.0f - gpu_smoothstep (0.0f, 1.0f, run);
        float w = 1.0f - gpu_smoothstep (0.0f, 1.0f, rim);
        float layer =
          way.paved
            ? 0.145f
            : placement_mix (
                0.030f, 0.015f, 1.0f - gpu_smoothstep (2.0f, 2.8f, road.half));
        float rise = road.centre + layer - raw;
        float2 dr = road.dir * ((flags == 1u ? -6.0f : 6.0f) / span) * run *
                    (1.0f - run) * w;
        float2 ds = left (road.dir) * ((ac > 0.0f ? -6.0f : 6.0f) / shape.w) *
                    rim * (1.0f - rim) * flat;
        change = rise * (flat * w);
        slope = mix (slope, road.dir * dot (road.dir, slope), flat * w) +
                rise * (dr + ds);
      }
      unsigned link = way.link & 0x3fffffffu;
      unsigned count = 0u;
      if (link > 0u)
        count = gpu_load (index, link);
      for (unsigned j = 0u; j < count; ++j) {
        unsigned at = link + 1u + 5u * j;
        unsigned ref = gpu_load (index, at);
        bool rear = ref % 2u == 1u;
        unsigned segment = 3u * (ref / 2u);
        float4 ends = gpu_load (segments, segment);
        float2 base = rear ? swizzle (ends, 2, 3) : swizzle (ends, 0, 1);
        float2 p = road_seam (point - base, period);
        float r = gpu_sqrt (dot (p, p));
        unsigned info = gpu_load (index, at + 4u);
        float inner = float ((info >> 12u) & 1023u) / 32.0f;
        float outer = float (info >> 22u) / 16.0f;
        if (r < outer) {
          float4 h = gpu_load (segments, segment + 1u);
          float2 axis = apron_pair (gpu_load (index, at + 1u));
          float2 grades = apron_pair (gpu_load (index, at + 2u));
          float2 fan = apron_pair (gpu_load (index, at + 3u));
          float width = float ((info >> 2u) & 1023u) / 64.0f;
          unsigned kind = info % 4u;
          float layer = kind == 1u ? 0.145f : (kind == 2u ? 0.015f : 0.030f);
          float station = dot (axis, p);
          float s = dot (left (axis), p);
          float gain = s > 0.0f ? fan.y : fan.x;
          float2 rise = ramp_section (station, 3.0f);
          float2 turn =
            ramp_section (gpu_max (0.0f, gpu_abs (s) - 0.35f * width), width);
          float rim = gpu_sqrt (s * s + 0.0225f);
          float cap = rim - 0.15f - width;
          float rounded = gpu_sqrt (cap * cap + 0.04f);
          float fall = 0.5f * (rim - 0.15f + width - rounded);
          float target = (rear ? h.y : h.x) + layer + station * grades.x +
                         grades.y * rise.x + gain * turn.x - shape.z * fall;
          float amount = 1.0f - gpu_smoothstep (inner, outer, r);
          float w = amount * hold;
          if (kind == 1u && way.paved && gpu_abs (d - road.half) < 1.8f &&
              w > 0.66f) {
            RoadBucket bucket =
              survey_bucket (index, point, period, roads, true);
            float corner = paved_corner (segments,
                                         index,
                                         point,
                                         period,
                                         roads,
                                         shape,
                                         bucket.start,
                                         bucket.count,
                                         road);
            flare = gpu_max (flare, corner * gpu_smoothstep (0.66f, 1.0f, w));
          }
          float delta = target - (raw + change);
          float x = grades.x + grades.y * rise.y;
          float z = gain * turn.y * (s >= 0.0f ? 1.0f : -1.0f) -
                    shape.z * 0.5f * (s / rim) * (1.0f - cap / rounded);
          float2 fit = axis * x + left (axis) * z;
          float k = gpu_clamp ((r - inner) / (outer - inner), 0.0f, 1.0f);
          float2 dr = p * ((-6.0f * k * (1.0f - k) * hold) /
                           ((outer - inner) * gpu_max (r, 0.01f)));
          float2 ds = left (road.dir) * -4.0f * edge * (1.0f - edge) * amount *
                      (ac >= 0.0f ? 1.0f : -1.0f);
          slope = mix (slope, fit, w) + delta * (dr + ds);
          change += delta * w;
        }
      }
    }
    return { raw + change, slope.x, slope.y, flare };
  }

  // A bench supports its own gravel. Bank roots instead follow the blend
  // between that surface and the terrain triangle at the foot of the cut.
  float4 wayside_plane (const float2& spot,
                        const float2& period,
                        const float3& eye,
                        const RoadPoint& road,
                        const Way& way,
                        unsigned s,
                        bool root,
                        const Uniform<Terrain, 6>& terrain,
                        Storage<float4, 7> segments,
                        Storage<unsigned, 8> index,
                        const Texture2D<16>& heights,
                        const Texture2D<18>& fine) {
    float4 shape = terrain.value.road_shape;
    float4 roads = terrain.value.roads;
    float2 p = wrap_grid (spot, period);
    float4 plane = { 0.0f, 0.0f, 0.0f, 0.0f };
    if (!way.path && !way.bench) {
      plane =
        graded_plane (p, period, road, way, roads, shape, segments, index);
    } else {
      float3 base = { 0.0f, 0.0f, 0.0f };
      if (!way.bench || root)
        base = survey_plane (
          spot, swizzle (eye, 0, 2), terrain, segments, index, heights, fine);
      float ac = road.across;
      float hw = road.half;
      float skin = way_relief (spot, ac, road.along, road, way);
      if (!way.bench) {
        float2 d = spot - swizzle (eye, 0, 2);
        float y = base.x - eye.y;
        float on = terrain.value.road_batter.w > 0.0f
                     ? 1.0f - gpu_smoothstep (6.25f, 20.25f, dot (d, d) + y * y)
                     : 0.0f;
        float3 strip = cart_strip (road, way.style);
        float2 tilt = left (road.dir) * strip.z;
        plane = root ? float4 { base.x + skin, base.y, base.z, 0.0f }
                     : rgba (base + float3 { on * skin, 0.0f, 0.0f } +
                               on * float3 { strip.y, tilt.x, tilt.y },
                             0.0f);
      } else {
        RoadBucket bucket = survey_bucket (index, p, period, roads, true);
        float level = way.level;
        if (hw <= 2.0f && gpu_abs (ac) < 3.75f) {
          float2 sum = bench_sum (
            segments, index, p, period, roads, bucket.start, bucket.count);
          if (sum.y > 0.0001f)
            level = sum.x / sum.y;
        }
        plane = float4 { level + skin, way.slope.x, way.slope.y, 0.0f };
        if (root) {
          plane = rgba (base, 0.0f);
          float4 hit = search_ribbon (segments,
                                      index,
                                      p,
                                      period,
                                      roads,
                                      shape.w,
                                      bucket.start,
                                      bucket.count,
                                      false);
          float run = road_run (index, road_data (roads, s));
          float end =
            run > 0.0f ? gpu_min (road.along, run - road.along) : 1.0e6f;
          float support =
            gpu_smoothstep (0.0f, shape.w, gpu_min (hit.y - hit.x, end));
          float toe = 1.6f * shape.w;
          float out = gpu_abs (ac) - hw - road.shoulder;
          float f = gpu_clamp (out / toe, 0.0f, 1.0f);
          float hold = support * (1.0f - gpu_smoothstep (0.0f, toe, out));
          float delta = level + skin + 0.06f - base.x;
          float lift = hold * delta - 0.06f;
          if (hit.w == float (s) && support > 0.0f && lift > 0.0f) {
            float slope = 0.0f;
            if (way.path) {
              float margin =
                path_margin (spot, ac, road.along, hw, way.passage);
              float u = margin / gpu_clamp (hw * 0.185f, 0.09f, 0.185f);
              float a = u + 0.79f;
              float b = u - 0.79f;
              float rise = 0.137f + 0.103f * way.passage.x +
                           0.165f * (value_noise (spot * 3.75f) - 0.5f) +
                           0.092f * (value_noise (spot * 10.25f) - 0.5f);
              slope = 2.2f * rise *
                      (a * gpu_max (0.0f, 1.0f - a * a) -
                       b * gpu_max (0.0f, 1.0f - b * b));
            }
            float fall = -6.0f * f * (1.0f - f) * delta * support / toe;
            float2 outward = (ac < 0.0f ? -1.0f : 1.0f) * left (road.dir);
            float2 tilt = mix (swizzle (base, 1, 2), way.slope, hold) +
                          outward * (fall + hold * slope);
            plane = float4 { base.x + lift, tilt.x, tilt.y, 0.0f };
          }
        }
      }
    }
    return plane;
  }

  // One short occluder under the broadest fold. Evaluate fallen-piece at
  // stem 0, centre rib, t = 0.42 as in bank-fibres.lisp.
  float3 leaf_fold (unsigned seed,
                    const float2& outward,
                    const float2& tilt,
                    float span) {
    float a = 6.283185f * tree_hash (seed, 6u);
    float2 axis = left (outward) * gpu_cos (a) + outward * gpu_sin (a);
    float bow = 4.0f * 0.42f * (1.0f - 0.42f);
    float arch = 0.035f + 0.103f * tree_hash (seed, 34u);
    float sway =
      span * ((tree_hash (tree_mix (seed), 7u) - 0.5f) * 0.19f * bow);
    float2 xz = axis * (span * 0.42f) + left (axis) * sway;
    float y = dot (xz, tilt) + (0.0026f + span * bow * arch) + 0.0034f * bow;
    return { xz.x, y - 0.005f, xz.y };
  }

  void gather_roots (const float2& spot,
                     const float2& period,
                     const float3& eye,
                     unsigned seed,
                     const RoadPoint& road,
                     const Way& way,
                     unsigned s,
                     const float4& relief,
                     const Uniform<Fan, 10>& fan,
                     const Uniform<Terrain, 6>& terrain,
                     Storage<float4, 7> segments,
                     Storage<unsigned, 8> index,
                     const Texture2D<16>& heights,
                     const Texture2D<18>& fine,
                     Storage<float4, 12> contacts,
                     RWStorage<float4, 3> chips,
                     RWStorage<unsigned, 4> arguments,
                     RWStorage<unsigned, 9> counts) {
    float ac = road.across;
    float margin = gpu_abs (ac) - road.half;
    bool worn = !way.path && !way.paved;
    if (way.path)
      margin = path_margin (spot, ac, road.along, road.half, way.passage);
    else if (worn)
      margin = carriage_stones (road, way, 0.01f).y;
    float3 strip = cart_strip (road, way.path ? way.style : 0.0f);
    float turf = strip.x;
    float tuft = gpu_smoothstep (-0.084f, 0.055f, margin);
    float cluster = value_noise (spot * 3.625f);
    float chance = mix (0.18f, 1.0f, gpu_smoothstep (0.21f, 0.72f, cluster)) *
                   gpu_smoothstep (-0.098f, 0.034f, margin) *
                   (1.0f - gpu_smoothstep (0.35f, 0.91f, margin));
    bool bud = turf > 0.036f && tree_hash (seed, 44u) <
                                  gpu_sqrt (turf) * mix (0.72f, 1.75f, cluster);
    float drift =
      0.21f * gpu_smoothstep (0.03f, 0.34f, turf) +
      (way.path ? 0.083f : (worn ? 0.40f : 0.142f)) *
        gpu_smoothstep (way.path ? -0.26f : (worn ? -0.42f : 0.075f),
                        worn ? -0.05f : 0.21f,
                        margin) *
        (1.0f - gpu_smoothstep (0.32f, 0.69f, margin));
    if (way.paved)
      drift += 0.137f * gpu_smoothstep (-0.38f, -0.19f, margin) *
               (1.0f - gpu_smoothstep (-0.14f, -0.06f, margin));
    bool fallen =
      tree_hash (seed, 53u) < drift * gpu_smoothstep (0.22f, 0.69f, cluster);
    bool middle = bud && !fallen;
    if (middle || fallen ||
        ((way.path || worn) && tree_hash (seed, 49u) < chance)) {
      float sign = ac < 0.0f ? -1.0f : 1.0f;
      float2 outward = sign * left (road.dir);
      float4 fit = wayside_plane (spot,
                                  period,
                                  eye,
                                  road,
                                  way,
                                  s,
                                  true,
                                  terrain,
                                  segments,
                                  index,
                                  heights,
                                  fine);
      float3 delta = float3 { spot.x, fit.x, spot.y } - eye;
      float press = 0.0f;
      if (middle || fallen)
        press = tyre_contact (
          contacts, terrain.value.road_batter.z, swizzle (delta, 0, 2));
      float compressed = gpu_smoothstep (0.0004f, 0.0052f, gpu_abs (press));
      float fade = terrain.value.road_batter.w > 0.0f
                     ? 1.0f - gpu_smoothstep (6.25f, 20.25f, dot (delta, delta))
                     : 0.0f;
      float2 tilt = swizzle (fit, 1, 2) + fade * strip.z * sign * outward;
      float3 rel = delta + float3 { 0.0f, fade * (strip.y + press), 0.0f };
      float dormant =
        gpu_smoothstep (0.44f, 0.58f, terrain_rise (fit.x, relief));
      float vigor = (1.0f - dormant) *
                    (1.0f - gpu_smoothstep (6.25f, 14.06f, dot (rel, rel)));
      if (vigor > 0.01f) {
        unsigned slot = gpu_atomic_add (arguments, 7u, 1u);
        unsigned dst = unsigned (fan.value.fan_options.w) + 3u * slot;
        if (fan.value.fan_options.x > 0.5f) {
          if (fallen && tree_hash (seed, 19u) >= 0.51f) {
            float span = 0.060f + 0.048f * tree_hash (seed, 17u);
            float3 centre = rel + vigor * leaf_fold (seed, outward, tilt, span);
            occupy (
              centre, 0.223f * vigor * span, fan.value.fan_grid, chips, counts);
          }
          if (middle && tree_hash (seed, 65u) < 0.22f) {
            float size = vigor * (0.56f + 0.51f * tree_hash (seed, 73u));
            float lift = size * mix (0.012f, 0.001f, compressed);
            float3 root = rel + float3 { 0.0f, lift, 0.0f };
            occupy (root, 0.028f * size, fan.value.fan_grid, chips, counts);
          }
        }
        float form = middle ? 2.0f + compressed : (fallen ? -1.0f : tuft);
        gpu_store (chips, dst, rgba (rel, gpu_as_float (seed)));
        gpu_store (
          chips, dst + 1u, float4 { outward.x, outward.y, tilt.x, tilt.y });
        gpu_store (chips, dst + 2u, float4 { vigor, margin, cluster, form });
      }
    }
  }

  // Survey once per pocket, but fit each splinter to its own piece of the
  // road or grass triangle. The largest cobbles fade over a longer range.
  void wayside_pocket (const float2& spot,
                       const float2& period,
                       const float3& eye,
                       unsigned s,
                       unsigned seed,
                       float radius,
                       float end,
                       float source,
                       unsigned capacity,
                       const Uniform<Fan, 10>& fan,
                       const Uniform<Terrain, 6>& terrain,
                       Storage<float4, 7> segments,
                       Storage<unsigned, 8> index,
                       const Texture2D<16>& heights,
                       const Texture2D<18>& fine,
                       const Texture2D<29>& water,
                       RWStorage<float4, 3> chips,
                       RWStorage<unsigned, 4> arguments,
                       RWStorage<unsigned, 9> counts) {
    unsigned number = unsigned (1.0f + 7.0f * tree_hash (seed, 55u));
    float angle = 6.2831853f * tree_hash (seed, 56u);
    unsigned data = road_data (terrain.value.roads, s);
    float4 shape = terrain.value.road_shape;
    for (unsigned piece = 0u; piece < number; ++piece) {
      bool first = piece == 0u;
      unsigned key = first ? seed : tree_mix (seed + piece * 16777619u);
      float u = tree_hash (key, 57u);
      float v = tree_hash (key, 58u);
      float sz = first ? radius : 0.009f + 0.016f * v * v;
      float phi = angle + 2.399963f * float (piece) + 0.53f * v;
      float reach = first ? 0.0f : radius + 0.025f + 0.115f * u;
      float2 place = spot + reach * float2 { gpu_cos (phi), gpu_sin (phi) };
      float limit = first ? end : gpu_min (end, 3.8f + 180.0f * sz);
      float2 offset = place - swizzle (eye, 0, 2);
      float d2 = dot (offset, offset);
      if (d2 < limit * limit) {
        RoadPoint road =
          road_point (segments, wrap_grid (place, period), period, shape, s);
        Way way = read_way (road, s, data, shape, segments, index);
        if (first || wayside_density (road, way, place, sz) > 0.06f) {
          float4 base = wayside_plane (place,
                                       period,
                                       eye,
                                       road,
                                       way,
                                       s,
                                       false,
                                       terrain,
                                       segments,
                                       index,
                                       heights,
                                       fine);
          float dy = base.x - eye.y;
          float d = gpu_sqrt (d2 + dy * dy);
          float fade = gpu_smoothstep (0.72f * limit, limit, d);
          float inner = road.half - gpu_abs (road.across);
          float bury = 0.16f * tree_hash (key, 59u) +
                       0.20f * gpu_smoothstep (0.020f, 0.104f, sz) +
                       0.15f * gpu_smoothstep (0.18f, 0.48f, inner);
          float rise = sz * (0.095f - bury - 0.89f * fade);
          if (d < limit && (base.w <= 0.0f || inner + base.w + sz < -0.05f)) {
            float2 bank = { 0.0f, 0.0f };
            if (way.bench)
              bank = wayside_slope (place, road, way, sz);
            float3 seat = rgb (base) + float3 { 0.0f, bank.x, bank.y };
            drop_chip (place,
                       seat,
                       sz,
                       rise,
                       key,
                       -1.0f - source,
                       eye,
                       capacity,
                       fan,
                       terrain,
                       heights,
                       water,
                       chips,
                       arguments,
                       counts);
          }
        }
      }
    }
  }

  // The verge row visits two gravel grids and an optional finer root grid.
  void verge (unsigned lane,
              const float3& eye,
              const float4& relief,
              unsigned capacity,
              const Uniform<Fan, 10>& fan,
              const Uniform<Terrain, 6>& terrain,
              Storage<float4, 7> segments,
              Storage<unsigned, 8> index,
              Storage<float4, 12> contacts,
              const Texture2D<16>& heights,
              const Texture2D<18>& fine,
              const Texture2D<29>& water,
              RWStorage<float4, 3> chips,
              RWStorage<unsigned, 4> arguments,
              RWStorage<unsigned, 9> counts) {
    float2 period =
      swizzle (terrain.value.size, 0, 1) * swizzle (terrain.value.scale, 0, 2);
    float2 view = swizzle (eye, 0, 2);
    float4 roads = terrain.value.roads;
    float4 shape = terrain.value.road_shape;
    unsigned grids = fan.value.fan_options.w > 0.0f ? 3u : 2u;
    for (unsigned grid = 0u; grid < grids; ++grid) {
      bool root = grid == 2u;
      bool broad = grid == 1u;
      float pace = root ? 8.0f : (broad ? 0.95f : 3.2f);
      float2 steps = gpu_max (gpu_floor (period * pace + 0.5f), 1.0f);
      float2 pitch = period / steps;
      float2 base = gpu_floor (view / pitch) - 32.0f;
      float2 cell = base + float2 { float (lane % 64u), float (lane / 64u) };
      float2 local = wrap_grid (cell, steps);
      unsigned x = lattice_index (local.x);
      unsigned z = lattice_index (local.y);
      unsigned seed = root ? tree_mix ((x * 0x8da6b343u) ^ (z * 0xd8163841u))
                           : tree_mix ((x * 0x9e3779b9u) ^ (z * 0x85ebca6bu) ^
                                       (broad ? 0x51c06b37u : 0x2fa73c91u));
      float2 jitter = { tree_hash (seed, root ? 47u : 51u),
                        tree_hash (seed, root ? 48u : 52u) };
      float2 spot = pitch * (cell + jitter);
      float2 delta = spot - view;
      float pick = tree_hash (seed, 53u);
      float cobble = gpu_smoothstep (0.90f, 1.0f, pick);
      float radius =
        broad ? 0.046f + 0.085f * pick * pick + 0.085f * cobble * cobble
              : 0.014f + 0.039f * pick * pick + 0.060f * cobble * cobble;
      float end = broad ? gpu_min (32.0f, 330.0f * radius)
                        : gpu_min (9.5f, 5.2f + 125.0f * radius);
      float chance = tree_hash (seed, 54u);
      float patch = value_noise (local * 0.16f);
      float pocket = mix (0.38f, 1.46f, gpu_smoothstep (0.26f, 0.71f, patch));
      if (dot (delta, delta) < (root ? 14.06f : end * end) &&
          (root || chance < pocket)) {
        float2 p = wrap_grid (spot, period);
        RoadBucket bucket = survey_bucket (index, p, period, roads, true);
        float4 hit = search_ribbon (segments,
                                    index,
                                    p,
                                    period,
                                    roads,
                                    shape.w,
                                    bucket.start,
                                    bucket.count,
                                    true);
        if (hit.w >= 0.0f) {
          unsigned s = unsigned (hit.w);
          RoadPoint road = road_point (segments, p, period, shape, s);
          if (road.kind != 2.0f && road.kind < 5.5f) {
            unsigned data = road_data (roads, s);
            Way way = read_way (road, s, data, shape, segments, index);
            float2 turn =
              drive_sweep (segments, index, p, period, roads, bucket);
            if (root) {
              if (turn.x < 0.45f)
                gather_roots (spot,
                              period,
                              eye,
                              seed,
                              road,
                              way,
                              s,
                              relief,
                              fan,
                              terrain,
                              segments,
                              index,
                              heights,
                              fine,
                              contacts,
                              chips,
                              arguments,
                              counts);
            } else if ((!broad || (!way.path && !way.paved)) &&
                       chance < pocket * (1.0f - 0.96f * (turn.x * turn.y)) *
                                  wayside_density (road, way, spot, radius)) {
              bool stable = !way.bench;
              if (way.bench) {
                float4 support = search_ribbon (segments,
                                                index,
                                                p,
                                                period,
                                                roads,
                                                shape.w,
                                                bucket.start,
                                                bucket.count,
                                                false);
                float run = road_run (index, data);
                stable = support.w == hit.w &&
                         support.y - support.x > shape.w &&
                         (run <= 0.0f ||
                          gpu_min (road.along, run - road.along) > shape.w);
              }
              if (stable)
                wayside_pocket (spot,
                                period,
                                eye,
                                s,
                                seed,
                                radius,
                                end,
                                patch,
                                capacity,
                                fan,
                                terrain,
                                segments,
                                index,
                                heights,
                                fine,
                                water,
                                chips,
                                arguments,
                                counts);
            }
          }
        }
      }
    }
  }

  bool clear_of_tread (const float2& xz,
                       float radius,
                       float distance,
                       const Uniform<Terrain, 6>& terrain,
                       Storage<float4, 7> segments,
                       Storage<unsigned, 8> index) {
    float2 period =
      swizzle (terrain.value.size, 0, 1) * swizzle (terrain.value.scale, 0, 2);
    float2 p = wrap_grid (xz, period);
    float4 roads = terrain.value.roads;
    float4 shape = terrain.value.road_shape;
    RoadBucket bucket =
      survey_bucket (index, p, period, roads, distance < 32.0f);
    float4 hit = search_ribbon (segments,
                                index,
                                p,
                                period,
                                roads,
                                shape.w,
                                bucket.start,
                                bucket.count,
                                false);
    bool clear = true;
    if (hit.w >= 0.0f) {
      RoadPoint road =
        road_point (segments, p, period, shape, unsigned (hit.w));
      float edge = gpu_abs (road.across) - road.half - road.shoulder;
      clear = road.kind >= 5.5f || edge > radius * 1.32f + 1.12f;
    }
    return clear;
  }
} // namespace scree

void scree_compute (Invocation<64> lane,
                    Uniform<Frame, 0> frame,
                    Uniform<Forest, 1> forest,
                    Storage<float4, 2> rocks,
                    RWStorage<float4, 3> chips,
                    RWStorage<unsigned, 4> arguments,
                    Storage<unsigned, 5> blocks,
                    Uniform<Terrain, 6> terrain,
                    Storage<float4, 7> road_segments,
                    Storage<unsigned, 8> road_index,
                    RWStorage<unsigned, 9> counts,
                    Uniform<scree::Fan, 10> fan,
                    Storage<float4, 12> contacts,
                    Texture2D<16> heights,
                    Texture2D<18> fine_heights,
                    Texture2D<29> water_levels) {
  float3 eye = rgb (frame.value.camera_position);
  float4 mode = forest.value.mode;
  float4 world = forest.value.world;
  unsigned capacity = unsigned (mode.z);
  if (lane.y == unsigned (fan.value.fan_options.z)) {
    scree::verge (lane.x,
                  eye,
                  frame.value.relief,
                  capacity,
                  fan,
                  terrain,
                  road_segments,
                  road_index,
                  contacts,
                  heights,
                  fine_heights,
                  water_levels,
                  chips,
                  arguments,
                  counts);
  } else {
    // One group expands one parent. A streamed tile pads its last block.
    unsigned parent = lane.y * 64u + lane.x / 64u;
    bool active = parent < unsigned (world.z);
    unsigned index = parent;
    if (mode.y > 0.5f) {
      unsigned block = (parent / 64u) * 2u;
      unsigned item = parent % 64u;
      active = item < gpu_load (blocks, block + 1u);
      index = gpu_load (blocks, block) + item;
    }
    if (active) {
      unsigned row = 3u * index;
      float4 rock = gpu_load (rocks, row);
      float radius = rock.w;
      float3 centre =
        scree::tree_root (rock, swizzle (world, 0, 1), rgb (forest.value.eye));
      float3 v = centre - eye;
      float altitude = terrain_rise (rock.y, frame.value.relief);
      if (radius > 0.34f && altitude < 0.65f && dot (v, v) < 1024.0f) {
        float reach = 0.85f + 2.4f * radius;
        float4 projected = forest.value.view * rgba (centre, 1.0f);
        float w = projected.w;
        float4 cull = forest.value.cull;
        if (w > -reach && gpu_abs (projected.x) < w + reach * cull.x &&
            gpu_abs (projected.y) < w + reach * cull.y) {
          unsigned seed = gpu_as_uint (gpu_load (rocks, row + 2u).x);
          float moist = gpu_load (rocks, row + 1u).w;
          float bearing = 6.2831853f * tree_hash (seed, 51u);
          float fans = gpu_min (1.0f, 0.81f * radius);
          float dist = gpu_sqrt (dot (v, v));
          float2 xz = swizzle (centre, 0, 2);
          unsigned i = lane.x % 64u;
          if (i < unsigned (11.0f + 42.0f * fans) &&
              scree::clear_of_tread (
                xz, radius, dist, terrain, road_segments, road_index)) {
            unsigned child = scree::tree_mix (seed + 16777619u * i);
            float u = tree_hash (child, 1u);
            float v0 = tree_hash (child, 2u);
            float around = float (i) * 2.399963f + u * 0.8f;
            float phi = bearing + (i % 5u < 3u ? around : 2.7f * (u - 0.5f));
            float offset = radius * (0.85f + 0.47f * v0) + 0.93f * v0 * v0;
            float pick = tree_hash (child, 3u);
            float r = (0.027f + 0.17f * pick * pick * pick) *
                      (0.72f + 0.42f * fans) * (1.1f - 0.58f * v0);
            float end = gpu_min (32.0f, 7.0f + r * 200.0f);
            float buried = 1.0f - gpu_smoothstep (0.51f, 0.65f, altitude);
            float keep =
              buried * (1.0f - gpu_smoothstep (end * 0.60f, end, dist));
            if (r * keep > 0.011f) {
              float2 place =
                xz + offset * float2 { gpu_cos (phi), gpu_sin (phi) };
              float3 fit = survey_plane (place,
                                         swizzle (eye, 0, 2),
                                         terrain,
                                         road_segments,
                                         road_index,
                                         heights,
                                         fine_heights);
              scree::drop_chip (place,
                                fit,
                                r,
                                r * (0.98f * keep - 0.76f),
                                child,
                                moist,
                                eye,
                                capacity,
                                fan,
                                terrain,
                                heights,
                                water_levels,
                                chips,
                                arguments,
                                counts);
            }
          }
        }
      }
    }
  }
}
