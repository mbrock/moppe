#include "hud_quad.hh"

struct BezierVertex {
  float4 position;
  float2 pos;
  Flat<float4> p01;
  Flat<float4> p2w;
  Flat<float4> fill;
  Flat<float4> casing;
  Flat<float4> style;
  Flat<float4> clip_box;
};

BezierVertex hud_bezier_vertex (unsigned index,
                                unsigned instance,
                                Uniform<Hud, 0> hud,
                                Storage<float4, 1> curves) {
  unsigned row = instance * 6u;
  float4 p01 = gpu_load (curves, row);
  float4 p2w = gpu_load (curves, row + 1u);
  float4 fill = gpu_load (curves, row + 2u);
  float4 casing = gpu_load (curves, row + 3u);
  float4 style = gpu_load (curves, row + 4u);
  float4 box = gpu_load (curves, row + 5u);
  float2 p0 = swizzle (p01, 0, 1);
  float2 p1 = swizzle (p01, 2, 3);
  float2 p2 = swizzle (p2w, 0, 1);
  float pixels_per_point = gpu_max (hud.value.output.y, 0.5f);
  bool ellipse = style.y == -5.0f;
  float half_width =
    (ellipse ? style.z : gpu_max (p2w.z, p2w.w)) + gpu_max (style.x, 0.0f);
  float pad = half_width + (ellipse ? 0.52f : 0.0f) + 2.0f / pixels_per_point;
  float2 bounds = { 0.0f, 0.0f };
  if (ellipse) {
    float2 u = p2 * p2w.z;
    float2 v = swizzle (p2, 1, 0) * p2w.w;
    bounds = gpu_sqrt (u * u + v * v);
  }
  float2 raw_lo =
    (ellipse ? p0 - bounds : gpu_min (gpu_min (p0, p1), p2)) - pad;
  float2 raw_hi =
    (ellipse ? p0 + bounds : gpu_max (gpu_max (p0, p1), p2)) + pad;

  // Intersect the padded curve with the clip rectangle or disc bounds.
  float clip_pad = 1.5f / pixels_per_point;
  bool rect = box.w >= 0.0f;
  float2 clip_lo = swizzle (box, 0, 1) - (rect ? clip_pad : box.z + clip_pad);
  float2 clip_hi = rect ? swizzle (box, 2, 3) + clip_pad
                        : swizzle (box, 0, 1) + (box.z + clip_pad);
  float2 lo = gpu_max (raw_lo, clip_lo);
  float2 hi = gpu_min (raw_hi, clip_hi);
  bool valid = lo.x < hi.x && lo.y < hi.y;
  float2 point = valid ? lo + (hi - lo) * quad_corner (index)
                       : float2 { -10000.0f, -10000.0f };
  return { hud_clip (hud.value.projection, point),
           point,
           { p01 },
           { p2w },
           { fill },
           { casing },
           { style },
           { box } };
}

float cbrt_signed (float v) {
  float a = gpu_abs (v);
  return a < 1e-12f ? 0.0f
                    : (v < 0.0f ? -1.0f : 1.0f) * gpu_pow (a, 0.33333334f);
}

// Abramowitz & Stegun 4.4.45, as in core/text.lisp.
float approx_acos (float x) {
  float ax = gpu_clamp (gpu_abs (x), 0.0f, 1.0f);
  float poly =
    1.5707288f + ax * (-0.2121144f + ax * (0.0742610f + ax * -0.0187293f));
  float res = gpu_sqrt (gpu_max (1.0f - ax, 0.0f)) * poly;
  return x < 0.0f ? 3.1415927f - res : res;
}

