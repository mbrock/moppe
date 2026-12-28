#include <moppe/spatial/bundle_storage.hh>

#include <moppe/terrain/domain.hh>
#include <moppe/terrain/domain_storage.hh>

#include <tests/test.hh>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

using namespace moppe;

namespace {
  // A domain whose site count belongs to its identity, so a file written
  // over one of them can be recognized as foreign by another.
  struct StoredRing {
    using index_type = std::size_t;

    std::size_t sites = 3;

    std::size_t size () const {
      return sites;
    }
    std::size_t offset (index_type index) const {
      return index;
    }
    index_type index (std::size_t offset) const {
      return offset;
    }

    friend bool operator== (const StoredRing&, const StoredRing&) = default;
  };

  QUANTITY_SPEC (stored_displacement, mp_units::isq::length, mp_units::subkind);
  QUANTITY_SPEC (stored_density, mp_units::dimensionless);

  using StoredDisplacement = quantity<stored_displacement[u::m], float>;
  using StoredDensity = quantity<stored_density[one], float>;
  using StoredRingBundle =
    spatial::Bundle<StoredRing, StoredDisplacement, StoredDensity>;
  using StoredNarrowBundle = spatial::Bundle<StoredRing, StoredDisplacement>;

  QUANTITY_SPEC (stored_direction,
                 mp_units::dimensionless,
                 mp_units::quantity_tensor_order::vector,
                 mp_units::subkind);
  using StoredDirection = quantity<stored_direction[one], Vec3>;
  using StoredVectorBundle = spatial::Bundle<StoredRing, StoredDirection>;

  QUANTITY_SPEC (stored_duration, mp_units::isq::duration, mp_units::subkind);
  using StoredDuration = quantity<stored_duration[u::s], float>;
  using StoredWrongUnitsBundle =
    spatial::Bundle<StoredRing, StoredDuration, StoredDensity>;
}

namespace moppe::spatial {
  template <>
  struct DomainStorage<StoredRing> {
    static void write (std::ostream& out, const StoredRing& domain) {
      detail::write_scalar (out, static_cast<std::uint64_t> (domain.sites));
    }

    static std::optional<StoredRing> read (std::istream& in) {
      std::uint64_t sites = 0;
      if (!detail::read_scalar (in, sites) || sites == 0)
        return std::nullopt;
      return StoredRing { static_cast<std::size_t> (sites) };
    }
  };
}

namespace {
  StoredRingBundle written_ring () {
    StoredRingBundle bundle (StoredRing { 3 });
    auto& [displacement, density] = bundle;
    displacement[0] = 1.0f * stored_displacement[u::m];
    displacement[2] = 5.0f * stored_displacement[u::m];
    density[1] = 0.25f * stored_density[one];
    return bundle;
  }
}

MOPPE_TEST (a_bundle_round_trips_every_column_over_its_own_domain) {
  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, written_ring ());

  const std::optional loaded = spatial::read_bundle<StoredRingBundle> (file);
  MOPPE_CHECK (loaded.has_value ());
  MOPPE_CHECK (loaded->domain () == StoredRing { 3 });
  const auto& displacement = spatial::get<stored_displacement> (*loaded);
  const auto& density = spatial::get<stored_density> (*loaded);
  MOPPE_CHECK_NEAR (displacement[0].numerical_value_in (u::m), 1.0f, 1e-6f);
  MOPPE_CHECK_NEAR (displacement[2].numerical_value_in (u::m), 5.0f, 1e-6f);
  MOPPE_CHECK_NEAR (density[1].numerical_value_in (one), 0.25f, 1e-6f);
}

