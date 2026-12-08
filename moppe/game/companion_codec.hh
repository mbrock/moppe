#ifndef MOPPE_GAME_COMPANION_CODEC_HH
#define MOPPE_GAME_COMPANION_CODEC_HH

// Symmetric declarative wire codec for companion multiplayer packets.
//
// Each wire record defines its layout ONCE in a templated visitor
// `visit(auto& io, auto& record)` that runs identically against both
// `WireWriter` (`WireCodec<true>`) and `WireReader` (`WireCodec<false>`).
// Field order, clamping, fixed-point quantization, optional presence, and
// bounded counts are declared in one place, making encode/decode drift
// impossible by construction.

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

namespace moppe::game::wire {
  namespace detail {
    template <class T>
    inline constexpr bool is_optional_v = false;
    template <class T>
    inline constexpr bool is_optional_v<std::optional<T>> = true;

    template <bool Writing>
    struct Storage;
    template <>
    struct Storage<true> {
      std::vector<std::uint8_t>* bytes = nullptr;
    };
    template <>
    struct Storage<false> {
      std::span<const std::uint8_t> bytes {};
      std::size_t at = 0;
      bool good = true;
    };
  }

  // Paired encode multiplier and decode step for fixed-point wire fields.
  struct FixedScale {
    scale_factor_t encode;
    scale_factor_t decode;
  };

  template <class Int>
  inline Int pack_scaled (scale_factor_t scaled) {
    constexpr long lo = std::same_as<Int, std::int16_t> ? -32767L : 0L;
    constexpr long hi = std::same_as<Int, std::int16_t>   ? 32767L
                        : std::same_as<Int, std::uint8_t> ? 255L
                                                          : 65535L;
    const scale_factor_t clamped =
      std::isfinite (scaled.numerical_value_in (one))
        ? std::clamp (scaled,
                      static_cast<float> (lo) * scale_factor[one],
                      static_cast<float> (hi) * scale_factor[one])
        : 0.0f * scale_factor[one];
    return static_cast<Int> (
      std::clamp (std::lround (clamped.numerical_value_in (one)), lo, hi));
  }

  // Symmetric little-endian wire encoder (`Writing == true`) and validated
  // decoder (`Writing == false`). On read, truncation, non-finite numbers,
  // out-of-range enums, or oversized counts spoil the stream cleanly.
  template <bool Writing>
  class WireCodec {
  public:
    static constexpr bool is_writer = Writing;
    static constexpr bool is_reader = !Writing;

    template <class T>
    using ref_t = std::conditional_t<Writing, const T&, T&>;

    template <class T>
    static constexpr bool access_ok =
      Writing || !std::is_const_v<std::remove_reference_t<T>>;

    explicit WireCodec (std::vector<std::uint8_t>& bytes)
      requires (Writing)
        : m_store { &bytes } {}

    explicit WireCodec (std::span<const std::uint8_t> bytes)
      requires (!Writing)
        : m_store { bytes, 0, true } {}

    template <class T, class V = std::remove_cvref_t<T>>
      requires (std::integral<V> && !std::same_as<V, bool> && access_ok<T>)
    void field (T&& value) {
      if constexpr (Writing)
        put_raw<V> (value);
      else
        value = get_raw<V> ();
    }

    void field (ref_t<bool> value) {
      if constexpr (Writing)
        put_raw<std::uint8_t> (value ? 1u : 0u);
      else
        value = get_raw<std::uint8_t> () != 0;
    }

    template <class T, class F = std::remove_cvref_t<T>>
      requires (std::floating_point<F> && access_ok<T>)
    void field (T&& value) {
      if constexpr (Writing)
        put_raw<F> (value);
      else
        value = get_finite<F> ();
    }

    void field (ref_t<Vec3> value) {
      if constexpr (Writing) {
        for (std::size_t i = 0; i < 3; ++i)
          put_raw<float> (static_cast<float> (value[i]));
      } else {
        value = position_value (get_position ());
      }
    }

    // Scalar mp-units quantities serialize in their own unit.
    template <class T, class Q = std::remove_cvref_t<T>>
      requires (Quantity<Q> && std::floating_point<typename Q::rep> &&
                access_ok<T>)
    void field (T&& value) {
      if constexpr (Writing)
        put_raw (value.numerical_value_in (Q::unit));
      else
        value = get_finite<typename Q::rep> () * Q::reference;
    }

