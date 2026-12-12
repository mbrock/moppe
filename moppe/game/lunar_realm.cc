#include <moppe/game/lunar_realm.hh>

#include <moppe/color.hh>
#include <moppe/correct_math.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/gfx/mat4.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <random>

namespace moppe::game {
  namespace {
    namespace lr {
      namespace mp = mesh_primitives;

      constexpr std::uint32_t k_apollo_seed = 19690720u;
      constexpr int k_chunk_grid = 8;
      constexpr proportion_t p0 = 0.0f * proportion[one];
      constexpr proportion_t p1 = 1.0f * proportion[one];

      magnitude_t mag (float v) {
        return v * one;
      }

      proportion_t prop (float v) {
        return std::clamp (v, 0.0f, 1.0f) * proportion[one];
      }

      proportion_t hash2 (int ix, int iz, std::uint32_t seed) {
        std::uint32_t h = static_cast<std::uint32_t> (ix) * 374761393u +
                          static_cast<std::uint32_t> (iz) * 668265263u +
                          seed * 2147483647u;
        h = (h ^ (h >> 13u)) * 1274126177u;
        h ^= h >> 16u;
        return (static_cast<float> (h & 0x00ffffffu) / 16777216.0f) *
               proportion[one];
      }

      proportion_t
      value_noise_2d (magnitude_t x, magnitude_t z, std::uint32_t seed) {
        const int ix = static_cast<int> (std::floor (scalar_value (x)));
        const int iz = static_cast<int> (std::floor (scalar_value (z)));
        const magnitude_t fx = mag (scalar_value (x) - static_cast<float> (ix));
        const magnitude_t fz = mag (scalar_value (z) - static_cast<float> (iz));
        const magnitude_t ux = mag (scalar_value (fx) * scalar_value (fx) *
                                    (3.0f - 2.0f * scalar_value (fx)));
        const magnitude_t uz = mag (scalar_value (fz) * scalar_value (fz) *
                                    (3.0f - 2.0f * scalar_value (fz)));
        const proportion_t a = hash2 (ix, iz, seed);
        const proportion_t b = hash2 (ix + 1, iz, seed);
        const proportion_t c = hash2 (ix, iz + 1, seed);
        const proportion_t d = hash2 (ix + 1, iz + 1, seed);
        return prop (std::lerp (std::lerp (a.numerical_value_in (one),
                                           b.numerical_value_in (one),
                                           scalar_value (ux)),
                                std::lerp (c.numerical_value_in (one),
                                           d.numerical_value_in (one),
                                           scalar_value (ux)),
                                scalar_value (uz)));
      }

      proportion_t
      fbm_2d (magnitude_t x, magnitude_t z, int octaves, std::uint32_t seed) {
        magnitude_t sum = mag (0.0f);
        magnitude_t amp = mag (0.5f);
        scale_factor_t freq = 1.0f * scale_factor[one];
        magnitude_t norm = mag (0.0f);
        for (int i = 0; i < octaves; ++i) {
          const proportion_t n = value_noise_2d (
            mag (scalar_value (x) * freq.numerical_value_in (one)),
            mag (scalar_value (z) * freq.numerical_value_in (one)),
            seed + static_cast<std::uint32_t> (i) * 97u);
          sum = mag (scalar_value (sum) +
                     scalar_value (amp) * n.numerical_value_in (one));
          norm = mag (scalar_value (norm) + scalar_value (amp));
          amp = mag (scalar_value (amp) * 0.5f);
          freq = freq * 2.04f;
        }
        return scalar_value (norm) > 0.0f
                 ? prop (scalar_value (sum) / scalar_value (norm))
                 : p0;
      }

      proportion_t hash3 (int ix, int iy, int iz, std::uint32_t seed) {
        std::uint32_t h = static_cast<std::uint32_t> (ix) * 374761393u +
                          static_cast<std::uint32_t> (iy) * 668265263u +
                          static_cast<std::uint32_t> (iz) * 2246822519u +
                          seed * 3266489917u;
        h = (h ^ (h >> 13u)) * 1274126177u;
        h ^= h >> 16u;
        return (static_cast<float> (h & 0x00ffffffu) / 16777216.0f) *
               proportion[one];
      }

      proportion_t value_noise_3d (const displacement_t& p,
                                   std::uint32_t seed) {
        const auto& pv = displacement_value (p);
        const int ix = static_cast<int> (std::floor (pv[0]));
        const int iy = static_cast<int> (std::floor (pv[1]));
        const int iz = static_cast<int> (std::floor (pv[2]));
        const magnitude_t fx = mag (pv[0] - static_cast<float> (ix));
        const magnitude_t fy = mag (pv[1] - static_cast<float> (iy));
        const magnitude_t fz = mag (pv[2] - static_cast<float> (iz));
        const magnitude_t ux = mag (scalar_value (fx) * scalar_value (fx) *
                                    (3.0f - 2.0f * scalar_value (fx)));
        const magnitude_t uy = mag (scalar_value (fy) * scalar_value (fy) *
                                    (3.0f - 2.0f * scalar_value (fy)));
        const magnitude_t uz = mag (scalar_value (fz) * scalar_value (fz) *
                                    (3.0f - 2.0f * scalar_value (fz)));
        const auto sample = [&] (int dx, int dy, int dz) {
          return hash3 (ix + dx, iy + dy, iz + dz, seed)
            .numerical_value_in (one);
        };
        const magnitude_t x00 = mag (
          std::lerp (sample (0, 0, 0), sample (1, 0, 0), scalar_value (ux)));
        const magnitude_t x10 = mag (
          std::lerp (sample (0, 1, 0), sample (1, 1, 0), scalar_value (ux)));
        const magnitude_t x01 = mag (
          std::lerp (sample (0, 0, 1), sample (1, 0, 1), scalar_value (ux)));
        const magnitude_t x11 = mag (
          std::lerp (sample (0, 1, 1), sample (1, 1, 1), scalar_value (ux)));
        return prop (std::lerp (
          std::lerp (scalar_value (x00), scalar_value (x10), scalar_value (uy)),
          std::lerp (scalar_value (x01), scalar_value (x11), scalar_value (uy)),
          scalar_value (uz)));
      }

      proportion_t
      fbm_3d (const displacement_t& p, int octaves, std::uint32_t seed) {
        magnitude_t sum = mag (0.0f);
        magnitude_t amp = mag (0.5f);
        scale_factor_t freq = 1.0f * scale_factor[one];
        magnitude_t norm = mag (0.0f);
        for (int i = 0; i < octaves; ++i) {
          const proportion_t n =
            value_noise_3d (p * freq.numerical_value_in (one),
                            seed + static_cast<std::uint32_t> (i) * 131u);
          sum = mag (scalar_value (sum) +
                     scalar_value (amp) * n.numerical_value_in (one));
          norm = mag (scalar_value (norm) + scalar_value (amp));
          amp = mag (scalar_value (amp) * 0.5f);
          freq = freq * 2.03f;
        }
        return scalar_value (norm) > 0.0f
                 ? prop (scalar_value (sum) / scalar_value (norm))
                 : p0;
      }

      void emit_strut (render::DrawList& dl,
                       const position_t& a,
                       const position_t& b,
                       meters_t radius,
                       int sides,
                       DisplayColor color) {
        const displacement_t delta = quantity_cast<isq::displacement> (b - a);
        const meters_t len = delta.magnitude ();
        if (len < 1e-3f * u::m)
          return;
        const direction_t axis = direction_of (delta);
        const auto& av = direction_value (axis);
        const direction_t ref = std::fabs (av[1]) > 0.92f
                                  ? unit_direction (Vec3 (1.0f, 0.0f, 0.0f))
                                  : unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
        const direction_t u_dir =
          unit_direction (normalized (cross (av, direction_value (ref))));
        const direction_t v_dir =
          unit_direction (cross (av, direction_value (u_dir)));
        dl.color (color);
        dl.begin (render::Prim::Quads);
        for (int i = 0; i < sides; ++i) {
          const radians_t a0 = mp::tau * (static_cast<float> (i) / sides);
          const radians_t a1 = mp::tau * (static_cast<float> (i + 1) / sides);
          const direction_t n0 =
            unit_direction (direction_value (u_dir) * libm::cos (a0) +
                            direction_value (v_dir) * libm::sin (a0));
          const direction_t n1 =
            unit_direction (direction_value (u_dir) * libm::cos (a1) +
                            direction_value (v_dir) * libm::sin (a1));
          const position_t pa0 =
            a + quantity_cast<isq::position_vector> (along (n0, radius));
          const position_t pb0 =
            b + quantity_cast<isq::position_vector> (along (n0, radius));
          const position_t pb1 =
            b + quantity_cast<isq::position_vector> (along (n1, radius));
          const position_t pa1 =
            a + quantity_cast<isq::position_vector> (along (n1, radius));
          dl.normal (direction_value (n0));
          dl.vertex (position_value (pa0));
          dl.vertex (position_value (pb0));
          dl.normal (direction_value (n1));
          dl.vertex (position_value (pb1));
          dl.vertex (position_value (pa1));
        }
        dl.end ();
      }

