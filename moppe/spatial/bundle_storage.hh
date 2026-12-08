#ifndef MOPPE_SPATIAL_BUNDLE_STORAGE_HH
#define MOPPE_SPATIAL_BUNDLE_STORAGE_HH

#include <moppe/spatial/bundle.hh>

#include <nanoarrow_ipc.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <istream>
#include <iterator>
#include <limits>
#include <optional>
#include <ostream>
#include <ranges>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(MOPPE_SPATIAL_USE_MMAP)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

// A bundle is a finite store of typed columns over one domain. It is written
// as one Arrow IPC stream record batch: scalar representations are Arrow
// numeric arrays, vector representations are fixed-size lists, and unusual
// trivially-copyable representations remain available as fixed-size binary.
//
// Units and quantity semantics live in field metadata. The domain's generic
// binary description lives in schema metadata. Arrow makes the tabular part
// portable and inspectable; a DomainStorage specialization still decides
// what constitutes that domain's identity.

namespace moppe::spatial {
  // Specialize for a domain that can write and recover its own identity.
  // The reader returns nothing when the stored description is not a domain.
  template <typename Domain>
  struct DomainStorage;

  template <typename Domain>
  concept StorableDomain =
    FiniteDomain<Domain> &&
    requires (std::ostream& out, std::istream& in, const Domain& domain) {
      DomainStorage<Domain>::write (out, domain);
      {
        DomainStorage<Domain>::read (in)
      } -> std::same_as<std::optional<Domain>>;
    };

  template <typename Value>
  concept StorableValue =
    BundleValue<Value> && std::is_trivially_copyable_v<Value> &&
    std::default_initializable<Value>;

  // ---- Binary fixed point -------------------------------------------------
  // Asked to (BundleStorage::fixed_point), a column of floats that all lie
  // on one grid of 65,536 steps of a power of two is written as 16-bit
  // codes, the grid in its field's metadata,
  // and read back to the very same floats: the step being a power of two
  // and the grid's origin a whole number of steps, every point on it is a
  // float, exactly. A column that is not on such a grid is written as it
  // is, so writing never loses anything; quantize_fixed16 puts a column on
  // its grid first, for quantities that never needed a float's precision.
  struct Fixed16 {
    // The step is 2^exponent; the grid starts origin steps from zero.
    int exponent = 0;
    std::int64_t origin = 0;

    double step () const {
      return std::ldexp (1.0, exponent);
    }

    float decode (std::uint16_t code) const {
      return static_cast<float> (
        std::ldexp (static_cast<double> (origin + code), exponent));
    }

    // The code nearest `value`, clamped onto the grid.
    std::uint16_t nearest (float value) const {
      if (!std::isfinite (value))
        return 0;
      const double steps = std::ldexp (static_cast<double> (value), -exponent) -
                           static_cast<double> (origin);
      return static_cast<std::uint16_t> (
        std::clamp (std::round (steps), 0.0, 65535.0));
    }

    // The code of a value on the grid, or nothing.
    std::optional<std::uint16_t> encode (float value) const {
      const std::uint16_t code = nearest (value);
      if (std::bit_cast<std::uint32_t> (decode (code)) !=
          std::bit_cast<std::uint32_t> (value))
        return std::nullopt;
      return code;
    }

    friend bool operator== (const Fixed16&, const Fixed16&) = default;
  };

  // How write_bundle stores float columns: as floats, or in fixed point
  // wherever a column lies on a grid (Fixed16), which reads back the same.
  enum class FloatStorage { plain, fixed_point };

  // The finest grid that holds MIN to MAX in 65,536 steps, each point of
  // which is a float; nothing for values beyond any such grid.
  inline std::optional<Fixed16> fixed16_grid (float min, float max) {
    if (!std::isfinite (min) || !std::isfinite (max) || max < min)
      return std::nullopt;
    for (int exponent = -40; exponent <= 40; ++exponent) {
      const double low = std::floor (std::ldexp (double (min), -exponent));
      const double high = std::ldexp (double (max), -exponent);
      if (high - low <= 65535.0 && std::abs (low) + 65535.0 < 16777216.0)
        return Fixed16 { exponent, static_cast<std::int64_t> (low) };
    }
    return std::nullopt;
  }

  // The grid a run of floats would be written on, if they all lie on one.
  template <std::ranges::input_range Floats>
  std::optional<Fixed16> fixed16_of (const Floats& values) {
    float min = std::numeric_limits<float>::infinity ();
    float max = -min;
    for (const float value : values) {
      if (!std::isfinite (value))
        return std::nullopt;
      min = std::min (min, value);
      max = std::max (max, value);
    }
    if (min > max)
      return std::nullopt;
    const std::optional<Fixed16> grid = fixed16_grid (min, max);
    if (!grid)
      return std::nullopt;
    for (const float value : values)
      if (!grid->encode (value))
        return std::nullopt;
    return grid;
  }

  namespace detail {
    inline constexpr std::string_view bundle_version = "1";
    inline constexpr std::string_view version_key = "moppe.bundle.version";
    inline constexpr std::string_view domain_key = "moppe.domain";
    inline constexpr std::string_view domain_type_key = "moppe.domain.type";
    inline constexpr std::string_view kind_key = "moppe.quantity.kind";
    inline constexpr std::string_view unit_key = "moppe.quantity.unit";
    inline constexpr std::string_view dimension_key =
      "moppe.quantity.dimension";
    inline constexpr std::string_view spec_key = "moppe.quantity.spec";
    inline constexpr std::string_view storage_key = "moppe.quantity.storage";

    using Metadata = std::vector<std::pair<std::string, std::string>>;

    // ---- Raw bytes, for domains describing their own identity -------------
    // A DomainStorage specialization writes whatever fields make up that
    // domain; these are the primitives it does it with.

    template <typename Scalar>
    void write_scalar (std::ostream& out, Scalar value) {
      out.write (reinterpret_cast<const char*> (&value), sizeof (value));
    }

    template <typename Scalar>
    bool read_scalar (std::istream& in, Scalar& value) {
      in.read (reinterpret_cast<char*> (&value), sizeof (value));
      return static_cast<bool> (in);
    }

    // ---- Speaking nanoarrow -----------------------------------------------

    using nanoarrow::UniqueArray;
    using nanoarrow::UniqueArrayStream;
    using nanoarrow::UniqueArrayView;
    using nanoarrow::UniqueBuffer;
    using nanoarrow::UniqueSchema;
    using nanoarrow::ipc::UniqueEncoder;
    using nanoarrow::ipc::UniqueInputStream;
    using nanoarrow::ipc::UniqueOutputStream;
    using nanoarrow::ipc::UniqueWriter;

    inline bool ok (ArrowErrorCode status) {
      return status == NANOARROW_OK;
    }

    inline ArrowStringView arrow_string_view (std::string_view value) {
      return { value.data (), static_cast<std::int64_t> (value.size ()) };
    }

    inline ArrowBufferView arrow_buffer_view (const void* data,
                                              std::size_t size) {
      ArrowBufferView result {};
      result.data.data = data;
      result.size_bytes = static_cast<std::int64_t> (size);
      return result;
    }

    inline bool set_metadata (ArrowSchema& schema, const Metadata& entries) {
      UniqueBuffer metadata;
      if (!ok (ArrowMetadataBuilderInit (metadata.get (), nullptr)))
        return false;
      for (const auto& [key, value] : entries)
        if (!ok (ArrowMetadataBuilderAppend (metadata.get (),
                                             arrow_string_view (key),
                                             arrow_string_view (value))))
          return false;
      return ok (ArrowSchemaSetMetadata (
        &schema, reinterpret_cast<const char*> (metadata->data)));
    }

    inline std::optional<std::string_view>
    metadata_value (const ArrowSchema& schema, std::string_view key) {
      if (!schema.metadata ||
          !ArrowMetadataHasKey (schema.metadata, arrow_string_view (key)))
        return std::nullopt;
      ArrowStringView value {};
      if (!ok (ArrowMetadataGetValue (
            schema.metadata, arrow_string_view (key), &value)))
        return std::nullopt;
      return std::string_view (value.data,
                               static_cast<std::size_t> (value.size_bytes));
    }

    inline bool metadata_matches (const ArrowSchema& schema,
                                  const Metadata& expected) {
      for (const auto& [key, value] : expected)
        if (metadata_value (schema, key) != value)
          return false;
      return true;
    }

    // ---- Quantities and their representations -----------------------------

    template <typename Value>
    using value_rep = typename Value::rep;