MOPPE_TEST (a_bundle_file_is_an_arrow_stream_with_quantity_metadata) {
  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, written_ring ());

  const std::string bytes = file.str ();
  MOPPE_CHECK (bytes.size () > 4);
  MOPPE_CHECK (static_cast<unsigned char> (bytes[0]) == 0xff);
  MOPPE_CHECK (static_cast<unsigned char> (bytes[1]) == 0xff);
  MOPPE_CHECK (static_cast<unsigned char> (bytes[2]) == 0xff);
  MOPPE_CHECK (static_cast<unsigned char> (bytes[3]) == 0xff);

  file.seekg (0);
  spatial::detail::UniqueArrayStream stream;
  MOPPE_CHECK (spatial::detail::read_ipc_stream (file, stream));
  ArrowError error;
  ArrowErrorInit (&error);
  spatial::detail::UniqueSchema schema;
  MOPPE_CHECK (ArrowArrayStreamGetSchema (
                 stream.get (), schema.get (), &error) == NANOARROW_OK);
  MOPPE_CHECK (std::string_view (schema->format) == "+s");
  MOPPE_CHECK (schema->n_children == 2);

  const ArrowSchema& displacement = *schema->children[0];
  MOPPE_CHECK (std::string_view (displacement.name) ==
               spatial::detail::quantity_spec_name<StoredDisplacement> ());
  MOPPE_CHECK (std::string_view (displacement.format) == "f");
  MOPPE_CHECK (spatial::detail::metadata_value (
                 displacement, spatial::detail::unit_key) == "m");
  MOPPE_CHECK (spatial::detail::metadata_value (
                 displacement, spatial::detail::dimension_key) == "L");
  MOPPE_CHECK (spatial::detail::metadata_value (
                 displacement, spatial::detail::kind_key) == "quantity");

  spatial::detail::UniqueArray batch;
  MOPPE_CHECK (ArrowArrayStreamGetNext (stream.get (), batch.get (), &error) ==
               NANOARROW_OK);
  spatial::detail::UniqueArrayView view;
  MOPPE_CHECK (ArrowArrayViewInitFromSchema (
                 view.get (), schema.get (), &error) == NANOARROW_OK);
  MOPPE_CHECK (ArrowArrayViewSetArray (view.get (), batch.get (), &error) ==
               NANOARROW_OK);
  MOPPE_CHECK_NEAR (
    ArrowArrayViewGetDoubleUnsafe (view->children[0], 2), 5.0, 1e-6);
}

MOPPE_TEST (a_vector_quantity_is_an_arrow_fixed_size_list) {
  StoredVectorBundle bundle (StoredRing { 3 });
  spatial::get<stored_direction> (bundle)[1] =
    StoredDirection (Vec3 { 1.0f, 2.0f, 3.0f }, StoredDirection::reference);

  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, bundle);
  const std::optional loaded = spatial::read_bundle<StoredVectorBundle> (file);

  MOPPE_CHECK (loaded.has_value ());
  const Vec3 value =
    spatial::get<stored_direction> (*loaded)[1].numerical_value_in (one);
  MOPPE_CHECK_NEAR (value[0], 1.0f, 1e-6f);
  MOPPE_CHECK_NEAR (value[1], 2.0f, 1e-6f);
  MOPPE_CHECK_NEAR (value[2], 3.0f, 1e-6f);
}

MOPPE_TEST (loading_keeps_the_callers_bundle_when_the_domain_differs) {
  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, written_ring ());

  StoredRingBundle wider (StoredRing { 5 });
  MOPPE_CHECK (!spatial::load_bundle (file, wider));
  MOPPE_CHECK (wider.size () == 5);
  MOPPE_CHECK_NEAR (
    spatial::get<stored_displacement> (wider)[0].numerical_value_in (u::m),
    0.0f,
    1e-6f);
}

MOPPE_TEST (a_file_from_another_column_shape_is_no_file_at_all) {
  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, written_ring ());

  StoredNarrowBundle narrow (StoredRing { 3 });
  MOPPE_CHECK (!spatial::load_bundle (file, narrow));
}

MOPPE_TEST (a_file_with_other_units_is_no_file_at_all) {
  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, written_ring ());

  StoredWrongUnitsBundle wrong_units (StoredRing { 3 });
  MOPPE_CHECK (!spatial::load_bundle (file, wrong_units));
}

MOPPE_TEST (an_empty_file_is_no_file_at_all) {
  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  StoredRingBundle bundle (StoredRing { 3 });
  MOPPE_CHECK (!spatial::load_bundle (file, bundle));
}

