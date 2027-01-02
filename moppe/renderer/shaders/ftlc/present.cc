#include "temporal.hh"

struct Present {
  float4 grade, sun_glare, heat, cut_planes;
};

struct PresentVertex {
  float4 position;
  float2 uv;
};

PresentVertex present_vertex (unsigned index) {
  float2 corner = fullscreen_corner (index);
  return { { corner.x, -corner.y, 0.0f, 1.0f },
           { corner.x * 0.5f + 0.5f, 0.5f - corner.y * 0.5f } };
}

float view_depth (float z, const float4& planes) {
  return planes.x * planes.y / (z * (planes.y - planes.x) + planes.x);
}

float3 neighbours (const Texture2D<16>& image,
                   const Sampler<48>& linear,
                   const float2& uv,
                   const float2& a,
                   const float2& b) {
  return 0.25f * (rgb (gpu_sample_level (image, linear, uv + a, 0.0f)) +
                  rgb (gpu_sample_level (image, linear, uv - a, 0.0f)) +
                  rgb (gpu_sample_level (image, linear, uv + b, 0.0f)) +
                  rgb (gpu_sample_level (image, linear, uv - b, 0.0f)));
}

float luminance (const float3& c) {
  return dot (c, float3 { 0.2126f, 0.7152f, 0.0722f });
}

float least_channel (const float3& c) {
  return gpu_min (c.x, gpu_min (c.y, c.z));
}

float peak_channel (const float3& c) {
  return gpu_max (c.x, gpu_max (c.y, c.z));
}

// Ease all channels towards grey together when the weakest one approaches
// zero. Clipping just that channel would lose shading in saturated colours.
float3 hold_gamut (const float3& c) {
  float luma = gpu_max (luminance (c), 1e-5f);
  float reach = (luma - least_channel (c)) / luma;
  float over = gpu_max ((reach - 0.45f) / 0.43f, 0.0f);
  float held = 0.45f + 0.43f * (over / (1.0f + over));
  float share = over > 0.0f ? held / reach : 1.0f;
  return mix (float3 { luma, luma, luma }, c, share);
}

float3 agx_curve (const float3& x) {
  float3 x2 = x * x;
  float3 x4 = x2 * x2;
  return 15.5f * (x4 * x2) - 40.14f * (x4 * x) + 31.96f * x4 -
         6.868f * (x2 * x) + 0.4298f * x2 + 0.1191f * x - 0.00232f;
}

// AgX inset and outset around a 14.5-stop log exposure range. The Punchy
// look returns display-encoded colour, including its contrast and saturation.
float3 tonemap (const float3& hdr) {
  float3 c = gpu_max (hdr * 1.45f, 1e-6f);
  float3 inset = { 0.84247906f * c.r + 0.07843360f * c.g + 0.07922375f * c.b,
                   0.04232824f * c.r + 0.87846864f * c.g + 0.07916613f * c.b,
                   0.04237565f * c.r + 0.07843360f * c.g + 0.87914297f * c.b };
  float3 safe = gpu_max (inset, 1e-6f);
  float3 ln = { gpu_log (safe.r), gpu_log (safe.g), gpu_log (safe.b) };
  float3 ev = ln * 1.44269504f;
  float3 logged = gpu_clamp ((ev + 11.25f) / 14.5f, 0.0f, 1.0f);
  float3 v = gpu_clamp (agx_curve (logged), 0.0f, 1.0f);
  float3 outset = { 1.19687900f * v.r - 0.09802088f * v.g - 0.09902974f * v.b,
                    -0.05289685f * v.r + 1.15190313f * v.g - 0.09896118f * v.b,
                    -0.05297163f * v.r - 0.09804345f * v.g +
                      1.15107367f * v.b };
  float3 punchy = gpu_pow (gpu_clamp (hold_gamut (outset), 0.0f, 1.0f), 1.34f);
  float y = luminance (punchy);
  float3 saturated = mix (float3 { y, y, y }, punchy, 1.16f);
  return gpu_clamp (hold_gamut (saturated), 0.0f, 1.0f);
}