    template <typename Value>
    constexpr const value_rep<Value>& representation (const Value& value) {
      if constexpr (mp_units::QuantityPoint<Value>)
        return value.quantity_ref_from (Value::point_origin)
          .numerical_value_ref_in (Value::unit);
      else
        return value.numerical_value_ref_in (Value::unit);
    }

    template <typename Value>
    Value value_from_representation (value_rep<Value> representation) {
      if constexpr (mp_units::QuantityPoint<Value>) {
        typename Value::quantity_type quantity (std::move (representation),
                                                Value::reference);
        return Value (std::move (quantity), Value::point_origin);
      } else {
        return Value (std::move (representation), Value::reference);
      }
    }

    template <typename Value>
    std::string quantity_spec_name () {
      using quantity_spec =
        std::remove_cvref_t<decltype (Value::quantity_spec)>;
      return std::string (mp_units::detail::type_name<quantity_spec> ());
    }

    template <typename Value>
    std::string quantity_kind () {
      return mp_units::QuantityPoint<Value> ? "point" : "quantity";
    }

    // ---- Arrow's numeric leaves -------------------------------------------

    template <typename Rep>
    concept ArrowScalar =
      std::same_as<Rep, float> || std::same_as<Rep, double> ||
      (std::integral<Rep> && sizeof (Rep) <= sizeof (std::uint64_t));

    template <typename Rep>
    concept ArrowVector = requires (Rep value, std::size_t index) {
      typename Rep::value_type;
      Rep::extent;
      value[index];
    } && ArrowScalar<typename Rep::value_type>;

    template <ArrowScalar Scalar>
    consteval ArrowType arrow_scalar_type () {
      if constexpr (std::same_as<Scalar, bool>)
        return NANOARROW_TYPE_BOOL;
      else if constexpr (std::same_as<Scalar, float>)
        return NANOARROW_TYPE_FLOAT;
      else if constexpr (std::same_as<Scalar, double>)
        return NANOARROW_TYPE_DOUBLE;
      else if constexpr (std::is_signed_v<Scalar> && sizeof (Scalar) == 1)
        return NANOARROW_TYPE_INT8;
      else if constexpr (std::is_unsigned_v<Scalar> && sizeof (Scalar) == 1)
        return NANOARROW_TYPE_UINT8;
      else if constexpr (std::is_signed_v<Scalar> && sizeof (Scalar) == 2)
        return NANOARROW_TYPE_INT16;
      else if constexpr (std::is_unsigned_v<Scalar> && sizeof (Scalar) == 2)
        return NANOARROW_TYPE_UINT16;
      else if constexpr (std::is_signed_v<Scalar> && sizeof (Scalar) == 4)
        return NANOARROW_TYPE_INT32;
      else if constexpr (std::is_unsigned_v<Scalar> && sizeof (Scalar) == 4)
        return NANOARROW_TYPE_UINT32;
      else if constexpr (std::is_signed_v<Scalar> && sizeof (Scalar) == 8)
        return NANOARROW_TYPE_INT64;
      else
        return NANOARROW_TYPE_UINT64;
    }

    template <ArrowScalar Scalar>
    bool append_scalar (ArrowArray& array, Scalar value) {
      if constexpr (std::same_as<Scalar, float> || std::same_as<Scalar, double>)
        return ok (ArrowArrayAppendDouble (&array, value));
      else if constexpr (std::is_signed_v<Scalar>)
        return ok (ArrowArrayAppendInt (&array, value));
      else
        return ok (ArrowArrayAppendUInt (&array, value));
    }

    template <ArrowScalar Scalar>
    Scalar scalar_at (const ArrowArrayView& view, std::int64_t index) {
      if constexpr (std::same_as<Scalar, float> || std::same_as<Scalar, double>)
        return static_cast<Scalar> (
          ArrowArrayViewGetDoubleUnsafe (&view, index));
      else if constexpr (std::is_signed_v<Scalar>)
        return static_cast<Scalar> (ArrowArrayViewGetIntUnsafe (&view, index));
      else
        return static_cast<Scalar> (ArrowArrayViewGetUIntUnsafe (&view, index));
    }

    // ---- Fixed-point columns -----------------------------------------------

    inline constexpr std::string_view fixed16_storage = "fixed16";
    inline constexpr std::string_view fixed_exponent_key =
      "moppe.fixed.exponent";
    inline constexpr std::string_view fixed_origin_key = "moppe.fixed.origin";

    // A column that may travel as fixed point: one float per value, or a
    // fixed-size vector of floats whose components each take their own grid.
    template <typename Value>
    concept FixedScalarColumn = std::same_as<value_rep<Value>, float>;

    template <typename Value>
    concept FixedVectorColumn =
      ArrowVector<value_rep<Value>> &&
      std::same_as<typename value_rep<Value>::value_type, float>;

    using ColumnGrid = std::vector<Fixed16>;

    inline std::string fixed_axis_name (std::size_t axis, std::size_t extent) {
      constexpr std::array<const char*, 4> names { "x", "y", "z", "w" };
      if (extent <= names.size ())
        return names[axis];
      return std::to_string (axis);
    }

    inline std::string fixed_vector_storage_name (std::size_t extent) {
      return std::format ("{}[{}]", fixed16_storage, extent);
    }

    template <typename Value>
    ColumnGrid column_fixed16 (const auto& column) {
      if constexpr (FixedScalarColumn<Value>) {
        const std::optional<Fixed16> grid =
          fixed16_of (column | std::views::transform ([] (const Value& v) {
                        return representation (v);
                      }));
        if (grid)
          return { *grid };
      } else if constexpr (FixedVectorColumn<Value>) {
        constexpr std::size_t extent = value_rep<Value>::extent;
        ColumnGrid grids;
        grids.reserve (extent);
        for (std::size_t c = 0; c < extent; ++c) {
          const std::optional<Fixed16> grid =
            fixed16_of (column | std::views::transform ([c] (const Value& v) {
                          return representation (v)[c];
                        }));
          if (!grid)
            return {};
          grids.push_back (*grid);
        }
        return grids;
      }
      return {};
    }

    template <typename Integer>
    std::optional<Integer> parse_integer (std::string_view text) {
      Integer value {};
      const auto [end, error] =
        std::from_chars (text.data (), text.data () + text.size (), value);
      if (error != std::errc () || end != text.data () + text.size ())
        return std::nullopt;
      return value;
    }

    inline std::optional<Fixed16>
    parse_fixed16_grid (const ArrowSchema& field) {
      const std::optional exponent = metadata_value (field, fixed_exponent_key);
      const std::optional origin = metadata_value (field, fixed_origin_key);
      if (!exponent || !origin)
        return std::nullopt;
      const std::optional e = parse_integer<int> (*exponent);
      const std::optional o = parse_integer<std::int64_t> (*origin);
      if (!e || !o)
        return std::nullopt;
      return Fixed16 { *e, *o };
    }

    inline Metadata fixed16_grid_metadata (const Fixed16& grid) {
      return {
        { std::string (fixed_exponent_key), std::to_string (grid.exponent) },
        { std::string (fixed_origin_key), std::to_string (grid.origin) },
      };
    }

    // ---- One column, one encoding -----------------------------------------
    // How a quantity's representation becomes an Arrow column: each encoding
    // names itself, describes its own field, and carries values in both
    // directions. A representation Arrow has no better shape for travels as
    // its own bytes, which is what the primary template does.

    template <typename Value, typename Rep = value_rep<Value>>
    struct ColumnEncoding {
      static std::string name () {
        return std::format ("opaque[{}]", sizeof (Value));
      }

      static bool configure (ArrowSchema& schema) {
        return ok (ArrowSchemaSetTypeFixedSize (
          &schema,
          NANOARROW_TYPE_FIXED_SIZE_BINARY,
          static_cast<std::int32_t> (sizeof (Value))));
      }

      static bool append (ArrowArray& array, const Value& value) {
        return ok (ArrowArrayAppendBytes (
          &array, arrow_buffer_view (&value, sizeof (Value))));
      }

      static bool
      read (const ArrowArrayView& view, std::int64_t row, Value& value) {
        const ArrowBufferView bytes = ArrowArrayViewGetBytesUnsafe (&view, row);
        if (bytes.size_bytes != sizeof (Value))
          return false;
        std::memcpy (&value, bytes.data.data, sizeof (Value));
        return true;
      }
    };

    template <typename Value, ArrowScalar Rep>
    struct ColumnEncoding<Value, Rep> {
      static std::string name () {
        return "scalar";
      }

      static bool configure (ArrowSchema& schema) {
        return ok (ArrowSchemaSetType (&schema, arrow_scalar_type<Rep> ()));
      }