MOPPE_TEST (a_terrain_bundle_recovers_its_lattice_from_its_file) {
  using StoredElevationBundle =
    spatial::Bundle<terrain::TerrainDomain, terrain::SurfaceElevation>;
  const terrain::TerrainDomain domain (4, 3, 2.0f * u::m, 0.5f * u::m);
  StoredElevationBundle bundle (domain);
  spatial::get<terrain::surface_elevation> (bundle)[7] =
    terrain::surface_elevation_point (12.5f * u::m);

  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, bundle);
  const std::optional loaded =
    spatial::read_bundle<StoredElevationBundle> (file);

  MOPPE_CHECK (loaded.has_value ());
  MOPPE_CHECK (loaded->domain () == domain);
  MOPPE_CHECK_NEAR (terrain::surface_elevation_value (
                      spatial::get<terrain::surface_elevation> (*loaded)[7]),
                    12.5f,
                    1e-6f);
}

// A column put on its fixed-point grid stays there, and travels as 16-bit
// codes that read back to the very same floats.
MOPPE_TEST (a_quantized_column_travels_in_fixed_point_and_reads_back_exactly) {
  StoredRingBundle bundle (StoredRing { 3 });
  auto& [displacement, density] = bundle;
  displacement[0] = 30.6113f * stored_displacement[u::m];
  displacement[1] = 151.0371f * stored_displacement[u::m];
  displacement[2] = 303.0097f * stored_displacement[u::m];
  density[1] = 0.1f * stored_density[one];

  const std::optional grid = spatial::quantize_fixed16 (displacement);
  MOPPE_CHECK (grid.has_value ());
  // 272 metres in 65,536 steps: an eighth of a centimetre would not do.
  MOPPE_CHECK (grid->exponent == -7);
  MOPPE_CHECK_NEAR (
    displacement[1].numerical_value_in (u::m), 151.0371f, 0.004f);
  const StoredRingBundle once = bundle;
  (void)spatial::quantize_fixed16 (displacement);
  for (std::size_t i = 0; i < 3; ++i)
    MOPPE_CHECK (spatial::get<stored_displacement> (once)[i] ==
                 displacement[i]);

  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, bundle, spatial::FloatStorage::fixed_point);
  file.seekg (0);
  spatial::detail::UniqueArrayStream stream;
  MOPPE_CHECK (spatial::detail::read_ipc_stream (file, stream));
  ArrowError error;
  ArrowErrorInit (&error);
  spatial::detail::UniqueSchema schema;
  MOPPE_CHECK (ArrowArrayStreamGetSchema (
                 stream.get (), schema.get (), &error) == NANOARROW_OK);
  // The quantized column is 16-bit; the density, 0.1 being no point on a
  // binary grid, stays a float.
  MOPPE_CHECK (std::string_view (schema->children[0]->format) == "S");
  MOPPE_CHECK (std::string_view (schema->children[1]->format) == "f");

  file.seekg (0);
  const std::optional loaded = spatial::read_bundle<StoredRingBundle> (file);
  MOPPE_CHECK (loaded.has_value ());
  for (std::size_t i = 0; i < 3; ++i) {
    MOPPE_CHECK (spatial::get<stored_displacement> (*loaded)[i] ==
                 displacement[i]);
    MOPPE_CHECK (spatial::get<stored_density> (*loaded)[i] == density[i]);
  }
}

MOPPE_TEST (a_fixed_point_grid_holds_its_range_in_floats_exactly) {
  const std::optional grid = spatial::fixed16_grid (-40.25f, 600.5f);
  MOPPE_CHECK (grid.has_value ());
  MOPPE_CHECK (grid->decode (0) <= -40.25f);
  MOPPE_CHECK (grid->decode (65535) >= 600.5f);
  MOPPE_CHECK (grid->encode (grid->decode (12345)) == 12345);
  MOPPE_CHECK (!grid->encode (0.1f).has_value ());
  // A constant column is a grid of one point.
  MOPPE_CHECK (spatial::fixed16_grid (0.0f, 0.0f).has_value ());
  MOPPE_CHECK (!spatial::fixed16_grid (1.0f, 0.0f).has_value ());
}

