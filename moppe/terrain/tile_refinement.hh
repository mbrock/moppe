#ifndef MOPPE_TERRAIN_TILE_REFINEMENT_HH
#define MOPPE_TERRAIN_TILE_REFINEMENT_HH

#include <moppe/terrain/domain.hh>
#include <moppe/terrain/lithology.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace moppe::terrain {
  // Rectangular tile in coarse-grid coordinates.
  struct TileBounds {
    std::size_t origin_x = 0;
    std::size_t origin_z = 0;
    std::size_t coarse_width = 0;
    std::size_t coarse_height = 0;
  };

  // Parameters for constrained local fine-resolution tile refinement.
  // Refinement runs a short local stream-power and hillslope settle over a
  // bicubically interpolated coarse tile, projecting back onto exact coarse
  // cell averages (the honesty rule) and pinning the outer ring to the shared
  // coarse bicubic surface (exact seams between neighbours).
  struct TileRefinementParameters {
    std::size_t factor = 4;
    IterationCount steps = iteration_count (6);
    julian_years_t time_step = 15000.0f * moppe::astronomy::Julian_year;
    meters_per_julian_year_t reference_incision_rate =
      2.0e-5f * u::m / moppe::astronomy::Julian_year;
    square_meters_t reference_area = 1.0f * u::m2;
    quantity<stream_power_exponent[one], float> area_exponent =
      0.4f * stream_power_exponent[one];
    square_meters_per_julian_year_t diffusivity =
      2.5e-4f * u::m2 / moppe::astronomy::Julian_year;
    SurfaceElevation sea_level = surface_elevation_point (50.0f * u::m);
    Lithology lithology {};
    bool pin_edges = true;
  };

  struct TileRefinementResult {
    TerrainDomain domain;
    std::vector<SurfaceElevation> heights;
    std::vector<SurfaceElevation> bicubic_baseline;
    meters_t max_honesty_error = 0.0f * u::m;
    meters_t max_edge_pin_error = 0.0f * u::m;
  };

  // Exact factor x factor box-average downsample of a periodic elevation map.
  ElevationMap downsample_elevation (const ElevationMap& fine,
                                     std::size_t factor);

  // Evaluates the periodic Catmull-Rom bicubic surface of a coarse elevation
  // field at fine subcell (sub_x, sub_z) inside coarse cell (coarse_x,
  // coarse_z), aligned to the box-average centroid so linear slopes keep zero
  // phase shift.
  SurfaceElevation
  sample_coarse_bicubic (const TerrainDomain& coarse_domain,
                         std::span<const SurfaceElevation> coarse_heights,
                         std::size_t coarse_x,
                         std::size_t coarse_z,
                         std::size_t sub_x,
                         std::size_t sub_z,
                         std::size_t factor);

  // Enforces the honesty rule on a refined tile: shifts unpinned fine subcells
  // uniformly inside each coarse cell so every factor x factor block average
  // matches the coarse elevation exactly while leaving pinned border cells
  // unchanged. Returns the worst post-projection block-mean residual.
  meters_t project_honesty (const TerrainDomain& coarse_domain,
                            std::span<const SurfaceElevation> coarse_heights,
                            const TileBounds& bounds,
                            std::size_t factor,
                            bool pin_edges,
                            std::span<SurfaceElevation> fine_heights);

  // Whether a coarse world domain should enable on-demand fine terrain tile
  // refinement (Option A: coarse spacing > 3 m, or forced via
  // MOPPE_FINE_TERRAIN=1 / disabled via MOPPE_FINE_TERRAIN=0).
  bool wants_fine_terrain_refinement (const TerrainDomain& coarse_domain);

  // Encodes coarse contributing area relative to `coarse_cell_area` as a
  // 1-byte log2 code (0 = <= 1x cell area, step = 2^0.1 ≈ 7.2% up to 2^25.5x).
  std::uint8_t encode_coarse_drainage_log2 (square_meters_t area,
                                            square_meters_t coarse_cell_area);

  // Decodes a 1-byte log2 coarse contributing area code back to square metres.
  square_meters_t
  decode_coarse_drainage_log2 (std::uint8_t code,
                               square_meters_t coarse_cell_area);

  // Refines one coarse tile to fine resolution using bicubic initialization,
  // coarse-seeded upstream inflow, short constrained stream-power incision and
  // hillslope creep, pinned perimeter seams, and exact honesty projection.
  // Accepts either exact coarse contributing areas or compact 1-byte log2
  // codes (when `coarse_contributing_area` is empty).
  TileRefinementResult
  refine_tile (const TerrainDomain& coarse_domain,
               std::span<const SurfaceElevation> coarse_heights,
               const TileBounds& bounds,
               const TileRefinementParameters& parameters = {},
               std::span<const square_meters_t> coarse_contributing_area = {},
               std::span<const std::uint8_t> coarse_drainage_log2 = {});
}

#endif