      void emit_oriented_box (render::DrawList& dl,
                              const position_t& origin,
                              const direction_t& right,
                              const direction_t& up,
                              const direction_t& fwd,
                              meters_t hx,
                              meters_t y0,
                              meters_t y1,
                              meters_t hz,
                              DisplayColor color) {
        const auto pt = [&] (meters_t lx, meters_t ly, meters_t lz) {
          return origin +
                 quantity_cast<isq::position_vector> (
                   along (right, lx) + along (up, ly) + along (fwd, lz));
        };
        const position_t p000 = pt (-hx, y0, -hz);
        const position_t p100 = pt (hx, y0, -hz);
        const position_t p101 = pt (hx, y0, hz);
        const position_t p001 = pt (-hx, y0, hz);
        const position_t p010 = pt (-hx, y1, -hz);
        const position_t p110 = pt (hx, y1, -hz);
        const position_t p111 = pt (hx, y1, hz);
        const position_t p011 = pt (-hx, y1, hz);
        dl.color (color);
        dl.begin (render::Prim::Quads);
        dl.normal (direction_value (up));
        dl.vertex (position_value (p011));
        dl.vertex (position_value (p111));
        dl.vertex (position_value (p110));
        dl.vertex (position_value (p010));
        dl.normal (-direction_value (up));
        dl.vertex (position_value (p000));
        dl.vertex (position_value (p100));
        dl.vertex (position_value (p101));
        dl.vertex (position_value (p001));
        dl.normal (direction_value (fwd));
        dl.vertex (position_value (p001));
        dl.vertex (position_value (p101));
        dl.vertex (position_value (p111));
        dl.vertex (position_value (p011));
        dl.normal (-direction_value (fwd));
        dl.vertex (position_value (p100));
        dl.vertex (position_value (p000));
        dl.vertex (position_value (p010));
        dl.vertex (position_value (p110));
        dl.normal (direction_value (right));
        dl.vertex (position_value (p101));
        dl.vertex (position_value (p100));
        dl.vertex (position_value (p110));
        dl.vertex (position_value (p111));
        dl.normal (-direction_value (right));
        dl.vertex (position_value (p000));
        dl.vertex (position_value (p001));
        dl.vertex (position_value (p011));
        dl.vertex (position_value (p010));
        dl.end ();
      }

      void emit_lunar_boulder (render::DrawList& dl,
                               const position_t& center,
                               meters_t radius,
                               radians_t yaw,
                               std::uint32_t seed) {
        constexpr int rings = 5;
        constexpr int slices = 8;
        const magnitude_t c_y = mag (libm::cos (yaw));
        const magnitude_t s_y = mag (libm::sin (yaw));
        const auto vert = [&] (int ri, int si) -> position_t {
          const radians_t phi =
            (-0.46f * PI + (0.94f * PI) * (static_cast<float> (ri) / rings)) *
            u::rad;
          const radians_t theta =
            mp::tau * (static_cast<float> (si % slices) / slices);
          const direction_t dir =
            unit_direction (Vec3 (libm::cos (phi) * libm::cos (theta),
                                  libm::sin (phi),
                                  libm::cos (phi) * libm::sin (theta)));
          const auto& dv = direction_value (dir);
          const proportion_t n = fbm_3d (
            displacement (dv * 1.9f + Vec3 (1.7f, 2.3f, 0.9f)), 3, seed);
          const meters_t scale =
            radius * (0.76f + 0.44f * n.numerical_value_in (one));
          const scale_factor_t squash_y =
            (dv[1] < 0.0f ? 0.56f : 0.78f) * scale_factor[one];
          const meters_t lx = scale * dv[0];
          const meters_t ly = scale * dv[1] * squash_y.numerical_value_in (one);
          const meters_t lz = scale * dv[2];
          return center + quantity_cast<isq::position_vector> (displacement (
                            lx * scalar_value (c_y) - lz * scalar_value (s_y),
                            ly + 0.30f * radius,
                            lx * scalar_value (s_y) + lz * scalar_value (c_y)));
        };
        const proportion_t shade =
          prop (0.28f + 0.14f * hash2 (static_cast<int> (seed & 255u), 7, seed)
                                  .numerical_value_in (one));
        const DisplayColor base_col (shade.numerical_value_in (one),
                                     shade.numerical_value_in (one) * 1.01f,
                                     shade.numerical_value_in (one) * 1.03f);
        dl.begin (render::Prim::Triangles);
        for (int ri = 0; ri < rings; ++ri) {
          for (int si = 0; si < slices; ++si) {
            const position_t p00 = vert (ri, si);
            const position_t p10 = vert (ri + 1, si);
            const position_t p11 = vert (ri + 1, si + 1);
            const position_t p01 = vert (ri, si + 1);
            const direction_t n1 = unit_direction (
              normalized (cross (position_value (p10) - position_value (p00),
                                 position_value (p11) - position_value (p00))));
            const direction_t n2 = unit_direction (
              normalized (cross (position_value (p11) - position_value (p00),
                                 position_value (p01) - position_value (p00))));
            const proportion_t dust_top =
              prop (0.5f + 0.5f * direction_value (n1)[1]);
            dl.color (mix_display (base_col,
                                   DisplayColor (0.52f, 0.53f, 0.54f),
                                   0.45f * dust_top.numerical_value_in (one) *
                                     blend_weight[one]));
            dl.normal (direction_value (n1));
            dl.vertex (position_value (p00));
            dl.vertex (position_value (p11));
            dl.vertex (position_value (p10));
            dl.normal (direction_value (n2));
            dl.vertex (position_value (p00));
            dl.vertex (position_value (p01));
            dl.vertex (position_value (p11));
          }
        }
        dl.end ();
      }

      // Seamless 256x256 pure-neutral grayscale Apollo regolith grain and
      // micro-pockmark texture so the lunar surface reads as crisp dusty
      // basalt powder right up to the astronaut's boots with zero tiling grid.
      render::TexturePtr make_regolith_texture (render::Renderer& r) {
        constexpr int N = 256;
        std::vector<std::uint8_t> pixels (static_cast<std::size_t> (N * N * 3));
        const auto periodic_noise =
          [] (int x, int y, int period, std::uint32_t seed) {
            const magnitude_t fx =
              mag (static_cast<float> (x) * static_cast<float> (period) / N);
            const magnitude_t fy =
              mag (static_cast<float> (y) * static_cast<float> (period) / N);
            const int ix = static_cast<int> (std::floor (scalar_value (fx)));
            const int iy = static_cast<int> (std::floor (scalar_value (fy)));
            const magnitude_t tx =
              mag (scalar_value (fx) - static_cast<float> (ix));
            const magnitude_t ty =
              mag (scalar_value (fy) - static_cast<float> (iy));
            const magnitude_t ux = mag (scalar_value (tx) * scalar_value (tx) *
                                        (3.0f - 2.0f * scalar_value (tx)));
            const magnitude_t uy = mag (scalar_value (ty) * scalar_value (ty) *
                                        (3.0f - 2.0f * scalar_value (ty)));
            const auto wrap = [period] (int k) {
              return ((k % period) + period) % period;
            };
            const proportion_t a = hash2 (wrap (ix), wrap (iy), seed);
            const proportion_t b = hash2 (wrap (ix + 1), wrap (iy), seed);
            const proportion_t c = hash2 (wrap (ix), wrap (iy + 1), seed);
            const proportion_t d = hash2 (wrap (ix + 1), wrap (iy + 1), seed);
            return prop (std::lerp (std::lerp (a.numerical_value_in (one),
                                               b.numerical_value_in (one),
                                               scalar_value (ux)),
                                    std::lerp (c.numerical_value_in (one),
                                               d.numerical_value_in (one),
                                               scalar_value (ux)),
                                    scalar_value (uy)));
          };
        struct MicroCrater {
          magnitude_t cx {};
          magnitude_t cy {};
          magnitude_t rad {};
        };
        std::array<MicroCrater, 28> pits {};
        for (std::size_t i = 0; i < pits.size (); ++i) {
          pits[i] = {
            .cx = mag (
              hash2 (static_cast<int> (i), 11, 555u).numerical_value_in (one) *
              N),
            .cy = mag (
              hash2 (static_cast<int> (i), 23, 555u).numerical_value_in (one) *
              N),
            .rad = mag (3.5f + 11.0f * hash2 (static_cast<int> (i), 37, 555u)
                                         .numerical_value_in (one)),
          };
        }
        for (int y = 0; y < N; ++y) {
          for (int x = 0; x < N; ++x) {
            const proportion_t v = prop (
              0.50f * periodic_noise (x, y, 8, 1001u).numerical_value_in (one) +
              0.28f *
                periodic_noise (x, y, 16, 1007u).numerical_value_in (one) +
              0.14f *
                periodic_noise (x, y, 32, 1013u).numerical_value_in (one) +
              0.08f * hash2 (x, y, 1019u).numerical_value_in (one));
            magnitude_t shade =
              mag (0.72f + 0.34f * (v.numerical_value_in (one) - 0.5f));
            for (const MicroCrater& pit : pits) {
              magnitude_t dx =
                mag (static_cast<float> (x) - scalar_value (pit.cx));
              magnitude_t dy =
                mag (static_cast<float> (y) - scalar_value (pit.cy));
              if (scalar_value (dx) > 0.5f * N)
                dx = mag (scalar_value (dx) - N);
              if (scalar_value (dx) < -0.5f * N)
                dx = mag (scalar_value (dx) + N);
              if (scalar_value (dy) > 0.5f * N)
                dy = mag (scalar_value (dy) - N);
              if (scalar_value (dy) < -0.5f * N)
                dy = mag (scalar_value (dy) + N);
              const magnitude_t dist =
                mag (std::hypot (scalar_value (dx), scalar_value (dy)) /
                     scalar_value (pit.rad));
              if (scalar_value (dist) < 1.35f) {
                if (scalar_value (dist) < 0.85f) {
                  const magnitude_t dir = mag (
                    (scalar_value (dx) * 0.71f - scalar_value (dy) * 0.60f) /
                    scalar_value (pit.rad));
                  shade = mag (
                    scalar_value (shade) +
                    std::clamp (scalar_value (dir) * 0.14f, -0.13f, 0.10f) *
                      (1.0f - scalar_value (dist)));
                } else {
                  const magnitude_t rim = mag (
                    1.0f - std::fabs (scalar_value (dist) - 1.05f) / 0.30f);
                  shade = mag (scalar_value (shade) +
                               0.06f * std::max (0.0f, scalar_value (rim)));
                }
              }
            }
            const int g = static_cast<int> (
              std::clamp (scalar_value (shade), 0.42f, 1.0f) * 255.0f);
            const std::size_t off = static_cast<std::size_t> ((y * N + x) * 3);
            pixels[off + 0] = static_cast<std::uint8_t> (g);
            pixels[off + 1] = static_cast<std::uint8_t> (g);
            pixels[off + 2] = static_cast<std::uint8_t> (std::min (255, g + 2));
          }
        }
        render::TextureDesc desc;
        desc.width = N;
        desc.height = N;
        desc.format = render::TextureFormat::RGB8;
        desc.filter = render::TextureFilter::Mipmap;
        desc.wrap = render::TextureWrap::Repeat;
        desc.max_anisotropy = 8.0f;
        return r.create_texture (desc, pixels.data ());
      }
    }
  }