    // Scalar mp-units quantity points (clocks) serialize relative to origin.
    template <class T, class QP = std::remove_cvref_t<T>>
      requires (QuantityPoint<QP> && std::floating_point<typename QP::rep> &&
                access_ok<T>)
    void field (T&& value) {
      if constexpr (Writing)
        put_raw (
          value.delta_from (QP::point_origin).numerical_value_in (QP::unit));
      else
        value =
          QP::point_origin + get_finite<typename QP::rep> () * QP::reference;
    }

    void field (ref_t<position_t> value) {
      if constexpr (Writing)
        field (position_value (value));
      else
        value = get_position ();
    }

    void field (ref_t<velocity_t> value) {
      if constexpr (Writing) {
        field (velocity_value (value));
      } else {
        const position_t p = get_position ();
        value = velocity (position_value (p));
      }
    }

    template <class... Args>
    void fields (Args&&... args) {
      (field (std::forward<Args> (args)), ...);
    }

    template <class T, class Q = std::remove_cvref_t<T>>
      requires (Quantity<Q> && std::floating_point<typename Q::rep> &&
                access_ok<T>)
    void clamped (T&& value, Q lo, Q hi) {
      field (value);
      if constexpr (!Writing)
        value = std::clamp (value, lo, hi);
    }

    void direction (ref_t<direction_t> dir, const direction_t& fallback) {
      if constexpr (Writing) {
        field (direction_value (dir));
      } else {
        const position_t p = get_position ();
        dir = normalize_dir (unit_direction (position_value (p)),
                             1e3f * scale_factor[one],
                             fallback);
      }
    }

    void dir_i16 (ref_t<direction_t> dir, const direction_t& fallback) {
      if constexpr (Writing) {
        for (std::size_t i = 0; i < 3; ++i)
          put_raw (pack_scaled<std::int16_t> (
            (static_cast<float> (direction_value (dir)[i]) * 32767.0f) *
            scale_factor[one]));
      } else {
        const auto axis = [this] () {
          return (static_cast<float> (get_raw<std::int16_t> ()) / 32767.0f) *
                 scale_factor[one];
        };
        const scale_factor_t x = axis (), y = axis (), z = axis ();
        dir = normalize_dir (unit_direction (Vec3 (x.numerical_value_in (one),
                                                   y.numerical_value_in (one),
                                                   z.numerical_value_in (one))),
                             1e9f * scale_factor[one],
                             fallback);
      }
    }

    void vel_i16 (ref_t<velocity_t> vel, FixedScale s) {
      if constexpr (Writing) {
        for (std::size_t i = 0; i < 3; ++i)
          put_raw (pack_scaled<std::int16_t> (
            (velocity_value (vel)[i] * s.encode.numerical_value_in (one)) *
            scale_factor[one]));
      } else {
        const auto axis = [this, s] () {
          return (static_cast<float> (get_raw<std::int16_t> ()) *
                  s.decode.numerical_value_in (one)) *
                 (u::m / u::s);
        };
        const speed_t vx = axis (), vy = axis (), vz = axis ();
        vel = velocity (
          Vec3 (speed_value (vx), speed_value (vy), speed_value (vz)));
      }
    }

    // Fixed-point quantization into `Int` (`uint8_t`, `uint16_t`, `int16_t`).
    template <class Int, class T, class Q = std::remove_cvref_t<T>>
      requires (Quantity<Q> && std::same_as<typename Q::rep, float> &&
                access_ok<T>)
    void fixed (T&& value, FixedScale s) {
      if constexpr (Writing)
        put_raw (pack_scaled<Int> ((value.numerical_value_in (Q::unit) *
                                    s.encode.numerical_value_in (one)) *
                                   scale_factor[one]));
      else
        value = (static_cast<float> (get_raw<Int> ()) *
                 s.decode.numerical_value_in (one)) *
                Q::reference;
    }

    template <class Int, class T, class Q = std::remove_cvref_t<T>>
      requires (Quantity<Q> && std::same_as<typename Q::rep, float> &&
                access_ok<T>)
    void fixed (T&& value, FixedScale s, Q lo, Q hi) {
      fixed<Int> (value, s);
      if constexpr (!Writing)
        value = std::clamp (value, lo, hi);
    }

