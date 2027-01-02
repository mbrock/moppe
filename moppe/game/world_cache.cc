#include <moppe/game/world_cache.hh>

#include <moppe/file_output.hh>
#include <moppe/game/land.hh>
#include <moppe/game/memory_report.hh>
#include <moppe/game/raster_cache.hh>
#include <moppe/parallel.hh>
#include <moppe/spatial/bundle_storage.hh>
#include <moppe/terrain/domain_storage.hh>
#include <moppe/terrain/tile_refinement.hh>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <mutex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

// The cache is portable data: every value is written as a fixed-width
// little-endian scalar (the Arrow bundles carry their own schema), so a world
// baked on an arm64 Mac loads unchanged on an x86-64 Xbox.
static_assert (std::endian::native == std::endian::little,
               "world caches are stored little-endian");

namespace moppe::game {
  namespace {
    constexpr std::array<char, 12> CACHE_MAGIC { 'M', 'O', 'P', 'P', 'E', 'W',
                                                 'O', 'R', 'L', 'D', '0', '1' };
    // Version 19 runs rivers at four tenths of their spate, inside the bars
    // their beds were shaped by.
    // Version 18 carries running water across the corner where a stream
    // steps diagonally from cell to cell.
    // Version 17 takes each reach's nearest section for a cell's level and
    // keeps running levels off standing water.
    // Version 16 stands running water at the stage its discharge needs
    // (terrain/watercourse.hh); earlier water was a film on the bed.
    // Version 15 is the first world generated the same on every platform
    // (docs/determinism.md); earlier caches hold their platform's own.
    // Version 13 reconstructs the full hillslope gradient before applying the
    // nonlinear transport law. Version 12 used one cardinal component.
    // Version 30 takes smaller lakes and millponds for outlets and favours
    // sanctuaries in sight of one another.
    // Version 29 joins each branch to the road it leaves before laying it
    // along the contours.
    // Version 28 bridges the rivers the roads cross (RoadBridge).
    // Version 27 lays each cart road again at full resolution along the
    // contours, winding round spurs and into gullies.
    // Version 26 counts every journey along a way, not only those crossing
    // its middle step.
    // Version 25 plans roads round the earthwork between the planning
    // lattice's nodes and holds their grade through deep cuts and fills.
    // Version 24 reads the ground's disturbance (game/disturbance.hh).
    // Version 23 builds the roads into the ground and keeps their profiles.
    // Version 22 keeps the planned roads (terrain/roads.hh).
    // Version 32 bridges a river over a wide floodplain on its own span,
    // reached by embankments, rather than leaving the road in it.
    // Version 33 crosses ponds and small streams on embankments over
    // culverts (RoadCulvert).
    // Version 34 ends a bridge where the bank already stands at its deck.
    // Version 35 cuts the ground under a span clear of the deck.
    // Version 36 ends each cart road on dry ground in a level turning
    // place, keeps the treads clear of standing water beside them, and
    // leaves the ground under a bridge's deck bare.
    // Version 38 lays a loop round the world through the landing for the
    // bus (Road::loop).
    // Version 39 widens the roads, the bus's lane among them.
    // Version 40 cuts roadside ditches along road cuts.
    // Version 41 permits inland bus routes and bakes river beds before trails.
    // Version 42 penalises lengthwise road routing in rivers and shallow water.
    // Version 43 eliminates flooded cart roads via full-footprint water
    // routing, self-flood refinement, and wet-road bridging.
    // Version 44 closes road.loop seam gaps and fixes cliff-rim watercourse
    // painting and road-nearest footpath erasure.
    // Version 45 enforces flush road-junction/crossing elevations and yields
    // dead-end turning pads to hard junction pins.
    // Version 46 bounds steep mountain road earthwork, lifts low-clearance
    // bridges to clear painted water, clamps unbanked running-water rims, and
    // assigns spillway currents across steep sluggish drops.
    // Version 47 persists WayTier on RoadNetwork ways and stores the RFC-016
    // convivial RouteGraph (route-graph.bin) with 5 way tiers and 16 place
    // kinds.
    // Version 48 retains the winding highway across RouteGraph junctions.
    // Version 49 prices roads on their actual sites, merges shared links
    // before routing traffic and fits continuous curves through junctions.
    // Version 50 orders equally attractive trail destinations by site ID.
    // The chosen trunks change later paths and vegetation on large worlds.
    // Version 51 stores the signed outslope of each trail station.
    // Version 52 clears shallow sills under the finished river surface.
    // Version 53 connects lake spills through pools to the sea.
    // Version 54 clears the banks between diagonal soundings.
    // Version 55 adds RoadTunnel bores on major roads.
    // Version 56 requires deep mountain overburden and steep hillside portals
    // on RoadTunnel bores.
    // Version 57 joins diagonal streams, traces sloping shorelines and
    // grades road turnings in 24 segments instead of 12.
    // Version 58 reconnects surveyed pool outlets through the channel bed.
    // Version 59 fits trail turns between fixed junctions before grading.
    // Version 60 keeps the forest cover whole across roads and trails.
    // Version 61 surveys the chalk shore and regional canopy on the 80 km map.
    constexpr std::uint32_t CACHE_VERSION = 61;
    // A finished world is derived from its land, so a change to what land a
    // recipe makes (LAND_VERSION) retires the finished worlds made from the
    // old land as surely as a change to their own layout does.
    constexpr std::uint32_t STORED_VERSION =
      CACHE_VERSION * 1000 + static_cast<std::uint32_t> (LAND_VERSION);
  }

  std::uint16_t world_cache_version () noexcept {
    return static_cast<std::uint16_t> (CACHE_VERSION);
  }

  std::string recipe_cache_identity (const terrain::WorldRecipe& recipe) {
    const auto bits = [] (float value) {
      return std::bit_cast<std::uint32_t> (value);
    };
    std::ostringstream name;
    name << terrain::profile_id (recipe.generation_profile ()) << '-'
         << recipe.resolution () << '-' << recipe.seed ().value << std::hex
         << "-extent-";
    for (std::size_t component = 0; component < 3; ++component)
      name << (component ? "-" : "")
           << bits (extent_value (recipe.extent ())[component]);
    name << "-water-"
         << bits ((recipe.water_datum ()).numerical_value_in (u::m));
    name << "-uplift-"
         << bits (recipe.evolution ().uplift_duration.numerical_value_in (
              moppe::astronomy::Julian_year));
    name << "-channel-"
         << bits (
              recipe.evolution ().channel_initiation_area.numerical_value_in (
                u::m * u::m));
    name << "-runoff-"
         << bits (recipe.evolution ()
                    .fluvial_transport.runoff_rate.numerical_value_in (
                      u::m / moppe::astronomy::Julian_year));
    name << "-concentration-"
         << bits (recipe.evolution ()
                    .fluvial_transport.concentration_at_unit_slope
                    .numerical_value_in (mp_units::one));
    name << "-slope-"
         << bits (recipe.evolution ()
                    .critical_hillslope_gradient.numerical_value_in (
                      mp_units::one));
    name << "-waste-"
         << bits (
              recipe.evolution ()
                .maximum_hillslope_diffusivity_multiplier.numerical_value_in (
                  mp_units::one));
    if (recipe.evolution ().glaciation.enabled) {
      std::uint32_t hash = 2166136261u;
      auto mix = [&] (std::uint32_t v) {
        hash ^= v;
        hash *= 16777619u;
      };
      mix (bits (recipe.evolution ().glaciation.start_time.numerical_value_in (
        moppe::astronomy::Julian_year)));
      mix (bits (recipe.evolution ().glaciation.end_time.numerical_value_in (
        moppe::astronomy::Julian_year)));
      mix (
        bits (recipe.evolution ().glaciation.erosion_rate.numerical_value_in (
          u::m / moppe::astronomy::Julian_year)));
      name << "-g" << hash;
    }
    return name.str ();
  }

  namespace {

    spatial_extent_t forest_period (const terrain::TerrainDomain& domain) {
      return spatial_extent_in_metres (
        Vec3 (domain.period_x ().numerical_value_in (u::m),
              0,
              domain.period_z ().numerical_value_in (u::m)));
    }

    std::filesystem::path file_in (const std::string& directory,
                                   const char* name) {
      return std::filesystem::path (directory) / name;
    }

