// Portable GPU terrain orogeny driver over NHAL compute.
// Runs the FastFlow stream-power & hillslope evolution shaders defined in
// moppe/terrain/shaders/orogeny.lisp on Metal 4, Vulkan 1.3, and Direct3D 12.
#include <moppe/terrain/gpu_evolution.hh>

#include <moppe/terrain/flood.hh>

#include <orogeny_reflection.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace moppe::terrain {
  namespace {
    using nhal::Buffer;
    using nhal::BufferDesc;
    using nhal::Device;
    using nhal::Memory;
    using nhal::Pipeline;
    using nhal::Transient;
    namespace shaders = nhal::shaders;

    constexpr std::uint32_t group_size = 128;
    constexpr std::uint32_t meta_slots = 128;
    constexpr std::uint32_t meta_invalid_slot = 96;
    constexpr std::uint32_t max_dispatch_slots = 32;
    constexpr std::uint32_t dispatch_stride_bytes = 16;
    constexpr auto year = moppe::astronomy::Julian_year;
    constexpr auto square_metre = u::m * u::m;

    using Params = shaders::orogeny_incise::Params;
    using Lith = shaders::orogeny_incise::Lith;
    using Budget = shaders::orogeny_receivers::OrogenyBudget;
    using PackedVec4 = std::array<float, 4>;

    struct Material {
      SedimentThickness cover = SedimentThickness::zero ();
      map::ErodedSurfaceMaterial cut = map::ErodedSurfaceMaterial::zero ();
      map::DepositedSurfaceMaterial fill =
        map::DepositedSurfaceMaterial::zero ();
      meters_t rise = 0.0f * u::m;
    };
    static_assert (sizeof (Material) == 16);
    static_assert (std::is_trivially_copyable_v<Material>);

    float u32_bits (std::uint32_t value) {
      return std::bit_cast<float> (value);
    }

    std::uint32_t groups_for (std::uint32_t count, std::uint32_t size) {
      return (count + size - 1u) / size;
    }

    Lith pack_lithology (const Lithology& lith) {
      Lith g {};
      if (!lith.enabled)
        return g;
      g.lith_a = { u32_bits (1u),
                   surface_elevation_value (lith.unconformity_base),
                   meters_value (lith.shale_thickness),
                   meters_value (lith.transition_half_width) };
      g.lith_b = { meters_value (lith.bedding_wavelength),
                   lith.bedding_contrast.numerical_value_in (one),
                   lith.limestone_erodibility.numerical_value_in (one),
                   lith.shale_erodibility.numerical_value_in (one) };
      g.lith_c = { lith.gneiss_erodibility.numerical_value_in (one),
                   lith.granite_erodibility.numerical_value_in (one),
                   meters_value (lith.cover_scale),
                   0.0f };
      std::array<PackedVec4*, 6> folds { &g.fold_0, &g.fold_1, &g.fold_2,
                                         &g.fold_3, &g.fold_4, &g.fold_5 };
      for (std::size_t k = 0; k < lith.fold_waves.size (); ++k) {
        const FoldWave& w = lith.fold_waves[k];
        *folds[k] = { static_cast<float> (w.cycles_x),
                      static_cast<float> (w.cycles_z),
                      meters_value (w.amplitude),
                      radians_value (w.phase) };
      }
      struct FissureRefs {
        PackedVec4* line;
        PackedVec4* shape;
        PackedVec4* warp_a;
        PackedVec4* warp_b;
        PackedVec4* mod;
      };
      std::array<FissureRefs, 3> fissures {
        FissureRefs {
          &g.f0_line, &g.f0_shape, &g.f0_warp_a, &g.f0_warp_b, &g.f0_mod },
        FissureRefs {
          &g.f1_line, &g.f1_shape, &g.f1_warp_a, &g.f1_warp_b, &g.f1_mod },
        FissureRefs {
          &g.f2_line, &g.f2_shape, &g.f2_warp_a, &g.f2_warp_b, &g.f2_mod },
      };
      for (std::size_t k = 0; k < lith.fissures.size (); ++k) {
        const FissureFamily& f = lith.fissures[k];
        const FissureRefs& dst = fissures[k];
        *dst.line = { static_cast<float> (f.cycles_x),
                      static_cast<float> (f.cycles_z),
                      radians_value (f.phase),
                      meters_value (f.spacing) };
        *dst.shape = { meters_value (f.half_width),
                       f.boost.numerical_value_in (one),
                       radians_value (f.warp_amplitude_a),
                       radians_value (f.warp_amplitude_b) };
        *dst.warp_a = { static_cast<float> (f.warp_a_x),
                        static_cast<float> (f.warp_a_z),
                        radians_value (f.warp_a_phase),
                        f.modulation_depth.numerical_value_in (one) };
        *dst.warp_b = { static_cast<float> (f.warp_b_x),
                        static_cast<float> (f.warp_b_z),
                        radians_value (f.warp_b_phase),
                        radians_value (f.modulation_phase) };
        *dst.mod = { static_cast<float> (f.modulation_x),
                     static_cast<float> (f.modulation_z),
                     f.uplift_suppression.numerical_value_in (one),
                     0.0f };
      }
      return g;
    }

    struct OrogenyPipelines {
      Device& device;
#define MOPPE_OROGENY_COMPUTE(name) Pipeline name;
#include <orogeny_programs.def>
#undef MOPPE_OROGENY_COMPUTE

      OrogenyPipelines (Device& dev, const OrogenyShaders& code)
          : device (dev) {
#define MOPPE_OROGENY_COMPUTE(name)                                            \
  name = device.create_compute_pipeline (                                      \
    { &shaders::name::program, code.name, #name });
#include <orogeny_programs.def>
#undef MOPPE_OROGENY_COMPUTE
      }

      ~OrogenyPipelines () {
        device.wait_idle ();
#define MOPPE_OROGENY_COMPUTE(name)                                            \
  if (name)                                                                    \
    device.destroy (name);
#include <orogeny_programs.def>
#undef MOPPE_OROGENY_COMPUTE
      }

      OrogenyPipelines (const OrogenyPipelines&) = delete;
      OrogenyPipelines& operator= (const OrogenyPipelines&) = delete;
    };

    struct Level {
      TerrainDomain domain;
      std::vector<SurfaceElevation> base;
      std::vector<meters_per_julian_year_t> uplift;
      std::vector<Material> material;
      std::vector<meters_t> change;

      explicit Level (TerrainDomain d)
          : domain (d), base (d.size ()), uplift (d.size ()),
            material (d.size ()), change (d.size ()) {}
    };

    Level restrict_level (const Level& fine) {
      const auto& d = fine.domain;
      Level coarse ({ d.width () / 2,
                      d.height () / 2,
                      2 * d.spacing_x (),
                      2 * d.spacing_z () });
      for (std::size_t i = 0; i < coarse.domain.size (); ++i) {
        const std::size_t j = 2 * (i % coarse.domain.width ()) +
                              2 * (i / coarse.domain.width ()) * d.width ();
        meters_t h = 0.0f * u::m;
        for (auto k : { j, j + 1, j + d.width (), j + d.width () + 1 }) {
          h += 0.25f * surface_elevation_value (fine.base[k]) * u::m;
          coarse.uplift[i] += 0.25f * fine.uplift[k];
          coarse.material[i].cover += 0.25f * fine.material[k].cover;
        }
        coarse.base[i] = surface_elevation_point (h);
      }
      return coarse;
    }

    // Conservative, cell-centred bilinear transfer of the evolved delta.
    // Retain each fine cell's original geology, including its subgrid relief.
    void refine (const Level& coarse, Level& fine) {
      const int w = int (coarse.domain.width ()),
                h = int (coarse.domain.height ());
      for (int z = 0; z < h * 2; ++z)
        for (int x = 0; x < w * 2; ++x) {
          const std::size_t i = std::size_t (z) * 2 * w + x;
          const int xx = x / 2, zz = z / 2;
          const int nx = (xx + (x % 2 ? 1 : w - 1)) % w;
          const int nz = (zz + (z % 2 ? 1 : h - 1)) % h;
          Material m {};
          auto add = [&] (int j, blend_weight_t weight) {
            const auto factor = weight.numerical_value_in (one);
            fine.change[i] += factor * coarse.change[j];
            const Material c = coarse.material[j];
            m.cover += factor * c.cover;
            m.cut += factor * c.cut;
            m.fill += factor * c.fill;
            m.rise += factor * c.rise;
          };
          add (zz * w + xx, 0.5625f * blend_weight[one]);
          add (zz * w + nx, 0.1875f * blend_weight[one]);
          add (nz * w + xx, 0.1875f * blend_weight[one]);
          add (nz * w + nx, 0.0625f * blend_weight[one]);
          fine.material[i] = m;
        }
    }

    LocalEvolutionBudget evolve_level (Device& gpu,
                                       const OrogenyPipelines& pipe,
                                       Level& land,
                                       const StreamPowerEvolution& model,
                                       std::uint32_t first_step,
                                       std::uint32_t steps) {
      const auto& d = land.domain;
      const std::uint32_t n = static_cast<std::uint32_t> (d.size ());
      const std::uint64_t bytes = std::uint64_t (n) * sizeof (float);
      const std::uint32_t levels = std::bit_width (n);

      std::vector<Buffer> owned;
      auto make_buf = [&] (std::uint64_t size,
                           nhal::BufferUsage usage,
                           const char* label,
                           std::span<const std::byte> initial = {}) {
        Buffer b =
          gpu.create_buffer ({ size, Memory::device, usage, label }, initial);
        owned.push_back (b);
        return b;
      };
      struct BufferCleanup {
        Device& dev;
        std::vector<Buffer>& list;
        ~BufferCleanup () {
          if (list.empty ())
            return;
          dev.wait_idle ();
          for (Buffer b : list)
            dev.destroy (b);
          list.clear ();
          dev.wait_idle ();
        }
      } cleanup { gpu, owned };

      std::vector<SurfaceElevation> initial (n);
      std::vector<std::uint32_t> ocean_bits ((n + 31u) / 32u, 0u);
      {
        for (std::size_t i = 0; i < n; ++i)
          initial[i] = land.base[i] + land.change[i];
        auto outlets = ocean_component (d, initial, model.sea_level);
        if (outlets.empty ())
          outlets.push_back (
            std::min_element (initial.begin (), initial.end ()) -
            initial.begin ());
        for (auto i : outlets)
          ocean_bits[i >> 5u] |= (1u << (i & 31u));
      }

      std::vector<Budget> zero_budget (n);
      std::vector<std::uint32_t> zero_meta (meta_slots, 0u);

      const nhal::BufferUsage rw = nhal::buffer_storage_write;
      const nhal::BufferUsage ro = nhal::buffer_read;

      static_assert (sizeof (SurfaceElevation) == sizeof (float));
      static_assert (sizeof (meters_per_julian_year_t) == sizeof (float));
      Buffer h =
        make_buf (bytes, rw, "orogeny.h", std::as_bytes (std::span (initial)));
      Buffer temp = make_buf (bytes, rw, "orogeny.temp");
      Buffer uplift = make_buf (
        bytes, ro, "orogeny.uplift", std::as_bytes (std::span (land.uplift)));
      Buffer ocean = make_buf (ocean_bits.size () * sizeof (std::uint32_t),
                               ro,
                               "orogeny.ocean",
                               std::as_bytes (std::span (ocean_bits)));
      Buffer material = make_buf (std::uint64_t (n) * sizeof (Material),
                                  rw,
                                  "orogeny.material",
                                  std::as_bytes (std::span (land.material)));
      Buffer budget = make_buf (std::uint64_t (n) * sizeof (Budget),
                                rw,
                                "orogeny.budget",
                                std::as_bytes (std::span (zero_budget)));
      Buffer meta = make_buf (meta_slots * sizeof (std::uint32_t),
                              rw,
                              "orogeny.meta",
                              std::as_bytes (std::span (zero_meta)));
      Buffer dispatch_args =
        make_buf (max_dispatch_slots * dispatch_stride_bytes,
                  rw | nhal::buffer_indirect,
                  "orogeny.dispatch_args");

      auto col = [&] (const char* label) {
        return make_buf (bytes, rw, label);
      };
      Buffer parent = col ("orogeny.parent");
      Buffer basin = col ("orogeny.basin");
      Buffer component = col ("orogeny.component");
      Buffer minima = col ("orogeny.minima");
      Buffer border = col ("orogeny.border");
      Buffer best = col ("orogeny.best");
      Buffer merge = col ("orogeny.merge");
      Buffer first = col ("orogeny.first");
      Buffer sibling = col ("orogeny.sibling");
      Buffer nodes = make_buf (4 * bytes, rw, "orogeny.nodes");
      Buffer mirror = make_buf (4 * bytes, rw, "orogeny.mirror");
      Buffer ends = make_buf (2 * bytes, rw, "orogeny.ends");

      // Disjoint stages share scratch workspaces (never aliased in one
      // dispatch).
      Buffer area = component, up = basin;
      // After catchments finishes, nodes holds packed topo uvec4 and mirror
      // holds flow vec4 (solved/outgoing, spill, load.x, load.y).
      Buffer topo = nodes, flow = mirror;

      const Lith packed_lith = pack_lithology (model.lithology);
      const julian_years_t dt = model.time_step;
      const meters_t dx = d.spacing_x ();
      const meters_t dz = d.spacing_z ();
      const SurfaceElevation sea = model.sea_level;
      const meters_per_julian_year_t incision = model.reference_incision_rate;
      const square_meters_t reference_area = model.reference_area;
      const auto exponent = model.area_exponent;
      const square_meters_t channel_area = model.channel_initiation_area;
      const meters_per_julian_year_t concentration =
        model.fluvial_transport.concentration_at_unit_slope.numerical_value_in (
          one) *
        model.fluvial_transport.runoff_rate;
      const auto critical = model.critical_hillslope_gradient;
      const auto multiplier = model.maximum_hillslope_diffusivity_multiplier;

      gpu.flush_resources ();

      for (std::uint32_t s = first_step; s < first_step + steps; ++s) {
        const julian_years_t elapsed_time = static_cast<float> (s) * dt;
        const julian_years_t step_dt =
          std::min (dt, model.duration - elapsed_time);
        const julian_years_t uplift_rem = model.uplift_duration - elapsed_time;
        const julian_years_t uplift_dt =
          std::clamp (uplift_rem, 0.0f * year, step_dt);
        const julian_years_t remaining_uplift_dt =
          std::max (uplift_rem, 0.0f * year);
        const meters_t max_deposit = step_dt * model.maximum_deposition_rate;

        Params p {};
        p.grid = { u32_bits (std::uint32_t (d.width ())),
                   u32_bits (std::uint32_t (d.height ())),
                   u32_bits (n),
                   u32_bits (s) };
        p.slots = {
          u32_bits (0u), u32_bits (0u), u32_bits (0u), u32_bits (levels)
        };
        p.spacing = { meters_value (dx),
                      meters_value (dz),
                      step_dt.numerical_value_in (year),
                      uplift_dt.numerical_value_in (year) };
        p.model_a = { remaining_uplift_dt.numerical_value_in (year),
                      surface_elevation_value (sea),
                      incision.numerical_value_in (u::m / year),
                      reference_area.numerical_value_in (square_metre) };
        p.model_b = { exponent.numerical_value_in (one),
                      channel_area.numerical_value_in (square_metre),
                      concentration.numerical_value_in (u::m / year),
                      meters_value (max_deposit) };
        p.creep_p = { 0.0f,
                      critical.numerical_value_in (one),
                      multiplier.numerical_value_in (one),
                      0.0f };

        if (!gpu.begin_frame ())
          throw std::runtime_error ("NHAL: compute frame unavailable");

        const Transient lith_slice =
          gpu.upload (std::span<const Lith> (&packed_lith, 1));

        gpu.begin_compute_pass ("orogeny");

        auto run = [&] (Pipeline pl,
                        std::initializer_list<Buffer> args,
                        std::uint32_t count,
                        std::uint32_t wg = group_size,
                        std::uint32_t from_slot = 0,
                        std::uint32_t to_slot = 0) {
          p.grid[2] = u32_bits (count);
          p.slots[1] = u32_bits (from_slot);
          p.slots[2] = u32_bits (to_slot);
          gpu.set_pipeline (pl);
          gpu.set_uniforms (0, p);
          std::uint32_t binding = 1;
          for (Buffer arg : args)
            gpu.set_buffer (binding++, arg);
          gpu.dispatch (groups_for (count, wg));
        };

        auto sparse = [&] (Pipeline pl,
                           std::initializer_list<Buffer> args,
                           std::uint32_t slot,
                           std::uint32_t from_slot = 0,
                           std::uint32_t to_slot = 0) {
          p.slots[0] = u32_bits (slot);
          p.slots[1] = u32_bits (from_slot);
          p.slots[2] = u32_bits (to_slot);
          gpu.set_pipeline (pl);
          gpu.set_uniforms (0, p);
          std::uint32_t binding = 1;
          for (Buffer arg : args)
            gpu.set_buffer (binding++, arg);
          gpu.dispatch_indirect (dispatch_args,
                                 std::uint64_t (slot) * dispatch_stride_bytes);
        };

        auto sparse_lith = [&] (Pipeline pl,
                                std::initializer_list<Buffer> args,
                                std::uint32_t level) {
          p.slots[0] = u32_bits (level);
          gpu.set_pipeline (pl);
          gpu.set_uniforms (0, p);
          gpu.set_buffer (1, lith_slice);
          std::uint32_t binding = 2;
          for (Buffer arg : args)
            gpu.set_buffer (binding++, arg);
          gpu.dispatch_indirect (dispatch_args,
                                 std::uint64_t (level) * dispatch_stride_bytes);
        };

        run (pipe.orogeny_clear_buckets, { meta, dispatch_args }, 3, 64, 0);
        run (pipe.orogeny_receivers,
             { h, ocean, parent, component, minima, meta, budget },
             n);

        Buffer src = parent, dst = first;
        for (std::uint32_t bits = 0; bits < levels; bits += 3) {
          run (pipe.orogeny_roots, { src, dst }, n);
          src = dst;
          dst = (dst == first) ? sibling : first;
        }
        run (pipe.orogeny_borders, { src, ocean, basin, border, meta }, n);
        run (pipe.orogeny_grids, { meta, dispatch_args }, 2, 64, 0);

        for (std::uint32_t r = 0; r < levels; ++r) {
          sparse (pipe.orogeny_reset_choices, { minima, best, meta }, 0);
          sparse (pipe.orogeny_saddles,
                  { h, basin, component, best, border, meta },
                  1);
          sparse (pipe.orogeny_carve,
                  { minima, best, basin, component, merge, parent, meta },
                  0);
          Buffer links = merge, jumps = first;
          for (std::uint32_t bits = 0; bits < levels; bits += 3) {
            sparse (
              pipe.orogeny_jump_components, { minima, links, jumps, meta }, 0);
            std::swap (links, jumps);
          }
          sparse (pipe.orogeny_relabel, { minima, links, component, meta }, 0);
          run (pipe.orogeny_next_merge, { meta, dispatch_args }, 1, 1);
        }

        run (pipe.orogeny_donors, { parent, first, sibling }, n);
        run (pipe.orogeny_clear_buckets, { meta, dispatch_args }, 2, 64, 0);
        Buffer rake_src = nodes, rake_dst = mirror;
        Buffer active = minima, next = border;
        run (pipe.orogeny_start_rake,
             { first, sibling, rake_src, rake_dst, active, meta },
             n);
        run (pipe.orogeny_grids, { meta, dispatch_args }, 1, 64, 0);

        for (std::uint32_t r = 0; r < 3 * levels + 2; ++r) {
          const std::uint32_t a = r % 2u;
          const std::uint32_t b = 1u - a;
          run (pipe.orogeny_clear_buckets, { meta, dispatch_args }, 1, 64, b);
          sparse (pipe.orogeny_rake,
                  { rake_src, rake_dst, active, next, meta },
                  a,
                  a,
                  b);
          run (pipe.orogeny_grids, { meta, dispatch_args }, 1, 64, b);
          std::swap (rake_src, rake_dst);
          std::swap (active, next);
        }

        run (pipe.orogeny_catchments, { first, rake_src, area }, n);
        run (
          pipe.orogeny_clear_buckets, { meta, dispatch_args }, levels, 64, 0);
        run (pipe.orogeny_chains,
             { parent, area, first, sibling, up, meta, ocean, topo },
             n);
        run (pipe.orogeny_offsets, { meta }, levels, 64);
        run (pipe.orogeny_grids, { meta, dispatch_args }, levels, 64, 0);
        run (pipe.orogeny_bin_chains, { topo, up, meta, ends }, n);

        for (std::uint32_t k = levels; k > 0; --k)
          sparse_lith (pipe.orogeny_incise,
                       { topo, up, ends, meta, h, uplift, material, flow },
                       k - 1);

        for (std::uint32_t k = 0; k < levels; ++k)
          sparse_lith (pipe.orogeny_transport,
                       { topo, ends, meta, flow, h, uplift, material, budget },
                       k);

        const square_meters_t diffusion = step_dt * model.diffusivity;
        const auto stability = 2.0f * diffusion *
                               multiplier.numerical_value_in (one) *
                               (1.0f / (dx * dx) + 1.0f / (dz * dz));
        const std::uint32_t sweeps = static_cast<std::uint32_t> (
          std::ceil (stability.numerical_value_in (one)));
        if (sweeps)
          p.creep_p[0] = (diffusion / static_cast<float> (sweeps))
                           .numerical_value_in (square_metre);
        for (std::uint32_t k = 0; k < sweeps; ++k) {
          run (pipe.orogeny_creep, { h, temp, ocean, material }, n);
          std::swap (h, temp);
        }

        gpu.end_compute_pass ();
        gpu.end_frame ();
      }

      std::uint32_t invalid = 0;
      gpu.read_buffer (meta,
                       std::uint64_t (meta_invalid_slot) *
                         sizeof (std::uint32_t),
                       std::as_writable_bytes (std::span (&invalid, 1)));
      if (invalid)
        throw std::runtime_error ("incomplete GPU drainage forest");

      // Release scratch buffers before allocating host readback buffers so
      // peak memory stays low on 4096^2 unified-memory devices.
      auto release_except = [&] (Buffer keep_a, Buffer keep_b, Buffer keep_c) {
        std::vector<Buffer> kept;
        kept.reserve (3);
        for (Buffer b : owned) {
          if (b == keep_a || b == keep_b || b == keep_c)
            kept.push_back (b);
          else
            gpu.destroy (b);
        }
        owned = std::move (kept);
        gpu.wait_idle ();
      };
      release_except (h, material, budget);

      std::vector<SurfaceElevation> final_h (n);
      std::vector<Material> final_m (n);
      std::vector<Budget> final_b (n);
      gpu.read_buffer (h, 0, std::as_writable_bytes (std::span (final_h)));
      gpu.read_buffer (
        material, 0, std::as_writable_bytes (std::span (final_m)));
      gpu.read_buffer (budget, 0, std::as_writable_bytes (std::span (final_b)));
      release_except ({}, {}, {});

      LocalEvolutionBudget result {};
      quantity<u::m, double> uplift_sum = 0.0 * u::m;
      quantity<u::m, double> export_sum = 0.0 * u::m;
      quantity<u::m, double> volume_error = 0.0 * u::m;
      std::uint64_t drained = 0;
      for (std::size_t i = 0; i < n; ++i) {
        const meters_t change =
          quantity_cast<isq::length> (final_h[i] - land.base[i]);
        const quantity<u::m, double> rise =
          quantity<u::m, double> (final_m[i].rise) -
          quantity<u::m, double> (land.material[i].rise);
        const quantity<u::m, double> exported =
          double (final_b[i].exported) * u::m;
        uplift_sum += rise;
        export_sum += exported;
        volume_error += quantity<u::m, double> (change) -
                        quantity<u::m, double> (land.change[i]) - rise +
                        exported;
        land.change[i] = change;
        land.material[i] = final_m[i];
        drained += final_b[i].drained;
        if (!isfinite (change) || !isfinite (final_m[i].cover))
          throw std::runtime_error ("non-finite GPU terrain");
      }
      result.tectonic_uplift = uplift_sum * d.cell_area ();
      result.exported_sediment = export_sum * d.cell_area ();
      result.balance_error = volume_error * d.cell_area ();
      result.drainage_area_error =
        (static_cast<float> (drained) - static_cast<float> (n)) *
        d.cell_area ();
      if (drained != n)
        throw std::runtime_error ("GPU catchments do not cover the domain: " +
                                  std::to_string (drained) + " of " +
                                  std::to_string (n));
      return result;
    }
  }

  LocalEvolutionBudget
  evolve_gpu (Device& device,
              const OrogenyShaders& shader_code,
              map::SurfaceGeometry& surface,
              std::span<const meters_per_julian_year_t> uplift,
              const StreamPowerEvolution& model,
              bool multigrid) {
    const auto& d = surface.domain ();
    auto& heights = spatial::get<surface_elevation> (surface);
    detail::validate_stream_power_evolution (d, heights, uplift, model);
    if (model.duration == 0 * year)
      return {};
    if (d.width () < 3 || d.height () < 3 || d.size () > (1u << 26))
      throw std::invalid_argument ("unsupported GPU evolution domain or time");

    OrogenyPipelines pipelines (device, shader_code);

    std::vector<Level> pyramid;
    pyramid.emplace_back (d);
    auto& cover = spatial::get<sediment_thickness> (surface);
    for (std::size_t i = 0; i < d.size (); ++i) {
      pyramid[0].base[i] = heights[i];
      pyramid[0].uplift[i] = uplift[i];
      if (!isfinite (cover[i]) || cover[i] < 0 * sediment_thickness[u::m])
        throw std::invalid_argument ("invalid initial sediment thickness");
      pyramid[0].material[i].cover = cover[i];
    }

    const auto requested =
      std::ceil ((julian_years_f64_t (model.duration) / model.time_step)
                   .numerical_value_in (one));
    if (requested > std::numeric_limits<int>::max ())
      throw std::invalid_argument ("too many GPU evolution steps");
    const std::uint32_t total = static_cast<std::uint32_t> (requested);
    const bool bare = std::ranges::all_of (
      cover, [] (auto depth) { return depth == SedimentThickness::zero (); });
    while (multigrid && bare && pyramid.back ().domain.width () >= 1024 &&
           pyramid.back ().domain.height () >= 1024 &&
           pyramid.back ().domain.width () % 2 == 0 &&
           pyramid.back ().domain.height () % 2 == 0 && pyramid.size () < total)
      pyramid.push_back (restrict_level (pyramid.back ()));

    std::uint32_t elapsed = 0;
    LocalEvolutionBudget result {};
    for (std::size_t l = pyramid.size (); l-- > 0;) {
      const std::uint32_t remaining = total - elapsed;
      const std::uint32_t steps =
        l ? std::min (remaining - std::uint32_t (l), (remaining + 1u) / 2u)
          : remaining;
      const auto budget =
        evolve_level (device, pipelines, pyramid[l], model, elapsed, steps);
      elapsed += steps;
      result.tectonic_uplift += budget.tectonic_uplift;
      result.exported_sediment += budget.exported_sediment;
      result.balance_error += budget.balance_error;
      result.drainage_area_error = budget.drainage_area_error;
      if (l)
        refine (pyramid[l], pyramid[l - 1]);
    }

    auto& cut = spatial::get<map::eroded_surface_material> (surface);
    auto& fill = spatial::get<map::deposited_surface_material> (surface);
    for (std::size_t i = 0; i < d.size (); ++i) {
      const Material m = pyramid[0].material[i];
      heights[i] += pyramid[0].change[i];
      cover[i] = m.cover;
      cut[i] += m.cut;
      fill[i] += m.fill;
    }
    return result;
  }

  LocalEvolutionBudget
  evolve_gpu (map::SurfaceGeometry& surface,
              std::span<const meters_per_julian_year_t> uplift,
              const StreamPowerEvolution& model,
              bool multigrid) {
    auto device = create_orogeny_device ();
    return evolve_gpu (
      *device, orogeny_shaders (), surface, uplift, model, multigrid);
  }
}
