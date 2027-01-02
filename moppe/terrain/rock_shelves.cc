#include <moppe/terrain/rock_shelves.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/parallel.hh>
#include <moppe/terrain/biomes.hh>
#include <moppe/terrain/glacier_tongue.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace moppe::terrain {
  namespace {
    constexpr proportion_t full_rock = 1.f * proportion[one];
  }

  RockShelves::RockShelves (const map::SurfaceReadings& readings,
                            const map::SurfaceGeometry& ground,
                            const WaterSheets& water,
                            std::uint32_t seed)
      : m_seed (seed) {
    const auto& alvar = spatial::get<map::alvar_abundance> (readings);
    const auto& rock = spatial::get<map::bedrock_exposure> (readings);
    const auto& shore = spatial::get<map::waterline_distance> (readings);
    const auto& trail = spatial::get<map::trail_influence> (readings);
    const auto& home = spatial::get<map::home_base_influence> (readings);
    const auto& wet = spatial::get<map::surface_moisture> (readings);
    const auto count = readings.domain ().size ();
    if (alvar.empty () || rock.empty ())
      return;
    // Two bits per coarse cell, 4 MiB on the 80 km map. Keep both the
    // coast and the approaches to the trail clear of new ledges.
    m_exposure.resize ((count + 3) / 4);
    const GlacierTongue glacier (readings, ground, water);
    if (has_provinces (readings.domain ()))
      m_sand_and_ice.resize (m_exposure.size ());
    parallel_for (m_exposure.size (), 16384, [&] (auto first, auto last) {
      for (std::size_t b = first; b < last; ++b) {
        unsigned packed = 0;
        for (std::size_t k = 0; k < 4 && 4 * b + k < count; ++k) {
          const auto i = 4 * b + k;
          const proportion_t exposed =
            std::max (band (0.18f * full_rock, 0.62f * full_rock, alvar[i]),
                      band (0.12f * full_rock, 0.52f * full_rock, rock[i]));
          if (shore[i] < 7.9f * u::m || trail[i] > 0.42f * full_rock ||
              home[i] > 0.01f * full_rock)
            continue;
          auto strength = exposed;
          if (!m_sand_and_ice.empty ()) {
            // High nibble: transverse ice folds. Low nibble: sand.
            if (glacier[i] > .35f * full_rock) {
              m_sand_and_ice[b] |= 1u << (4 + k);
              packed |= 3u << (2 * k);
              continue;
            }
            const auto sand = provinces (readings, ground, water, i).desert;
            if (sand > exposed) {
              strength = sand;
              m_sand_and_ice[b] |= 1u << k;
            }
          }
          if (strength == 0.f * full_rock)
            continue;
          const auto dry =
            full_rock - band (0.32f * full_rock, 0.62f * full_rock, wet[i]);
          const auto clear =
            full_rock - band (0.f * full_rock, 0.42f * full_rock, trail[i]);
          const auto cover = portion (portion (strength, dry), clear);
          packed |= static_cast<unsigned> (
                      std::lround (3.f * cover.numerical_value_in (one)))
                    << (2 * k);
        }
        m_exposure[b] = static_cast<std::uint8_t> (packed);
      }
    });
  }

  void RockShelves::shape (const TerrainDomain& domain,
                           std::span<const SurfaceElevation> coarse,
                           const TileBounds& tile,
                           std::size_t factor,
                           std::span<SurfaceElevation> heights) const {
    if (m_exposure.empty ())
      return;
    const auto w = tile.coarse_width * factor;
    const auto h = tile.coarse_height * factor;
    if (factor < 2 || heights.size () != w * h ||
        m_exposure.size () != (domain.size () + 3) / 4)
      throw std::invalid_argument ("invalid rock shelf tile");
    const auto exposure = [&] (std::size_t x, std::size_t z) {
      const auto i =
        ((tile.origin_z + z) % domain.height ()) * domain.width () +
        (tile.origin_x + x) % domain.width ();
      const int level = (m_exposure[i / 4] >> (2 * (i % 4))) & 3;
      if (m_sand_and_ice.empty ())
        return level;
      const auto mask = m_sand_and_ice[i / 4];
      if (mask & (16u << (i % 4)))
        return 4;
      return (mask & (1u << (i % 4))) ? -level : level;
    };
    const auto laps = [&] (meters_t span) {
      return static_cast<std::uint32_t> (std::max (
        1L,
        std::lround ((domain.period_x () / span).numerical_value_in (one))));
    };
    const auto course = laps (64.f * u::m);
    const auto fracture = laps (14.f * u::m);
    const auto extent = laps (125.f * u::m);
    const auto step = std::min (domain.spacing_x (), domain.spacing_z ()) /
                      static_cast<float> (factor);
    const meters_t throw_height = std::min (4.1f * u::m, 0.86f * step);
    const auto raised = [&] (proportion_t x, proportion_t z) {
      // The long joints run along (-1, 2). Integer windings return to
      // the same joint at each world seam. The shorter cross fractures
      // cut its face into separate ledges with a weathered lower step.
      const noise_signal_t zone =
        periodic_noise (x, z, extent, m_seed ^ 0xacf1u);
      const noise_signal_t across = periodic_noise (
        4.f * x + 2.f * z, 2.f * z - x, course, m_seed ^ 0x931du);
      const noise_signal_t cross =
        periodic_noise (x, z, fracture, m_seed ^ 0x4d11u);
      constexpr auto n = noise_signal[one];
      const auto cut =
        across + 0.33f * (cross - 0.5f * n) + 0.37f * (zone - 0.5f * n);
      const auto slab = 0.68f * band (0.53f * n, 0.67f * n, cut) +
                        0.32f * band (0.33f * n, 0.57f * n, cut);
      const auto strength =
        0.22f * full_rock + 0.78f * band (0.23f * n, 0.63f * n, zone);
      return portion (throw_height,
                      portion (slab - 0.44f * full_rock, strength));
    };
    const auto at = [factor] (
                      std::size_t start, std::size_t i, std::size_t size) {
      // Same half-cell origin as sample_coarse_bicubic.
      return ((static_cast<float> (start) - 0.5f +
               (static_cast<float> (i) + 0.5f) / static_cast<float> (factor)) /
              static_cast<float> (size)) *
             proportion[one];
    };
    std::vector<SurfaceElevation> shaped;
    for (std::size_t bz = 0; bz < tile.coarse_height; ++bz)
      for (std::size_t bx = 0; bx < tile.coarse_width; ++bx) {
        const auto level = exposure (bx, bz);
        if (!level)
          continue;
        if (shaped.empty ())
          shaped.assign (heights.begin (), heights.end ());
        const auto cover =
          (static_cast<float> (std::min (3, std::abs (level))) / 3.f) *
          proportion[one];
        for (std::size_t z = bz * factor; z < (bz + 1) * factor; ++z)
          for (std::size_t x = bx * factor; x < (bx + 1) * factor; ++x) {
            const auto edge = std::min ({ x, w - 1 - x, z, h - 1 - z });
            if (!edge)
              continue;
            const auto border = band (0.f * full_rock,
                                      3.f * full_rock,
                                      static_cast<float> (edge) * full_rock);
            const auto east = at (tile.origin_x, x, domain.width ());
            const auto south = at (tile.origin_z, z, domain.height ());
            auto rise = raised (east, south);
            if (level == 4) {
              const auto bend = periodic_noise (east, south, extent, m_seed);
              const auto phase =
                (2000.f * east + 400.f * south).numerical_value_in (one) +
                .9f * bend.numerical_value_in (one);
              const auto gap = std::abs (phase - std::round (phase));
              // Break the down-valley lip into separate seracs. The
              // projection below pays for each split from its shoulders.
              const auto joint = periodic_noise (east, south, course, m_seed);
              const auto split = std::max (0.f, 1.f - gap * 6.f);
              rise =
                throw_height *
                (.12f - split * (.26f + .68f * joint.numerical_value_in (one)));
            } else if (level < 0) {
              // Two planes meet at a wandering crest. Integer windings
              // close both seams; the short slip face looks downwind.
              const auto bend = periodic_noise (east, south, extent, m_seed);
              const auto phase =
                (2400.f * east + 600.f * south).numerical_value_in (one) +
                .65f * bend.numerical_value_in (one);
              const auto t = phase - std::floor (phase);
              rise =
                throw_height * (std::min (t / .68f, (1.f - t) / .32f) - .5f);
            }
            shaped[z * w + x] +=
              ElevationChange (portion (rise, portion (cover, border)));
          }
      }
    if (shaped.empty ())
      return;
    // Keep the familiar skyline. The same constrained projection as
    // the erosion solve preserves block means and bounds local relief.
    // Its smooth correction reaches neighbouring cells, so copy back
    // whole active blocks only. Untouched ground stays bit-identical.
    project_honesty (domain, coarse, tile, factor, true, shaped);
    for (std::size_t z = 0; z < h; ++z)
      for (std::size_t x = 0; x < w; x += factor)
        if (exposure (x / factor, z / factor))
          std::copy_n (
            shaped.data () + z * w + x, factor, heights.data () + z * w + x);
  }
}
