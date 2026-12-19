#ifndef MOPPE_GFX_SIGNAL_HH
#define MOPPE_GFX_SIGNAL_HH

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#elif defined(__SSE2__)
#include <emmintrin.h>
#if defined(__SSE4_1__)
#include <smmintrin.h>
#endif
#elif defined(__wasm_simd128__)
#include <wasm_simd128.h>
#endif

// The shaping primitives the world is built out of: a soft step between two
// edges, a repeatable hash, and the periodic value noise laid over the torus.
//
// Each of these had grown several copies -- four separate smoothsteps, three
// hashes -- all of them bare floats, all of them the same arithmetic. One
// definition each, and the ones that carry a meaning say so: a smoothstep
// answers a proportion, and noise answers a noise signal, both of which the
// quantity registry already had names for and nothing used.

namespace moppe {
  // Applying a factor or taking a share preserves the kind of the value,
  // including when that value is itself dimensionless.
  template <mp_units::Quantity Q>
  constexpr Q scaled_by (Q value, scale_factor_t factor) {
    return value * factor.numerical_value_in (mp_units::one);
  }

  template <mp_units::Quantity Q>
  constexpr Q portion (Q value, proportion_t share) {
    return value * share.numerical_value_in (mp_units::one);
  }

  // Fractional cell coordinate, already in [0, 1].
  constexpr blend_weight_t cubic_weight (magnitude_t t) {
    return mp_units::quantity_cast<blend_weight> (
      t * t * (3.0f * mp_units::one - 2.0f * t));
  }