    template <typename Bundle>
    void save_bundle (const Bundle& bundle, const std::filesystem::path& path) {
      std::ofstream output (path, std::ios::binary);
      if (!output)
        throw std::runtime_error ("can't write world cache: " + path.string ());
      spatial::write_bundle (output,
                             bundle,
                             spatial::FloatStorage::plain,
                             spatial::Compression::zstd);
      output.close ();
      if (!output)
        throw std::runtime_error ("can't write world cache: " + path.string ());
    }

    template <typename Bundle, auto... Skip>
    consteval std::uint64_t mask_without () {
      std::uint64_t mask = ~std::uint64_t { 0 };
      ((mask &= ~(std::uint64_t { 1 } << Bundle::template spec_index<Skip>)),
       ...);
      return mask;
    }

    template <typename Bundle>
    std::optional<Bundle>
    read_field (const std::filesystem::path& path,
                const terrain::TerrainDomain& expected,
                std::uint64_t column_mask = ~std::uint64_t { 0 }) {
      auto field = spatial::read_bundle_file<Bundle> (path, column_mask);
      if (field && field->domain () == expected)
        return field;
      return std::nullopt;
    }

    // One field read as a task per column. The largest file holds sixteen
    // compressed columns, and decoding them in turn took as long as all of
    // the other files together. `on_ready` runs on the thread that places
    // the last column.
    template <typename Bundle>
    class FieldRead {
    public:
      FieldRead (std::filesystem::path path,
                 const terrain::TerrainDomain& domain)
          : m_path (std::move (path)), m_field (Bundle::unallocated (domain)) {}

      void plan (std::vector<std::function<void ()>>& tasks,
                 std::uint64_t column_mask = ~std::uint64_t { 0 },
                 std::function<void (const Bundle&)> on_ready = {}) {
        m_on_ready = std::move (on_ready);
        static_assert (Bundle::column_count < 64);
        column_mask &= (std::uint64_t { 1 } << Bundle::column_count) - 1;
#if defined(MOPPE_SPATIAL_USE_MMAP)
        m_left = std::popcount (column_mask);
        for (auto rest = column_mask; rest; rest &= rest - 1)
          tasks.emplace_back ([this, column = rest & -rest] { read (column); });
#else
        // Without a mapping each read would decode the whole stream.
        m_left = 1;
        tasks.emplace_back ([this, column_mask] { read (column_mask); });
#endif
      }

      // The finished field, or nothing if any column failed.
      std::optional<Bundle> take () {
        if (m_left != 0 || m_failed)
          return std::nullopt;
        return std::move (m_field);
      }

    private:
      void read (std::uint64_t columns) {
        if (auto part = read_field<Bundle> (m_path, m_field.domain (), columns))
          [&]<std::size_t... I> (std::index_sequence<I...>) {
            ((columns >> I & 1 ? void (spatial::get<I> (m_field) =
                                         std::move (spatial::get<I> (*part)))
                               : void ()),
             ...);
          }(std::make_index_sequence<Bundle::column_count> {});
        else
          m_failed = true;
        if (--m_left == 0 && !m_failed && m_on_ready)
          m_on_ready (m_field);
      }

      std::filesystem::path m_path;
      Bundle m_field;
      std::function<void (const Bundle&)> m_on_ready;
      std::atomic<int> m_left = 0;
      std::atomic<bool> m_failed = false;
    };

    class BinaryWriter {
    public:
      explicit BinaryWriter (const std::filesystem::path& path)
          : m_file (path, std::ios::binary), m_output (m_file) {
        if (!m_output)
          throw std::runtime_error ("can't write world cache: " +
                                    path.string ());
      }

      explicit BinaryWriter (std::ostream& output) : m_output (output) {}
      BinaryWriter (const BinaryWriter&) = delete;
      BinaryWriter& operator= (const BinaryWriter&) = delete;

      template <typename Value>
        requires std::is_trivially_copyable_v<Value>
      void scalar (Value value) {
        m_output.write (reinterpret_cast<const char*> (&value), sizeof (value));
      }

      // A quantity as the number it is in `reference`'s unit, the file's.
      template <mp_units::Quantity Q, mp_units::Reference R>
      void quantity (Q value, R reference) {
        scalar (value.numerical_value_in (get_unit (reference)));
      }

      void bytes (const void* data, std::size_t size) {
        m_output.write (static_cast<const char*> (data),
                        static_cast<std::streamsize> (size));
      }

      template <typename Value>
        requires std::is_trivially_copyable_v<Value>
      void vector (std::span<const Value> values) {
        scalar (static_cast<std::uint64_t> (values.size ()));
        bytes (values.data (), values.size_bytes ());
      }

      void ids (std::span<const terrain::CellIndex> values) {
        static_assert (sizeof (terrain::CellIndex) == sizeof (std::uint32_t) &&
                       std::is_trivially_copyable_v<terrain::CellIndex>);
        vector (values);
      }

      void finish () {
        m_file.close ();
        if (!m_output)
          throw std::runtime_error ("failed while writing world cache");
      }

    private:
      std::ofstream m_file;
      std::ostream& m_output;
    };

    class BinaryReader {
    public:
      explicit BinaryReader (const std::filesystem::path& path)
          : m_file (path, std::ios::binary), m_input (m_file) {}

      explicit BinaryReader (std::istream& input) : m_input (input) {}
      BinaryReader (const BinaryReader&) = delete;
      BinaryReader& operator= (const BinaryReader&) = delete;

      explicit operator bool () const {
        return static_cast<bool> (m_input);
      }

      template <typename Value>
        requires std::is_trivially_copyable_v<Value>
      bool scalar (Value& value) {
        m_input.read (reinterpret_cast<char*> (&value), sizeof (value));
        return static_cast<bool> (m_input);
      }

      // What the writer's quantity wrote: a number in `reference`'s unit,
      // of `value`'s representation.
      template <mp_units::Quantity Q, mp_units::Reference R>
      bool quantity (Q& value, R reference) {
        typename Q::rep number {};
        if (!scalar (number))
          return false;
        value = number * reference;
        return true;
      }

      bool bytes (void* data, std::size_t size) {
        m_input.read (static_cast<char*> (data),
                      static_cast<std::streamsize> (size));
        return static_cast<bool> (m_input);
      }

      bool skip_bytes (std::size_t size) {
        if (size == 0)
          return true;
        if (size > static_cast<std::size_t> (
                     std::numeric_limits<std::streamoff>::max ()))
          return false;
        m_input.seekg (static_cast<std::streamoff> (size), std::ios::cur);
        return static_cast<bool> (m_input);
      }

      template <typename Value>
        requires std::is_trivially_copyable_v<Value>
      bool skip_vector (std::size_t expected_exact, std::size_t max_count) {
        std::uint64_t count = 0;
        if (!scalar (count) || count > max_count ||
            (expected_exact && count != expected_exact))
          return false;
        return skip_bytes (static_cast<std::size_t> (count) * sizeof (Value));
      }

      template <typename Value>
        requires std::is_trivially_copyable_v<Value>
      bool vector (std::vector<Value>& values, std::size_t maximum) {
        std::uint64_t count = 0;
        if (!scalar (count) || count > maximum)
          return false;
        values.resize (static_cast<std::size_t> (count));
        return bytes (values.data (), values.size () * sizeof (Value));
      }

      bool ids (std::vector<terrain::CellIndex>& values, std::size_t maximum) {
        static_assert (sizeof (terrain::CellIndex) == sizeof (std::uint32_t) &&
                       std::is_trivially_copyable_v<terrain::CellIndex>);
        return vector (values, maximum);
      }

    private:
      std::ifstream m_file;
      std::istream& m_input;
    };

    // The units the file keeps each kind of quantity in.
    constexpr auto square_metre = u::m * u::m;
    constexpr auto cubic_metre = u::m * u::m * u::m;
    constexpr auto julian_year = moppe::astronomy::Julian_year;
    constexpr auto slope_ratio = terrain::terrain_slope[mp_units::one];
    constexpr auto proportion_unit = proportion[mp_units::one];

    void write_recipe (BinaryWriter& output,
                       const terrain::WorldRecipe& recipe) {
      output.bytes (CACHE_MAGIC.data (), CACHE_MAGIC.size ());
      output.scalar (STORED_VERSION);
      output.scalar (static_cast<std::uint32_t> (recipe.resolution ()));
      output.scalar (recipe.seed ().value);
      output.scalar (static_cast<std::uint32_t> (recipe.generation_profile ()));
      const auto& evolution = recipe.evolution ();
      for (std::size_t component = 0; component < 3; ++component)
        output.scalar (extent_value (recipe.extent ())[component]);
      output.quantity (recipe.water_datum (), u::m);
      output.quantity (evolution.uplift_duration, julian_year);
      output.quantity (evolution.channel_initiation_area, square_metre);
      output.quantity (evolution.fluvial_transport.runoff_rate,
                       u::m / julian_year);
      output.quantity (evolution.fluvial_transport.concentration_at_unit_slope,
                       mp_units::one);
      output.quantity (evolution.critical_hillslope_gradient, mp_units::one);
      output.quantity (evolution.maximum_hillslope_diffusivity_multiplier,
                       mp_units::one);
    }