  LunarRealm::LunarRealm ()
      : m_surface (terrain::TerrainDomain (
          grid_resolution,
          grid_resolution,
          domain_extent / static_cast<float> (grid_resolution - 1),
          domain_extent / static_cast<float> (grid_resolution - 1))) {
    generate_surface ();
    populate_landmarks ();
  }

  direction_t LunarRealm::sun_direction () {
    return unit_direction (normalized (Vec3 (0.71f, 0.36f, -0.60f)));
  }

  direction_t LunarRealm::earth_direction () {
    return unit_direction (normalized (Vec3 (-0.21f, 0.195f, 0.958f)));
  }

  position_t LunarRealm::landing_pad () const {
    return m_landing_pad;
  }

  direction_t LunarRealm::landing_heading () const {
    return unit_direction (Vec3 (0.0f, 0.0f, 1.0f));
  }

  position_t LunarRealm::approach_position () const {
    const plan_position_t at =
      plan (m_landing_pad) + plan_displacement (0.0f * u::m, -145.0f * u::m);
    const meters_t ground = elevation_at (at);
    return at_height (at, ground + 88.0f * u::m);
  }

  position_t LunarRealm::flag_position () const {
    return m_flag_pos;
  }

  position_t LunarRealm::plaque_position () const {
    return m_plaque_pos;
  }

  position_t LunarRealm::lm_position () const {
    return m_lm_pos;
  }

  position_t LunarRealm::lrv_position () const {
    return m_lrv_pos;
  }

  position_t LunarRealm::alsep_position () const {
    return m_alsep_pos;
  }

  meters_t LunarRealm::elevation_at (plan_position_t at) const {
    const plan_position_t clamped = clamp_to_basin (at);
    return terrain::surface_elevation_value (
             spatial::sample<terrain::surface_elevation> (
               m_surface, at_height (clamped, 0.0f * u::m))) *
           u::m;
  }

  direction_t LunarRealm::normal_at (plan_position_t at) const {
    const plan_position_t clamped = clamp_to_basin (at);
    const auto n = spatial::sample<terrain::terrain_normal> (
      m_surface, at_height (clamped, 0.0f * u::m));
    const auto& v = n.numerical_value_ref_in (one);
    return length2 (v) > 1e-4f ? unit_direction (normalized (v))
                               : unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
  }

  bool LunarRealm::in_bounds (plan_position_t at) const {
    constexpr meters_t margin = 65.0f * u::m;
    return x_of (at) >= margin && x_of (at) <= domain_extent - margin &&
           z_of (at) >= margin && z_of (at) <= domain_extent - margin;
  }

  plan_position_t LunarRealm::clamp_to_basin (plan_position_t at) const {
    constexpr meters_t margin = 65.0f * u::m;
    return plan_position (
      std::clamp (x_of (at), margin, domain_extent - margin),
      std::clamp (z_of (at), margin, domain_extent - margin));
  }

  void LunarRealm::generate_surface () {
    const plan_position_t center =
      plan_position (0.5f * domain_extent, 0.5f * domain_extent);
    std::mt19937 rng (lr::k_apollo_seed);
    std::uniform_real_distribution<float> unit (0.0f, 1.0f);

    m_craters.clear ();
    struct HeroSpec {
      meters_t dx, dz, radius, depth, rim;
    };
    constexpr std::array<HeroSpec, 4> hero_specs { {
      { -255.0f * u::m,
        290.0f * u::m,
        165.0f * u::m,
        21.0f * u::m,
        5.8f * u::m },
      { 285.0f * u::m,
        215.0f * u::m,
        145.0f * u::m,
        18.5f * u::m,
        5.2f * u::m },
      { -310.0f * u::m,
        -260.0f * u::m,
        195.0f * u::m,
        24.5f * u::m,
        6.4f * u::m },
      { 240.0f * u::m,
        -330.0f * u::m,
        155.0f * u::m,
        19.0f * u::m,
        5.0f * u::m },
    } };
    for (const HeroSpec& spec : hero_specs) {
      m_craters.push_back ({
        .center = center + plan_displacement (spec.dx, spec.dz),
        .radius = spec.radius,
        .depth = spec.depth,
        .rim_height = spec.rim,
        .central_peak = spec.depth * 0.24f,
      });
    }

    m_craters.push_back ({
      .center = center + plan_displacement (62.0f * u::m, 48.0f * u::m),
      .radius = 22.0f * u::m,
      .depth = 3.4f * u::m,
      .rim_height = 1.25f * u::m,
      .central_peak = 0.0f * u::m,
    });
    m_craters.push_back ({
      .center = center + plan_displacement (-68.0f * u::m, 56.0f * u::m),
      .radius = 28.0f * u::m,
      .depth = 4.2f * u::m,
      .rim_height = 1.55f * u::m,
      .central_peak = 0.0f * u::m,
    });

    for (int i = 0; i < 20; ++i) {
      const radians_t ang = unit (rng) * lr::mp::tau;
      const meters_t dist = (155.0f + 780.0f * std::sqrt (unit (rng))) * u::m;
      const meters_t radius = (34.0f + 56.0f * unit (rng)) * u::m;
      const meters_t depth = radius * (0.115f + 0.035f * unit (rng));
      m_craters.push_back ({
        .center = center + plan_displacement (dist * libm::cos (ang),
                                              dist * libm::sin (ang)),
        .radius = radius,
        .depth = depth,
        .rim_height = depth * 0.28f,
        .central_peak = radius > 72.0f * u::m ? depth * 0.16f : 0.0f * u::m,
      });
    }

    for (int i = 0; i < 64; ++i) {
      const radians_t ang = unit (rng) * lr::mp::tau;
      const meters_t dist = (88.0f + 950.0f * std::sqrt (unit (rng))) * u::m;
      const meters_t radius = (9.0f + 22.0f * unit (rng)) * u::m;
      const meters_t depth = radius * (0.12f + 0.04f * unit (rng));
      m_craters.push_back ({
        .center = center + plan_displacement (dist * libm::cos (ang),
                                              dist * libm::sin (ang)),
        .radius = radius,
        .depth = depth,
        .rim_height = depth * 0.26f,
        .central_peak = 0.0f * u::m,
      });
    }

    const terrain::TerrainDomain& dom = m_surface.domain ();
    auto& elev_col = spatial::get<terrain::surface_elevation> (m_surface);
    auto& norm_col = spatial::get<terrain::terrain_normal> (m_surface);
    auto& sed_col = spatial::get<terrain::sediment_thickness> (m_surface);

    const std::size_t w = dom.width ();
    const std::size_t h = dom.height ();
    const meters_t dx = dom.spacing_x ();
    const meters_t dz = dom.spacing_z ();

    for (std::size_t rz = 0; rz < h; ++rz) {
      const meters_t z = static_cast<float> (rz) * dz;
      for (std::size_t rx = 0; rx < w; ++rx) {
        const meters_t x = static_cast<float> (rx) * dx;
        const plan_position_t pt = plan_position (x, z);
        const meters_t pad_dist = hypot (pt - center);

        const proportion_t rim_t =
          lr::prop (smoothstep (520.0f, 1120.0f, meters_value (pad_dist)));
        const proportion_t highland_noise =
          lr::fbm_2d (lr::mag (meters_value (x) * 0.0022f),
                      lr::mag (meters_value (z) * 0.0022f),
                      4,
                      101u);
        const meters_t mare_undul =
          (lr::fbm_2d (lr::mag (meters_value (x) * 0.0085f),
                       lr::mag (meters_value (z) * 0.0085f),
                       3,
                       211u)
             .numerical_value_in (one) -
           0.5f) *
          4.2f * u::m;
        const meters_t fine_ripple =
          (lr::fbm_2d (lr::mag (meters_value (x) * 0.038f),
                       lr::mag (meters_value (z) * 0.038f),
                       2,
                       307u)
             .numerical_value_in (one) -
           0.5f) *
          0.55f * u::m;

        const proportion_t pad_keep =
          lr::prop (smoothstep (36.0f, 92.0f, meters_value (pad_dist)));
        const scale_factor_t rim_sq =
          (rim_t.numerical_value_in (one) * rim_t.numerical_value_in (one)) *
          scale_factor[one];
        meters_t y =
          base_elevation +
          mare_undul * (0.08f + 0.92f * pad_keep.numerical_value_in (one)) +
          fine_ripple * (0.22f + 0.78f * pad_keep.numerical_value_in (one)) +
          (42.0f + 88.0f * highland_noise.numerical_value_in (one)) *
            rim_sq.numerical_value_in (one) * u::m;

        for (const Crater& c : m_craters) {
          const meters_t d = hypot (pt - c.center);
          const magnitude_t u_r =
            lr::mag ((d / c.radius).numerical_value_in (one));
          if (scalar_value (u_r) >= 2.15f)
            continue;
          if (scalar_value (u_r) < 1.0f) {
            const proportion_t bowl =
              lr::prop (1.0f - scalar_value (u_r) * scalar_value (u_r));
            const proportion_t rim_lip =
              lr::prop (smoothstep (0.72f, 1.0f, scalar_value (u_r)));
            y -= c.depth * (bowl.numerical_value_in (one) *
                            (1.0f - 0.15f * rim_lip.numerical_value_in (one)));
            y += c.rim_height * (rim_lip.numerical_value_in (one) *
                                 rim_lip.numerical_value_in (one));
            if (c.central_peak > 0.0f * u::m && scalar_value (u_r) < 0.34f) {
              const proportion_t pk =
                lr::prop (1.0f - scalar_value (u_r) / 0.34f);
              const magnitude_t pk_s = lr::mag (
                pk.numerical_value_in (one) * pk.numerical_value_in (one) *
                (3.0f - 2.0f * pk.numerical_value_in (one)));
              y += c.central_peak * scalar_value (pk_s);
            }
          } else {
            const proportion_t skirt =
              lr::prop (1.0f - smoothstep (1.0f, 2.15f, scalar_value (u_r)));
            y += c.rim_height * (skirt.numerical_value_in (one) *
                                 skirt.numerical_value_in (one));
          }
        }

        const std::size_t idx = dom.offset ({ rx, rz });
        elev_col[idx] = terrain::surface_elevation_point (y);
        sed_col[idx] = 0.25f * terrain::sediment_thickness[u::m];
      }
    }

    for (std::size_t rz = 0; rz < h; ++rz) {
      const std::size_t zm = rz > 0 ? rz - 1 : 0;
      const std::size_t zp = rz + 1 < h ? rz + 1 : h - 1;
      for (std::size_t rx = 0; rx < w; ++rx) {
        const std::size_t xm = rx > 0 ? rx - 1 : 0;
        const std::size_t xp = rx + 1 < w ? rx + 1 : w - 1;
        const meters_t h_xm =
          terrain::surface_elevation_value (elev_col[dom.offset ({ xm, rz })]) *
          u::m;
        const meters_t h_xp =
          terrain::surface_elevation_value (elev_col[dom.offset ({ xp, rz })]) *
          u::m;
        const meters_t h_zm =
          terrain::surface_elevation_value (elev_col[dom.offset ({ rx, zm })]) *
          u::m;
        const meters_t h_zp =
          terrain::surface_elevation_value (elev_col[dom.offset ({ rx, zp })]) *
          u::m;
        const meters_t span_x = static_cast<float> (xp - xm) * dx;
        const meters_t span_z = static_cast<float> (zp - zm) * dz;
        const direction_t n = unit_direction (normalized (
          Vec3 (-((h_xp - h_xm) / span_x).numerical_value_in (one),
                1.0f,
                -((h_zp - h_zm) / span_z).numerical_value_in (one))));
        norm_col[dom.offset ({ rx, rz })] =
          direction_value (n) * terrain::terrain_normal[one];
      }
    }
  }