MOPPE_TEST (a_quantized_vector_column_travels_as_fixed16_struct) {
  StoredVectorBundle bundle (StoredRing { 3 });
  auto& column = spatial::get<stored_direction> (bundle);
  column[0] = StoredDirection (Vec3 { -1.25f, 0.001f, 3.75f },
                               StoredDirection::reference);
  column[1] = StoredDirection (Vec3 { 0.3141f, -0.5f, 0.1234f },
                               StoredDirection::reference);
  column[2] =
    StoredDirection (Vec3 { 2.5f, 0.5f, -2.0f }, StoredDirection::reference);

  const std::optional grids = spatial::quantize_fixed16 (column);
  MOPPE_CHECK (grids.has_value ());

  std::stringstream file (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (file, bundle, spatial::FloatStorage::fixed_point);

  file.seekg (0);
  spatial::detail::UniqueArrayStream stream;
  MOPPE_CHECK (spatial::detail::read_ipc_stream (file, stream));
  ArrowError error;
  ArrowErrorInit (&error);
  spatial::detail::UniqueSchema schema;
  MOPPE_CHECK (ArrowArrayStreamGetSchema (
                 stream.get (), schema.get (), &error) == NANOARROW_OK);
  MOPPE_CHECK (std::string_view (schema->children[0]->format) == "+s");
  MOPPE_CHECK (schema->children[0]->n_children == 3);
  MOPPE_CHECK (std::string_view (schema->children[0]->children[0]->name) ==
               "x");
  MOPPE_CHECK (std::string_view (schema->children[0]->children[0]->format) ==
               "S");
  MOPPE_CHECK (std::string_view (schema->children[0]->children[2]->name) ==
               "z");

  file.seekg (0);
  const std::optional loaded = spatial::read_bundle<StoredVectorBundle> (file);
  MOPPE_CHECK (loaded.has_value ());
  for (std::size_t i = 0; i < 3; ++i) {
    const Vec3 expected = column[i].numerical_value_in (one);
    const Vec3 actual =
      spatial::get<stored_direction> (*loaded)[i].numerical_value_in (one);
    for (std::size_t c = 0; c < 3; ++c)
      MOPPE_CHECK (expected[c] == actual[c]);
  }
}

MOPPE_TEST (a_bundle_exports_to_the_arrow_c_data_interface) {
  StoredVectorBundle bundle (StoredRing { 3 });
  auto& column = spatial::get<stored_direction> (bundle);
  column[1] =
    StoredDirection (Vec3 { 0.25f, -0.5f, 1.0f }, StoredDirection::reference);
  (void)spatial::quantize_fixed16 (column);

  spatial::detail::UniqueSchema schema;
  spatial::detail::UniqueArray array;
  MOPPE_CHECK (spatial::export_bundle (
    bundle, *schema.get (), *array.get (), spatial::FloatStorage::fixed_point));
  MOPPE_CHECK (array->length == 3);
  MOPPE_CHECK (schema->n_children == 1);
  MOPPE_CHECK (std::string_view (schema->children[0]->format) == "+s");
}

MOPPE_TEST (large_allocator_handles_small_and_os_mapped_allocations) {
  // Below the 2 MiB threshold uses the heap; crossing above it uses OS VM
  // allocation (mmap / VirtualAlloc). Verify content across resize, copy,
  // move, and shrink-to-release.
  constexpr std::size_t small_count = 1024;
  constexpr std::size_t large_count =
    (spatial::large_allocation_threshold / sizeof (std::uint32_t)) + 4096;

  spatial::LargeVector<std::uint32_t> values (small_count);
  for (std::size_t i = 0; i < small_count; ++i)
    values[i] = static_cast<std::uint32_t> (i * 3u + 7u);
  MOPPE_CHECK (values[small_count - 1] == (small_count - 1) * 3u + 7u);

  values.resize (large_count);
  for (std::size_t i = 0; i < small_count; ++i)
    MOPPE_CHECK (values[i] == static_cast<std::uint32_t> (i * 3u + 7u));
  values[large_count - 1] = 0xdeadbeefU;

  spatial::LargeVector<std::uint32_t> copied = values;
  MOPPE_CHECK (copied.size () == large_count);
  MOPPE_CHECK (copied[0] == 7u);
  MOPPE_CHECK (copied[large_count - 1] == 0xdeadbeefU);

  spatial::LargeVector<std::uint32_t> moved = std::move (copied);
  MOPPE_CHECK (moved.size () == large_count);
  MOPPE_CHECK (moved[large_count - 1] == 0xdeadbeefU);

  spatial::LargeVector<std::uint32_t> ().swap (values);
  MOPPE_CHECK (values.empty ());
}

MOPPE_TEST (read_bundle_file_column_mask_skips_unselected_columns) {
  const std::filesystem::path path = std::filesystem::temp_directory_path () /
                                     "moppe-bundle-column-mask-test.arrows";
  {
    std::ofstream out (path, std::ios::binary | std::ios::trunc);
    MOPPE_CHECK (out.good ());
    spatial::write_bundle (out, written_ring ());
  }

  const std::optional only_first = spatial::read_bundle_file<StoredRingBundle> (
    path, std::uint64_t { 1 } << 0);
  MOPPE_CHECK (only_first.has_value ());
  MOPPE_CHECK (spatial::get<stored_displacement> (*only_first).size () == 3);
  MOPPE_CHECK (spatial::get<stored_density> (*only_first).empty ());
  MOPPE_CHECK_NEAR (
    spatial::get<stored_displacement> (*only_first)[0].numerical_value_in (
      u::m),
    1.0f,
    1e-6f);
  MOPPE_CHECK_NEAR (
    spatial::get<stored_displacement> (*only_first)[2].numerical_value_in (
      u::m),
    5.0f,
    1e-6f);

  const std::optional only_second =
    spatial::read_bundle_file<StoredRingBundle> (path,
                                                 std::uint64_t { 1 } << 1);
  MOPPE_CHECK (only_second.has_value ());
  MOPPE_CHECK (spatial::get<stored_displacement> (*only_second).empty ());
  MOPPE_CHECK (spatial::get<stored_density> (*only_second).size () == 3);
  MOPPE_CHECK_NEAR (
    spatial::get<stored_density> (*only_second)[1].numerical_value_in (one),
    0.25f,
    1e-6f);

  const std::optional none =
    spatial::read_bundle_file<StoredRingBundle> (path, std::uint64_t { 0 });
  MOPPE_CHECK (none.has_value ());
  MOPPE_CHECK (spatial::get<stored_displacement> (*none).empty ());
  MOPPE_CHECK (spatial::get<stored_density> (*none).empty ());

  std::filesystem::remove (path);
}

MOPPE_TEST (compressed_arrow_preserves_bits_and_skips_unselected_frames) {
  using Mixed = spatial::Bundle<StoredRing, StoredDirection, StoredDensity>;
  Mixed bundle (StoredRing { 4096 });
  auto& densities = spatial::get<stored_density> (bundle);
  densities[17] = -0.0f * stored_density[one];
  densities[18] = 0.125f * stored_density[one];

  std::stringstream stream (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (
    stream, bundle, spatial::FloatStorage::plain, spatial::Compression::zstd);
  MOPPE_CHECK (stream.good ());
  auto bytes = stream.str ();
  MOPPE_CHECK (bytes.size () < 4096);
  const auto restored = spatial::read_bundle<Mixed> (stream);
  MOPPE_CHECK (restored.has_value ());
  MOPPE_CHECK (std::signbit (
    spatial::get<stored_density> (*restored)[17].numerical_value_in (one)));

  // Break the first frame. A mapped read of just the second column
  // must still succeed, even though the skipped vector has a child.
  const auto frame = bytes.find ("\x28\xb5\x2f\xfd");
  MOPPE_CHECK (frame != std::string::npos);
  bytes[frame] ^= 1;
  const auto path =
    std::filesystem::temp_directory_path () / "moppe-corrupt-frame.arrows";
  {
    std::ofstream out (path, std::ios::binary);
    out.write (bytes.data (), bytes.size ());
    MOPPE_CHECK (out.good ());
  }
  MOPPE_CHECK (!spatial::read_bundle_file<Mixed> (path));
#if defined(MOPPE_SPATIAL_USE_MMAP)
  const auto selected = spatial::read_bundle_file<Mixed> (path, 2);
  MOPPE_CHECK (selected.has_value ());
  MOPPE_CHECK (spatial::get<stored_direction> (*selected).empty ());
  MOPPE_CHECK (spatial::get<stored_density> (*selected) == densities);
#endif
  std::filesystem::remove (path);
}

// A mapped file unpacks each column in place, in stretches of 65536 codes.
// The stream reader goes through nanoarrow and has to agree with it.
MOPPE_TEST (compressed_fixed_columns_read_the_same_from_file_and_stream) {
  using Mixed = spatial::Bundle<StoredRing, StoredDirection, StoredDensity>;
  constexpr std::size_t count = 65536 * 2 + 77;
  Mixed bundle (StoredRing { count });
  auto& densities = spatial::get<stored_density> (bundle);
  auto& directions = spatial::get<stored_direction> (bundle);
  for (std::size_t i = 0; i < count; ++i) {
    const float x = float (i * 7919 % 4096) / 4096.f - .25f;
    densities[i] = x * stored_density[one];
    directions[i] =
      StoredDirection (Vec3 { x, -x, 2 * x }, StoredDirection::reference);
  }
  const auto path =
    std::filesystem::temp_directory_path () / "moppe-packed-columns.arrows";
  for (const auto floats :
       { spatial::FloatStorage::fixed_point, spatial::FloatStorage::plain }) {
    std::stringstream stream (std::ios::in | std::ios::out | std::ios::binary);
    spatial::write_bundle (stream, bundle, floats, spatial::Compression::zstd);
    {
      std::ofstream out (path, std::ios::binary);
      out << stream.str ();
    }
    const auto streamed = spatial::read_bundle<Mixed> (stream);
    const auto mapped = spatial::read_bundle_file<Mixed> (path);
    MOPPE_CHECK (streamed.has_value () && mapped.has_value ());
    MOPPE_CHECK (spatial::get<stored_density> (*mapped) == densities);
    MOPPE_CHECK (spatial::get<stored_density> (*streamed) == densities);
    MOPPE_CHECK (spatial::get<stored_direction> (*mapped) == directions);
  }
  std::filesystem::remove (path);
}

MOPPE_TEST (fixed16_rejects_nan_columns_without_mutating_or_corrupting) {
  const float nan = std::numeric_limits<float>::quiet_NaN ();
  const std::array<float, 3> with_nan { 0.0f, nan, 1.0f };
  MOPPE_CHECK (!spatial::fixed16_of (with_nan).has_value ());
  const spatial::Fixed16 grid { 0, 0 };
  MOPPE_CHECK (grid.nearest (nan) == 0u);

  StoredRingBundle scalar_bundle (StoredRing { 3 });
  auto& disp = spatial::get<stored_displacement> (scalar_bundle);
  disp[0] = 0.0f * stored_displacement[u::m];
  disp[1] = nan * stored_displacement[u::m];
  disp[2] = 1.0f * stored_displacement[u::m];
  MOPPE_CHECK (!spatial::quantize_fixed16 (disp).has_value ());
  MOPPE_CHECK (std::isnan (disp[1].numerical_value_in (u::m)));

  // Fixed-point write falls back to plain float storage when NaN is present.
  std::stringstream stream (std::ios::in | std::ios::out | std::ios::binary);
  spatial::write_bundle (
    stream, scalar_bundle, spatial::FloatStorage::fixed_point);
  MOPPE_CHECK (stream.good ());
  const auto restored = spatial::read_bundle<StoredRingBundle> (stream);
  MOPPE_CHECK (restored.has_value ());
  MOPPE_CHECK (std::isnan (
    spatial::get<stored_displacement> (*restored)[1].numerical_value_in (
      u::m)));

  StoredVectorBundle vec_bundle (StoredRing { 3 });
  auto& dir = spatial::get<stored_direction> (vec_bundle);
  dir[0] =
    StoredDirection (Vec3 { 0.0f, 0.0f, 0.0f }, StoredDirection::reference);
  dir[1] =
    StoredDirection (Vec3 { 0.0f, nan, 0.0f }, StoredDirection::reference);
  dir[2] =
    StoredDirection (Vec3 { 1.0f, 1.0f, 1.0f }, StoredDirection::reference);
  MOPPE_CHECK (!spatial::quantize_fixed16 (dir).has_value ());
  MOPPE_CHECK (std::isnan (dir[1].numerical_value_in (one)[1]));
}