    std::optional<spatial_extent_t> read_extent (BinaryReader& input) {
      std::array<meters_t, 3> lanes {};
      for (auto& lane : lanes)
        if (!input.quantity (lane, u::m) || !isfinite (lane) ||
            lane <= 0 * u::m)
          return std::nullopt;
      return spatial_extent_in_metres (Vec3 (meters_value (lanes[0]),
                                             meters_value (lanes[1]),
                                             meters_value (lanes[2])));
    }

    bool read_recipe (BinaryReader& input, const terrain::WorldRecipe& recipe) {
      std::array<char, CACHE_MAGIC.size ()> magic {};
      std::uint32_t version = 0;
      std::uint32_t resolution = 0;
      std::uint32_t seed = 0;
      std::uint32_t profile = 0;
      meters_t water {};
      julian_years_t uplift {};
      square_meters_t channel_initiation_area {};
      meters_per_julian_year_t runoff {};
      terrain::SedimentConcentration concentration_at_unit_slope {};
      proportion_t critical_hillslope_gradient {};
      proportion_t maximum_hillslope_multiplier {};
      if (!input.bytes (magic.data (), magic.size ()) ||
          !input.scalar (version) || !input.scalar (resolution) ||
          !input.scalar (seed) || !input.scalar (profile))
        return false;
      const auto extent = read_extent (input);
      if (!extent)
        return false;
      const auto& evolution = recipe.evolution ();
      return input.quantity (water, u::m) &&
             input.quantity (uplift, julian_year) &&
             input.quantity (channel_initiation_area, square_metre) &&
             input.quantity (runoff, u::m / julian_year) &&
             input.quantity (concentration_at_unit_slope,
                             terrain::sediment_concentration[mp_units::one]) &&
             input.quantity (critical_hillslope_gradient,
                             proportion[mp_units::one]) &&
             input.quantity (maximum_hillslope_multiplier,
                             proportion[mp_units::one]) &&
             magic == CACHE_MAGIC && version == STORED_VERSION &&
             resolution == static_cast<std::uint32_t> (recipe.resolution ()) &&
             seed == recipe.seed ().value &&
             profile ==
               static_cast<std::uint32_t> (recipe.generation_profile ()) &&
             *extent == recipe.extent () && water == recipe.water_datum () &&
             uplift == evolution.uplift_duration &&
             channel_initiation_area == evolution.channel_initiation_area &&
             runoff == evolution.fluvial_transport.runoff_rate &&
             concentration_at_unit_slope ==
               evolution.fluvial_transport.concentration_at_unit_slope &&
             critical_hillslope_gradient ==
               evolution.critical_hillslope_gradient &&
             maximum_hillslope_multiplier ==
               evolution.maximum_hillslope_diffusivity_multiplier;
    }

    void write_flood (BinaryWriter& output, const terrain::FloodField& flood) {
      output.scalar (flood.sea_level);
      output.scalar (static_cast<std::uint8_t> (flood.has_ocean));
      output.vector<std::uint8_t> (flood.ocean);
      output.ids (flood.spill_receiver);
    }

    bool read_flood (BinaryReader& input,
                     terrain::FloodField& flood,
                     std::size_t cells,
                     bool skip_arrays = false) {
      std::uint8_t has_ocean = 0;
      if (!input.scalar (flood.sea_level) || !input.scalar (has_ocean))
        return false;
      flood.has_ocean = has_ocean != 0;
      if (skip_arrays)
        return input.skip_vector<std::uint8_t> (cells, cells) &&
               input.skip_vector<std::uint32_t> (cells, cells);
      if (!input.vector (flood.ocean, cells) ||
          !input.ids (flood.spill_receiver, cells) ||
          flood.ocean.size () != cells || flood.spill_receiver.size () != cells)
        return false;
      return true;
    }

    void write_lakes (BinaryWriter& output, const terrain::LakeCensus& lakes) {
      static_assert (sizeof (terrain::WaterBodyId) == sizeof (std::uint32_t) &&
                     std::is_trivially_copyable_v<terrain::WaterBodyId>);
      output.vector<terrain::WaterBodyId> (lakes.membership ().values ());
      output.scalar (
        static_cast<std::uint64_t> (lakes.water_bodies ().size ()));
      for (const terrain::WaterBody& body : lakes.water_bodies ()) {
        output.scalar (body.id.value);
        output.scalar (
          static_cast<std::uint64_t> (terrain::count_value (body.cells)));
        output.quantity (body.area, square_metre);
        output.quantity (body.maximum_depth, u::m);
        output.quantity (body.mean_depth, u::m);
        output.quantity (body.volume, cubic_metre);
        output.quantity (body.surface_level, u::m);
        output.scalar (static_cast<std::uint8_t> (body.ocean_connected));
        output.scalar (body.outlet_cell.value);
        output.scalar (body.spill_cell.value);
        output.scalar (static_cast<std::uint32_t> (body.classification));
        output.quantity (body.inradius, u::m);
        output.scalar (static_cast<std::uint8_t> (body.channel_like));
      }
    }

    bool read_lakes (BinaryReader& input,
                     terrain::LakeCensus& lakes,
                     std::size_t cells,
                     bool skip_membership = false) {
      std::uint64_t membership_count = 0;
      if (!input.scalar (membership_count) || membership_count != cells)
        return false;
      std::vector<terrain::WaterBodyId> membership;
      if (skip_membership) {
        if (!input.skip_bytes (cells * sizeof (std::uint32_t)))
          return false;
      } else {
        static_assert (sizeof (terrain::WaterBodyId) ==
                         sizeof (std::uint32_t) &&
                       std::is_trivially_copyable_v<terrain::WaterBodyId>);
        membership.resize (cells);
        if (!input.bytes (membership.data (),
                          cells * sizeof (terrain::WaterBodyId)))
          return false;
      }
      std::uint64_t body_count = 0;
      if (!input.scalar (body_count) || body_count > cells)
        return false;
      std::vector<terrain::WaterBody> bodies;
      bodies.reserve (static_cast<std::size_t> (body_count));
      for (std::uint64_t index = 0; index < body_count; ++index) {
        std::uint32_t id = 0;
        std::uint64_t count = 0;
        square_meters_t area {};
        meters_t maximum_depth {}, mean_depth {}, surface_level {}, inradius {};
        cubic_meters_t volume {};
        std::uint8_t ocean = 0, channel_like = 0;
        std::uint32_t outlet = 0, spill = 0, classification = 0;
        if (!input.scalar (id) || !input.scalar (count) ||
            !input.quantity (area, square_metre) ||
            !input.quantity (maximum_depth, u::m) ||
            !input.quantity (mean_depth, u::m) ||
            !input.quantity (volume, cubic_metre) ||
            !input.quantity (surface_level, u::m) || !input.scalar (ocean) ||
            !input.scalar (outlet) || !input.scalar (spill) ||
            !input.scalar (classification) ||
            !input.quantity (inradius, u::m) || !input.scalar (channel_like) ||
            count > cells ||
            classification >
              static_cast<std::uint32_t> (terrain::WaterBodyClass::Sea))
          return false;
        bodies.push_back (
          { .id = terrain::WaterBodyId { id },
            .cells = terrain::cell_count (count),
            .area = area,
            .maximum_depth = maximum_depth,
            .mean_depth = mean_depth,
            .volume = volume,
            .surface_level = surface_level,
            .ocean_connected = ocean != 0,
            .outlet_cell = terrain::CellIndex { outlet },
            .spill_cell = terrain::CellIndex { spill },
            .classification =
              static_cast<terrain::WaterBodyClass> (classification),
            .inradius = inradius,
            .channel_like = channel_like != 0 });
      }
      lakes = terrain::LakeCensus (std::move (membership), std::move (bodies));
      return true;
    }