  void LunarRealm::populate_landmarks () {
    const plan_position_t center =
      plan_position (0.5f * domain_extent, 0.5f * domain_extent);
    const auto grounded = [&] (meters_t dx, meters_t dz) {
      const plan_position_t p = center + plan_displacement (dx, dz);
      return at_height (p, elevation_at (p));
    };

    m_landing_pad = grounded (0.0f * u::m, 0.0f * u::m);
    m_flag_pos = grounded (13.5f * u::m, 16.5f * u::m);
    m_plaque_pos = grounded (9.8f * u::m, 14.2f * u::m);
    m_lm_pos = grounded (-21.0f * u::m, 25.0f * u::m);
    m_lrv_pos = grounded (22.5f * u::m, 8.5f * u::m);
    m_alsep_pos = grounded (18.0f * u::m, 24.5f * u::m);

    std::mt19937 rng (lr::k_apollo_seed + 42u);
    std::uniform_real_distribution<float> unit (0.0f, 1.0f);
    m_boulders.clear ();
    std::vector<mov::Trunk> colliders;

    const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    colliders.push_back ({ .root = m_flag_pos,
                           .axis = up,
                           .height = 3.1f * u::m,
                           .radius = 0.22f * u::m });
    colliders.push_back ({ .root = m_plaque_pos,
                           .axis = up,
                           .height = 1.4f * u::m,
                           .radius = 0.55f * u::m });
    colliders.push_back ({ .root = m_lm_pos,
                           .axis = up,
                           .height = 3.4f * u::m,
                           .radius = 3.1f * u::m });
    colliders.push_back ({ .root = m_lrv_pos,
                           .axis = up,
                           .height = 1.6f * u::m,
                           .radius = 1.45f * u::m });
    colliders.push_back ({ .root = m_alsep_pos,
                           .axis = up,
                           .height = 1.5f * u::m,
                           .radius = 0.95f * u::m });

    for (int i = 0; i < 48; ++i) {
      const radians_t ang = unit (rng) * lr::mp::tau;
      const meters_t dist =
        i < 16 ? (26.0f + 58.0f * unit (rng)) * u::m
               : (84.0f + 360.0f * std::sqrt (unit (rng))) * u::m;
      const plan_position_t p =
        center +
        plan_displacement (dist * libm::cos (ang), dist * libm::sin (ang));
      if (hypot (p - plan (m_lm_pos)) < 7.0f * u::m ||
          hypot (p - plan (m_lrv_pos)) < 5.5f * u::m ||
          hypot (p - plan (m_flag_pos)) < 4.5f * u::m ||
          hypot (p - plan (m_alsep_pos)) < 4.5f * u::m)
        continue;
      const meters_t radius = (0.55f + 1.85f * unit (rng) * unit (rng)) * u::m;
      const position_t pos = at_height (p, elevation_at (p));
      m_boulders.push_back (
        { .position = pos,
          .radius = radius,
          .yaw = unit (rng) * lr::mp::tau,
          .seed = lr::k_apollo_seed + static_cast<std::uint32_t> (i) * 193u });
      if (radius >= 0.72f * u::m) {
        colliders.push_back ({ .root = pos,
                               .axis = up,
                               .height = radius * 1.15f,
                               .radius = radius * 0.85f });
      }
    }
    for (int i = 0; i < 88; ++i) {
      const radians_t ang = unit (rng) * lr::mp::tau;
      const meters_t dist = (9.5f + 74.0f * std::sqrt (unit (rng))) * u::m;
      const plan_position_t p =
        center +
        plan_displacement (dist * libm::cos (ang), dist * libm::sin (ang));
      if (hypot (p - center) < 9.0f * u::m ||
          hypot (p - plan (m_lm_pos)) < 4.8f * u::m ||
          hypot (p - plan (m_lrv_pos)) < 2.8f * u::m ||
          hypot (p - plan (m_plaque_pos)) < 1.8f * u::m)
        continue;
      const meters_t radius = (0.12f + 0.30f * unit (rng) * unit (rng)) * u::m;
      const position_t pos = at_height (p, elevation_at (p));
      m_boulders.push_back ({ .position = pos,
                              .radius = radius,
                              .yaw = unit (rng) * lr::mp::tau,
                              .seed = lr::k_apollo_seed + 9001u +
                                      static_cast<std::uint32_t> (i) * 257u });
    }

    m_trunks.set_trunks (std::move (colliders),
                         plan_extent (0.0f * u::m, 0.0f * u::m));
    m_trunks.focus (m_landing_pad);
  }

  void LunarRealm::ensure_meshes (render::Renderer& r,
                                  const render::Font* font) {
    if (m_gpu_ready)
      return;
    m_regolith_tex = lr::make_regolith_texture (r);
    bake_terrain_chunks (r);
    bake_earth_orb (r);
    bake_tranquility_base (r, font);
    bake_boulders (r);
    m_gpu_ready = true;
  }

  void LunarRealm::clear_gpu () {
    m_chunks.clear ();
    m_regolith_tex.reset ();
    m_earth_mesh.reset ();
    m_landmarks_mesh.reset ();
    m_boulders_mesh.reset ();
    m_plaque_text.reset ();
    m_gpu_ready = false;
  }