// Closest distance and curve parameter t, from the depressed cubic.
float2 quad_bezier_dist (const float2& pos,
                         const float2& p0,
                         const float2& p1,
                         const float2& p2) {
  float2 a = p1 - p0;
  float2 b = p0 - 2.0f * p1 + p2;
  float bb = dot (b, b);
  float2 result = { 0.0f, 0.0f };
  if (bb < gpu_max (0.000001f, 0.0005f * dot (a, a))) {
    // Avoid cancellation in the cubic on nearly straight segments.
    float2 seg = p2 - p0;
    float len2 = gpu_max (dot (seg, seg), 1e-8f);
    float t = gpu_clamp (dot (pos - p0, seg) / len2, 0.0f, 1.0f);
    float2 q = p0 + seg * t - pos;
    result = float2 { gpu_sqrt (dot (q, q)), t };
  } else {
    float2 c = 2.0f * a;
    float2 d = p0 - pos;
    float kk = 1.0f / bb;
    float kx = kk * dot (a, b);
    float ky = kk * ((2.0f * dot (a, a) + dot (d, b)) / 3.0f);
    float kz = kk * dot (d, a);
    float p = ky - kx * kx;
    float q = kx * (2.0f * kx * kx - 3.0f * ky) + kz;
    float h = q * q + 4.0f * (p * p * p);
    if (h >= 0.0f) {
      float s = gpu_sqrt (h);
      float u = cbrt_signed (0.5f * (s - q)) + cbrt_signed (0.5f * (-s - q));
      float t = gpu_clamp (u - kx, 0.0f, 1.0f);
      float2 v = d + (c + b * t) * t;
      result = float2 { gpu_sqrt (dot (v, v)), t };
    } else {
      float z = gpu_sqrt (gpu_max (-p, 1e-8f));
      float arg = gpu_clamp (q / (2.0f * p * z), -1.0f, 1.0f);
      float angle = 0.33333334f * approx_acos (arg);
      float m = gpu_cos (angle);
      float n = gpu_sin (angle) * 1.7320508f;
      float t1 = gpu_clamp ((m + m) * z - kx, 0.0f, 1.0f);
      float t2 = gpu_clamp ((-n - m) * z - kx, 0.0f, 1.0f);
      float2 v1 = d + (c + b * t1) * t1;
      float2 v2 = d + (c + b * t2) * t2;
      float d1 = dot (v1, v1);
      float d2 = dot (v2, v2);
      result =
        d1 <= d2 ? float2 { gpu_sqrt (d1), t1 } : float2 { gpu_sqrt (d2), t2 };
    }
  }
  return result;
}

// Newton on 1/length(q) - 1, where radii * q is the nearest rim point.
// A first-order distance leaves streaks on nearly edge-on rings.
float ellipse_step (float s, float diff, const float2& p) {
  float2 den = { diff + s, s };
  float2 q = p / den;
  float r2 = dot (q, q);
  float slope = dot (q, q / den);
  float step = (gpu_sqrt (r2) - 1.0f) * r2 / gpu_max (1e-10f, slope);
  return s + gpu_max (0.0f, step);
}

float2 ellipse_distance (const float2& pos,
                         const float2& center,
                         const float2& axis,
                         const float2& radii,
                         const float2& sun) {
  float2 other = { -axis.y, axis.x };
  float2 p = pos - center;
  float x = dot (p, axis);
  float y = dot (p, other);
  float2 local = { gpu_abs (x), gpu_abs (y) };
  float2 rp = radii * local;
  float2 r2 = radii * radii;
  float diff = gpu_max (0.0f, r2.x - r2.y);
  float s = gpu_max (0.000001f, gpu_max (rp.x - diff, rp.y));
  for (unsigned i = 0u; i < 5u; ++i)
    s = ellipse_step (s, diff, rp);
  // Reconstruct v on the unit circle even as s and y approach zero.
  float u = gpu_min (1.0f, rp.x / (s + diff));
  float v = gpu_sqrt (gpu_max (0.0f, 1.0f - u * u));
  float2 delta = local - radii * float2 { u, v };
  float2 radial = axis * (x < 0.0f ? -u : u) + other * (y < 0.0f ? -v : v);
  float shine = gpu_clamp (dot (radial, sun), 0.0f, 1.0f);
  float peak = shine * shine * shine * shine;
  return { gpu_sqrt (dot (delta, delta)), peak * peak * peak };
}