  // The canonical soft step. Returns 0 below edge0, 1 above edge1, and the
  // cubic ease between them.
  inline float smoothstep (float edge0, float edge1, float value) {
    const float t = std::clamp ((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
  }

  // The same step between two edges of a measured quantity: an elevation
  // band, a distance falloff, a depth ramp. The edges and the value share a
  // unit, their ratio does not have one, and the answer is a proportion.
  template <typename Edge, typename Value>
    requires requires (Edge edge, Value value) {
      (value - edge) / (edge - edge);
    }
  proportion_t band (Edge edge0, Edge edge1, Value value) {
    const float t =
      ((value - edge0) / (edge1 - edge0)).numerical_value_in (mp_units::one);
    return smoothstep (0.0f, 1.0f, t) * proportion[mp_units::one];
  }

  // std::lerp between two values of one quantity, or two points, by a
  // dimensionless weight (a blend weight, a proportion, a fraction of a
  // cell): bitwise the float lerp of their numbers, so typing a lerp
  // changes no result.
  template <mp_units::Quantity Q, mp_units::Quantity Weight>
    requires (Weight::unit == mp_units::one)
  Q lerp (Q from, Q to, Weight weight) {
    return Q { std::lerp (from.numerical_value_in (Q::unit),
                          to.numerical_value_in (Q::unit),
                          weight.numerical_value_in (mp_units::one)),
               Q::reference };
  }

  template <mp_units::QuantityPoint P, mp_units::Quantity Weight>
    requires (Weight::unit == mp_units::one)
  P lerp (P from, P to, Weight weight) {
    return P { lerp (from.delta_from_zero (), to.delta_from_zero (), weight),
               P::point_origin };
  }

  // A repeatable hash over lattice coordinates and a world seed. The world
  // has to look the same on every run and on every backend, so this is
  // spelled out rather than drawn from a random engine.
  inline std::uint32_t
  lattice_hash (std::uint32_t x, std::uint32_t z, std::uint32_t seed) {
    std::uint32_t value = seed ^ (x * 0x9e3779b9U) ^ (z * 0x85ebca6bU);
    value ^= value >> 16;
    value *= 0x7feb352dU;
    value ^= value >> 15;
    value *= 0x846ca68bU;
    value ^= value >> 16;
    return value;
  }

  inline float unit_hash (std::uint32_t bits) {
    return static_cast<float> (bits & 0x00ffffffU) /
           static_cast<float> (0x01000000U);
  }

  // Independent unit values off one identity, a named lane at a time: this
  // site's heading, its size, its colour. Callers ask for a lane instead of
  // mixing a fresh seed by hand, so two properties of the same thing cannot
  // accidentally end up correlated.
  inline float hash_lane (std::uint32_t identity, std::uint32_t lane) {
    return unit_hash (lattice_hash (identity, lane, 0x517cc1b7U));
  }

  // Value noise that repeats a whole number of times around the torus, so it
  // meets itself at the seam.
  //
  // The place is where a site stands as a fraction of one lap. The count is
  // how many patches fit around the world -- and it is one number, used both
  // to scale the place and to wrap the lattice, because those are the same
  // number. They were once written separately and had to be kept in step by
  // hand; a field whose scale and period disagree simply stops closing.
  //
  // It has to be a whole number for the same reason.
  inline noise_signal_t periodic_noise (proportion_t along_x,
                                        proportion_t along_z,
                                        std::uint32_t patches_per_lap,
                                        std::uint32_t seed) {
    const float patches = static_cast<float> (patches_per_lap);
    const float x = along_x.numerical_value_in (mp_units::one) * patches;
    const float z = along_z.numerical_value_in (mp_units::one) * patches;
    const float xf = std::floor (x);
    const float zf = std::floor (z);
    const auto wrap = [patches_per_lap] (float value) {
      const std::int64_t period = static_cast<std::int64_t> (patches_per_lap);
      const std::int64_t whole = static_cast<std::int64_t> (value);
      return static_cast<std::uint32_t> ((whole % period + period) % period);
    };
    const std::uint32_t x0 = wrap (xf);
    const std::uint32_t z0 = wrap (zf);
    const std::uint32_t x1 = (x0 + 1) % patches_per_lap;
    const std::uint32_t z1 = (z0 + 1) % patches_per_lap;
    const float tx = smoothstep (0.0f, 1.0f, x - xf);
    const float tz = smoothstep (0.0f, 1.0f, z - zf);
    const float a = unit_hash (lattice_hash (x0, z0, seed));
    const float b = unit_hash (lattice_hash (x1, z0, seed));
    const float c = unit_hash (lattice_hash (x0, z1, seed));
    const float d = unit_hash (lattice_hash (x1, z1, seed));
    return std::lerp (std::lerp (a, b, tx), std::lerp (c, d, tx), tz) *
           noise_signal[mp_units::one];
  }

  // Precomputed lattice coordinates and easing weights for four adjacent
  // X samples sharing one Z row and period, reused across multiple seeds
  // (for example, all species in vegetation competition).
  struct PeriodicRow4 {
#if defined(__aarch64__) && defined(__ARM_NEON)
    uint32x4_t x0_mul;
    uint32x4_t x1_mul;
    float32x4_t tx;
    float32x4_t tz;
#elif defined(__SSE2__)
    __m128i x0_mul;
    __m128i x1_mul;
    __m128 tx;
    __m128 tz;
#elif defined(__wasm_simd128__)
    v128_t x0_mul;
    v128_t x1_mul;
    v128_t tx;
    v128_t tz;
#else
    std::array<std::uint32_t, 4> x0_mul;
    std::array<std::uint32_t, 4> x1_mul;
    std::array<float, 4> tx;
    float tz;
#endif
    std::uint32_t z0_mul;
    std::uint32_t z1_mul;
  };

  namespace detail {
    inline std::uint32_t wrap_periodic_index (float value,
                                              std::uint32_t patches_per_lap) {
      const std::int64_t period = static_cast<std::int64_t> (patches_per_lap);
      const std::int64_t whole = static_cast<std::int64_t> (value);
      return static_cast<std::uint32_t> ((whole % period + period) % period);
    }

#if defined(__aarch64__) && defined(__ARM_NEON)
    inline float32x4_t hash_unit4_neon (uint32x4_t x_mul, uint32x4_t sz) {
      uint32x4_t value = veorq_u32 (sz, x_mul);
      value = veorq_u32 (value, vshrq_n_u32 (value, 16));
      value = vmulq_u32 (value, vdupq_n_u32 (0x7feb352dU));
      value = veorq_u32 (value, vshrq_n_u32 (value, 15));
      value = vmulq_u32 (value, vdupq_n_u32 (0x846ca68bU));
      value = veorq_u32 (value, vshrq_n_u32 (value, 16));
      const uint32x4_t low = vandq_u32 (value, vdupq_n_u32 (0x00ffffffU));
      return vmulq_f32 (vcvtq_f32_u32 (low),
                        vdupq_n_f32 (1.0f / static_cast<float> (0x01000000U)));
    }

    // Exact bitwise match to C++20 std::lerp(a, b, t) for 0 <= a, b, t <= 1.
    inline float32x4_t
    lerp_unit4_neon (float32x4_t a, float32x4_t b, float32x4_t t) {
      const float32x4_t zero = vdupq_n_f32 (0.0f);
      const float32x4_t one_v = vdupq_n_f32 (1.0f);
      const uint32x4_t either_zero =
        vorrq_u32 (vceqq_f32 (a, zero), vceqq_f32 (b, zero));
      const float32x4_t zero_branch =
        vaddq_f32 (vmulq_f32 (t, b), vmulq_f32 (vsubq_f32 (one_v, t), a));
      const float32x4_t x = vaddq_f32 (a, vmulq_f32 (t, vsubq_f32 (b, a)));
      const uint32x4_t b_gt_a = vcgtq_f32 (b, a);
      const float32x4_t clamped =
        vbslq_f32 (b_gt_a, vminq_f32 (x, b), vmaxq_f32 (x, b));
      const float32x4_t pos_branch =
        vbslq_f32 (vceqq_f32 (t, one_v), b, clamped);
      return vbslq_f32 (either_zero, zero_branch, pos_branch);
    }
#elif defined(__SSE2__)
    inline __m128i mul_u32_sse2 (__m128i a, __m128i b) {
#if defined(__SSE4_1__)
      return _mm_mullo_epi32 (a, b);
#else
      const __m128i lo = _mm_mul_epu32 (a, b);
      const __m128i hi =
        _mm_mul_epu32 (_mm_srli_si128 (a, 4), _mm_srli_si128 (b, 4));
      return _mm_unpacklo_epi32 (
        _mm_shuffle_epi32 (lo, _MM_SHUFFLE (0, 0, 2, 0)),
        _mm_shuffle_epi32 (hi, _MM_SHUFFLE (0, 0, 2, 0)));
#endif
    }

    inline __m128 select_f32_sse2 (__m128 mask, __m128 a, __m128 b) {
      return _mm_or_ps (_mm_and_ps (mask, a), _mm_andnot_ps (mask, b));
    }

    inline __m128 hash_unit4_sse2 (__m128i x_mul, __m128i sz) {
      __m128i value = _mm_xor_si128 (sz, x_mul);
      value = _mm_xor_si128 (value, _mm_srli_epi32 (value, 16));
      value = mul_u32_sse2 (value, _mm_set1_epi32 (0x7feb352d));
      value = _mm_xor_si128 (value, _mm_srli_epi32 (value, 15));
      value =
        mul_u32_sse2 (value, _mm_set1_epi32 (static_cast<int> (0x846ca68bU)));
      value = _mm_xor_si128 (value, _mm_srli_epi32 (value, 16));
      const __m128i low = _mm_and_si128 (value, _mm_set1_epi32 (0x00ffffff));
      return _mm_mul_ps (_mm_cvtepi32_ps (low),
                         _mm_set1_ps (1.0f / static_cast<float> (0x01000000U)));
    }

    // Exact bitwise match to C++20 std::lerp(a, b, t) for 0 <= a, b, t <= 1.
    inline __m128 lerp_unit4_sse2 (__m128 a, __m128 b, __m128 t) {
      const __m128 zero = _mm_setzero_ps ();
      const __m128 one_v = _mm_set1_ps (1.0f);
      const __m128 either_zero =
        _mm_or_ps (_mm_cmpeq_ps (a, zero), _mm_cmpeq_ps (b, zero));
      const __m128 zero_branch =
        _mm_add_ps (_mm_mul_ps (t, b), _mm_mul_ps (_mm_sub_ps (one_v, t), a));
      const __m128 x = _mm_add_ps (a, _mm_mul_ps (t, _mm_sub_ps (b, a)));
      const __m128 b_gt_a = _mm_cmpgt_ps (b, a);
      const __m128 clamped =
        select_f32_sse2 (b_gt_a, _mm_min_ps (x, b), _mm_max_ps (x, b));
      const __m128 pos_branch =
        select_f32_sse2 (_mm_cmpeq_ps (t, one_v), b, clamped);
      return select_f32_sse2 (either_zero, zero_branch, pos_branch);
    }
#elif defined(__wasm_simd128__)
    inline v128_t hash_unit4_wasm (v128_t x_mul, v128_t sz) {
      v128_t value = wasm_v128_xor (sz, x_mul);
      value = wasm_v128_xor (value, wasm_u32x4_shr (value, 16));
      value = wasm_i32x4_mul (value, wasm_u32x4_splat (0x7feb352dU));
      value = wasm_v128_xor (value, wasm_u32x4_shr (value, 15));
      value = wasm_i32x4_mul (value, wasm_u32x4_splat (0x846ca68bU));
      value = wasm_v128_xor (value, wasm_u32x4_shr (value, 16));
      const v128_t low = wasm_v128_and (value, wasm_u32x4_splat (0x00ffffffU));
      return wasm_f32x4_mul (
        wasm_f32x4_convert_u32x4 (low),
        wasm_f32x4_splat (1.0f / static_cast<float> (0x01000000U)));
    }

    // Exact bitwise match to C++20 std::lerp(a, b, t) for 0 <= a, b, t <= 1.
    inline v128_t lerp_unit4_wasm (v128_t a, v128_t b, v128_t t) {
      const v128_t zero = wasm_f32x4_splat (0.0f);
      const v128_t one_v = wasm_f32x4_splat (1.0f);
      const v128_t either_zero =
        wasm_v128_or (wasm_f32x4_eq (a, zero), wasm_f32x4_eq (b, zero));
      const v128_t zero_branch = wasm_f32x4_add (
        wasm_f32x4_mul (t, b), wasm_f32x4_mul (wasm_f32x4_sub (one_v, t), a));
      const v128_t x =
        wasm_f32x4_add (a, wasm_f32x4_mul (t, wasm_f32x4_sub (b, a)));
      const v128_t b_gt_a = wasm_f32x4_gt (b, a);
      const v128_t clamped = wasm_v128_bitselect (
        wasm_f32x4_min (x, b), wasm_f32x4_max (x, b), b_gt_a);
      const v128_t pos_branch =
        wasm_v128_bitselect (b, clamped, wasm_f32x4_eq (t, one_v));
      return wasm_v128_bitselect (zero_branch, pos_branch, either_zero);
    }
#endif

    // Bit-identical horizontal box-blur over rows [begin, end), processing
    // four rows together to hide the loop-carried floating-point addition
    // latency while preserving exact per-pixel summation order.
    inline void box_blur_horizontal_rows (const float* __restrict__ src,
                                          float* __restrict__ dst,
                                          int width,
                                          int rx,
                                          float wx,
                                          std::size_t begin,
                                          std::size_t end) {
      const int init_left = (width - rx % width) % width;
      const int init_right = (rx + 1) % width;
      std::size_t z = begin;
      for (; z + 4 <= end; z += 4) {
        const float* __restrict__ r0 = src + (z + 0) * width;
        const float* __restrict__ r1 = src + (z + 1) * width;
        const float* __restrict__ r2 = src + (z + 2) * width;
        const float* __restrict__ r3 = src + (z + 3) * width;
        float* __restrict__ o0 = dst + (z + 0) * width;
        float* __restrict__ o1 = dst + (z + 1) * width;
        float* __restrict__ o2 = dst + (z + 2) * width;
        float* __restrict__ o3 = dst + (z + 3) * width;
        float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
        for (int k = -rx; k <= rx; ++k) {
          const int col = (k % width + width) % width;
          s0 += r0[col];
          s1 += r1[col];
          s2 += r2[col];
          s3 += r3[col];
        }
        int left = init_left;
        int right = init_right;
        for (int x = 0; x < width; ++x) {
          o0[x] = s0 * wx;
          o1[x] = s1 * wx;
          o2[x] = s2 * wx;
          o3[x] = s3 * wx;
          s0 += r0[right] - r0[left];
          s1 += r1[right] - r1[left];
          s2 += r2[right] - r2[left];
          s3 += r3[right] - r3[left];
          if (++left == width)
            left = 0;
          if (++right == width)
            right = 0;
        }
      }
      for (; z < end; ++z) {
        const float* __restrict__ row = src + z * width;
        float* __restrict__ out = dst + z * width;
        float sum = 0.0f;
        for (int k = -rx; k <= rx; ++k)
          sum += row[(k % width + width) % width];
        int left = init_left;
        int right = init_right;
        for (int x = 0; x < width; ++x) {
          out[x] = sum * wx;
          sum += row[right] - row[left];
          if (++left == width)
            left = 0;
          if (++right == width)
            right = 0;
        }
      }
    }

    // Bit-identical vertical box-blur over a contiguous tile of up to 64
    // columns using 4-wide SIMD so every column accumulates in the exact
    // serial order with zero FMA contraction.
    inline void box_blur_vertical_tile (const float* __restrict__ src,
                                        float* __restrict__ dst,
                                        int width,
                                        int height,
                                        int rz,
                                        float wz,
                                        std::size_t x,
                                        std::size_t lanes) {
      constexpr std::size_t max_tile = 64;
      alignas (16) float sum[max_tile] {};
      [[maybe_unused]] const std::size_t vec_lanes = lanes & ~std::size_t { 3 };
      for (int k = -rz; k <= rz; ++k) {
        const int row = (k % height + height) % height;
        const float* __restrict__ src_row =
          src + static_cast<std::size_t> (row) * width + x;
        std::size_t j = 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
        for (; j < vec_lanes; j += 4)
          vst1q_f32 (sum + j,
                     vaddq_f32 (vld1q_f32 (sum + j), vld1q_f32 (src_row + j)));
#elif defined(__SSE2__)
        for (; j < vec_lanes; j += 4)
          _mm_store_ps (
            sum + j,
            _mm_add_ps (_mm_load_ps (sum + j), _mm_loadu_ps (src_row + j)));
#elif defined(__wasm_simd128__)
        for (; j < vec_lanes; j += 4)
          wasm_v128_store (sum + j,
                           wasm_f32x4_add (wasm_v128_load (sum + j),
                                           wasm_v128_load (src_row + j)));
#endif
        for (; j < lanes; ++j)
          sum[j] += src_row[j];
      }
      int top = (height - rz % height) % height;
      int bottom = (rz + 1) % height;
#if defined(__aarch64__) && defined(__ARM_NEON)
      const float32x4_t vwz = vdupq_n_f32 (wz);
#elif defined(__SSE2__)
      const __m128 vwz = _mm_set1_ps (wz);
#elif defined(__wasm_simd128__)
      const v128_t vwz = wasm_f32x4_splat (wz);
#endif
      for (int z = 0; z < height; ++z) {
        float* __restrict__ dst_row =
          dst + static_cast<std::size_t> (z) * width + x;
        const float* __restrict__ bot_row =
          src + static_cast<std::size_t> (bottom) * width + x;
        const float* __restrict__ top_row =
          src + static_cast<std::size_t> (top) * width + x;
        std::size_t j = 0;
#if defined(__aarch64__) && defined(__ARM_NEON)
        for (; j < vec_lanes; j += 4) {
          const float32x4_t s = vld1q_f32 (sum + j);
          vst1q_f32 (dst_row + j, vmulq_f32 (s, vwz));
          const float32x4_t diff =
            vsubq_f32 (vld1q_f32 (bot_row + j), vld1q_f32 (top_row + j));
          vst1q_f32 (sum + j, vaddq_f32 (s, diff));
        }
#elif defined(__SSE2__)
        for (; j < vec_lanes; j += 4) {
          const __m128 s = _mm_load_ps (sum + j);
          _mm_storeu_ps (dst_row + j, _mm_mul_ps (s, vwz));
          const __m128 diff =
            _mm_sub_ps (_mm_loadu_ps (bot_row + j), _mm_loadu_ps (top_row + j));
          _mm_store_ps (sum + j, _mm_add_ps (s, diff));
        }
#elif defined(__wasm_simd128__)
        for (; j < vec_lanes; j += 4) {
          const v128_t s = wasm_v128_load (sum + j);
          wasm_v128_store (dst_row + j, wasm_f32x4_mul (s, vwz));
          const v128_t diff = wasm_f32x4_sub (wasm_v128_load (bot_row + j),
                                              wasm_v128_load (top_row + j));
          wasm_v128_store (sum + j, wasm_f32x4_add (s, diff));
        }
#endif
        for (; j < lanes; ++j) {
          dst_row[j] = sum[j] * wz;
          sum[j] += bot_row[j] - top_row[j];
        }
        if (++top == height)
          top = 0;
        if (++bottom == height)
          bottom = 0;
      }
    }
  }

  inline PeriodicRow4
  prepare_periodic_row4 (std::array<proportion_t, 4> along_x,
                         proportion_t along_z,
                         std::uint32_t patches_per_lap) {
    const float patches = static_cast<float> (patches_per_lap);
    const float z = along_z.numerical_value_in (mp_units::one) * patches;
    const float zf = std::floor (z);
    const std::uint32_t z0 = detail::wrap_periodic_index (zf, patches_per_lap);
    const std::uint32_t z1 = (z0 + 1U) % patches_per_lap;
    const float tz = smoothstep (0.0f, 1.0f, z - zf);
    const std::uint32_t z0_mul = z0 * 0x85ebca6bU;
    const std::uint32_t z1_mul = z1 * 0x85ebca6bU;
    alignas (16) const float ax[4] = {
      along_x[0].numerical_value_in (mp_units::one),
      along_x[1].numerical_value_in (mp_units::one),
      along_x[2].numerical_value_in (mp_units::one),
      along_x[3].numerical_value_in (mp_units::one),
    };

#if defined(__aarch64__) && defined(__ARM_NEON)
    const float32x4_t vp = vdupq_n_f32 (patches);
    const float32x4_t vx = vmulq_f32 (vld1q_f32 (ax), vp);
    const float32x4_t vxf = vrndmq_f32 (vx);
    const uint32x4_t in_range =
      vandq_u32 (vcgeq_f32 (vxf, vdupq_n_f32 (0.0f)), vcltq_f32 (vxf, vp));
    uint32x4_t vx0, vx1;
    if (patches_per_lap <= 0x01000000U && vminvq_u32 (in_range) != 0U) {
      vx0 = vcvtq_u32_f32 (vxf);
      const uint32x4_t vnext = vaddq_u32 (vx0, vdupq_n_u32 (1U));
      vx1 = vbicq_u32 (vnext, vceqq_u32 (vnext, vdupq_n_u32 (patches_per_lap)));
    } else {
      alignas (16) float xf_arr[4];
      vst1q_f32 (xf_arr, vxf);
      alignas (16) std::uint32_t x0_arr[4], x1_arr[4];
      for (int k = 0; k < 4; ++k) {
        x0_arr[k] = detail::wrap_periodic_index (xf_arr[k], patches_per_lap);
        x1_arr[k] = (x0_arr[k] + 1U) % patches_per_lap;
      }
      vx0 = vld1q_u32 (x0_arr);
      vx1 = vld1q_u32 (x1_arr);
    }
    const float32x4_t vfrac = vminq_f32 (
      vmaxq_f32 (vsubq_f32 (vx, vxf), vdupq_n_f32 (0.0f)), vdupq_n_f32 (1.0f));
    const float32x4_t vtx = vmulq_f32 (
      vmulq_f32 (vfrac, vfrac),
      vsubq_f32 (vdupq_n_f32 (3.0f), vmulq_f32 (vdupq_n_f32 (2.0f), vfrac)));
    const uint32x4_t prime_x = vdupq_n_u32 (0x9e3779b9U);
    return {
      .x0_mul = vmulq_u32 (vx0, prime_x),
      .x1_mul = vmulq_u32 (vx1, prime_x),
      .tx = vtx,
      .tz = vdupq_n_f32 (tz),
      .z0_mul = z0_mul,
      .z1_mul = z1_mul,
    };
#elif defined(__SSE2__)
    const __m128 vp = _mm_set1_ps (patches);
    const __m128 vx = _mm_mul_ps (_mm_load_ps (ax), vp);
#if defined(__SSE4_1__)
    const __m128 vxf = _mm_floor_ps (vx);
#else
    alignas (16) float x_arr[4], xf_init[4];
    _mm_store_ps (x_arr, vx);
    for (int k = 0; k < 4; ++k)
      xf_init[k] = std::floor (x_arr[k]);
    const __m128 vxf = _mm_load_ps (xf_init);
#endif
    const __m128 zero = _mm_setzero_ps ();
    const __m128 in_range =
      _mm_and_ps (_mm_cmpge_ps (vxf, zero), _mm_cmplt_ps (vxf, vp));
    __m128i vx0, vx1;
    if (patches_per_lap <= 0x01000000U && _mm_movemask_ps (in_range) == 0xF) {
      vx0 = _mm_cvttps_epi32 (vxf);
      const __m128i vnext = _mm_add_epi32 (vx0, _mm_set1_epi32 (1));
      const __m128i vwrap = _mm_cmpeq_epi32 (
        vnext, _mm_set1_epi32 (static_cast<int> (patches_per_lap)));
      vx1 = _mm_andnot_si128 (vwrap, vnext);
    } else {
      alignas (16) float xf_arr[4];
      _mm_store_ps (xf_arr, vxf);
      alignas (16) std::uint32_t x0_arr[4], x1_arr[4];
      for (int k = 0; k < 4; ++k) {
        x0_arr[k] = detail::wrap_periodic_index (xf_arr[k], patches_per_lap);
        x1_arr[k] = (x0_arr[k] + 1U) % patches_per_lap;
      }
      vx0 = _mm_load_si128 (reinterpret_cast<const __m128i*> (x0_arr));
      vx1 = _mm_load_si128 (reinterpret_cast<const __m128i*> (x1_arr));
    }
    const __m128 vfrac =
      _mm_min_ps (_mm_max_ps (_mm_sub_ps (vx, vxf), zero), _mm_set1_ps (1.0f));
    const __m128 vtx = _mm_mul_ps (
      _mm_mul_ps (vfrac, vfrac),
      _mm_sub_ps (_mm_set1_ps (3.0f), _mm_mul_ps (_mm_set1_ps (2.0f), vfrac)));
    const __m128i prime_x = _mm_set1_epi32 (static_cast<int> (0x9e3779b9U));
    return {
      .x0_mul = detail::mul_u32_sse2 (vx0, prime_x),
      .x1_mul = detail::mul_u32_sse2 (vx1, prime_x),
      .tx = vtx,
      .tz = _mm_set1_ps (tz),
      .z0_mul = z0_mul,
      .z1_mul = z1_mul,
    };
#elif defined(__wasm_simd128__)
    const v128_t vp = wasm_f32x4_splat (patches);
    const v128_t vx = wasm_f32x4_mul (wasm_v128_load (ax), vp);
    const v128_t vxf = wasm_f32x4_floor (vx);
    const v128_t zero = wasm_f32x4_splat (0.0f);
    const v128_t in_range =
      wasm_v128_and (wasm_f32x4_ge (vxf, zero), wasm_f32x4_lt (vxf, vp));
    v128_t vx0, vx1;
    if (patches_per_lap <= 0x01000000U && wasm_i32x4_all_true (in_range)) {
      vx0 = wasm_u32x4_trunc_sat_f32x4 (vxf);
      const v128_t vnext = wasm_i32x4_add (vx0, wasm_u32x4_splat (1U));
      const v128_t vwrap =
        wasm_i32x4_eq (vnext, wasm_u32x4_splat (patches_per_lap));
      vx1 = wasm_v128_andnot (vnext, vwrap);
    } else {
      alignas (16) float xf_arr[4];
      wasm_v128_store (xf_arr, vxf);
      alignas (16) std::uint32_t x0_arr[4], x1_arr[4];
      for (int k = 0; k < 4; ++k) {
        x0_arr[k] = detail::wrap_periodic_index (xf_arr[k], patches_per_lap);
        x1_arr[k] = (x0_arr[k] + 1U) % patches_per_lap;
      }
      vx0 = wasm_v128_load (x0_arr);
      vx1 = wasm_v128_load (x1_arr);
    }
    const v128_t vfrac = wasm_f32x4_min (
      wasm_f32x4_max (wasm_f32x4_sub (vx, vxf), zero), wasm_f32x4_splat (1.0f));
    const v128_t vtx = wasm_f32x4_mul (
      wasm_f32x4_mul (vfrac, vfrac),
      wasm_f32x4_sub (wasm_f32x4_splat (3.0f),
                      wasm_f32x4_mul (wasm_f32x4_splat (2.0f), vfrac)));
    const v128_t prime_x = wasm_u32x4_splat (0x9e3779b9U);
    return {
      .x0_mul = wasm_i32x4_mul (vx0, prime_x),
      .x1_mul = wasm_i32x4_mul (vx1, prime_x),
      .tx = vtx,
      .tz = wasm_f32x4_splat (tz),
      .z0_mul = z0_mul,
      .z1_mul = z1_mul,
    };
#else
    PeriodicRow4 row {};
    row.tz = tz;
    row.z0_mul = z0_mul;
    row.z1_mul = z1_mul;
    for (int k = 0; k < 4; ++k) {
      const float x = ax[k] * patches;
      const float xf = std::floor (x);
      const std::uint32_t x0 =
        detail::wrap_periodic_index (xf, patches_per_lap);
      const std::uint32_t x1 = (x0 + 1U) % patches_per_lap;
      row.x0_mul[k] = x0 * 0x9e3779b9U;
      row.x1_mul[k] = x1 * 0x9e3779b9U;
      row.tx[k] = smoothstep (0.0f, 1.0f, x - xf);
    }
    return row;
#endif
  }

  inline std::array<noise_signal_t, 4>
  sample_periodic_row4 (const PeriodicRow4& row, std::uint32_t seed) {
    alignas (16) float out[4];
#if defined(__aarch64__) && defined(__ARM_NEON)
    const uint32x4_t sz0 = vdupq_n_u32 (seed ^ row.z0_mul);
    const uint32x4_t sz1 = vdupq_n_u32 (seed ^ row.z1_mul);
    const float32x4_t a = detail::hash_unit4_neon (row.x0_mul, sz0);
    const float32x4_t b = detail::hash_unit4_neon (row.x1_mul, sz0);
    const float32x4_t c = detail::hash_unit4_neon (row.x0_mul, sz1);
    const float32x4_t d = detail::hash_unit4_neon (row.x1_mul, sz1);
    const float32x4_t ab = detail::lerp_unit4_neon (a, b, row.tx);
    const float32x4_t cd = detail::lerp_unit4_neon (c, d, row.tx);
    vst1q_f32 (out, detail::lerp_unit4_neon (ab, cd, row.tz));
#elif defined(__SSE2__)
    const __m128i sz0 = _mm_set1_epi32 (static_cast<int> (seed ^ row.z0_mul));
    const __m128i sz1 = _mm_set1_epi32 (static_cast<int> (seed ^ row.z1_mul));
    const __m128 a = detail::hash_unit4_sse2 (row.x0_mul, sz0);
    const __m128 b = detail::hash_unit4_sse2 (row.x1_mul, sz0);
    const __m128 c = detail::hash_unit4_sse2 (row.x0_mul, sz1);
    const __m128 d = detail::hash_unit4_sse2 (row.x1_mul, sz1);
    const __m128 ab = detail::lerp_unit4_sse2 (a, b, row.tx);
    const __m128 cd = detail::lerp_unit4_sse2 (c, d, row.tx);
    _mm_store_ps (out, detail::lerp_unit4_sse2 (ab, cd, row.tz));
#elif defined(__wasm_simd128__)
    const v128_t sz0 = wasm_u32x4_splat (seed ^ row.z0_mul);
    const v128_t sz1 = wasm_u32x4_splat (seed ^ row.z1_mul);
    const v128_t a = detail::hash_unit4_wasm (row.x0_mul, sz0);
    const v128_t b = detail::hash_unit4_wasm (row.x1_mul, sz0);
    const v128_t c = detail::hash_unit4_wasm (row.x0_mul, sz1);
    const v128_t d = detail::hash_unit4_wasm (row.x1_mul, sz1);
    const v128_t ab = detail::lerp_unit4_wasm (a, b, row.tx);
    const v128_t cd = detail::lerp_unit4_wasm (c, d, row.tx);
    wasm_v128_store (out, detail::lerp_unit4_wasm (ab, cd, row.tz));
#else
    const auto finish_hash = [] (std::uint32_t value) {
      value ^= value >> 16;
      value *= 0x7feb352dU;
      value ^= value >> 15;
      value *= 0x846ca68bU;
      value ^= value >> 16;
      return unit_hash (value);
    };
    const std::uint32_t sz0 = seed ^ row.z0_mul;
    const std::uint32_t sz1 = seed ^ row.z1_mul;
    for (int k = 0; k < 4; ++k) {
      const float a = finish_hash (sz0 ^ row.x0_mul[k]);
      const float b = finish_hash (sz0 ^ row.x1_mul[k]);
      const float c = finish_hash (sz1 ^ row.x0_mul[k]);
      const float d = finish_hash (sz1 ^ row.x1_mul[k]);
      out[k] = std::lerp (
        std::lerp (a, b, row.tx[k]), std::lerp (c, d, row.tx[k]), row.tz);
    }
#endif
    return { out[0] * noise_signal[mp_units::one],
             out[1] * noise_signal[mp_units::one],
             out[2] * noise_signal[mp_units::one],
             out[3] * noise_signal[mp_units::one] };
  }

  // Four adjacent X samples on one Z row, bit-identical to four calls to
  // periodic_noise.
  inline std::array<noise_signal_t, 4>
  periodic_noise_row4 (std::array<proportion_t, 4> along_x,
                       proportion_t along_z,
                       std::uint32_t patches_per_lap,
                       std::uint32_t seed) {
    return sample_periodic_row4 (
      prepare_periodic_row4 (along_x, along_z, patches_per_lap), seed);
  }
}

#endif