  void LunarRealm::bake_terrain_chunks (render::Renderer& r) {
    m_chunks.clear ();
    const terrain::TerrainDomain& dom = m_surface.domain ();
    const auto& elev_col = spatial::get<terrain::surface_elevation> (m_surface);
    const auto& norm_col = spatial::get<terrain::terrain_normal> (m_surface);
    const std::size_t w = dom.width ();
    const std::size_t h = dom.height ();
    const meters_t dx = dom.spacing_x ();
    const meters_t dz = dom.spacing_z ();
    const plan_position_t center =
      plan_position (0.5f * domain_extent, 0.5f * domain_extent);

    const std::size_t cells_x = w - 1;
    const std::size_t cells_z = h - 1;
    const std::size_t step_x =
      (cells_x + lr::k_chunk_grid - 1) / lr::k_chunk_grid;
    const std::size_t step_z =
      (cells_z + lr::k_chunk_grid - 1) / lr::k_chunk_grid;

    const auto regolith_color = [&] (std::size_t rx, std::size_t rz) {
      const meters_t x = static_cast<float> (rx) * dx;
      const meters_t z = static_cast<float> (rz) * dz;
      const std::size_t idx = dom.offset ({ rx, rz });
      const meters_t y_rel =
        terrain::surface_elevation_value (elev_col[idx]) * u::m -
        base_elevation;
      const auto& n = norm_col[idx].numerical_value_ref_in (one);
      const proportion_t slope =
        lr::prop (1.0f - std::clamp (n[1], 0.0f, 1.0f));
      const proportion_t grain =
        lr::fbm_2d (lr::mag (meters_value (x) * 0.045f),
                    lr::mag (meters_value (z) * 0.045f),
                    3,
                    709u);
      const proportion_t patches =
        lr::fbm_2d (lr::mag (meters_value (x) * 0.009f),
                    lr::mag (meters_value (z) * 0.009f),
                    3,
                    919u);
      const proportion_t highland_frac =
        lr::prop (smoothstep (4.0f, 48.0f, meters_value (y_rel)));
      const proportion_t ejecta_frac =
        lr::prop (smoothstep (0.04f, 0.24f, slope.numerical_value_in (one)));
      const meters_t pad_dist = hypot (plan_position (x, z) - center);
      const proportion_t blast_apron =
        lr::prop (1.0f - smoothstep (10.0f, 34.0f, meters_value (pad_dist)));

      const DisplayColor mare_dark (0.34f, 0.345f, 0.355f);
      const DisplayColor mare_mid (0.48f, 0.485f, 0.495f);
      const DisplayColor highland (0.72f, 0.725f, 0.74f);
      const DisplayColor fresh_ejecta (0.84f, 0.845f, 0.86f);

      DisplayColor c =
        mix_display (mare_dark,
                     mare_mid,
                     patches.numerical_value_in (one) * blend_weight[one]);
      c = mix_display (c,
                       highland,
                       highland_frac.numerical_value_in (one) *
                         blend_weight[one]);
      c = mix_display (c,
                       fresh_ejecta,
                       0.55f * ejecta_frac.numerical_value_in (one) *
                         blend_weight[one]);
      c = mix_display (c,
                       DisplayColor (0.56f, 0.575f, 0.60f),
                       0.30f * blast_apron.numerical_value_in (one) *
                         blend_weight[one]);
      const scale_factor_t micro =
        (0.86f + 0.28f * grain.numerical_value_in (one)) * scale_factor[one];
      return scale_display (c, micro);
    };

    for (int cz = 0; cz < lr::k_chunk_grid; ++cz) {
      const std::size_t z0 = static_cast<std::size_t> (cz) * step_z;
      const std::size_t z1 = std::min (cells_z, z0 + step_z);
      if (z0 >= z1)
        continue;
      for (int cx = 0; cx < lr::k_chunk_grid; ++cx) {
        const std::size_t x0 = static_cast<std::size_t> (cx) * step_x;
        const std::size_t x1 = std::min (cells_x, x0 + step_x);
        if (x0 >= x1)
          continue;

        render::DrawList dl;
        render::DrawState st;
        st.cull = true;
        dl.state (st);
        dl.lit (true);
        dl.fogged (false);
        if (m_regolith_tex)
          dl.set_texture (m_regolith_tex.get ());
        dl.material (lr::p0, 0.94f * proportion[one], lr::p0, lr::p0);
        dl.begin (render::Prim::Triangles);

        meters_t min_y = 1e9f * u::m;
        meters_t max_y = -1e9f * u::m;
        const auto emit_v = [&] (std::size_t rx, std::size_t rz) {
          const std::size_t idx = dom.offset ({ rx, rz });
          const meters_t vx = static_cast<float> (rx) * dx;
          const meters_t vz = static_cast<float> (rz) * dz;
          const meters_t y =
            terrain::surface_elevation_value (elev_col[idx]) * u::m;
          min_y = std::min (min_y, y);
          max_y = std::max (max_y, y);
          dl.color (regolith_color (rx, rz));
          dl.normal (norm_col[idx].numerical_value_in (one));
          dl.uv (meters_value (vx) * 0.085f, meters_value (vz) * 0.085f);
          dl.vertex (meters_value (vx), meters_value (y), meters_value (vz));
        };

        for (std::size_t rz = z0; rz < z1; ++rz) {
          for (std::size_t rx = x0; rx < x1; ++rx) {
            emit_v (rx, rz);
            emit_v (rx, rz + 1);
            emit_v (rx + 1, rz + 1);

            emit_v (rx, rz);
            emit_v (rx + 1, rz + 1);
            emit_v (rx + 1, rz);
          }
        }
        dl.end ();

        const meters_t mid_x = 0.5f * static_cast<float> (x0 + x1) * dx;
        const meters_t mid_z = 0.5f * static_cast<float> (z0 + z1) * dz;
        const meters_t mid_y = 0.5f * (min_y + max_y);
        const meters_t half_x = 0.5f * static_cast<float> (x1 - x0) * dx;
        const meters_t half_z = 0.5f * static_cast<float> (z1 - z0) * dz;
        const meters_t half_y = 0.5f * (max_y - min_y) + 4.0f * u::m;
        const displacement_t ext = displacement (half_x, half_y, half_z);
        m_chunks.push_back ({
          .center = at_height (plan_position (mid_x, mid_z), mid_y),
          .radius = ext.magnitude (),
          .mesh = r.create_mesh (dl),
        });
      }
    }
  }