    void write_rivers (BinaryWriter& output,
                       const terrain::RiverNetwork& rivers) {
      output.quantity (rivers.minimum_area, square_metre);
      output.quantity (rivers.waterfall_parameters.minimum_drop, u::m);
      output.quantity (rivers.waterfall_parameters.minimum_slope, slope_ratio);
      output.scalar (static_cast<std::uint64_t> (
        terrain::count_value (rivers.waterfall_parameters.separation_cells)));
      output.scalar (static_cast<std::uint64_t> (rivers.reaches.size ()));
      for (const terrain::RiverReach& reach : rivers.reaches) {
        output.scalar (reach.id.value);
        output.ids (reach.cells);
        output.scalar (reach.upstream_body.value);
        output.scalar (reach.downstream_body.value);
        output.scalar (static_cast<std::uint8_t> (reach.downstream_ocean));
        output.scalar (reach.downstream_reach.value);
        output.quantity (reach.upstream_area, square_metre);
        output.quantity (reach.downstream_area, square_metre);
        output.quantity (reach.maximum_slope, slope_ratio);
        output.quantity (reach.alignment.length, u::m);
        output.scalar (
          static_cast<std::uint64_t> (reach.alignment.points.size ()));
        for (const terrain::RiverAlignmentPoint& point :
             reach.alignment.points) {
          output.quantity (x_of (point.place), u::m);
          output.quantity (z_of (point.place), u::m);
          output.quantity (point.distance, u::m);
          output.quantity (point.flow_distance, u::m);
          output.quantity (point.contributing_area, square_metre);
          output.quantity (point.slope, slope_ratio);
          output.quantity (point.waterfall, proportion_unit);
          output.quantity (point.standing_water, proportion_unit);
          output.quantity (point.water_level.delta_from_zero (), u::m);
          output.quantity (point.pooled, proportion_unit);
        }
      }
      output.scalar (static_cast<std::uint64_t> (rivers.waterfalls.size ()));
      for (const terrain::Waterfall& waterfall : rivers.waterfalls) {
        output.scalar (waterfall.reach_id.value);
        output.scalar (waterfall.lip_cell.value);
        output.scalar (waterfall.foot_cell.value);
        output.quantity (waterfall.drop, u::m);
        output.quantity (waterfall.horizontal_distance, u::m);
        output.quantity (waterfall.slope, slope_ratio);
        output.quantity (waterfall.contributing_area, square_metre);
      }
      output.vector<std::uint8_t> (rivers.body_traversed);
    }

    bool read_rivers (BinaryReader& input,
                      terrain::RiverNetwork& rivers,
                      std::size_t cells,
                      std::size_t bodies) {
      std::uint64_t separation = 0, reach_count = 0;
      if (!input.quantity (rivers.minimum_area, square_metre) ||
          !input.quantity (rivers.waterfall_parameters.minimum_drop, u::m) ||
          !input.quantity (rivers.waterfall_parameters.minimum_slope,
                           slope_ratio) ||
          !input.scalar (separation) || !input.scalar (reach_count) ||
          reach_count > cells)
        return false;
      rivers.waterfall_parameters.separation_cells =
        terrain::separation_cell_count (separation);
      rivers.reaches.reserve (static_cast<std::size_t> (reach_count));
      for (std::uint64_t index = 0; index < reach_count; ++index) {
        terrain::RiverReach reach;
        std::uint8_t downstream_ocean = 0;
        std::uint64_t point_count = 0;
        if (!input.scalar (reach.id.value) || !input.ids (reach.cells, cells) ||
            !input.scalar (reach.upstream_body.value) ||
            !input.scalar (reach.downstream_body.value) ||
            !input.scalar (downstream_ocean) ||
            !input.scalar (reach.downstream_reach.value) ||
            !input.quantity (reach.upstream_area, square_metre) ||
            !input.quantity (reach.downstream_area, square_metre) ||
            !input.quantity (reach.maximum_slope, slope_ratio) ||
            !input.quantity (reach.alignment.length, u::m) ||
            !input.scalar (point_count) || point_count > cells * 8)
          return false;
        reach.downstream_ocean = downstream_ocean != 0;
        reach.alignment.points.resize (static_cast<std::size_t> (point_count));
        for (terrain::RiverAlignmentPoint& point : reach.alignment.points) {
          meters_t x, z, water_level;
          if (!input.quantity (x, u::m) || !input.quantity (z, u::m) ||
              !input.quantity (point.distance, u::m) ||
              !input.quantity (point.flow_distance, u::m) ||
              !input.quantity (point.contributing_area, square_metre) ||
              !input.quantity (point.slope, slope_ratio) ||
              !input.quantity (point.waterfall, proportion_unit) ||
              !input.quantity (point.standing_water, proportion_unit) ||
              !input.quantity (water_level, u::m) ||
              !input.quantity (point.pooled, proportion_unit))
            return false;
          point.place = plan_position (x, z);
          point.water_level = terrain::surface_elevation_point (water_level);
        }
        rivers.reaches.push_back (std::move (reach));
      }
      std::uint64_t waterfall_count = 0;
      if (!input.scalar (waterfall_count) || waterfall_count > cells)
        return false;
      rivers.waterfalls.resize (static_cast<std::size_t> (waterfall_count));
      for (terrain::Waterfall& waterfall : rivers.waterfalls) {
        if (!input.scalar (waterfall.reach_id.value) ||
            !input.scalar (waterfall.lip_cell.value) ||
            !input.scalar (waterfall.foot_cell.value) ||
            !input.quantity (waterfall.drop, u::m) ||
            !input.quantity (waterfall.horizontal_distance, u::m) ||
            !input.quantity (waterfall.slope, slope_ratio) ||
            !input.quantity (waterfall.contributing_area, square_metre))
          return false;
      }
      return input.vector (rivers.body_traversed, bodies) &&
             rivers.body_traversed.size () == bodies;
    }

    void write_trail_plan (BinaryWriter& output,
                           const terrain::TrailPlan& plan,
                           const terrain::TrailAlignment& alignment) {
      output.scalar (plan.home_base.value);
      output.scalar (plan.scenic_focus.value);
      output.ids (plan.control_sites);
      output.ids (plan.circuit);
      output.quantity (alignment.length, u::m);
      output.vector<plan_position_t> (alignment.points);
    }

    void write_trails (BinaryWriter& output,
                       const terrain::TrailNetwork& trails) {
      write_trail_plan (output, trails.plan, trails.alignment);
      output.quantity (trails.formed_width, u::m);
      // Each change is stored as its float metres.
      static_assert (sizeof (terrain::ElevationChange) == sizeof (float));
      output.vector<terrain::ElevationChange> (trails.earthwork_delta);
    }

    // Roads are stored as they were before their types: a point two
    // floats (x, z), a height one float, a culvert (point, invert,
    // diameter) twelve bytes, and ages the years as floats.
    static_assert (sizeof (plan_position_t) == 2 * sizeof (float) &&
                   std::is_trivially_copyable_v<plan_position_t>);
    static_assert (sizeof (age_t) == sizeof (float) &&
                   std::is_trivially_copyable_v<age_t>);
    static_assert (sizeof (terrain::SurfaceElevation) == sizeof (float) &&
                   std::is_trivially_copyable_v<terrain::SurfaceElevation>);
    static_assert (sizeof (terrain::RoadCulvert) == 12 &&
                   offsetof (terrain::RoadCulvert, invert) == 4 &&
                   offsetof (terrain::RoadCulvert, diameter) == 8 &&
                   std::is_trivially_copyable_v<terrain::RoadCulvert>);

    void write_roads (BinaryWriter& output, const terrain::RoadNetwork& roads) {
      output.scalar (static_cast<std::uint64_t> (roads.places.size ()));
      for (const terrain::RoadPlace& place : roads.places) {
        output.scalar (static_cast<std::uint32_t> (place.kind));
        output.scalar (place.at);
        output.scalar (place.height);
        output.scalar (place.founded);
        output.scalar (place.abandoned);
      }
      output.scalar (static_cast<std::uint64_t> (roads.roads.size ()));
      for (const terrain::Road& road : roads.roads) {
        output.scalar (static_cast<std::uint32_t> (road.kind));
        output.scalar (static_cast<std::uint32_t> (road.tier));
        output.scalar (road.traffic);
        output.scalar (road.age);
        output.scalar (road.abandoned);
        output.scalar (static_cast<std::uint32_t> (road.loop));
        output.vector<plan_position_t> (road.points);
        output.vector<terrain::SurfaceElevation> (road.heights);
        output.vector<grade_t> (road.outslope);
        output.vector<terrain::RoadBridge> (road.bridges);
        output.vector<terrain::RoadTunnel> (road.tunnels);
        output.vector<terrain::RoadCulvert> (road.culverts);
      }
      output.scalar (static_cast<std::uint64_t> (roads.sightlines.size ()));
      for (const auto& [a, b] : roads.sightlines) {
        output.scalar (static_cast<std::uint64_t> (a));
        output.scalar (static_cast<std::uint64_t> (b));
      }
    }