      static bool append (ArrowArray& array, const Value& value) {
        return append_scalar (array, representation (value));
      }

      static bool
      read (const ArrowArrayView& view, std::int64_t row, Value& value) {
        value = value_from_representation<Value> (scalar_at<Rep> (view, row));
        return true;
      }
    };

    template <typename Value, ArrowVector Rep>
    struct ColumnEncoding<Value, Rep> {
      using Component = typename Rep::value_type;
      static constexpr std::size_t extent = Rep::extent;

      static std::string name () {
        return std::format ("vector[{}]", extent);
      }

      static bool configure (ArrowSchema& schema) {
        return ok (ArrowSchemaSetTypeFixedSize (
                 &schema,
                 NANOARROW_TYPE_FIXED_SIZE_LIST,
                 static_cast<std::int32_t> (extent))) &&
               ok (ArrowSchemaSetType (schema.children[0],
                                       arrow_scalar_type<Component> ()));
      }

      static bool append (ArrowArray& array, const Value& value) {
        const Rep& components = representation (value);
        for (std::size_t component = 0; component < extent; ++component)
          if (!append_scalar (*array.children[0], components[component]))
            return false;
        return ok (ArrowArrayFinishElement (&array));
      }

      static bool
      read (const ArrowArrayView& view, std::int64_t row, Value& value) {
        if (view.n_children < 1 || !view.children || !view.children[0])
          return false;
        Rep components {};
        for (std::size_t component = 0; component < extent; ++component) {
          const std::int64_t index = row * static_cast<std::int64_t> (extent) +
                                     static_cast<std::int64_t> (component);
          if (ArrowArrayViewIsNull (view.children[0], index))
            return false;
          components[component] =
            scalar_at<Component> (*view.children[0], index);
        }
        value = value_from_representation<Value> (std::move (components));
        return true;
      }
    };

    template <typename Value>
    Metadata column_metadata (const ColumnGrid& fixed = {}) {
      std::string storage = ColumnEncoding<Value>::name ();
      if (!fixed.empty ()) {
        if constexpr (FixedScalarColumn<Value>)
          storage = std::string (fixed16_storage);
        else if constexpr (FixedVectorColumn<Value>)
          storage = fixed_vector_storage_name (value_rep<Value>::extent);
      }
      Metadata metadata {
        { std::string (kind_key), quantity_kind<Value> () },
        { std::string (unit_key), std::format ("{:P}", Value::unit) },
        { std::string (dimension_key), std::format ("{:P}", Value::dimension) },
        { std::string (spec_key), quantity_spec_name<Value> () },
        { std::string (storage_key), std::move (storage) }
      };
      if constexpr (FixedScalarColumn<Value>) {
        if (fixed.size () == 1) {
          metadata.emplace_back (std::string (fixed_exponent_key),
                                 std::to_string (fixed[0].exponent));
          metadata.emplace_back (std::string (fixed_origin_key),
                                 std::to_string (fixed[0].origin));
        }
      }
      return metadata;
    }

    template <typename Value>
    bool configure_column_schema (ArrowSchema& schema,
                                  const ColumnGrid& fixed = {}) {
      const std::string spec = quantity_spec_name<Value> ();
      bool typed = false;
      if constexpr (FixedScalarColumn<Value>) {
        if (fixed.size () == 1)
          typed = ok (ArrowSchemaSetType (&schema, NANOARROW_TYPE_UINT16));
      } else if constexpr (FixedVectorColumn<Value>) {
        constexpr std::size_t extent = value_rep<Value>::extent;
        if (fixed.size () == extent) {
          typed = ok (ArrowSchemaSetTypeStruct (
            &schema, static_cast<std::int64_t> (extent)));
          for (std::size_t c = 0; typed && c < extent; ++c) {
            const std::string axis = fixed_axis_name (c, extent);
            typed =
              ok (ArrowSchemaSetType (schema.children[c],
                                      NANOARROW_TYPE_UINT16)) &&
              ok (ArrowSchemaSetName (schema.children[c], axis.c_str ())) &&
              set_metadata (*schema.children[c],
                            fixed16_grid_metadata (fixed[c]));
          }
        }
      }
      if (fixed.empty ())
        typed = ColumnEncoding<Value>::configure (schema);
      return typed && ok (ArrowSchemaSetName (&schema, spec.c_str ())) &&
             set_metadata (schema, column_metadata<Value> (fixed));
    }

    // The grid(s) a stored fixed-point column of this quantity was written on;
    // empty when the column is not one.
    template <typename Value>
    ColumnGrid stored_fixed16 (const ArrowSchema& actual) {
      if constexpr (FixedScalarColumn<Value>) {
        if (metadata_value (actual, storage_key) != fixed16_storage ||
            !actual.format || std::string_view (actual.format) != "S" ||
            !actual.name || actual.name != quantity_spec_name<Value> ())
          return {};
        for (const auto& [key, value] : column_metadata<Value> ())
          if (key != storage_key && metadata_value (actual, key) != value)
            return {};
        const std::optional<Fixed16> grid = parse_fixed16_grid (actual);
        if (!grid)
          return {};
        return { *grid };
      } else if constexpr (FixedVectorColumn<Value>) {
        constexpr std::size_t extent = value_rep<Value>::extent;
        if (metadata_value (actual, storage_key) !=
              fixed_vector_storage_name (extent) ||
            !actual.format || std::string_view (actual.format) != "+s" ||
            actual.n_children != static_cast<std::int64_t> (extent) ||
            !actual.name || actual.name != quantity_spec_name<Value> ())
          return {};
        for (const auto& [key, value] : column_metadata<Value> ())
          if (key != storage_key && metadata_value (actual, key) != value)
            return {};
        ColumnGrid grids;
        grids.reserve (extent);
        for (std::size_t c = 0; c < extent; ++c) {
          if (!actual.children || !actual.children[c])
            return {};
          const ArrowSchema& child = *actual.children[c];
          if (!child.format || std::string_view (child.format) != "S")
            return {};
          const std::optional<Fixed16> grid = parse_fixed16_grid (child);
          if (!grid)
            return {};
          grids.push_back (*grid);
        }
        return grids;
      } else {
        return {};
      }
    }

    inline bool schema_shape_matches (const ArrowSchema& actual,
                                      const ArrowSchema& expected) {
      if (!actual.format || !expected.format ||
          std::string_view (actual.format) != expected.format ||
          actual.flags != expected.flags ||
          actual.n_children != expected.n_children)
        return false;
      if ((actual.name || expected.name) &&
          (!actual.name || !expected.name ||
           std::string_view (actual.name) != expected.name))
        return false;
      for (std::int64_t child = 0; child < actual.n_children; ++child)
        if (!actual.children || !expected.children || !actual.children[child] ||
            !expected.children[child] ||
            !schema_shape_matches (*actual.children[child],
                                   *expected.children[child]))
          return false;
      return true;
    }

    // A stored column belongs to this quantity when it has the field this
    // quantity would write, down to its units.
    template <typename Value>
    bool column_schema_matches (const ArrowSchema& actual) {
      UniqueSchema expected;
      ArrowSchemaInit (expected.get ());
      return configure_column_schema<Value> (*expected.get ()) &&
             schema_shape_matches (actual, *expected.get ()) &&
             metadata_matches (actual, column_metadata<Value> ());
    }

    template <typename Value>
    bool read_value (const ArrowArrayView& view,
                     std::int64_t row,
                     Value& value,
                     const ColumnGrid& fixed = {}) {
      if (ArrowArrayViewIsNull (&view, row))
        return false;
      if constexpr (FixedScalarColumn<Value>) {
        if (fixed.size () == 1) {
          value = value_from_representation<Value> (
            fixed[0].decode (static_cast<std::uint16_t> (
              ArrowArrayViewGetUIntUnsafe (&view, row))));
          return true;
        }
      } else if constexpr (FixedVectorColumn<Value>) {
        using Rep = value_rep<Value>;
        constexpr std::size_t extent = Rep::extent;
        if (fixed.size () == extent) {
          if (view.n_children != static_cast<std::int64_t> (extent) ||
              !view.children)
            return false;
          Rep components {};
          for (std::size_t c = 0; c < extent; ++c) {
            if (!view.children[c] ||
                ArrowArrayViewIsNull (view.children[c], row))
              return false;
            components[c] = fixed[c].decode (static_cast<std::uint16_t> (
              ArrowArrayViewGetUIntUnsafe (view.children[c], row)));
          }
          value = value_from_representation<Value> (std::move (components));
          return true;
        }
      }
      return ColumnEncoding<Value>::read (view, row, value);
    }