  void LunarRealm::bake_earth_orb (render::Renderer& r) {
    constexpr int rings = 36;
    constexpr int slices = 56;
    constexpr meters_t radius_m = 112.0f * u::m;
    const direction_t sun = sun_direction ();
    const direction_t view_from_earth =
      unit_direction (normalized (-direction_value (earth_direction ())));

    const auto sample_earth = [&] (const direction_t& n) -> DisplayColor {
      const auto& nv = direction_value (n);
      const direction_t p = unit_direction (Vec3 (
        nv[0] * 0.92f + nv[1] * 0.39f, -nv[0] * 0.39f + nv[1] * 0.92f, nv[2]));
      const auto& pv = direction_value (p);
      const proportion_t lat = lr::prop (std::fabs (pv[1]));
      const proportion_t macro = lr::prop (
        0.55f * lr::fbm_3d (
                  displacement (pv * 1.55f + Vec3 (1.4f, 2.1f, 3.8f)), 4, 1969u)
                  .numerical_value_in (one) +
        0.45f * (0.5f + 0.5f * std::sin (pv[0] * 2.8f + 1.4f * pv[2] + 0.8f) *
                          std::cos (pv[1] * 2.2f - 0.7f * pv[0])));
      const proportion_t detail = lr::fbm_3d (
        displacement (pv * 5.8f + Vec3 (7.2f, 0.8f, 4.1f)), 3, 2001u);
      const proportion_t continent = lr::prop (
        smoothstep (0.435f,
                    0.485f,
                    macro.numerical_value_in (one) +
                      0.16f * (detail.numerical_value_in (one) - 0.5f)));
      const proportion_t ice = lr::prop (
        smoothstep (0.72f,
                    0.84f,
                    lat.numerical_value_in (one) +
                      0.10f * (detail.numerical_value_in (one) - 0.5f)));

      const displacement_t cloud_p =
        displacement (Vec3 (pv[0] * 2.2f + 0.60f * std::sin (pv[1] * 6.5f),
                            pv[1] * 4.2f,
                            pv[2] * 2.2f + 0.60f * std::cos (pv[1] * 6.5f)));
      const proportion_t cloud_raw =
        lr::fbm_3d (cloud_p + displacement (Vec3 (2.7f, 4.3f, 1.8f)), 4, 888u);
      const proportion_t clouds = lr::prop (
        smoothstep (0.44f, 0.59f, cloud_raw.numerical_value_in (one)));

      const DisplayColor deep_ocean (0.03f, 0.11f, 0.38f);
      const DisplayColor shallow_ocean (0.06f, 0.28f, 0.58f);
      const DisplayColor ocean =
        mix_display (deep_ocean,
                     shallow_ocean,
                     smoothstep (0.38f, 0.50f, macro.numerical_value_in (one)) *
                       blend_weight[one]);
      const DisplayColor lush (0.14f, 0.42f, 0.15f);
      const DisplayColor desert (0.76f, 0.60f, 0.34f);
      const proportion_t arid = lr::prop (
        smoothstep (0.10f,
                    0.50f,
                    1.0f -
                      std::fabs (lat.numerical_value_in (one) - 0.28f) * 2.6f) *
        smoothstep (0.32f, 0.62f, detail.numerical_value_in (one)));
      DisplayColor surface = mix_display (
        ocean,
        mix_display (
          lush, desert, arid.numerical_value_in (one) * blend_weight[one]),
        continent.numerical_value_in (one) * blend_weight[one]);
      surface = mix_display (surface,
                             DisplayColor (0.94f, 0.96f, 1.0f),
                             ice.numerical_value_in (one) * blend_weight[one]);
      surface = mix_display (surface,
                             DisplayColor (0.98f, 0.99f, 1.0f),
                             (0.88f * clouds.numerical_value_in (one)) *
                               blend_weight[one]);

      const magnitude_t ndotl = lr::mag (dot (nv, direction_value (sun)));
      const scale_factor_t lit =
        (smoothstep (-0.06f, 0.16f, scalar_value (ndotl)) *
         (0.20f + 0.96f * std::max (0.0f, scalar_value (ndotl)))) *
        scale_factor[one];
      const direction_t half_v = unit_direction (
        normalized (direction_value (sun) + direction_value (view_from_earth)));
      const proportion_t spec = lr::prop (
        (1.0f - continent.numerical_value_in (one)) *
        (1.0f - clouds.numerical_value_in (one)) *
        std::pow (std::max (0.0f, dot (nv, direction_value (half_v))), 26.0f) *
        0.42f * smoothstep (0.0f, 0.25f, scalar_value (ndotl)));
      const proportion_t limb = lr::prop (std::pow (
        1.0f -
          std::clamp (dot (nv, direction_value (view_from_earth)), 0.0f, 1.0f),
        3.0f));
      const proportion_t sunlit_limb =
        lr::prop (limb.numerical_value_in (one) *
                  smoothstep (-0.02f, 0.38f, scalar_value (ndotl)));
      const proportion_t night =
        lr::prop (1.0f - smoothstep (-0.10f, 0.05f, scalar_value (ndotl)));
      const proportion_t cities = lr::prop (
        night.numerical_value_in (one) * continent.numerical_value_in (one) *
        (1.0f - ice.numerical_value_in (one)) *
        (1.0f - 0.7f * clouds.numerical_value_in (one)) *
        smoothstep (0.64f,
                    0.78f,
                    lr::fbm_3d (displacement (pv * 18.0f), 2, 4242u)
                      .numerical_value_in (one)));

      return DisplayColor (
        std::clamp (surface.red * (0.008f + lit.numerical_value_in (one)) +
                      spec.numerical_value_in (one) * 0.85f +
                      sunlit_limb.numerical_value_in (one) * 0.22f +
                      cities.numerical_value_in (one) * 0.75f,
                    0.0f,
                    1.4f),
        std::clamp (surface.green * (0.010f + lit.numerical_value_in (one)) +
                      spec.numerical_value_in (one) * 0.92f +
                      sunlit_limb.numerical_value_in (one) * 0.58f +
                      cities.numerical_value_in (one) * 0.56f,
                    0.0f,
                    1.4f),
        std::clamp (surface.blue * (0.018f + lit.numerical_value_in (one)) +
                      spec.numerical_value_in (one) * 1.05f +
                      sunlit_limb.numerical_value_in (one) * 1.05f +
                      cities.numerical_value_in (one) * 0.22f,
                    0.0f,
                    1.5f));
    };

    render::DrawList dl;
    render::DrawState st;
    st.cull = true;
    dl.state (st);
    dl.lit (false);
    dl.fogged (false);
    dl.begin (render::Prim::Triangles);
    const auto sphere_n = [] (int ri, int si) -> direction_t {
      const radians_t phi =
        (-0.5f * PI + PI * (static_cast<float> (ri) / rings)) * u::rad;
      const radians_t theta =
        lr::mp::tau * (static_cast<float> (si % slices) / slices);
      return unit_direction (Vec3 (libm::cos (phi) * libm::cos (theta),
                                   libm::sin (phi),
                                   libm::cos (phi) * libm::sin (theta)));
    };
    for (int ri = 0; ri < rings; ++ri) {
      for (int si = 0; si < slices; ++si) {
        const direction_t n00 = sphere_n (ri, si);
        const direction_t n10 = sphere_n (ri + 1, si);
        const direction_t n11 = sphere_n (ri + 1, si + 1);
        const direction_t n01 = sphere_n (ri, si + 1);
        const auto emit = [&] (const direction_t& n) {
          dl.color (sample_earth (n));
          dl.normal (direction_value (n));
          dl.vertex (displacement_value (along (n, radius_m)));
        };
        emit (n00);
        emit (n11);
        emit (n10);
        emit (n00);
        emit (n01);
        emit (n11);
      }
    }
    dl.end ();
    m_earth_mesh = r.create_mesh (dl);
  }