    bool read_roads (BinaryReader& input,
                     terrain::RoadNetwork& roads,
                     std::size_t cells) {
      std::uint64_t count = 0;
      if (!input.scalar (count) || count > cells)
        return false;
      roads.places.resize (static_cast<std::size_t> (count));
      for (terrain::RoadPlace& place : roads.places) {
        std::uint32_t kind = 0;
        if (!input.scalar (kind) ||
            kind > static_cast<std::uint32_t> (
                     terrain::RoadPlace::Kind::Sanctuary) ||
            !input.scalar (place.at) || !input.scalar (place.height) ||
            !input.scalar (place.founded) || !input.scalar (place.abandoned))
          return false;
        place.kind = static_cast<terrain::RoadPlace::Kind> (kind);
      }
      if (!input.scalar (count) || count > cells)
        return false;
      roads.roads.resize (static_cast<std::size_t> (count));
      for (terrain::Road& road : roads.roads) {
        std::uint32_t kind = 0, tier = 0, loop = 0;
        if (!input.scalar (kind) ||
            kind > static_cast<std::uint32_t> (terrain::Road::Kind::Footpath) ||
            !input.scalar (tier) ||
            tier > static_cast<std::uint32_t> (terrain::WayTier::Count) ||
            !input.scalar (road.traffic) || !input.scalar (road.age) ||
            !input.scalar (road.abandoned) || !input.scalar (loop) ||
            loop > 1 || !input.vector (road.points, cells) ||
            !input.vector (road.heights, cells) ||
            (!road.heights.empty () &&
             road.heights.size () != road.points.size ()) ||
            !input.vector (road.outslope, cells) ||
            (!road.outslope.empty () &&
             road.outslope.size () != road.heights.size ()) ||
            !input.vector (road.bridges, cells) ||
            !input.vector (road.tunnels, cells) ||
            !input.vector (road.culverts, cells))
          return false;
        for (const terrain::RoadCulvert& culvert : road.culverts)
          if (culvert.at >= road.points.size ())
            return false;
        for (const terrain::RoadBridge& bridge : road.bridges)
          if (bridge.first > bridge.last || bridge.last >= road.points.size ())
            return false;
        for (const terrain::RoadTunnel& tunnel : road.tunnels)
          if (tunnel.first >= tunnel.last || tunnel.last >= road.points.size ())
            return false;
        road.kind = static_cast<terrain::Road::Kind> (kind);
        road.tier = static_cast<terrain::WayTier> (tier);
        road.loop = loop != 0;
      }
      if (!input.scalar (count) || count > cells)
        return false;
      roads.sightlines.resize (static_cast<std::size_t> (count));
      for (auto& [a, b] : roads.sightlines) {
        std::uint64_t first = 0, second = 0;
        if (!input.scalar (first) || !input.scalar (second) ||
            first >= roads.places.size () || second >= roads.places.size ())
          return false;
        a = static_cast<std::size_t> (first);
        b = static_cast<std::size_t> (second);
      }
      return true;
    }

    constexpr std::array<char, 8> ROUTE_GRAPH_MAGIC { 'M', 'O', 'P', 'R',
                                                      'G', '0', '0', '1' };

    void write_route_graph (BinaryWriter& out,
                            const terrain::RouteGraph& graph) {
      out.bytes (ROUTE_GRAPH_MAGIC.data (), ROUTE_GRAPH_MAGIC.size ());
      out.scalar (plan_value (graph.period).x ());
      out.scalar (plan_value (graph.period).z ());

      out.scalar (static_cast<std::uint64_t> (graph.places.size ()));
      for (const terrain::RoutePlace& p : graph.places) {
        out.scalar (static_cast<std::uint8_t> (p.kind));
        out.scalar (static_cast<std::uint8_t> (p.scale));
        out.scalar (static_cast<std::uint8_t> (p.has_facing ? 1 : 0));
        out.scalar (static_cast<std::uint8_t> (p.emergent ? 1 : 0));
        out.scalar (p.at);
        out.scalar (p.height);
        out.scalar (plan_value (p.facing).x ());
        out.scalar (plan_value (p.facing).z ());
        out.scalar (p.attraction.numerical_value_in (mp_units::one));
        out.scalar (p.regard.numerical_value_in (mp_units::one));
        out.scalar (p.founded);
        out.scalar (p.abandoned);
        out.scalar (p.node);
      }

      out.scalar (static_cast<std::uint64_t> (graph.nodes.size ()));
      for (const terrain::RouteNode& n : graph.nodes) {
        out.scalar (static_cast<std::uint32_t> (n.kind));
        out.scalar (n.at);
        out.scalar (n.height);
        out.scalar (n.place);
      }

      out.scalar (graph.circuit_ways);
      out.scalar (static_cast<std::uint64_t> (graph.ways.size ()));
      for (const terrain::RouteWay& w : graph.ways) {
        out.scalar (w.from);
        out.scalar (w.to);
        out.scalar (static_cast<std::uint8_t> (w.tier));
        out.scalar (static_cast<std::uint8_t> (w.loop ? 1 : 0));
        out.scalar (w.flux.numerical_value_in (mp_units::one));
        out.scalar (w.age);
        out.scalar (w.abandoned);
        out.scalar (meters_value (w.length));
        out.scalar (w.mean_grade.numerical_value_in (mp_units::one));
        out.scalar (w.max_grade.numerical_value_in (mp_units::one));
        out.scalar (w.half_rule_compliance.numerical_value_in (mp_units::one));
        out.scalar (w.switchbacks);
        out.vector<plan_position_t> (w.points);
        out.vector<terrain::SurfaceElevation> (w.heights);
      }

      out.scalar (static_cast<std::uint64_t> (graph.sightlines.size ()));
      for (const auto& [a, b] : graph.sightlines) {
        out.scalar (a);
        out.scalar (b);
      }
    }

    void write_route_graph (const std::filesystem::path& path,
                            const terrain::RouteGraph& graph) {
      BinaryWriter out (path);
      write_route_graph (out, graph);
      out.finish ();
    }