    // Fold a check over the columns of a bundle, handing each one its value
    // type and position. Stops at the first column that says no.
    template <typename... Values, typename Check>
    bool every_column (Check&& check) {
      return [&]<std::size_t... Column> (std::index_sequence<Column...>) {
        return (check.template operator()<Values, Column> () && ...);
      }(std::index_sequence_for<Values...> {});
    }

    // ---- Domain identity ---------------------------------------------------
    // The domain writes opaque bytes only it can interpret; hex keeps schema
    // metadata printable for generic Arrow tooling.

    inline std::string hex_encode (std::string_view bytes) {
      constexpr std::string_view digits = "0123456789abcdef";
      std::string encoded;
      encoded.reserve (bytes.size () * 2);
      for (const unsigned char byte : bytes) {
        encoded.push_back (digits[byte >> 4]);
        encoded.push_back (digits[byte & 0x0f]);
      }
      return encoded;
    }

    inline std::optional<std::string> hex_decode (std::string_view encoded) {
      const auto nibble = [] (char digit) -> std::optional<unsigned char> {
        if (digit >= '0' && digit <= '9')
          return static_cast<unsigned char> (digit - '0');
        if (digit >= 'a' && digit <= 'f')
          return static_cast<unsigned char> (digit - 'a' + 10);
        return std::nullopt;
      };
      if (encoded.size () % 2 != 0)
        return std::nullopt;

      std::string bytes;
      bytes.reserve (encoded.size () / 2);
      for (std::size_t index = 0; index < encoded.size (); index += 2) {
        const std::optional high = nibble (encoded[index]);
        const std::optional low = nibble (encoded[index + 1]);
        if (!high || !low)
          return std::nullopt;
        bytes.push_back (
          static_cast<char> (static_cast<unsigned char> (*high << 4) | *low));
      }
      return bytes;
    }

    template <typename Domain>
    std::string domain_type_name () {
      return std::string (mp_units::detail::type_name<Domain> ());
    }

    template <typename Domain>
    std::string domain_description (const Domain& domain) {
      std::ostringstream out (std::ios::binary);
      DomainStorage<Domain>::write (out, domain);
      return std::move (out).str ();
    }

    template <typename Domain>
    Metadata bundle_metadata (const Domain& domain) {
      return { { std::string (version_key), std::string (bundle_version) },
               { std::string (domain_type_key), domain_type_name<Domain> () },
               { std::string (domain_key),
                 hex_encode (domain_description (domain)) } };
    }

    template <typename Domain>
    std::optional<Domain> read_domain (const ArrowSchema& schema) {
      if (metadata_value (schema, version_key) != bundle_version ||
          metadata_value (schema, domain_type_key) !=
            domain_type_name<Domain> ())
        return std::nullopt;

      const std::optional description = metadata_value (schema, domain_key);
      if (!description)
        return std::nullopt;
      const std::optional decoded = hex_decode (*description);
      if (!decoded)
        return std::nullopt;

      std::istringstream in (*decoded, std::ios::in | std::ios::binary);
      std::optional<Domain> domain = DomainStorage<Domain>::read (in);
      if (!domain || in.peek () != std::char_traits<char>::eof ())
        return std::nullopt;
      return domain;
    }

    // ---- One bundle, one record batch --------------------------------------

    template <std::size_t Count>
    using ColumnGrids = std::array<ColumnGrid, Count>;

    template <typename Domain, typename... Quantities>
    bool
    configure_bundle_schema (ArrowSchema& schema,
                             const Bundle<Domain, Quantities...>& bundle,
                             const ColumnGrids<sizeof...(Quantities)>& grids) {
      ArrowSchemaInit (&schema);
      return ok (ArrowSchemaSetTypeStruct (
               &schema, static_cast<std::int64_t> (sizeof...(Quantities)))) &&
             every_column<Quantities...> (
               [&]<typename Value, std::size_t Column> () {
                 return configure_column_schema<Value> (
                   *schema.children[Column], grids[Column]);
               }) &&
             set_metadata (schema, bundle_metadata (bundle.domain ()));
    }

    template <typename Domain, typename... Quantities>
    bool build_bundle_array (ArrowArray& array,
                             const Bundle<Domain, Quantities...>& bundle,
                             const ColumnGrids<sizeof...(Quantities)>& grids,
                             ArrowError& error) {
      for (std::size_t row = 0; row < bundle.size (); ++row) {
        const bool appended = every_column<Quantities...> (
          [&]<typename Value, std::size_t Column> () {
            const Value& value = get<Column> (bundle)[row];
            if constexpr (FixedScalarColumn<Value>) {
              if (grids[Column].size () == 1)
                return ok (ArrowArrayAppendUInt (
                  array.children[Column],
                  *grids[Column][0].encode (representation (value))));
            } else if constexpr (FixedVectorColumn<Value>) {
              constexpr std::size_t extent = value_rep<Value>::extent;
              if (grids[Column].size () == extent) {
                const auto& components = representation (value);
                for (std::size_t c = 0; c < extent; ++c)
                  if (!ok (ArrowArrayAppendUInt (
                        array.children[Column]->children[c],
                        *grids[Column][c].encode (components[c]))))
                    return false;
                return ok (ArrowArrayFinishElement (array.children[Column]));
              }
            }
            return ColumnEncoding<Value>::append (*array.children[Column],
                                                  value);
          });
        if (!appended || !ok (ArrowArrayFinishElement (&array)))
          return false;
      }
      return ok (ArrowArrayFinishBuilding (
        &array, NANOARROW_VALIDATION_LEVEL_FULL, &error));
    }

    template <typename Domain, typename... Quantities>
    bool build_bundle_c_data (UniqueSchema& schema,
                              UniqueArray& array,
                              const Bundle<Domain, Quantities...>& bundle,
                              FloatStorage floats) {
      ArrowError error;
      ArrowErrorInit (&error);

      // Every float or float-vector column that lies on a fixed-point grid
      // travels on it.
      ColumnGrids<sizeof...(Quantities)> grids;
      if (floats == FloatStorage::fixed_point)
        every_column<Quantities...> (
          [&]<typename Value, std::size_t Column> () {
            grids[Column] = column_fixed16<Value> (get<Column> (bundle));
            return true;
          });

      return configure_bundle_schema (*schema.get (), bundle, grids) &&
             ok (ArrowArrayInitFromSchema (
               array.get (), schema.get (), &error)) &&
             build_bundle_array (*array.get (), bundle, grids, error);
    }

    template <typename Value>
    consteval bool contiguous_plain_column () {
      using Rep = value_rep<Value>;
      if constexpr (ArrowScalar<Rep>)
        return !std::same_as<Rep, bool> && sizeof (Value) == sizeof (Rep) &&
               std::is_trivially_copyable_v<Value>;
      else if constexpr (ArrowVector<Rep>)
        return !std::same_as<typename Rep::value_type, bool> &&
               sizeof (Value) ==
                 sizeof (typename Rep::value_type) * Rep::extent &&
               std::is_trivially_copyable_v<Value>;
      else
        return std::is_trivially_copyable_v<Value>;
    }

    struct BorrowedPlainColumn {
      ArrowArray node {};
      ArrowArray leaf {};
      const void* node_buffers[2] { nullptr, nullptr };
      const void* leaf_buffers[2] { nullptr, nullptr };
      ArrowArray* child_ptr = nullptr;
    };

    template <typename Value>
    void bind_plain_column_array (BorrowedPlainColumn& slot,
                                  const LargeVector<Value>& column) {
      using Rep = value_rep<Value>;
      const auto count = static_cast<std::int64_t> (column.size ());
      slot.node.length = count;
      slot.node.null_count = 0;
      slot.node.offset = 0;
      if constexpr (ArrowVector<Rep>) {
        constexpr std::size_t extent = Rep::extent;
        slot.node.n_buffers = 1;
        slot.node.buffers = slot.node_buffers;
        slot.node.n_children = 1;
        slot.child_ptr = &slot.leaf;
        slot.node.children = &slot.child_ptr;

        slot.leaf.length = count * static_cast<std::int64_t> (extent);
        slot.leaf.null_count = 0;
        slot.leaf.offset = 0;
        slot.leaf.n_buffers = 2;
        slot.leaf_buffers[1] = column.data ();
        slot.leaf.buffers = slot.leaf_buffers;
      } else {
        slot.node.n_buffers = 2;
        slot.node_buffers[1] = column.data ();
        slot.node.buffers = slot.node_buffers;
      }
    }

    inline constexpr std::int64_t round_up_8 (std::int64_t size) noexcept {
      return (size + 7) & ~std::int64_t { 7 };
    }