  void LunarRealm::bake_tranquility_base (render::Renderer& r,
                                          const render::Font* font) {
    namespace mp = mesh_primitives;
    render::DrawList dl;
    render::DrawState st;
    st.cull = false;
    dl.state (st);
    dl.lit (true);
    dl.fogged (false);

    const direction_t up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    const DisplayColor alum (0.78f, 0.80f, 0.83f);
    const DisplayColor dark_metal (0.16f, 0.17f, 0.19f);
    const DisplayColor kapton_gold (0.86f, 0.64f, 0.14f);
    const DisplayColor kapton_amber (0.68f, 0.44f, 0.09f);
    const DisplayColor foil_silver (0.84f, 0.86f, 0.90f);
    const DisplayColor white_hull (0.92f, 0.93f, 0.95f);

    // 1) Outstretched US/NASA Flag on telescoping aluminum L-bar pole.
    {
      const position_t base = m_flag_pos;
      const direction_t along_flag =
        unit_direction (normalized (Vec3 (0.82f, 0.0f, -0.57f)));
      const direction_t face_n = unit_direction (
        cross (direction_value (up), direction_value (along_flag)));
      const position_t pole_top =
        base + quantity_cast<isq::position_vector> (along (up, 3.05f * u::m));
      const position_t bar_end =
        pole_top +
        quantity_cast<isq::position_vector> (along (along_flag, 1.82f * u::m));

      dl.material (
        0.75f * proportion[one], 0.30f * proportion[one], lr::p0, lr::p0);
      lr::emit_strut (
        dl,
        base - quantity_cast<isq::position_vector> (along (up, 0.25f * u::m)),
        pole_top,
        0.032f * u::m,
        10,
        alum);
      lr::emit_strut (dl, pole_top, bar_end, 0.024f * u::m, 8, alum);

      dl.material (lr::p0, 0.82f * proportion[one], lr::p0, lr::p0);
      constexpr int segs_u = 10;
      constexpr int stripes = 13;
      constexpr meters_t flag_w = 1.76f * u::m;
      constexpr meters_t flag_h = 0.96f * u::m;
      const DisplayColor flag_red (0.76f, 0.11f, 0.15f);
      const DisplayColor flag_white (0.94f, 0.95f, 0.96f);
      const DisplayColor flag_blue (0.09f, 0.17f, 0.46f);

      const auto flag_pt = [&] (proportion_t u_f,
                                proportion_t v_f) -> position_t {
        const meters_t ripple = 0.036f *
                                std::sin (u_f.numerical_value_in (one) * 8.2f +
                                          v_f.numerical_value_in (one) * 1.4f) *
                                (0.25f + 0.75f * u_f.numerical_value_in (one)) *
                                u::m;
        return pole_top +
               quantity_cast<isq::position_vector> (
                 along (along_flag,
                        0.04f * u::m + u_f.numerical_value_in (one) * flag_w) -
                 along (up,
                        0.03f * u::m + v_f.numerical_value_in (one) * flag_h) +
                 along (face_n, ripple));
      };

      dl.begin (render::Prim::Quads);
      for (int s = 0; s < stripes; ++s) {
        const proportion_t v0 = lr::prop (static_cast<float> (s) / stripes);
        const proportion_t v1 = lr::prop (static_cast<float> (s + 1) / stripes);
        for (int iu = 0; iu < segs_u; ++iu) {
          const proportion_t u0 = lr::prop (static_cast<float> (iu) / segs_u);
          const proportion_t u1 =
            lr::prop (static_cast<float> (iu + 1) / segs_u);
          const bool in_canton = (s < 7) && (iu < 4);
          DisplayColor c = (s % 2 == 0) ? flag_red : flag_white;
          if (in_canton)
            c = ((s + iu) % 2 == 0) ? flag_blue
                                    : mix_display (flag_blue,
                                                   flag_white,
                                                   0.26f * blend_weight[one]);
          const position_t p00 = flag_pt (u0, v0);
          const position_t p10 = flag_pt (u1, v0);
          const position_t p11 = flag_pt (u1, v1);
          const position_t p01 = flag_pt (u0, v1);
          const direction_t n = unit_direction (
            normalized (cross (position_value (p01) - position_value (p00),
                               position_value (p10) - position_value (p00))));
          dl.color (c);
          dl.normal (direction_value (n));
          dl.vertex (position_value (p00));
          dl.vertex (position_value (p10));
          dl.vertex (position_value (p11));
          dl.vertex (position_value (p01));
        }
      }
      dl.end ();
    }

    // 2) Tranquility Base Commemorative Stainless-Steel Plaque Lectern.
    {
      const direction_t fwd =
        unit_direction (normalized (Vec3 (-0.52f, 0.0f, -0.85f)));
      const direction_t right =
        unit_direction (cross (direction_value (up), direction_value (fwd)));
      dl.material (
        0.45f * proportion[one], 0.45f * proportion[one], lr::p0, lr::p0);
      lr::emit_oriented_box (dl,
                             m_plaque_pos,
                             right,
                             up,
                             fwd,
                             0.52f * u::m,
                             -0.25f * u::m,
                             0.18f * u::m,
                             0.36f * u::m,
                             dark_metal);
      lr::emit_oriented_box (dl,
                             m_plaque_pos,
                             right,
                             up,
                             fwd,
                             0.12f * u::m,
                             0.18f * u::m,
                             1.05f * u::m,
                             0.10f * u::m,
                             alum);
      const direction_t tilt_n = unit_direction (normalized (
        direction_value (fwd) * 0.80f + direction_value (up) * 0.60f));
      const direction_t tilt_up = unit_direction (
        cross (direction_value (tilt_n), direction_value (right)));
      const position_t board_center =
        m_plaque_pos +
        quantity_cast<isq::position_vector> (along (up, 1.12f * u::m));
      lr::emit_oriented_box (dl,
                             board_center,
                             right,
                             tilt_up,
                             tilt_n,
                             0.56f * u::m,
                             -0.30f * u::m,
                             0.30f * u::m,
                             0.025f * u::m,
                             DisplayColor (0.20f, 0.22f, 0.25f));
      lr::emit_oriented_box (dl,
                             board_center,
                             right,
                             tilt_up,
                             tilt_n,
                             0.59f * u::m,
                             -0.33f * u::m,
                             0.33f * u::m,
                             0.015f * u::m,
                             alum);

      if (font) {
        render::TextList tl;
        render::TextStyle title;
        title.size = 76.0f;
        title.red = 0.96f;
        title.green = 0.94f;
        title.blue = 0.86f;
        title.alpha = 1.0f;
        title.tracking = 0.08f;
        render::TextStyle body = title;
        body.size = 54.0f;
        body.tracking = 0.04f;
        font->draw (tl,
                    520.0f,
                    150.0f,
                    "TRANQUILITY BASE",
                    title,
                    render::TextAlign::Center);
        font->draw (tl,
                    520.0f,
                    265.0f,
                    "WE CAME IN PEACE",
                    body,
                    render::TextAlign::Center);
        font->draw (tl,
                    520.0f,
                    355.0f,
                    "FOR ALL MANKIND",
                    body,
                    render::TextAlign::Center);
        const position_t text_origin =
          board_center +
          quantity_cast<isq::position_vector> (along (right, -0.52f * u::m) +
                                               along (tilt_up, 0.26f * u::m) +
                                               along (tilt_n, 0.032f * u::m));
        tl.place (position_value (text_origin),
                  direction_value (right) * 0.001f,
                  direction_value (tilt_up) * 0.001f);
        m_plaque_text = r.create_world_text (tl);
      }
    }

    // 3) Apollo Lunar Module ("Eagle") Gold-Foil Descent Stage + 4 Spider Legs.
    {
      const position_t lm = m_lm_pos;
      const meters_t deck_y0 = 1.05f * u::m;
      const meters_t deck_y1 = 2.68f * u::m;
      const meters_t oct_r = 2.18f * u::m;

      dl.material (
        0.72f * proportion[one], 0.34f * proportion[one], lr::p0, lr::p0);
      mp::emit_cyl_y (dl,
                      x_of (lm),
                      z_of (lm),
                      y_of (lm) + deck_y0,
                      y_of (lm) + deck_y1,
                      oct_r,
                      oct_r * 0.97f,
                      8,
                      kapton_gold);
      mp::emit_cyl_y (dl,
                      x_of (lm),
                      z_of (lm),
                      y_of (lm) + deck_y0 + 0.14f * u::m,
                      y_of (lm) + deck_y0 + 0.72f * u::m,
                      oct_r * 1.02f,
                      oct_r * 1.02f,
                      8,
                      kapton_amber);
      dl.material (
        0.65f * proportion[one], 0.38f * proportion[one], lr::p0, lr::p0);
      mp::emit_cyl_y (dl,
                      x_of (lm),
                      z_of (lm),
                      y_of (lm) + deck_y1,
                      y_of (lm) + deck_y1 + 0.32f * u::m,
                      1.15f * u::m,
                      0.96f * u::m,
                      12,
                      foil_silver);
      dl.material (
        0.35f * proportion[one], 0.52f * proportion[one], lr::p0, lr::p0);
      mp::emit_cyl_y (dl,
                      x_of (lm),
                      z_of (lm),
                      y_of (lm) + 0.28f * u::m,
                      y_of (lm) + deck_y0 + 0.05f * u::m,
                      0.68f * u::m,
                      0.32f * u::m,
                      14,
                      dark_metal);

      for (int leg = 0; leg < 4; ++leg) {
        const radians_t ang =
          (0.25f * PI + 0.5f * PI * static_cast<float> (leg)) * u::rad;
        const direction_t radial =
          unit_direction (Vec3 (libm::cos (ang), 0.0f, libm::sin (ang)));
        const direction_t tang =
          unit_direction (Vec3 (-libm::sin (ang), 0.0f, libm::cos (ang)));
        const plan_position_t foot_plan =
          plan (lm) + plan_displacement (3.85f * u::m * libm::cos (ang),
                                         3.85f * u::m * libm::sin (ang));
        const position_t foot = at_height (foot_plan, elevation_at (foot_plan));
        const position_t knee =
          lm + quantity_cast<isq::position_vector> (
                 along (radial, 2.88f * u::m) + along (up, 1.55f * u::m));
        const position_t top_mount = lm + quantity_cast<isq::position_vector> (
                                            along (radial, 2.02f * u::m) +
                                            along (up, deck_y1 - 0.14f * u::m));
        const position_t bot_l =
          lm + quantity_cast<isq::position_vector> (
                 along (radial, 1.98f * u::m) + along (tang, 0.72f * u::m) +
                 along (up, deck_y0 + 0.18f * u::m));
        const position_t bot_r =
          lm + quantity_cast<isq::position_vector> (
                 along (radial, 1.98f * u::m) - along (tang, 0.72f * u::m) +
                 along (up, deck_y0 + 0.18f * u::m));

        dl.material (
          0.72f * proportion[one], 0.34f * proportion[one], lr::p0, lr::p0);
        lr::emit_strut (dl, top_mount, knee, 0.075f * u::m, 8, kapton_gold);
        lr::emit_strut (dl, knee, foot, 0.068f * u::m, 8, kapton_gold);
        lr::emit_strut (dl, bot_l, knee, 0.048f * u::m, 6, alum);
        lr::emit_strut (dl, bot_r, knee, 0.048f * u::m, 6, alum);
        mp::emit_cyl_y (dl,
                        x_of (foot),
                        z_of (foot),
                        y_of (foot) - 0.06f * u::m,
                        y_of (foot) + 0.12f * u::m,
                        0.52f * u::m,
                        0.44f * u::m,
                        12,
                        kapton_gold);
        if (leg == 0) {
          for (int r_i = 0; r_i < 6; ++r_i) {
            const proportion_t t =
              lr::prop (0.18f + 0.13f * static_cast<float> (r_i));
            const position_t p = position (
              position_value (foot) * (1.0f - t.numerical_value_in (one)) +
              position_value (knee) * t.numerical_value_in (one) +
              direction_value (radial) * 0.14f);
            const position_t ra = p - quantity_cast<isq::position_vector> (
                                        along (tang, 0.24f * u::m));
            const position_t rb = p + quantity_cast<isq::position_vector> (
                                        along (tang, 0.24f * u::m));
            lr::emit_strut (dl, ra, rb, 0.022f * u::m, 6, alum);
          }
        }
      }
    }

    // 4) Lunar Roving Vehicle (LRV Moon Buggy) with wire wheels & umbrella
    // dish.
    {
      const position_t lrv = m_lrv_pos;
      const direction_t fwd =
        unit_direction (normalized (Vec3 (-0.64f, 0.0f, 0.77f)));
      const direction_t right =
        unit_direction (cross (direction_value (fwd), direction_value (up)));
      dl.material (
        0.60f * proportion[one], 0.42f * proportion[one], lr::p0, lr::p0);
      lr::emit_oriented_box (dl,
                             lrv,
                             right,
                             up,
                             fwd,
                             0.92f * u::m,
                             0.42f * u::m,
                             0.54f * u::m,
                             1.52f * u::m,
                             alum);
      lr::emit_oriented_box (
        dl,
        lrv + quantity_cast<isq::position_vector> (along (fwd, 1.02f * u::m)),
        right,
        up,
        fwd,
        0.64f * u::m,
        0.54f * u::m,
        0.92f * u::m,
        0.42f * u::m,
        kapton_gold);
      for (const meters_t sx : { -0.44f * u::m, 0.44f * u::m }) {
        const position_t seat =
          lrv + quantity_cast<isq::position_vector> (along (right, sx) -
                                                     along (fwd, 0.18f * u::m));
        lr::emit_oriented_box (dl,
                               seat,
                               right,
                               up,
                               fwd,
                               0.26f * u::m,
                               0.56f * u::m,
                               0.64f * u::m,
                               0.26f * u::m,
                               white_hull);
        lr::emit_oriented_box (dl,
                               seat - quantity_cast<isq::position_vector> (
                                        along (fwd, 0.24f * u::m)),
                               right,
                               up,
                               fwd,
                               0.26f * u::m,
                               0.62f * u::m,
                               1.26f * u::m,
                               0.04f * u::m,
                               white_hull);
      }
      for (const meters_t sx : { -0.98f * u::m, 0.98f * u::m }) {
        for (const meters_t sz : { -1.10f * u::m, 1.10f * u::m }) {
          const position_t hub = lrv + quantity_cast<isq::position_vector> (
                                         along (right, sx) + along (fwd, sz) +
                                         along (up, 0.41f * u::m));
          const meters_t half_w =
            sx > 0.0f * u::m ? 0.12f * u::m : -0.12f * u::m;
          const position_t w_in =
            hub - quantity_cast<isq::position_vector> (along (right, half_w));
          const position_t w_out =
            hub + quantity_cast<isq::position_vector> (along (right, half_w));
          lr::emit_strut (dl,
                          w_in,
                          w_out,
                          0.41f * u::m,
                          14,
                          DisplayColor (0.34f, 0.35f, 0.37f));
          lr::emit_oriented_box (dl,
                                 hub + quantity_cast<isq::position_vector> (
                                         along (up, 0.45f * u::m)),
                                 right,
                                 up,
                                 fwd,
                                 0.16f * u::m,
                                 0.0f * u::m,
                                 0.05f * u::m,
                                 0.44f * u::m,
                                 white_hull);
        }
      }
      const position_t mast_base =
        lrv + quantity_cast<isq::position_vector> (along (right, 0.56f * u::m) +
                                                   along (fwd, 0.85f * u::m) +
                                                   along (up, 0.90f * u::m));
      const position_t dish_hub =
        mast_base +
        quantity_cast<isq::position_vector> (along (up, 1.18f * u::m));
      lr::emit_strut (dl, mast_base, dish_hub, 0.028f * u::m, 6, alum);
      const direction_t to_earth = earth_direction ();
      const auto& ev = direction_value (to_earth);
      const direction_t du =
        unit_direction (normalized (cross (ev, Vec3 (0.0f, 1.0f, 0.0f))));
      const direction_t dv = unit_direction (cross (ev, direction_value (du)));
      dl.color (kapton_gold);
      dl.begin (render::Prim::Triangles);
      constexpr int ribs = 12;
      for (int i = 0; i < ribs; ++i) {
        const radians_t a0 = mp::tau * (static_cast<float> (i) / ribs);
        const radians_t a1 = mp::tau * (static_cast<float> (i + 1) / ribs);
        const position_t rim0 =
          dish_hub + quantity_cast<isq::position_vector> (
                       along (du, 0.58f * u::m * libm::cos (a0)) +
                       along (dv, 0.58f * u::m * libm::sin (a0)) +
                       along (to_earth, 0.18f * u::m));
        const position_t rim1 =
          dish_hub + quantity_cast<isq::position_vector> (
                       along (du, 0.58f * u::m * libm::cos (a1)) +
                       along (dv, 0.58f * u::m * libm::sin (a1)) +
                       along (to_earth, 0.18f * u::m));
        dl.normal (ev);
        dl.vertex (position_value (dish_hub));
        dl.vertex (position_value (rim0));
        dl.vertex (position_value (rim1));
      }
      dl.end ();
      lr::emit_strut (dl,
                      dish_hub,
                      dish_hub + quantity_cast<isq::position_vector> (
                                   along (to_earth, 0.42f * u::m)),
                      0.018f * u::m,
                      6,
                      alum);
    }

    // 5) ALSEP Science Station & Laser Retroreflector Array.
    {
      const position_t al = m_alsep_pos;
      const direction_t to_earth = earth_direction ();
      const direction_t right = unit_direction (
        normalized (cross (direction_value (to_earth), direction_value (up))));
      const direction_t panel_up = unit_direction (
        cross (direction_value (right), direction_value (to_earth)));
      dl.material (
        0.45f * proportion[one], 0.30f * proportion[one], lr::p0, lr::p0);
      lr::emit_oriented_box (
        dl,
        al + quantity_cast<isq::position_vector> (along (up, 0.52f * u::m)),
        right,
        panel_up,
        to_earth,
        0.48f * u::m,
        -0.36f * u::m,
        0.36f * u::m,
        0.04f * u::m,
        DisplayColor (0.14f, 0.18f, 0.28f));
      lr::emit_strut (
        dl,
        al,
        al + quantity_cast<isq::position_vector> (along (up, 0.52f * u::m)),
        0.038f * u::m,
        8,
        alum);
      const position_t rtg =
        al + quantity_cast<isq::position_vector> (along (right, 1.35f * u::m));
      mp::emit_cyl_y (dl,
                      x_of (rtg),
                      z_of (rtg),
                      y_of (rtg),
                      y_of (rtg) + 0.72f * u::m,
                      0.14f * u::m,
                      0.14f * u::m,
                      10,
                      dark_metal);
    }

    m_landmarks_mesh = r.create_mesh (dl);
  }