    bool read_route_graph (BinaryReader& in,
                           terrain::RouteGraph& graph,
                           std::size_t cells) {
      std::array<char, ROUTE_GRAPH_MAGIC.size ()> magic {};
      if (!in.bytes (magic.data (), magic.size ()) ||
          magic != ROUTE_GRAPH_MAGIC)
        return false;
      meters_t px {}, pz {};
      if (!in.quantity (px, u::m) || !in.quantity (pz, u::m) ||
          !isfinite (px) || !isfinite (pz) || px < 0 * u::m || pz < 0 * u::m)
        return false;
      graph.period = plan_extent (px, pz);

      std::uint64_t count = 0;
      if (!in.scalar (count) || count > cells)
        return false;
      graph.places.resize (static_cast<std::size_t> (count));
      for (terrain::RoutePlace& p : graph.places) {
        std::uint8_t kind = 0, scale = 0, has_facing = 0, emergent = 0;
        magnitude_t fx {}, fz {};
        scale_factor_t att {}, reg {};
        if (!in.scalar (kind) ||
            kind >= static_cast<std::uint8_t> (terrain::PlaceKind::Count) ||
            !in.scalar (scale) ||
            scale > static_cast<std::uint8_t> (terrain::PlaceScale::Micro) ||
            !in.scalar (has_facing) || has_facing > 1 ||
            !in.scalar (emergent) || emergent > 1 || !in.scalar (p.at) ||
            !in.scalar (p.height) || !in.quantity (fx, mp_units::one) ||
            !in.quantity (fz, mp_units::one) ||
            !in.quantity (att, scale_factor[mp_units::one]) ||
            !in.quantity (reg, scale_factor[mp_units::one]) ||
            !in.scalar (p.founded) || !in.scalar (p.abandoned) ||
            !in.scalar (p.node))
          return false;
        p.kind = static_cast<terrain::PlaceKind> (kind);
        p.scale = static_cast<terrain::PlaceScale> (scale);
        p.has_facing = has_facing != 0;
        p.emergent = emergent != 0;
        p.facing = plan_unit_direction (
          Vec2 (fx.numerical_value_in (one), fz.numerical_value_in (one)));
        p.attraction = att;
        p.regard = reg;
      }

      if (!in.scalar (count) || count > cells)
        return false;
      graph.nodes.resize (static_cast<std::size_t> (count));
      for (terrain::RouteNode& n : graph.nodes) {
        std::uint32_t kind = 0;
        if (!in.scalar (kind) ||
            kind >
              static_cast<std::uint32_t> (terrain::RouteNodeKind::Bridgehead) ||
            !in.scalar (n.at) || !in.scalar (n.height) ||
            !in.scalar (n.place) ||
            (n.place != terrain::no_route_place &&
             n.place >= graph.places.size ()))
          return false;
        n.kind = static_cast<terrain::RouteNodeKind> (kind);
      }
      for (const terrain::RoutePlace& p : graph.places)
        if (p.node != terrain::no_route_node && p.node >= graph.nodes.size ())
          return false;

      if (!in.scalar (graph.circuit_ways) || !in.scalar (count) ||
          count > cells || graph.circuit_ways > count)
        return false;
      graph.ways.resize (static_cast<std::size_t> (count));
      for (terrain::RouteWay& w : graph.ways) {
        std::uint8_t tier = 0, loop = 0;
        if (!in.scalar (w.from) || !in.scalar (w.to) ||
            (w.from != terrain::no_route_node &&
             w.from >= graph.nodes.size ()) ||
            (w.to != terrain::no_route_node && w.to >= graph.nodes.size ()) ||
            !in.scalar (tier) ||
            tier >= static_cast<std::uint8_t> (terrain::WayTier::Count) ||
            !in.scalar (loop) || loop > 1 ||
            !in.quantity (w.flux, scale_factor[mp_units::one]) ||
            !in.scalar (w.age) || !in.scalar (w.abandoned) ||
            !in.quantity (w.length, u::m) ||
            !in.quantity (w.mean_grade, grade[mp_units::one]) ||
            !in.quantity (w.max_grade, grade[mp_units::one]) ||
            !in.quantity (w.half_rule_compliance, proportion[mp_units::one]) ||
            !in.scalar (w.switchbacks) || !in.vector (w.points, cells) ||
            !in.vector (w.heights, cells) ||
            (!w.heights.empty () && w.heights.size () != w.points.size ()))
          return false;
        w.tier = static_cast<terrain::WayTier> (tier);
        w.loop = loop != 0;
      }

      for (std::size_t i = 0; i < graph.circuit_ways; ++i) {
        const auto& arc = graph.ways[i];
        if (arc.tier != terrain::WayTier::Highway || arc.points.size () < 2 ||
            arc.heights.empty () || arc.from == terrain::no_route_node ||
            arc.to != graph.ways[(i + 1) % graph.circuit_ways].from)
          return false;
      }

      if (!in.scalar (count) || count > cells)
        return false;
      graph.sightlines.resize (static_cast<std::size_t> (count));
      for (auto& [a, b] : graph.sightlines) {
        if (!in.scalar (a) || !in.scalar (b) || a >= graph.places.size () ||
            b >= graph.places.size ())
          return false;
      }
      graph.rebuild_incidence ();
      return true;
    }

    bool read_route_graph (const std::filesystem::path& path,
                           terrain::RouteGraph& graph,
                           std::size_t cells) {
      BinaryReader in (path);
      return in && read_route_graph (in, graph, cells);
    }

    bool read_trail_plan (BinaryReader& input,
                          terrain::TrailPlan& plan,
                          terrain::TrailAlignment& alignment,
                          std::size_t cells) {
      return input.scalar (plan.home_base.value) &&
             input.scalar (plan.scenic_focus.value) &&
             input.ids (plan.control_sites, cells) &&
             input.ids (plan.circuit, cells) &&
             input.quantity (alignment.length, u::m) &&
             input.vector (alignment.points, cells * 8);
    }

    bool read_trails (BinaryReader& input,
                      terrain::TrailNetwork& trails,
                      std::size_t cells,
                      bool skip_earthwork = false) {
      if (!read_trail_plan (input, trails.plan, trails.alignment, cells))
        return false;
      if (!input.quantity (trails.formed_width, u::m))
        return false;
      if (skip_earthwork)
        return input.skip_vector<terrain::ElevationChange> (cells, cells);
      return input.vector (trails.earthwork_delta, cells) &&
             trails.earthwork_delta.size () == cells;
    }

    // Runs independent cache I/O tasks across worker threads using dynamic
    // work-stealing (largest tasks first) and rethrows the first worker
    // exception once all threads have joined so files::StagingDirectory can
    // clean up.
    void run_tasks_parallel (std::span<const std::function<void ()>> tasks) {
      if (tasks.empty ())
        return;
      std::atomic<std::size_t> next { 0 };
      std::atomic<bool> failed { false };
      std::mutex error_mutex;
      std::exception_ptr first_error;
      parallel_for (tasks.size (), 1, [&] (std::size_t, std::size_t) {
        while (!failed.load (std::memory_order_relaxed)) {
          const std::size_t index =
            next.fetch_add (1, std::memory_order_relaxed);
          if (index >= tasks.size ())
            return;
          try {
            tasks[index]();
          } catch (...) {
            failed.store (true, std::memory_order_relaxed);
            const std::lock_guard<std::mutex> lock (error_mutex);
            if (!first_error)
              first_error = std::current_exception ();
            return;
          }
        }
      });
      if (first_error)
        std::rethrow_exception (first_error);
    }
  }

  namespace {
    constexpr std::array<char, 8> survey_magic { 'M', 'O', 'P', 'S',
                                                 'U', 'R', '0', '1' };
    constexpr std::size_t survey_limit = 64 * 1024 * 1024;

    // Fingerprint the four persisted columns. The derived normals and
    // snow are rebuilt locally. A seed alone cannot distinguish edited land.
    std::uint64_t survey_input (const map::SurfaceGeometry& land) {
      return RasterCache::digest (std::array {
        RasterCache::digest (spatial::get<terrain::surface_elevation> (land)),
        RasterCache::digest (spatial::get<terrain::sediment_thickness> (land)),
        RasterCache::digest (spatial::get<map::eroded_surface_material> (land)),
        RasterCache::digest (
          spatial::get<map::deposited_surface_material> (land)) });
    }

    bool fits_land (const RouteSurvey& survey,
                    const terrain::TerrainDomain& domain) {
      const auto cell = [&] (terrain::CellIndex site) {
        return site.value < domain.size ();
      };
      // Paths may cross the seam and use an unwrapped chart. Reject
      // nonfinite or wildly out of range positions before rasterization.
      const auto point = [&] (const plan_position_t& at) {
        return abs (x_of (at)) <= 8 * domain.period_x () &&
               abs (z_of (at)) <= 8 * domain.period_z ();
      };
      const auto height = [] (terrain::SurfaceElevation value) {
        return std::isfinite (terrain::surface_elevation_value (value));
      };
      const auto& trail = survey.trail;
      const auto& graph = survey.routes;
      if (graph.period !=
            plan_extent (domain.period_x (), domain.period_z ()) ||
          !cell (trail.home_base) ||
          (trail.scenic_focus != terrain::no_cell &&
           !cell (trail.scenic_focus)) ||
          !std::ranges::all_of (trail.control_sites, cell) ||
          !std::ranges::all_of (trail.circuit, cell) ||
          !isfinite (survey.alignment.length) ||
          !std::ranges::all_of (survey.alignment.points, point))
        return false;
      for (const auto& place : graph.places)
        if (!point (place.at) || !height (place.height))
          return false;
      for (const auto& node : graph.nodes)
        if (!point (node.at) || !height (node.height))
          return false;
      for (const auto& way : graph.ways)
        if (!isfinite (way.length) ||
            !std::ranges::all_of (way.points, point) ||
            !std::ranges::all_of (way.heights, height))
          return false;
      return true;
    }
  }

  void save_route_survey (const std::string& path,
                          const terrain::WorldRecipe& recipe,
                          const map::SurfaceGeometry& land,
                          const RouteSurvey& survey) {
    if (!fits_land (survey, land.domain ()))
      throw std::invalid_argument ("route survey does not fit its land");
    std::ostringstream stream (std::ios::binary);
    BinaryWriter out (stream);
    write_recipe (out, recipe);
    out.scalar (survey_input (land));
    write_trail_plan (out, survey.trail, survey.alignment);
    write_route_graph (out, survey.routes);
    if (!stream)
      throw std::runtime_error ("cannot encode route survey");
    const auto body = std::move (stream).str ();
    if (body.size () > survey_limit)
      throw std::runtime_error ("route survey too large");
    files::StagingDirectory stage (path);
    const auto temporary = stage.path () / "routes";
    BinaryWriter file (temporary);
    file.bytes (survey_magic.data (), survey_magic.size ());
    file.scalar (RasterCache::digest (body));
    file.bytes (body.data (), body.size ());
    file.finish ();
    std::filesystem::rename (temporary, path);
  }