    inline bool write_all (std::ostream& out, const void* data, std::size_t n) {
      if (n == 0)
        return true;
      out.write (static_cast<const char*> (data),
                 static_cast<std::streamsize> (n));
      return static_cast<bool> (out);
    }

    struct IpcBufferSpan {
      std::int64_t offset = 0;
      std::int64_t length = 0;
    };

    inline void collect_view_buffers (ArrowArrayView& view,
                                      std::vector<ArrowBufferView>& real,
                                      std::vector<IpcBufferSpan>& real_spans,
                                      std::vector<IpcBufferSpan>& dummy_spans,
                                      std::int64_t& real_body_length,
                                      std::int64_t& dummy_body_length) {
      static constexpr std::uint8_t dummy_data[8] {};
      for (std::int64_t c = 0; c < view.n_children; ++c) {
        ArrowArrayView* child = view.children[c];
        for (std::int64_t b = 0; b < child->array->n_buffers; ++b) {
          const ArrowBufferView orig = child->buffer_views[b];
          real.push_back (orig);
          const std::int64_t real_begin = round_up_8 (real_body_length);
          real_spans.push_back ({ real_begin, orig.size_bytes });
          real_body_length = round_up_8 (real_begin + orig.size_bytes);

          const std::int64_t dummy_begin = round_up_8 (dummy_body_length);
          const std::int64_t dummy_len = orig.size_bytes > 0 ? 8 : 0;
          dummy_spans.push_back ({ dummy_begin, dummy_len });
          dummy_body_length = round_up_8 (dummy_begin + dummy_len);
          if (orig.size_bytes > 0) {
            child->buffer_views[b].data.data = dummy_data;
            child->buffer_views[b].size_bytes = dummy_len;
          }
        }
        collect_view_buffers (*child,
                              real,
                              real_spans,
                              dummy_spans,
                              real_body_length,
                              dummy_body_length);
      }
    }

    inline void restore_view_buffers (ArrowArrayView& view,
                                      const std::vector<ArrowBufferView>& real,
                                      std::size_t& cursor) {
      for (std::int64_t c = 0; c < view.n_children; ++c) {
        ArrowArrayView* child = view.children[c];
        for (std::int64_t b = 0; b < child->array->n_buffers; ++b)
          child->buffer_views[b] = real[cursor++];
        restore_view_buffers (*child, real, cursor);
      }
    }

    inline bool
    patch_record_batch_header (std::uint8_t* msg,
                               std::size_t msg_size,
                               const std::vector<IpcBufferSpan>& dummy_spans,
                               std::int64_t dummy_body_length,
                               const std::vector<IpcBufferSpan>& real_spans,
                               std::int64_t real_body_length) {
      // Encapsulated IPC message: 4-byte continuation (-1), 4-byte metadata
      // length, followed by the little-endian Message FlatBuffer.
      if (msg_size < 16)
        return false;
      std::uint8_t* const fb = msg + 8;
      const std::size_t fb_size = msg_size - 8;

      const auto read_u16 = [&] (std::size_t off, std::uint16_t& value) {
        if (off > fb_size || fb_size - off < 2)
          return false;
        std::memcpy (&value, fb + off, 2);
        return true;
      };
      const auto read_u32 = [&] (std::size_t off, std::uint32_t& value) {
        if (off > fb_size || fb_size - off < 4)
          return false;
        std::memcpy (&value, fb + off, 4);
        return true;
      };
      const auto read_i32 = [&] (std::size_t off, std::int32_t& value) {
        if (off > fb_size || fb_size - off < 4)
          return false;
        std::memcpy (&value, fb + off, 4);
        return true;
      };
      const auto read_i64 = [&] (std::size_t off, std::int64_t& value) {
        if (off > fb_size || fb_size - off < 8)
          return false;
        std::memcpy (&value, fb + off, 8);
        return true;
      };
      const auto table_field = [&] (std::size_t table,
                                    std::size_t field_index,
                                    std::size_t& field_pos) {
        std::int32_t vtable_rel = 0;
        if (!read_i32 (table, vtable_rel))
          return false;
        const std::int64_t vtable_signed =
          static_cast<std::int64_t> (table) - vtable_rel;
        if (vtable_signed < 0)
          return false;
        const auto vtable = static_cast<std::size_t> (vtable_signed);
        std::uint16_t vtable_size = 0;
        if (!read_u16 (vtable, vtable_size))
          return false;
        const std::size_t slot = 4 + 2 * field_index;
        if (slot + 2 > vtable_size)
          return false;
        std::uint16_t field_off = 0;
        if (!read_u16 (vtable + slot, field_off) || field_off == 0)
          return false;
        field_pos = table + field_off;
        return field_pos < fb_size;
      };

      std::uint32_t root_rel = 0;
      if (!read_u32 (0, root_rel))
        return false;
      const std::size_t message = root_rel;

      // Message.header (field 2) -> RecordBatch table.
      std::size_t header_pos = 0;
      std::uint32_t header_rel = 0;
      if (!table_field (message, 2, header_pos) ||
          !read_u32 (header_pos, header_rel))
        return false;
      const std::size_t batch = header_pos + header_rel;

      // Message.bodyLength (field 3) -> int64_t.
      std::size_t body_len_pos = 0;
      std::int64_t encoded_body_len = 0;
      if (!table_field (message, 3, body_len_pos) ||
          !read_i64 (body_len_pos, encoded_body_len) ||
          encoded_body_len != dummy_body_length)
        return false;
      std::memcpy (fb + body_len_pos, &real_body_length, 8);

      // RecordBatch.buffers (field 2) -> vector of {int64 offset, int64 len}.
      std::size_t bufs_pos = 0;
      std::uint32_t bufs_rel = 0;
      if (!table_field (batch, 2, bufs_pos) || !read_u32 (bufs_pos, bufs_rel))
        return false;
      const std::size_t bufs_vec = bufs_pos + bufs_rel;
      std::uint32_t bufs_count = 0;
      if (!read_u32 (bufs_vec, bufs_count) || bufs_count != real_spans.size ())
        return false;
      if (bufs_vec > fb_size - 4)
        return false;
      const std::size_t bufs_data = bufs_vec + 4;
      if (real_spans.size () > (fb_size - bufs_data) / 16)
        return false;
      for (std::size_t i = 0; i < real_spans.size (); ++i) {
        std::int64_t cur_off = 0;
        std::int64_t cur_len = 0;
        if (!read_i64 (bufs_data + i * 16, cur_off) ||
            !read_i64 (bufs_data + i * 16 + 8, cur_len) ||
            cur_off != dummy_spans[i].offset ||
            cur_len != dummy_spans[i].length)
          return false;
        std::memcpy (fb + bufs_data + i * 16, &real_spans[i].offset, 8);
        std::memcpy (fb + bufs_data + i * 16 + 8, &real_spans[i].length, 8);
      }
      return true;
    }

    // Streams the Schema message, one RecordBatch message, and the EOS marker
    // straight from the ArrowArrayView's column buffers into `out`. This
    // avoids ArrowIpcWriterWriteArrayView's contiguous `body_buffer` copy,
    // which otherwise allocates and doubles a multi-gigabyte scratch buffer
    // when writing wide bundles such as SurfaceReadings.
    inline bool write_ipc_stream_streaming (std::ostream& out,
                                            const ArrowSchema& schema,
                                            ArrowArrayView& view,
                                            ArrowError& error) {
      if constexpr (std::endian::native != std::endian::little)
        return false;
      if (view.offset != 0 || view.null_count != 0)
        return false;

      UniqueEncoder encoder;
      if (!ok (ArrowIpcEncoderInit (encoder.get ())))
        return false;

      // 1. Schema message.
      UniqueBuffer header;
      if (!ok (ArrowIpcEncoderEncodeSchema (encoder.get (), &schema, &error)) ||
          !ok (ArrowIpcEncoderFinalizeBuffer (
            encoder.get (), /*encapsulate=*/1, header.get ())) ||
          !write_all (
            out, header->data, static_cast<std::size_t> (header->size_bytes)))
        return false;

      // 2. RecordBatch metadata header, built with 8-byte placeholder buffers
      //    so nanoarrow emits the exact FlatBuffer layout without allocating a
      //    contiguous copy of the body, then patched with the real spans.
      std::vector<ArrowBufferView> real_buffers;
      std::vector<IpcBufferSpan> real_spans;
      std::vector<IpcBufferSpan> dummy_spans;
      std::int64_t real_body_length = 0;
      std::int64_t dummy_body_length = 0;
      collect_view_buffers (view,
                            real_buffers,
                            real_spans,
                            dummy_spans,
                            real_body_length,
                            dummy_body_length);

      UniqueBuffer dummy_body;
      const bool encoded = ok (ArrowIpcEncoderEncodeSimpleRecordBatch (
        encoder.get (), &view, dummy_body.get (), &error));
      std::size_t cursor = 0;
      restore_view_buffers (view, real_buffers, cursor);
      if (!encoded)
        return false;

      if (!ok (ArrowBufferResize (header.get (), 0, 0)) ||
          !ok (ArrowIpcEncoderFinalizeBuffer (
            encoder.get (), /*encapsulate=*/1, header.get ())))
        return false;

      if (real_body_length > 0 &&
          !patch_record_batch_header (
            header->data,
            static_cast<std::size_t> (header->size_bytes),
            dummy_spans,
            dummy_body_length,
            real_spans,
            real_body_length))
        return false;

      if (!write_all (
            out, header->data, static_cast<std::size_t> (header->size_bytes)))
        return false;

      // 3. Stream each real buffer directly with 8-byte zero padding.
      static constexpr std::array<std::uint8_t, 8> zeros {};
      for (const ArrowBufferView& buf : real_buffers) {
        if (buf.size_bytes > 0) {
          if (!write_all (
                out, buf.data.data, static_cast<std::size_t> (buf.size_bytes)))
            return false;
          const std::int64_t pad = round_up_8 (buf.size_bytes) - buf.size_bytes;
          if (pad > 0 &&
              !write_all (out, zeros.data (), static_cast<std::size_t> (pad)))
            return false;
        }
      }

      // 4. End-of-stream marker.
      static constexpr std::array<std::int32_t, 2> eos { -1, 0 };
      return write_all (out, eos.data (), sizeof (eos));
    }