float4 present_fragment (float2 uv,
                         Uniform<Present, 0> present,
                         Storage<float, 1> exposure,
                         Uniform<Frame, 2> frame,
                         Texture2D<16> image,
                         Texture2D<17> bloom,
                         Depth2D<18> scene_depth,
                         Sampler<48> linear) {
  float4 grade = present.value.grade;
  float4 planes = present.value.cut_planes;
  float4 heat = present.value.heat;
  float adapted = gpu_load (exposure, 0u) * grade.x;
  float2 size = swizzle (frame.value.temporal, 0, 1);
  float2 shift = swizzle (frame.value.temporal, 2, 3) * float2 { 0.5f, -0.5f };
  float2 at = gpu_clamp (
    gpu_floor ((uv + shift) * size), float2 { 0.0f, 0.0f }, size - 1.0f);
  float2 output_size = swizzle (frame.value.temporal_blend, 2, 3);

  // Refract only what lies behind the hot column, not the foreground.
  float2 bent = uv;
  if (heat.w > 0.0f) {
    float3 p = rgb (heat);
    float3 forward = rgb (frame.value.view_forward);
    float d = dot (p, forward);
    float3 ray = forward + rgb (frame.value.view_right) * (2.0f * uv.x - 1.0f) +
                 rgb (frame.value.view_up) * (1.0f - 2.0f * uv.y);
    float3 q = (d * ray - p) * float3 { 3.4f, 1.9f, 3.4f };
    float r2 = dot (q, q);
    if (r2 < 1.0f) {
      float depth = view_depth (gpu_texel (scene_depth, at), planes);
      float phase = dot (q, float3 { 5.0f, 8.0f, 4.0f }) - 13.0f * grade.z;
      float wave =
        gpu_sin (11.0f * q.y - 8.0f * grade.z + 2.0f * gpu_sin (phase));
      float amount = heat.w * (1.0f - r2) *
                     gpu_smoothstep (d, d + 0.3f, depth) *
                     (1.0f - gpu_smoothstep (2.0f, 9.0f, d));
      bent = uv + float2 { 0.0011f * wave * amount, 0.0f };
    }
  }

  // Bound detail recovery in scene light, after temporal accumulation.
  float3 sharp = rgb (gpu_sample (image, linear, bent));
  if (planes.w > 0.0f) {
    float2 pixel = 1.4f / output_size;
    float2 x = { pixel.x, 0.0f };
    float2 y = { 0.0f, pixel.y };
    float3 detail = sharp - neighbours (image, linear, bent, x, y);
    float3 limit = 0.30f * gpu_max (sharp, 0.0f);
    sharp = sharp + 1.20f * planes.w * gpu_clamp (detail, -limit, limit);
  }

  // Reconstruct the jittered depth texel in the room's rotating axes.
  // View depth runs along the optical axis, so leave the ray unnormalised.
  float outside = 0.0f;
  float amount = frame.value.view_up.w;
  if (amount > 0.0f) {
    float z = gpu_texel (scene_depth, at);
    outside = amount;
    if (z > 1e-6f && z <= 1.0f) {
      float2 st = (at + 0.5f) / size - shift;
      float2 ray =
        swizzle (frame.value.view_forward, 0, 2) +
        swizzle (frame.value.view_right, 0, 2) * (2.0f * st.x - 1.0f) +
        swizzle (frame.value.view_up, 0, 2) * (1.0f - 2.0f * st.y);
      float2 p =
        view_depth (z, planes) * ray - swizzle (frame.value.room_centre, 0, 2);
      float4 basis = frame.value.room_plan;
      float2 local = { dot (p, float2 { basis.y, -basis.x }),
                       dot (p, swizzle (basis, 0, 1)) };
      float2 edge = gpu_abs (local) - swizzle (basis, 2, 3);
      outside =
        amount * gpu_smoothstep (-0.04f, 0.55f, gpu_max (edge.x, edge.y));
    }
  }
  float3 lit = sharp;
  if (outside > 0.0f) {
    float radius = gpu_clamp (0.00155f * output_size.y, 1.0f, 3.5f);
    float2 a = radius / output_size;
    float2 b = a * float2 { 1.0f, -1.0f };
    lit = mix (sharp, neighbours (image, linear, uv, a, b), 0.72f * outside);
  }

  // The bright pass already applied exposure. Add bloom after the solar veil.
  float4 sun = present.value.sun_glare;
  float2 from_sun = (uv - swizzle (sun, 0, 1)) * float2 { sun.w, 1.0f };
  float disc = gpu_load (exposure, 1u);
  float halo = gpu_exp (-5.7f * gpu_sqrt (dot (from_sun, from_sun)));
  float3 veil = float3 { 1.0f, 0.872f, 0.65f } * (halo * 0.232f * sun.z * disc);
  float3 glowing = lit * adapted + veil * adapted;
  if (grade.w > 0.0f) {
    glowing =
      glowing + rgb (gpu_sample (bloom, linear, uv)) * (0.52f * grade.w);
  }

  float3 display = tonemap (glowing);
  float shadow = 1.0f - gpu_smoothstep (0.06f, 0.42f, luminance (display));
  float3 cool = float3 { -0.010f, 0.002f, 0.018f } * shadow;
  float3 toned = gpu_clamp (display + cool, 0.0f, 1.0f);
  float luma = luminance (toned);
  float range = peak_channel (toned) - least_channel (toned);
  float3 vibrant =
    mix (float3 { luma, luma, luma }, toned, 1.04f + 0.12f * (1.0f - range));

  float2 pixel = uv * float2 { 1920.0f, 1080.0f };
  float2 moving = pixel + float2 { grade.z * 173.0f, grade.z * 251.0f };
  float2 grain_at = moving - gpu_floor (moving / 1024.0f) * 1024.0f;
  float grain = gpu_fract (
    gpu_sin (dot (grain_at, float2 { 12.9898f, 78.233f })) * 43758.5453f);
  float speck =
    (grain - 0.5f) * (0.016f * (1.0f - 0.70f * luminance (vibrant)));

  // Compress the exterior after AgX so bright reflections stay subdued.
  float3 printed = vibrant;
  if (outside > 0.0f) {
    float3 ink = float3 { 0.026f, 0.038f, 0.054f } +
                 float3 { 0.255f, 0.298f, 0.330f } * luma + vibrant * 0.084f;
    printed = mix (vibrant, ink, outside);
  }
  float2 centred = (uv - 0.5f) * float2 { 1.0f, 0.72f };
  float vignette =
    1.0f - 0.08f * gpu_smoothstep (0.24f, 0.74f, dot (centred, centred));
  float3 final = gpu_clamp ((printed + speck) * vignette, 0.0f, 1.0f);
  float3 mapped = mix (gpu_pow (final, 2.2f), final, grade.y);

  // Spend HDR headroom on the clean print, recovering some pre-AgX colour
  // at the same peak without lifting the grain or the exterior.
  float room = planes.z - 1.0f;
  float peak = peak_channel (glowing);
  if (room > 0.0f && peak > 1.0f) {
    float excess = peak - 1.0f;
    float lift = room * excess / (2.0f * room + excess);
    float3 clean = gpu_pow (gpu_clamp (printed * vignette, 0.0f, 1.0f), 2.2f);
    float3 tint = gpu_max (glowing, 0.0f) * (peak_channel (clean) / peak);
    mapped = mapped + mix (clean, tint, 0.40f) * (lift * (1.0f - outside));
  }
  return rgba (mapped, 1.0f);
}