  std::optional<RouteSurvey>
  try_load_route_survey (const std::string& path,
                         const terrain::WorldRecipe& recipe,
                         const map::SurfaceGeometry& land) {
    // Check the whole file before following any of the variable lengths.
    std::error_code error;
    const auto bytes = std::filesystem::file_size (path, error);
    constexpr auto header = survey_magic.size () + sizeof (std::uint64_t);
    if (error || bytes <= header || bytes - header > survey_limit)
      return std::nullopt;
    BinaryReader file (path);
    std::array<char, survey_magic.size ()> magic {};
    std::uint64_t checksum = 0;
    if (!file.bytes (magic.data (), magic.size ()) || magic != survey_magic ||
        !file.scalar (checksum))
      return std::nullopt;
    std::string body (static_cast<std::size_t> (bytes - header), '\0');
    if (!file.bytes (body.data (), body.size ()) ||
        RasterCache::digest (body) != checksum)
      return std::nullopt;
    std::istringstream stream (std::move (body), std::ios::binary);
    BinaryReader in (stream);
    std::uint64_t key = 0;
    RouteSurvey survey;
    const auto cells = land.domain ().size ();
    if (!read_recipe (in, recipe) || !in.scalar (key) ||
        key != survey_input (land) ||
        !read_trail_plan (in, survey.trail, survey.alignment, cells) ||
        !read_route_graph (in, survey.routes, cells) ||
        stream.peek () != std::char_traits<char>::eof () ||
        !fits_land (survey, land.domain ()))
      return std::nullopt;
    return survey;
  }

  void
  prune_default_world_cache (const std::filesystem::directory_entry& entry) {
    constexpr std::string_view prefix = "world-default-v";
    const auto filename = entry.path ().filename ().string ();
    std::string_view name = filename;
    if (!name.starts_with (prefix))
      return;
    name.remove_prefix (prefix.size ());
    const auto dash = name.find ('-');
    if (dash == name.npos)
      return;

    // An older checkout must leave a newer build's worlds alone.
    std::uint32_t version = 0;
    const auto end = name.data () + dash;
    const auto parsed = std::from_chars (name.data (), end, version);
    if (parsed.ec != std::errc {} || parsed.ptr != end ||
        version >= STORED_VERSION)
      return;

    // Only retire known cache directories, including local GPU variants.
    for (const std::string_view flag :
         { ".nosculpt", ".nochannels", ".noglacial" })
      if (name.ends_with (flag))
        name.remove_suffix (flag.size ());
    if (!name.ends_with (".world") && !name.ends_with (".world.gpu-v2") &&
        !name.ends_with (".world.metal-v2") &&
        !name.ends_with (".world.metal-v1"))
      return;
    std::error_code error;
    if (std::filesystem::is_directory (entry.symlink_status (error)) &&
        std::filesystem::is_regular_file (entry.path () / "topology.bin",
                                          error))
      std::filesystem::remove_all (entry.path (), error);
  }

  std::string world_cache_name (const terrain::WorldRecipe& recipe,
                                const WorldCacheConfig& config) {
    if (config.mode == WorldCacheMode::Disabled)
      return {};
    const std::string cache_namespace =
      config.key.empty () ? "default" : "key-" + config.key;
#ifdef _WIN32
    // Allow room for the player's LocalAppData path, the backend suffix
    // and files inside the folder. The land's short key covers the same
    // knobs. We still validate the full recipe in topology.bin on read.
    const auto key =
      std::filesystem::path (land_file_name (recipe)).stem ().string ();
#else
    const auto key = recipe_cache_identity (recipe);
#endif
    const terrain::TerrainDomain domain (
      recipe.resolution (), recipe.resolution (), recipe.extent ());
    const auto policy =
      terrain::uses_default_route_policy (domain)
        ? ""
        : (terrain::wants_convivial_route_graph (domain) ? "-network"
                                                         : "-local");
    return "world-" + cache_namespace + "-v" + std::to_string (STORED_VERSION) +
           '-' + key + policy + ".world";
  }

  std::unique_ptr<GeneratedWorld>
  try_load_world_cache (WorldParams params,
                        terrain::WorldRecipe recipe,
                        const std::string& directory,
                        WorldCacheLoadMode load_mode,
                        const SurfaceRead& on_surface) {
    const bool play_only = load_mode == WorldCacheLoadMode::Play;
    const terrain::TerrainDomain domain (
      recipe.resolution (), recipe.resolution (), recipe.extent ());
    const std::size_t cells = domain.size ();
    BinaryReader topology (file_in (directory, "topology.bin"));
    if (!topology || !read_recipe (topology, recipe))
      return {};

    // Past a matching header, a rejection means a damaged or incompatible
    // cache rather than another world, so it says which part failed.
    const auto rejected = [&directory] (const char* part) {
      std::cerr << "moppe: world cache " << directory << ": " << part
                << " did not validate" << std::endl;
      return std::unique_ptr<GeneratedWorld> {};
    };
    log_memory_phase ("cache.start");
    // In Play mode, activation never reads sediment or erosion/deposition
    // history from surface.arrows, so skip allocating those 3 columns.
    constexpr std::uint64_t play_surface_mask =
      mask_without<map::SurfaceGeometry,
                   terrain::sediment_thickness,
                   map::eroded_surface_material,
                   map::deposited_surface_material> ();
    // Play activation packs tree_habitat and species abundances into compact
    // CoverGrids for tile-local forest streaming, so only soil_wetness is
    // skipped here.
    constexpr std::uint64_t play_readings_mask =
      mask_without<map::SurfaceReadings, terrain::soil_wetness> ();

    const std::uint32_t forest_seed = recipe.seed ().value ^ 0xa34c91e5U;
    const std::string forest_path =
      file_in (directory, "forest-plan.bin").string ();

    static_assert (alignof (std::optional<ForestPlan>) >= alignof (ForestPlan));
    std::optional<ForestPlan> forest;
    std::optional<terrain::FloodSurface> flood_surface;
    std::optional<terrain::DrainageReadings> drainage_readings;
    FieldRead<map::SurfaceGeometry> surface_read (
      file_in (directory, "surface.arrows"), domain);
    FieldRead<map::SurfaceReadings> readings_read (
      file_in (directory, "readings.arrows"), domain);
    FieldRead<terrain::WaterSheets> water_read (
      file_in (directory, "water.arrows"), domain);
    std::optional<terrain::TrailUseMap> trail_use;

    terrain::FloodField flood {
      .surface = terrain::FloodSurface::unallocated (domain),
    };
    terrain::DrainageGraph drainage {
      .readings = terrain::DrainageReadings::unallocated (domain),
    };
    terrain::TrailNetwork trails {
      .domain = domain,
      .use = terrain::TrailUseMap::unallocated (domain),
    };
    terrain::LakeCensus lakes;
    terrain::RiverNetwork rivers;
    terrain::RoadNetwork roads;
    terrain::RouteGraph route_graph;
    bool topology_ok = false;
    bool roads_ok = false;
    bool route_graph_ok = false;

    const auto read_drainage = [&] () {
      if (play_only)
        return topology.skip_vector<std::uint32_t> (cells, cells);
      return topology.ids (drainage.receiver, cells) &&
             drainage.receiver.size () == cells;
    };

    // The dynamic queue balances the load best when what cannot be split
    // starts first.
    std::vector<std::function<void ()>> load_tasks;
    load_tasks.emplace_back ([&] {
      topology_ok =
        read_flood (topology, flood, cells, play_only) &&
        read_lakes (topology, lakes, cells, play_only) && read_drainage () &&
        read_rivers (topology, rivers, cells, lakes.domain ().size ()) &&
        read_trails (topology, trails, cells, play_only);
      if (topology_ok)
        roads_ok = read_roads (topology, roads, cells);
    });
    load_tasks.emplace_back ([&] {
      const std::filesystem::path rg_path =
        file_in (directory, "route-graph.bin");
      std::error_code rg_ec;
      if (std::filesystem::is_regular_file (rg_path, rg_ec) && !rg_ec)
        route_graph_ok = read_route_graph (rg_path, route_graph, cells);
      else
        route_graph_ok = true;
    });
    const bool load_coarse_drainage =
      play_only && terrain::wants_fine_terrain_refinement (domain);
    if (!play_only) {
      load_tasks.emplace_back ([&] {
        flood_surface = read_field<terrain::FloodSurface> (
          file_in (directory, "flood.arrows"), domain);
      });
      load_tasks.emplace_back ([&] {
        drainage_readings = read_field<terrain::DrainageReadings> (
          file_in (directory, "drainage.arrows"), domain);
      });
      load_tasks.emplace_back ([&] {
        trail_use = read_field<terrain::TrailUseMap> (
          file_in (directory, "trail-use.arrows"), domain);
      });
    } else if (load_coarse_drainage) {
      load_tasks.emplace_back ([&] {
        constexpr std::uint64_t area_only_mask =
          std::uint64_t { 1 }
          << terrain::DrainageReadings::spec_index<terrain::contributing_area>;
        drainage_readings = read_field<terrain::DrainageReadings> (
          file_in (directory, "drainage.arrows"), domain, area_only_mask);
      });
    }
    if (!play_only) {
      load_tasks.emplace_back ([&] {
        forest = try_load_forest_plan (
          forest_path, forest_seed, forest_period (domain));
      });
    }
    surface_read.plan (load_tasks,
                       play_only ? play_surface_mask : ~std::uint64_t { 0 },
                       on_surface);
    readings_read.plan (load_tasks,
                        play_only ? play_readings_mask : ~std::uint64_t { 0 });
    water_read.plan (load_tasks);
    run_tasks_parallel (load_tasks);

    auto surface = surface_read.take ();
    auto readings = readings_read.take ();
    auto water = water_read.take ();
    if (!surface)
      return rejected ("surface.arrows");
    log_memory_phase ("cache.surface");

    if (!play_only) {
      if (!flood_surface)
        return rejected ("flood.arrows");
      flood.surface = std::move (*flood_surface);
      log_memory_phase ("cache.flood");
      if (!drainage_readings)
        return rejected ("drainage.arrows");
      drainage.readings = std::move (*drainage_readings);
      log_memory_phase ("cache.drainage");
    } else if (load_coarse_drainage && drainage_readings) {
      drainage.readings = std::move (*drainage_readings);
    }

    if (!water)
      return rejected ("water.arrows");
    log_memory_phase ("cache.water");

    if (!readings)
      return rejected ("readings.arrows");
    log_memory_phase ("cache.readings");

    if (!play_only) {
      if (!trail_use)
        return rejected ("trail-use.arrows");
      trails.use = std::move (*trail_use);
      log_memory_phase ("cache.trail-use");
    }

    if (!topology_ok)
      return rejected ("topology.bin");
    if (!roads_ok)
      return rejected ("topology.bin roads");
    if (!route_graph_ok)
      return rejected ("route-graph.bin");

    if (!forest) {
      if (play_only) {
        // Play mode streams trees per tile from PlayFields CoverGrids.
        forest.emplace ();
        forest->period = forest_period (domain);
      } else {
        // The plan is cheap beside the evolved surface it reads: an outdated
        // plan is re-planted from the cached fields instead of discarding the
        // whole world.
        forest = plan_global_forest (*surface, *readings, *water, forest_seed);
        try {
          save_forest_plan (*forest, forest_seed, forest_path);
        } catch (const std::exception& error) {
          std::cerr << "moppe: could not refresh the cached forest plan: "
                    << error.what () << std::endl;
        }
      }
    }

    Hydrology hydrology (std::move (flood),
                         std::move (lakes),
                         std::move (drainage),
                         std::move (rivers));
    return std::make_unique<GeneratedWorld> (params,
                                             std::move (recipe),
                                             std::move (*surface),
                                             std::move (hydrology),
                                             std::move (*water),
                                             std::move (trails),
                                             std::move (*readings),
                                             std::move (roads),
                                             std::move (*forest),
                                             std::move (route_graph));
  }