    inline bool write_ipc_stream_buffered (std::ostream& out,
                                           const ArrowSchema& schema,
                                           const ArrowArrayView& view,
                                           ArrowError& error) {
      UniqueOutputStream output;
      output->private_data = &out;
      output->release = [] (ArrowIpcOutputStream* self) {
        self->release = nullptr;
      };
      output->write = [] (ArrowIpcOutputStream* self,
                          const void* data,
                          int64_t size,
                          int64_t* written,
                          ArrowError*) -> ArrowErrorCode {
        auto& dst = *static_cast<std::ostream*> (self->private_data);
        try {
          dst.write (static_cast<const char*> (data),
                     static_cast<std::streamsize> (size));
        } catch (...) {
          *written = 0;
          return EIO;
        }
        if (!dst) {
          *written = 0;
          return EIO;
        }
        *written = size;
        return NANOARROW_OK;
      };

      UniqueWriter writer;
      if (!ok (ArrowIpcWriterInit (writer.get (), output.get ())))
        return false;
      return ok (ArrowIpcWriterWriteSchema (writer.get (), &schema, &error)) &&
             ok (ArrowIpcWriterWriteArrayView (writer.get (), &view, &error)) &&
             ok (ArrowIpcWriterWriteArrayView (writer.get (), nullptr, &error));
    }

    inline bool write_ipc_stream (std::ostream& out,
                                  const ArrowSchema& schema,
                                  ArrowArrayView& view,
                                  ArrowError& error) {
      if constexpr (std::endian::native == std::endian::little) {
        if (view.offset == 0 && view.null_count == 0)
          return write_ipc_stream_streaming (out, schema, view, error);
      }
      return write_ipc_stream_buffered (out, schema, view, error);
    }

    template <typename Domain, typename... Quantities>
    bool write_bundle_stream (std::ostream& out,
                              const Bundle<Domain, Quantities...>& bundle,
                              FloatStorage floats) {
      ArrowError error;
      ArrowErrorInit (&error);

      // Zero-copy fast path for plain contiguous columns: borrow the bundle's
      // existing memory directly into stack ArrowArray/ArrowArrayView wrappers
      // and stream straight to `out`.
      if (floats == FloatStorage::plain &&
          (contiguous_plain_column<Quantities> () && ...)) {
        ColumnGrids<sizeof...(Quantities)> empty_grids;
        UniqueSchema schema;
        UniqueArrayView view;
        if (!configure_bundle_schema (*schema.get (), bundle, empty_grids) ||
            !ok (ArrowArrayViewInitFromSchema (
              view.get (), schema.get (), &error)))
          return false;

        constexpr std::size_t col_count = sizeof...(Quantities);
        std::array<BorrowedPlainColumn, col_count> slots {};
        std::array<ArrowArray*, col_count> child_ptrs {};
        const void* root_buffers[1] { nullptr };
        ArrowArray root {};
        root.length = static_cast<std::int64_t> (bundle.size ());
        root.null_count = 0;
        root.offset = 0;
        root.n_buffers = 1;
        root.buffers = root_buffers;
        root.n_children = static_cast<std::int64_t> (col_count);
        root.children = child_ptrs.data ();

        every_column<Quantities...> (
          [&]<typename Value, std::size_t Column> () {
            bind_plain_column_array (slots[Column], get<Column> (bundle));
            child_ptrs[Column] = &slots[Column].node;
            return true;
          });

        if (!ok (ArrowArrayViewSetArray (view.get (), &root, &error)))
          return false;
        return write_ipc_stream (out, *schema.get (), *view.get (), error);
      }

      UniqueSchema schema;
      UniqueArray array;
      UniqueArrayView view;
      if (!build_bundle_c_data (schema, array, bundle, floats) ||
          !ok (ArrowArrayViewInitFromSchema (
            view.get (), schema.get (), &error)) ||
          !ok (ArrowArrayViewSetArray (view.get (), array.get (), &error)))
        return false;

      return write_ipc_stream (out, *schema.get (), *view.get (), error);
    }

    inline bool read_ipc_stream (std::istream& in, UniqueArrayStream& stream) {
      // Nanoarrow owns its decoded batch. Stream the encoded IPC bytes
      // directly into its buffers, even for a non-seekable input.
      UniqueInputStream input;
      input->private_data = &in;
      input->release = [] (ArrowIpcInputStream* self) {
        self->release = nullptr;
      };
      input->read = [] (ArrowIpcInputStream* self,
                        uint8_t* out,
                        int64_t count,
                        int64_t* received,
                        ArrowError*) -> ArrowErrorCode {
        auto& src = *static_cast<std::istream*> (self->private_data);
        // Never unwind a C callback if the stream enables exceptions.
        try {
          src.read (reinterpret_cast<char*> (out), count);
        } catch (const std::ios_base::failure&) {
          if (!src.eof ())
            return EIO;
        } catch (...) {
          return EIO;
        }
        *received = src.gcount ();
        return src.bad () ? EIO : NANOARROW_OK;
      };
      return ok (
        ArrowIpcArrayStreamReaderInit (stream.get (), input.get (), nullptr));
    }

    // A bundle is exactly one record batch, so a second one means this file
    // is telling some other story.
    inline bool read_only_batch (ArrowArrayStream& stream,
                                 UniqueArray& array,
                                 ArrowError& error) {
      if (!ok (ArrowArrayStreamGetNext (&stream, array.get (), &error)) ||
          !array->release)
        return false;

      UniqueArray end;
      return ok (ArrowArrayStreamGetNext (&stream, end.get (), &error)) &&
             !end->release;
    }

    inline bool view_batch (UniqueArrayView& view,
                            ArrowSchema& schema,
                            ArrowArray& array,
                            ArrowError& error) {
      return ok (ArrowArrayViewInitFromSchema (view.get (), &schema, &error)) &&
             ok (ArrowArrayViewSetArray (view.get (), &array, &error)) &&
             ok (ArrowArrayViewValidate (
               view.get (), NANOARROW_VALIDATION_LEVEL_FULL, &error));
    }