    template <class T, class Q = std::remove_cvref_t<T>>
      requires (Quantity<Q> && std::same_as<typename Q::rep, float> &&
                access_ok<T>)
    void fixed_i16_div (T&& value, scale_factor_t scale) {
      if constexpr (Writing)
        put_raw (
          pack_scaled<std::int16_t> ((value.numerical_value_in (Q::unit) *
                                      scale.numerical_value_in (one)) *
                                     scale_factor[one]));
      else
        value = (static_cast<float> (get_raw<std::int16_t> ()) /
                 scale.numerical_value_in (one)) *
                Q::reference;
    }

    void wrapped_angle_i16 (ref_t<radians_t> angle) {
      if constexpr (Writing) {
        constexpr radians_t full_turn = 6.2831853f * u::rad;
        constexpr scale_factor_t half_scale =
          (32767.0f / 3.14159265f) * scale_factor[one];
        const radians_t wrapped =
          std::remainder (radians_value (angle), radians_value (full_turn)) *
          u::rad;
        put_raw (pack_scaled<std::int16_t> (
          (radians_value (wrapped) * half_scale.numerical_value_in (one)) *
          scale_factor[one]));
      } else {
        constexpr radians_t step = (3.14159265f / 32767.0f) * u::rad;
        angle = static_cast<float> (get_raw<std::int16_t> ()) * step;
      }
    }

    void unit_u8 (ref_t<proportion_t> value) {
      if constexpr (Writing)
        put_raw (pack_scaled<std::uint8_t> (
          (value.numerical_value_in (one) * 255.0f) * scale_factor[one]));
      else
        value = (static_cast<float> (get_raw<std::uint8_t> ()) / 255.0f) *
                proportion[one];
    }

    template <class T, class Enum = std::remove_cvref_t<T>>
      requires (std::is_enum_v<Enum> && access_ok<T>)
    void enum_byte (T&& value, std::size_t limit_exclusive) {
      if constexpr (Writing) {
        put_raw (static_cast<std::uint8_t> (value));
      } else {
        const std::uint8_t raw = get_raw<std::uint8_t> ();
        if (!m_store.good || raw >= limit_exclusive)
          return spoil ();
        value = static_cast<Enum> (raw);
      }
    }

    void clamped_byte (ref_t<std::size_t> value, std::size_t count) {
      if constexpr (Writing)
        put_raw (
          static_cast<std::uint8_t> (std::min<std::size_t> (value, 255)));
      else
        value = count > 0
                  ? std::min<std::size_t> (get_raw<std::uint8_t> (), count - 1)
                  : 0u;
    }

    template <class... Bools>
      requires (sizeof...(Bools) > 0 && sizeof...(Bools) <= 8 &&
                (std::same_as<std::remove_cvref_t<Bools>, bool> && ...) &&
                (access_ok<Bools> && ...))
    void bit_flags (Bools&&... flags) {
      unsigned bit = 1u;
      if constexpr (Writing) {
        unsigned bits = 0;
        ((bits |= flags ? bit : 0u, bit <<= 1), ...);
        put_raw (static_cast<std::uint8_t> (bits));
      } else {
        const unsigned bits = get_raw<std::uint8_t> ();
        ((flags = (bits & bit) != 0u, bit <<= 1), ...);
      }
    }

    template <class T, class Fn>
    void optional_if (bool present, T& value, Fn&& fn) {
      if constexpr (detail::is_optional_v<std::remove_cvref_t<T>>) {
        if constexpr (Writing) {
          if (present && value.has_value ())
            fn (*this, *value);
        } else if (present) {
          fn (*this, value.emplace ());
        } else {
          value.reset ();
        }
      } else if (present) {
        fn (*this, value);
      }
    }

    template <class T>
    void optional_if (bool present, T& value) {
      optional_if (
        present, value, [] (WireCodec& io, auto& v) { io.field (v); });
    }

    template <class Vec, class Fn>
    void bounded_items (Vec& vec,
                        std::size_t count,
                        std::size_t max_count,
                        Fn&& fn) {
      if constexpr (Writing) {
        const std::size_t n = std::min ({ vec.size (), count, max_count });
        for (std::size_t i = 0; i < n; ++i)
          fn (*this, vec[i]);
      } else {
        if (!m_store.good || count > max_count)
          return spoil ();
        vec.clear ();
        vec.reserve (count);
        for (std::size_t i = 0; i < count && m_store.good; ++i)
          fn (*this, vec.emplace_back ());
      }
    }