float4 hud_bezier_fragment (float2 pos,
                            Flat<float4> v_p01,
                            Flat<float4> v_p2w,
                            Flat<float4> v_fill,
                            Flat<float4> v_casing,
                            Flat<float4> v_style,
                            Flat<float4> v_clip,
                            Uniform<Hud, 0> hud) {
  float4 box = v_clip.value;
  float aa = 1.0f / gpu_max (hud.value.output.y, 0.5f);
  float2 dc = pos - swizzle (box, 0, 1);
  float edge = box.w >= 0.0f ? gpu_max (gpu_max (box.x - pos.x, pos.x - box.z),
                                        gpu_max (box.y - pos.y, pos.y - box.w))
                             : gpu_sqrt (dot (dc, dc)) - box.z;
  float clip_cov = 1.0f - gpu_smoothstep (-0.5f * aa, 0.5f * aa, edge);
  gpu_discard_if (clip_cov <= 0.001f);

  float4 p2w = v_p2w.value;
  float4 style = v_style.value;
  float4 fill = v_fill.value;
  float4 casing = v_casing.value;
  float2 p0 = swizzle (v_p01.value, 0, 1);
  float2 p1 = swizzle (v_p01.value, 2, 3);
  float2 p2 = swizzle (p2w, 0, 1);
  float period = style.y;
  bool ellipse = period == -5.0f;
  float2 dt = ellipse ? ellipse_distance (pos, p0, p2, swizzle (p2w, 2, 3), p1)
                      : quad_bezier_dist (pos, p0, p1, p2);
  float dist = dt.x;
  float t = dt.y;
  float shine = ellipse ? t * style.w : 0.0f;
  float hw = ellipse ? style.z + 0.52f * shine : mix (p2w.z, p2w.w, t);
  if (period > 0.001f) {
    // Estimate arclength to t and round off the ends of each dash.
    float2 q0 = mix (p0, p1, t);
    float2 a = p1 - p0;
    float2 b = p0 - 2.0f * p1 + p2;
    float2 bt = p0 + (2.0f * a + b * t) * t;
    float2 v0 = bt - p0;
    float2 v1 = q0 - p0;
    float2 v2 = bt - q0;
    float s = (gpu_sqrt (dot (v0, v0)) +
               2.0f * (gpu_sqrt (dot (v1, v1)) + gpu_sqrt (dot (v2, v2)))) *
              0.33333334f;
    float u = gpu_fract ((style.w + s) / period) * period;
    float outside = u <= style.z ? 0.0f : gpu_min (u - style.z, period - u);
    dist = gpu_sqrt (dist * dist + outside * outside);
  }
  float core_cov = 1.0f - gpu_smoothstep (hw - 0.5f * aa, hw + 0.5f * aa, dist);
  float extra = gpu_max (style.x, 0.0f);
  bool glow = period < -0.5f;
  float case_cov = 0.0f;
  if (extra > 0.001f && casing.w > 0.001f) {
    if (glow) {
      // The luminous pen's soft shoulder has zero slope at both edges.
      float d = gpu_clamp ((dist - hw) / extra, 0.0f, 1.0f);
      float k = 1.0f - d;
      case_cov = k * k * k * (1.0f + 3.0f * d);
    } else {
      float case_hw = hw + extra;
      case_cov =
        1.0f - gpu_smoothstep (case_hw - 0.5f * aa, case_hw + 0.5f * aa, dist);
    }
  }
  float power = glow && !ellipse ? mix (style.z, style.w, t) : 1.0f;
  float a_core = power * fill.w * core_cov;
  float a_case = power * gpu_min (1.0f, casing.w + 0.35f * shine) * case_cov;
  float behind = a_case * (1.0f - a_core);
  float out_a = a_core + behind;
  float alpha = out_a * clip_cov;
  gpu_discard_if (alpha <= 0.001f);

  // Adjacent spans own opposite halves of their shared end plane. Only
  // trim the cap, since a tight bend can cross its own end plane.
  if (period < -1.5f && !ellipse) {
    gpu_discard_if (t <= 0.0001f && (period == -2.0f || period == -4.0f) &&
                    dot (pos - p0, p1 - p0) < 0.0f);
    gpu_discard_if (t >= 0.9999f && period <= -3.0f &&
                    dot (pos - p2, p2 - p1) >= 0.0f);
  }
  float3 core = mix (rgb (fill), float3 { 1.0f, 1.0f, 0.976f }, shine);
  float3 color =
    (core * a_core + rgb (casing) * behind) / gpu_max (out_a, 0.0001f);
  return hud_color (color, alpha, hud.value.output.x);
}