    template <typename Value>
    bool fill_column (LargeVector<Value>& column,
                      std::size_t count,
                      const ArrowArrayView& view,
                      const ColumnGrid& fixed) {
      column.resize (count);
      if (count == 0)
        return true;
      using Rep = value_rep<Value>;
      if (fixed.empty () && view.offset == 0 && view.null_count == 0 &&
          view.buffer_views[0].size_bytes == 0) {
        if constexpr (ArrowScalar<Rep> && !std::same_as<Rep, bool> &&
                      sizeof (Value) == sizeof (Rep) &&
                      std::is_trivially_copyable_v<Value>) {
          const std::size_t bytes = count * sizeof (Value);
          if (view.buffer_views[1].data.data &&
              view.buffer_views[1].size_bytes >= 0 &&
              static_cast<std::size_t> (view.buffer_views[1].size_bytes) >=
                bytes) {
            std::memcpy (column.data (), view.buffer_views[1].data.data, bytes);
            return true;
          }
        } else if constexpr (ArrowVector<Rep> &&
                             !std::same_as<typename Rep::value_type, bool> &&
                             std::is_trivially_copyable_v<Value>) {
          using Component = typename Rep::value_type;
          constexpr std::size_t extent = Rep::extent;
          const ArrowArrayView* leaf =
            view.n_children > 0 && view.children ? view.children[0] : nullptr;
          if (leaf && leaf->offset == 0 && leaf->null_count == 0 &&
              leaf->buffer_views[0].size_bytes == 0) {
            const std::size_t elem_bytes = count * extent * sizeof (Component);
            if (leaf->buffer_views[1].data.data &&
                leaf->buffer_views[1].size_bytes >= 0 &&
                static_cast<std::size_t> (leaf->buffer_views[1].size_bytes) >=
                  elem_bytes) {
              if constexpr (sizeof (Value) == extent * sizeof (Component)) {
                std::memcpy (
                  column.data (), leaf->buffer_views[1].data.data, elem_bytes);
                return true;
              } else {
                const auto* src = static_cast<const Component*> (
                  leaf->buffer_views[1].data.data);
                for (std::size_t row = 0; row < count; ++row) {
                  Rep components {};
                  for (std::size_t c = 0; c < extent; ++c)
                    components[c] = src[row * extent + c];
                  column[row] =
                    value_from_representation<Value> (std::move (components));
                }
                return true;
              }
            }
          }
        } else if constexpr (!ArrowScalar<Rep> && !ArrowVector<Rep> &&
                             std::is_trivially_copyable_v<Value>) {
          const std::size_t bytes = count * sizeof (Value);
          if (view.buffer_views[1].data.data &&
              view.buffer_views[1].size_bytes >= 0 &&
              static_cast<std::size_t> (view.buffer_views[1].size_bytes) >=
                bytes) {
            std::memcpy (column.data (), view.buffer_views[1].data.data, bytes);
            return true;
          }
        }
      }
      // Fast per-column Fixed16 decode when there are no nulls.
      if constexpr (FixedScalarColumn<Value>) {
        if (fixed.size () == 1 && view.offset == 0 && view.null_count == 0 &&
            view.buffer_views[0].size_bytes == 0 &&
            view.buffer_views[1].data.data &&
            view.buffer_views[1].size_bytes >= 0 &&
            static_cast<std::size_t> (view.buffer_views[1].size_bytes) >=
              count * sizeof (std::uint16_t)) {
          const auto* codes =
            static_cast<const std::uint16_t*> (view.buffer_views[1].data.data);
          const Fixed16 grid = fixed[0];
          for (std::size_t row = 0; row < count; ++row)
            column[row] =
              value_from_representation<Value> (grid.decode (codes[row]));
          return true;
        }
      }
      for (std::size_t row = 0; row < count; ++row)
        if (!read_value (
              view, static_cast<std::int64_t> (row), column[row], fixed))
          return false;
      return true;
    }

#if defined(MOPPE_SPATIAL_USE_MMAP)
    class MappedReadOnlyFile {
    public:
      explicit MappedReadOnlyFile (const std::filesystem::path& path) {
        const int fd = ::open (path.c_str (), O_RDONLY);
        if (fd < 0)
          return;
        struct stat st {};
        if (::fstat (fd, &st) == 0 && st.st_size > 0) {
          const std::size_t size = static_cast<std::size_t> (st.st_size);
          void* ptr = ::mmap (nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
          if (ptr != MAP_FAILED) {
            ::madvise (ptr, size, MADV_SEQUENTIAL);
            m_data = static_cast<const std::uint8_t*> (ptr);
            m_size = size;
          }
        }
        ::close (fd);
      }

      ~MappedReadOnlyFile () {
        if (m_data)
          ::munmap (const_cast<std::uint8_t*> (m_data), m_size);
      }

      MappedReadOnlyFile (const MappedReadOnlyFile&) = delete;
      MappedReadOnlyFile& operator= (const MappedReadOnlyFile&) = delete;

      explicit operator bool () const noexcept {
        return m_data != nullptr;
      }

      const std::uint8_t* data () const noexcept {
        return m_data;
      }

      std::size_t size () const noexcept {
        return m_size;
      }

    private:
      const std::uint8_t* m_data = nullptr;
      std::size_t m_size = 0;
    };
#endif
  }

  template <typename Domain, typename... Quantities>
    requires StorableDomain<Domain> && (StorableValue<Quantities> && ...)
  bool export_bundle (const Bundle<Domain, Quantities...>& bundle,
                      ArrowSchema& out_schema,
                      ArrowArray& out_array,
                      FloatStorage floats = FloatStorage::plain) {
    detail::UniqueSchema schema;
    detail::UniqueArray array;
    if (!detail::build_bundle_c_data (schema, array, bundle, floats))
      return false;
    ArrowSchemaMove (schema.get (), &out_schema);
    ArrowArrayMove (array.get (), &out_array);
    return true;
  }

  template <typename Domain, typename... Quantities>
    requires StorableDomain<Domain> && (StorableValue<Quantities> && ...)
  void write_bundle (std::ostream& out,
                     const Bundle<Domain, Quantities...>& bundle,
                     FloatStorage floats = FloatStorage::plain) {
    if (!detail::write_bundle_stream (out, bundle, floats))
      out.setstate (std::ios::failbit);
  }

  template <typename BundleType>
  struct BundleStorage;

  template <typename Domain, typename... Quantities>
    requires StorableDomain<Domain> && (StorableValue<Quantities> && ...)
  struct BundleStorage<Bundle<Domain, Quantities...>> {
    using bundle_type = Bundle<Domain, Quantities...>;

    static std::optional<bundle_type>
    read (std::istream& in, std::uint64_t column_mask = ~std::uint64_t { 0 }) {
      detail::UniqueArrayStream stream;
      if (!detail::read_ipc_stream (in, stream))
        return std::nullopt;

      ArrowError error;
      ArrowErrorInit (&error);
      detail::UniqueSchema schema;
      if (!detail::ok (
            ArrowArrayStreamGetSchema (stream.get (), schema.get (), &error)) ||
          !columns_match (*schema.get ()))
        return std::nullopt;

      std::optional<Domain> domain =
        detail::read_domain<Domain> (*schema.get ());
      if (!domain)
        return std::nullopt;

      detail::UniqueArray array;
      detail::UniqueArrayView view;
      if (!detail::read_only_batch (*stream.get (), array, error) ||
          array->length != static_cast<std::int64_t> (domain->size ()) ||
          !detail::view_batch (view, *schema.get (), *array.get (), error))
        return std::nullopt;

      bundle_type bundle = bundle_type::unallocated (std::move (*domain));
      if (!fill_columns (
            bundle, *view.get (), grids (*schema.get ()), column_mask))
        return std::nullopt;
      return bundle;
    }

    static std::optional<bundle_type>
    read_file (const std::filesystem::path& path,
               std::uint64_t column_mask = ~std::uint64_t { 0 }) {
#if defined(MOPPE_SPATIAL_USE_MMAP)
      detail::MappedReadOnlyFile mapped (path);
      if (mapped) {
        auto zero_copy =
          decode_mapped (mapped.data (), mapped.size (), column_mask);
        if (zero_copy.has_value ())
          return zero_copy.value ();
        if (!zero_copy.retry_stream)
          return std::nullopt;
      }
#endif
      std::ifstream input (path, std::ios::binary);
      if (!input)
        return std::nullopt;
      return read (input, column_mask);
    }

  private:
    using Grids = detail::ColumnGrids<sizeof...(Quantities)>;

#if defined(MOPPE_SPATIAL_USE_MMAP)
    struct MappedResult {
      std::optional<bundle_type> bundle;
      bool retry_stream = false;

      bool has_value () const noexcept {
        return bundle.has_value ();
      }

      bundle_type value () {
        return std::move (*bundle);
      }
    };