    template <class Vec, class Fn>
    void bounded_vector (Vec& vec, std::size_t max_count, Fn&& fn) {
      if constexpr (Writing) {
        const std::size_t n = std::min (vec.size (), max_count);
        put_raw (static_cast<std::uint8_t> (n));
        for (std::size_t i = 0; i < n; ++i)
          fn (*this, vec[i]);
      } else {
        bounded_items (
          vec, get_raw<std::uint8_t> (), max_count, std::forward<Fn> (fn));
      }
    }

    template <class Vec>
    void bounded_vector (Vec& vec, std::size_t max_count) {
      bounded_vector (
        vec, max_count, [] (WireCodec& io, auto& elem) { io.field (elem); });
    }

    template <class Arr, class Fn>
    void fixed_array (Arr& arr, Fn&& fn) {
      for (auto& elem : arr)
        fn (*this, elem);
    }

    template <class Arr>
    void fixed_array (Arr& arr) {
      for (auto& elem : arr)
        field (elem);
    }

    void check (bool ok) {
      if constexpr (!Writing)
        if (!ok)
          spoil ();
    }
    void spoil () {
      if constexpr (!Writing)
        m_store.good = false;
    }
    bool good () const {
      if constexpr (Writing)
        return true;
      else
        return m_store.good;
    }
    bool finished () const {
      if constexpr (Writing)
        return true;
      else
        return m_store.good && m_store.at == m_store.bytes.size ();
    }

  private:
    position_t get_position ()
      requires (!Writing)
    {
      const meters_t x = get_finite<float> () * u::m;
      const meters_t y = get_finite<float> () * u::m;
      const meters_t z = get_finite<float> () * u::m;
      return position (
        Vec3 (meters_value (x), meters_value (y), meters_value (z)));
    }

    static direction_t normalize_dir (const direction_t& raw,
                                      scale_factor_t max_len,
                                      const direction_t& fallback) {
      const scale_factor_t size =
        length (direction_value (raw)) * scale_factor[one];
      if (size < 1e-3f * scale_factor[one] || size > max_len)
        return fallback;
      return unit_direction (direction_value (raw) *
                             (1.0f / size.numerical_value_in (one)));
    }

    template <class T>
    void put_raw (T value)
      requires (Writing)
    {
      std::uint8_t raw[sizeof (T)];
      std::memcpy (raw, &value, sizeof (T));
      if constexpr (std::endian::native == std::endian::big)
        std::reverse (raw, raw + sizeof (T));
      m_store.bytes->insert (m_store.bytes->end (), raw, raw + sizeof (T));
    }

    template <class T>
    T get_raw ()
      requires (!Writing)
    {
      T value {};
      if (m_store.bytes.size () - m_store.at < sizeof (T)) {
        m_store.good = false;
        m_store.at = m_store.bytes.size ();
        return value;
      }
      std::uint8_t raw[sizeof (T)];
      std::memcpy (raw, m_store.bytes.data () + m_store.at, sizeof (T));
      m_store.at += sizeof (T);
      if constexpr (std::endian::native == std::endian::big)
        std::reverse (raw, raw + sizeof (T));
      std::memcpy (&value, raw, sizeof (T));
      return value;
    }

    template <std::floating_point F>
    F get_finite ()
      requires (!Writing)
    {
      const F value = get_raw<F> ();
      if (!std::isfinite (value))
        m_store.good = false;
      return m_store.good ? value : F { 0 };
    }

    detail::Storage<Writing> m_store;
  };

  using WireWriter = WireCodec<true>;
  using WireReader = WireCodec<false>;

  template <class T, class Fn>
  std::vector<std::uint8_t>
  encode_with (const T& value, Fn&& visit, std::size_t reserve_bytes = 64) {
    std::vector<std::uint8_t> bytes;
    bytes.reserve (reserve_bytes);
    WireWriter out (bytes);
    visit (out, value);
    return bytes;
  }

  template <class T, class Fn>
  std::optional<T> decode_with (std::span<const std::uint8_t> bytes,
                                Fn&& visit) {
    WireReader in (bytes);
    T value {};
    visit (in, value);
    if (!in.finished ())
      return std::nullopt;
    return value;
  }
}

#endif