  void LunarRealm::bake_boulders (render::Renderer& r) {
    render::DrawList dl;
    render::DrawState st;
    st.cull = true;
    dl.state (st);
    dl.lit (true);
    dl.fogged (false);
    dl.material (lr::p0, 0.92f * proportion[one], lr::p0, lr::p0);
    for (const Boulder& b : m_boulders)
      lr::emit_lunar_boulder (dl, b.position, b.radius, b.yaw, b.seed);
    m_boulders_mesh = r.create_mesh (dl);
  }

  void LunarRealm::cast_shadows (render::Renderer& r,
                                 const position_t& camera) {
    if (!m_gpu_ready)
      return;
    for (const TerrainChunk& ch : m_chunks) {
      const displacement_t d =
        quantity_cast<isq::displacement> (ch.center - camera);
      if (d.magnitude () < ch.radius + 320.0f * u::m && ch.mesh)
        r.draw_mesh (*ch.mesh, Mat4::identity ());
    }
    if (m_landmarks_mesh)
      r.draw_mesh (*m_landmarks_mesh, Mat4::identity ());
    if (m_boulders_mesh)
      r.draw_mesh (*m_boulders_mesh, Mat4::identity ());
  }

  void
  LunarRealm::draw (render::Renderer& r, const position_t& camera, seconds_t) {
    if (!m_gpu_ready)
      return;
    if (m_earth_mesh) {
      const position_t earth_center =
        camera + quantity_cast<isq::position_vector> (
                   along (earth_direction (), 1450.0f * u::m));
      r.draw_mesh (*m_earth_mesh,
                   Mat4::translation (position_value (earth_center)));
    }
    for (const TerrainChunk& ch : m_chunks) {
      if (ch.mesh && r.in_scene (ch.center, ch.radius))
        r.draw_mesh (*ch.mesh, Mat4::identity ());
    }
    if (m_landmarks_mesh)
      r.draw_mesh (*m_landmarks_mesh, Mat4::identity ());
    if (m_boulders_mesh)
      r.draw_mesh (*m_boulders_mesh, Mat4::identity ());
    if (m_plaque_text)
      r.draw_world_text (*m_plaque_text);
  }

  void LunarRealm::draw_glows (render::Renderer& r,
                               const position_t& camera,
                               seconds_t time) {
    if (!m_gpu_ready)
      return;
    namespace mp = mesh_primitives;
    render::DrawList dl;
    render::DrawState st;
    st.blend = true;
    st.additive = true;
    st.depth_write = false;
    st.cull = false;
    dl.state (st);
    dl.lit (false);
    dl.fogged (false);
    dl.set_texture (mp::glow_disc (r));
    dl.begin (render::Prim::Quads);

    const position_t earth_pos =
      camera + quantity_cast<isq::position_vector> (
                 along (earth_direction (), 1495.0f * u::m) +
                 along (sun_direction (), 24.0f * u::m));
    mp::emit_halo (dl,
                   camera,
                   earth_pos,
                   132.0f * u::m,
                   DisplayColor (0.20f, 0.54f, 1.0f),
                   0.22f * proportion[one]);

    const position_t sun_pos =
      camera + quantity_cast<isq::position_vector> (
                 along (sun_direction (), 1600.0f * u::m));
    mp::emit_halo (dl,
                   camera,
                   sun_pos,
                   145.0f * u::m,
                   DisplayColor (1.0f, 0.98f, 0.90f),
                   0.48f * proportion[one]);
    mp::emit_halo (dl,
                   camera,
                   sun_pos,
                   38.0f * u::m,
                   DisplayColor (1.0f, 1.0f, 0.98f),
                   lr::p1);

    const proportion_t blink =
      lr::prop (0.5f + 0.5f * std::sin (seconds_value (time) * 3.8f));
    if (blink > 0.35f * proportion[one]) {
      const position_t lm_beacon =
        m_lm_pos + quantity_cast<isq::position_vector> (
                     displacement (0.0f * u::m, 3.12f * u::m, 0.0f * u::m));
      mp::emit_halo (dl,
                     camera,
                     lm_beacon,
                     0.72f * u::m,
                     DisplayColor (1.0f, 0.72f, 0.22f),
                     0.75f * blink);
    }
    const proportion_t alsep_blink =
      lr::prop (0.5f + 0.5f * std::sin (seconds_value (time) * 2.4f + 1.5f));
    if (alsep_blink > 0.35f * proportion[one]) {
      const position_t al_beacon =
        m_alsep_pos + quantity_cast<isq::position_vector> (
                        displacement (0.0f * u::m, 0.96f * u::m, 0.0f * u::m));
      mp::emit_halo (dl,
                     camera,
                     al_beacon,
                     0.45f * u::m,
                     DisplayColor (0.32f, 0.96f, 0.58f),
                     0.65f * alsep_blink);
    }
    dl.end ();

    if (!dl.empty ())
      r.draw_list (dl);
  }
}