    static MappedResult decode_mapped (const std::uint8_t* data,
                                       std::size_t size,
                                       std::uint64_t column_mask) {
      ArrowError error;
      ArrowErrorInit (&error);
      nanoarrow::ipc::UniqueDecoder decoder;
      if (!detail::ok (ArrowIpcDecoderInit (decoder.get ())))
        return { std::nullopt, true };

      std::size_t pos = 0;
      const auto remaining = [&] () {
        return detail::arrow_buffer_view (data + pos, size - pos);
      };

      // Message 1: Schema.
      if (!detail::ok (ArrowIpcDecoderVerifyHeader (
            decoder.get (), remaining (), &error)) ||
          decoder->message_type != NANOARROW_IPC_MESSAGE_TYPE_SCHEMA ||
          decoder->header_size_bytes < 0 || decoder->body_size_bytes < 0)
        return { std::nullopt, false };
      const std::size_t schema_header =
        static_cast<std::size_t> (decoder->header_size_bytes);
      const std::size_t schema_body =
        static_cast<std::size_t> (decoder->body_size_bytes);
      if (schema_header > size - pos ||
          schema_body > size - pos - schema_header ||
          !detail::ok (
            ArrowIpcDecoderDecodeHeader (decoder.get (), remaining (), &error)))
        return { std::nullopt, false };
      const std::size_t schema_total = schema_header + schema_body;

      detail::UniqueSchema schema;
      if (!detail::ok (ArrowIpcDecoderDecodeSchema (
            decoder.get (), schema.get (), &error)) ||
          !columns_match (*schema.get ()))
        return { std::nullopt, false };
      std::optional<Domain> domain =
        detail::read_domain<Domain> (*schema.get ());
      if (!domain)
        return { std::nullopt, false };
      const Grids col_grids = grids (*schema.get ());

      if (!detail::ok (ArrowIpcDecoderSetEndianness (decoder.get (),
                                                     decoder->endianness)) ||
          !detail::ok (
            ArrowIpcDecoderSetSchema (decoder.get (), schema.get (), &error)))
        return { std::nullopt, false };
      pos += schema_total;

      // Message 2: Single RecordBatch.
      if (pos >= size ||
          !detail::ok (ArrowIpcDecoderVerifyHeader (
            decoder.get (), remaining (), &error)) ||
          decoder->message_type != NANOARROW_IPC_MESSAGE_TYPE_RECORD_BATCH ||
          decoder->header_size_bytes < 0 || decoder->body_size_bytes < 0)
        return { std::nullopt, false };
      const std::size_t batch_header =
        static_cast<std::size_t> (decoder->header_size_bytes);
      const std::size_t batch_body =
        static_cast<std::size_t> (decoder->body_size_bytes);
      if (batch_header > size - pos || batch_body > size - pos - batch_header ||
          !detail::ok (
            ArrowIpcDecoderDecodeHeader (decoder.get (), remaining (), &error)))
        return { std::nullopt, false };

      const ArrowBufferView body_view =
        detail::arrow_buffer_view (data + pos + batch_header, batch_body);
      pos += batch_header + batch_body;

      ArrowArrayView* view = nullptr;
      const ArrowErrorCode decode_status = ArrowIpcDecoderDecodeArrayView (
        decoder.get (), body_view, -1, &view, &error);
      if (decode_status == ENOTSUP)
        return { std::nullopt, true };
      if (!detail::ok (decode_status) || !view ||
          view->length != static_cast<std::int64_t> (domain->size ()) ||
          !detail::ok (ArrowArrayViewValidate (
            view, NANOARROW_VALIDATION_LEVEL_FULL, &error)))
        return { std::nullopt, false };

      bundle_type bundle = bundle_type::unallocated (std::move (*domain));
      if (!fill_columns (bundle, *view, col_grids, column_mask))
        return { std::nullopt, false };

      // Reject streams carrying more than one record batch.
      if (pos < size) {
        std::int32_t prefix_size = 0;
        const ArrowErrorCode tail = ArrowIpcDecoderPeekHeader (
          decoder.get (), remaining (), &prefix_size, &error);
        if (tail != ENODATA)
          return { std::nullopt, false };
      }
      return { std::move (bundle), false };
    }
#endif

    static Grids grids (const ArrowSchema& schema) {
      Grids grids;
      detail::every_column<Quantities...> (
        [&]<typename Value, std::size_t Column> () {
          grids[Column] =
            detail::stored_fixed16<Value> (*schema.children[Column]);
          return true;
        });
      return grids;
    }

    static bool columns_match (const ArrowSchema& schema) {
      return schema.n_children ==
               static_cast<std::int64_t> (sizeof...(Quantities)) &&
             detail::every_column<Quantities...> (
               [&]<typename Value, std::size_t Column> () {
                 return detail::column_schema_matches<Value> (
                          *schema.children[Column]) ||
                        !detail::stored_fixed16<Value> (
                           *schema.children[Column])
                           .empty ();
               });
    }

    static bool fill_columns (bundle_type& bundle,
                              const ArrowArrayView& view,
                              const Grids& grids,
                              std::uint64_t column_mask) {
      if (view.n_children !=
            static_cast<std::int64_t> (sizeof...(Quantities)) ||
          (sizeof...(Quantities) > 0 && !view.children))
        return false;
      const std::size_t count = bundle.size ();
      return detail::every_column<Quantities...> (
        [&]<typename Value, std::size_t Column> () {
          if (Column < 64 && !(column_mask & (std::uint64_t { 1 } << Column)))
            return true;
          if (!view.children[Column])
            return false;
          return detail::fill_column (
            get<Column> (bundle), count, *view.children[Column], grids[Column]);
        });
    }
  };

  template <typename BundleType>
  std::optional<BundleType> read_bundle (std::istream& in) {
    return BundleStorage<BundleType>::read (in);
  }

  template <typename BundleType>
  std::optional<BundleType>
  read_bundle_file (const std::filesystem::path& path,
                    std::uint64_t column_mask = ~std::uint64_t { 0 }) {
    return BundleStorage<BundleType>::read_file (path, column_mask);
  }

  // Read into a bundle that already has the domain the caller means to keep.
  // A file over some other domain leaves the bundle untouched, so a caller
  // can treat a stale file as no file at all.
  template <typename Domain, typename... Quantities>
    requires StorableDomain<Domain> && std::equality_comparable<Domain> &&
             (StorableValue<Quantities> && ...)
  bool load_bundle (std::istream& in, Bundle<Domain, Quantities...>& bundle) {
    std::optional loaded = read_bundle<Bundle<Domain, Quantities...>> (in);
    if (!loaded || !(loaded->domain () == bundle.domain ()))
      return false;
    bundle = std::move (*loaded);
    return true;
  }

  // Puts a column of float quantities on the finest fixed-point grid that
  // holds its range (Fixed16), rounding each value to the nearest point, and
  // returns the grid; a column on a grid already is left as it is. Written
  // out, the column then takes two bytes a value and reads back the same.
  template <std::ranges::forward_range Column>
    requires detail::FixedScalarColumn<std::ranges::range_value_t<Column>>
  std::optional<Fixed16> quantize_fixed16 (Column& column) {
    using Value = std::ranges::range_value_t<Column>;
    float min = std::numeric_limits<float>::infinity ();
    float max = -min;
    for (const Value& value : column) {
      if (!std::isfinite (detail::representation (value)))
        return std::nullopt;
      min = std::min (min, detail::representation (value));
      max = std::max (max, detail::representation (value));
    }
    const std::optional<Fixed16> grid = fixed16_grid (min, max);
    if (!grid)
      return std::nullopt;
    for (Value& value : column)
      value = detail::value_from_representation<Value> (
        grid->decode (grid->nearest (detail::representation (value))));
    return grid;
  }

  // Same per-axis fixed-point quantization for a column of float vectors
  // (Vec3, Vec2): each axis takes its own Fixed16 grid and travels as a
  // struct of contiguous uint16 buffers.
  template <std::ranges::forward_range Column>
    requires detail::FixedVectorColumn<std::ranges::range_value_t<Column>>
  std::optional<
    std::array<Fixed16,
               detail::value_rep<std::ranges::range_value_t<Column>>::extent>>
  quantize_fixed16 (Column& column) {
    using Value = std::ranges::range_value_t<Column>;
    using Rep = detail::value_rep<Value>;
    using Component = typename Rep::value_type;
    constexpr std::size_t extent = Rep::extent;
    std::array<Fixed16, extent> grids {};
    for (std::size_t c = 0; c < extent; ++c) {
      Component low = std::numeric_limits<Component>::infinity ();
      Component high = -low;
      for (const Value& value : column) {
        const Component sample = detail::representation (value)[c];
        if (!std::isfinite (sample))
          return std::nullopt;
        low = std::min (low, sample);
        high = std::max (high, sample);
      }
      const std::optional<Fixed16> grid = fixed16_grid (low, high);
      if (!grid)
        return std::nullopt;
      grids[c] = *grid;
    }
    for (Value& value : column) {
      Rep rep = detail::representation (value);
      for (std::size_t c = 0; c < extent; ++c)
        rep[c] = grids[c].decode (grids[c].nearest (rep[c]));
      value = detail::value_from_representation<Value> (std::move (rep));
    }
    return grids;
  }
}

#endif