  void save_world_cache (const GeneratedWorld& world,
                         const std::string& directory) {
    files::StagingDirectory temporary (directory);
    const auto partial = [&temporary] (const char* name) {
      return temporary.path () / name;
    };
    const auto& [flood, lakes, drainage, rivers] = world.hydrology ();
    // Order largest files first so dynamic work-stealing balances I/O across
    // threads. Each task streams straight from existing memory into its own
    // file inside `temporary.path ()`, so concurrent writes are order-
    // independent and keep peak memory flat.
    const std::array<std::function<void ()>, 9> save_tasks {
      [&] { save_bundle (world.readings (), partial ("readings.arrows")); },
      [&] { save_bundle (world.surface (), partial ("surface.arrows")); },
      [&] { save_bundle (world.water_surface (), partial ("water.arrows")); },
      [&] {
        BinaryWriter topology (partial ("topology.bin"));
        write_recipe (topology, world.recipe ());
        write_flood (topology, flood);
        write_lakes (topology, lakes);
        topology.ids (drainage.receiver);
        write_rivers (topology, rivers);
        write_trails (topology, world.trails ());
        write_roads (topology, world.roads ());
        topology.finish ();
      },
      [&] { save_bundle (flood.surface, partial ("flood.arrows")); },
      [&] { save_bundle (drainage.readings, partial ("drainage.arrows")); },
      [&] { save_bundle (world.trails ().use, partial ("trail-use.arrows")); },
      [&] {
        if (!world.forest ().sites.empty ())
          save_forest_plan (world.forest (),
                            world.recipe ().seed ().value ^ 0xa34c91e5U,
                            partial ("forest-plan.bin").string ());
      },
      [&] {
        if (!world.route_graph ().places.empty () ||
            !world.route_graph ().ways.empty ())
          write_route_graph (partial ("route-graph.bin"), world.route_graph ());
      },
    };
    run_tasks_parallel (save_tasks);
    // First try to publish without disturbing another writer's cache.
    std::error_code error;
    std::filesystem::rename (temporary.path (), directory, error);
    if (!error) {
      temporary.keep ();
      return;
    }

    // Keep the previous directory intact until the replacement is ready.
    // A reader in the interval between the renames sees a cache miss.
    files::StagingDirectory previous (directory);
    const auto old = previous.path () / "previous";
    error.clear ();
    std::filesystem::rename (directory, old, error);
    const bool moved_previous = !error;
    if (error && error != std::errc::no_such_file_or_directory)
      throw std::filesystem::filesystem_error (
        "move old world cache", directory, old, error);
    if (moved_previous)
      previous.keep ();

    error.clear ();
    std::filesystem::rename (temporary.path (), directory, error);
    if (!error) {
      temporary.keep ();
      previous.discard ();
      return;
    }
    if (try_load_world_cache (world.params (), world.recipe (), directory)) {
      previous.discard ();
      return;
    }

    if (moved_previous) {
      std::error_code restore_error;
      std::filesystem::rename (old, directory, restore_error);
      if (restore_error) {
        throw std::filesystem::filesystem_error (
          "publish world cache; previous cache kept at " + old.string (),
          temporary.path (),
          directory,
          error);
      }
      previous.discard ();
    }
    throw std::filesystem::filesystem_error (
      "publish world cache", temporary.path (), directory, error);
  }

  std::optional<WorldCacheIdentity>
  read_world_cache_identity (const std::string& directory) {
    if (directory.empty ())
      return std::nullopt;
    BinaryReader input (file_in (directory, "topology.bin"));
    std::array<char, CACHE_MAGIC.size ()> magic {};
    std::uint32_t version = 0;
    std::uint32_t resolution = 0;
    std::uint32_t seed = 0;
    std::uint32_t profile = 0;
    if (!input || !input.bytes (magic.data (), magic.size ()) ||
        !input.scalar (version) || !input.scalar (resolution) ||
        !input.scalar (seed) || !input.scalar (profile) ||
        magic != CACHE_MAGIC || version != STORED_VERSION || resolution == 0 ||
        resolution > (1u << 16) ||
        profile > static_cast<std::uint32_t> (
                    terrain::TerrainGenerationProfile::Research))
      return std::nullopt;
    const auto extent = read_extent (input);
    if (!extent)
      return std::nullopt;
    return WorldCacheIdentity {
      .extent = *extent,
      .resolution = static_cast<int> (resolution),
      .seed = seed,
      .profile = static_cast<terrain::TerrainGenerationProfile> (profile),
    };
  }
}
