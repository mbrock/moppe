#include <moppe/correct_math.hh>
#include <moppe/parallel.hh>
#include <moppe/terrain/fractional_drainage.hh>

#include <moppe/profile.hh>
#include <moppe/spatial/bundle_operations.hh>
#include <moppe/terrain/flood.hh>
#include <moppe/terrain/lowest_ready.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <queue>
#include <stdexcept>
#include <utility>
#include <vector>

namespace moppe::terrain {
  namespace {
    // Local to the routing pass, so it stays out of the registry in
    // moppe/quantities.hh: nothing outside this file stores one.
    QUANTITY_SPEC (routing_surface_elevation,
                   mp_units::isq::height,
                   mp_units::subkind);
    using RoutingSurfaceElevation = mp_units::quantity_point<
      routing_surface_elevation[mp_units::si::metre],
      mp_units::default_point_origin (
        routing_surface_elevation[mp_units::si::metre]),
      float>;
    using RoutingSurface =
      spatial::Bundle<TerrainCellDomain, RoutingSurfaceElevation>;

    constexpr std::array neighbour_offsets {
      std::array { 1, 0 },   std::array { 1, -1 }, std::array { 0, -1 },
      std::array { -1, -1 }, std::array { -1, 0 }, std::array { -1, 1 },
      std::array { 0, 1 },   std::array { 1, 1 }
    };

    struct FacetOffsets {
      int cardinal_x;
      int cardinal_y;
      int diagonal_x;
      int diagonal_y;
    };

    constexpr std::array facet_offsets {
      FacetOffsets { 1, 0, 1, -1 },   FacetOffsets { 0, -1, 1, -1 },
      FacetOffsets { 0, -1, -1, -1 }, FacetOffsets { -1, 0, -1, -1 },
      FacetOffsets { -1, 0, -1, 1 },  FacetOffsets { 0, 1, -1, 1 },
      FacetOffsets { 0, 1, 1, 1 },    FacetOffsets { 1, 0, 1, 1 }
    };

    float normalized_angle (float radians) {
      constexpr float turn = 2.0f * std::numbers::pi_v<float>;
      radians = std::fmod (radians, turn);
      return radians < 0.0f ? radians + turn : radians;
    }

    meters_t
    offset_distance (int columns, int rows, const TerrainDomain& grid) {
      return cr::hypot (
               static_cast<float> (columns) *
                 (grid.spacing_x ()).numerical_value_in (moppe::u::m),
               static_cast<float> (rows) *
                 (grid.spacing_z ()).numerical_value_in (moppe::u::m)) *
             mp_units::si::metre;
    }

    DrainageDirection
    direction_for_offset (int columns, int rows, const TerrainDomain& grid) {
      const float x = static_cast<float> (columns) *
                      (grid.spacing_x ()).numerical_value_in (moppe::u::m);
      const float z = static_cast<float> (rows) *
                      (grid.spacing_z ()).numerical_value_in (moppe::u::m);
      return normalized_angle (cr::atan2 (z, x)) *
             drainage_direction[mp_units::angular::radian];
    }

    // The horizontal unit vector toward a neighbour.
    Vec3 offset_unit_vector (int columns, int rows, const TerrainDomain& grid) {
      const float x = static_cast<float> (columns) *
                      (grid.spacing_x ()).numerical_value_in (moppe::u::m);
      const float z = static_cast<float> (rows) *
                      (grid.spacing_z ()).numerical_value_in (moppe::u::m);
      const float distance = cr::hypot (x, z);
      return Vec3 (x / distance, 0.0f, z / distance);
    }

    Vec3 direction_vector (DrainageDirection direction) {
      const float radians =
        direction.numerical_value_in (mp_units::angular::radian);
      return Vec3 (cr::cos (radians), 0.0f, cr::sin (radians));
    }

    struct NeighbourGeometry {
      int columns;
      int rows;
      meters_t distance;
      DrainageDirection direction;
      Vec3 unit_direction;
    };

    struct FacetGeometry {
      FacetOffsets offsets;
      meters_t d1;
      meters_t d2;
      radians_t extent;
      float u1_x;
      float u1_z;
      float u2_x;
      float u2_z;
    };

    struct DInfinityStencil {
      std::array<NeighbourGeometry, neighbour_offsets.size ()> neighbours;
      std::array<FacetGeometry, facet_offsets.size ()> facets;

      explicit DInfinityStencil (const TerrainDomain& grid) {
        for (std::size_t i = 0; i < neighbour_offsets.size (); ++i) {
          const int columns = neighbour_offsets[i][0];
          const int rows = neighbour_offsets[i][1];
          const DrainageDirection direction =
            direction_for_offset (columns, rows, grid);
          neighbours[i] = { .columns = columns,
                            .rows = rows,
                            .distance = offset_distance (columns, rows, grid),
                            .direction = direction,
                            .unit_direction =
                              offset_unit_vector (columns, rows, grid) };
        }
        for (std::size_t i = 0; i < facet_offsets.size (); ++i) {
          const FacetOffsets offsets = facet_offsets[i];
          const meters_t d1 =
            offset_distance (offsets.cardinal_x, offsets.cardinal_y, grid);
          const meters_t d2 =
            offset_distance (offsets.diagonal_x - offsets.cardinal_x,
                             offsets.diagonal_y - offsets.cardinal_y,
                             grid);
          const float d1_m = (d1).numerical_value_in (moppe::u::m);
          const float d2_m = (d2).numerical_value_in (moppe::u::m);
          facets[i] = {
            .offsets = offsets,
            .d1 = d1,
            .d2 = d2,
            .extent = cr::atan2 (d2_m, d1_m) * u::rad,
            .u1_x = offsets.cardinal_x *
                    (grid.spacing_x ()).numerical_value_in (moppe::u::m) / d1_m,
            .u1_z = offsets.cardinal_y *
                    (grid.spacing_z ()).numerical_value_in (moppe::u::m) / d1_m,
            .u2_x = (offsets.diagonal_x - offsets.cardinal_x) *
                    (grid.spacing_x ()).numerical_value_in (moppe::u::m) / d2_m,
            .u2_z = (offsets.diagonal_y - offsets.cardinal_y) *
                    (grid.spacing_z ()).numerical_value_in (moppe::u::m) / d2_m
          };
        }
      }
    };

    // The slope, made steeper or gentler by how well the way runs on
    // along the channel the previous pass carved.
    slope_t route_score (slope_t slope,
                         const Vec3& direction,
                         ChannelTangent previous_tangent,
                         ChannelPersistence persistence) {
      const Vec3 previous = previous_tangent.numerical_value_in (mp_units::one);
      const float previous_length_squared = length2 (previous);
      if (previous_length_squared <= 1e-12f)
        return slope;
      const float alignment = std::clamp (dot (direction, previous) /
                                            std::sqrt (previous_length_squared),
                                          -1.0f,
                                          1.0f);
      const float memory = persistence.numerical_value_in (mp_units::one);
      return slope * (1.0f + memory * alignment);
    }

    FractionalFlowRoute single_route (CellIndex receiver,
                                      int columns,
                                      int rows,
                                      const TerrainDomain& grid) {
      FractionalFlowRoute route;
      route.arcs[0] = { .receiver = receiver,
                        .fraction = 1.0f * flow_fraction[mp_units::one] };
      route.arc_count = 1;
      route.run = offset_distance (columns, rows, grid);
      return route;
    }

    std::array<int, 2> receiver_offset (CellIndex cell,
                                        CellIndex receiver,
                                        const TerrainCellDomain& domain) {
      const int width = static_cast<int> (domain.width ());
      const int height = static_cast<int> (domain.height ());
      int dx = static_cast<int> (receiver.value % domain.width ()) -
               static_cast<int> (cell.value % domain.width ());
      int dy = static_cast<int> (receiver.value / domain.width ()) -
               static_cast<int> (cell.value / domain.width ());
      if (dx > width / 2)
        dx -= width;
      if (dx < -width / 2)
        dx += width;
      if (dy > height / 2)
        dy -= height;
      if (dy < -height / 2)
        dy += height;
      return { dx, dy };
    }

    struct RouteReading {
      FractionalFlowRoute route;
      DrainageDirection direction =
        0.0f * drainage_direction[mp_units::angular::radian];
      // The same direction as a horizontal unit vector, which the
      // accumulation needs and should not have to recover from the angle.
      Vec3 unit_direction;
      slope_t slope = 0.0f * terrain_slope[mp_units::one];
    };

    RouteReading d_infinity_route (const RoutingSurface& surface,
                                   CellIndex cell,
                                   ChannelTangent previous_tangent,
                                   ChannelPersistence persistence,
                                   const DInfinityStencil& stencil) {
      const TerrainCellDomain& domain = surface.domain ();
      const TerrainDomain& grid = domain.terrain_domain ();
      const auto focus = spatial::BundleFocus (surface, cell);
      const RoutingSurfaceElevation center =
        spatial::get<routing_surface_elevation> (focus);
      RouteReading best;
      slope_t best_score = 0.0f * terrain_slope[mp_units::one];

      // Single-neighbour candidates cover bounded edges and are also the
      // clamped-to-edge cases of the triangular-facet construction.
      for (const NeighbourGeometry& geometry : stencil.neighbours) {
        const auto receiver =
          domain.neighbour (cell, geometry.columns, geometry.rows);
        if (!receiver)
          continue;
        const auto drop = center - spatial::get<routing_surface_elevation> (
                                     focus.row (*receiver));
        const slope_t slope =
          quantity_cast<terrain_slope> (drop / geometry.distance);
        const slope_t score = route_score (
          slope, geometry.unit_direction, previous_tangent, persistence);
        if (score > best_score) {
          best_score = score;
          best.route =
            single_route (*receiver, geometry.columns, geometry.rows, grid);
          best.direction = geometry.direction;
          best.unit_direction = geometry.unit_direction;
          best.slope = slope;
        }
      }

      // The facet that wins, and where on it, decided by plain arithmetic;
      // the angles the reading reports are computed once, for the winner.
      const FacetGeometry* best_facet = nullptr;
      slope_t best_s1 = 0.0f * terrain_slope[mp_units::one];
      slope_t best_s2 = 0.0f * terrain_slope[mp_units::one];

      for (const FacetGeometry& geometry : stencil.facets) {
        const FacetOffsets offsets = geometry.offsets;
        const auto cardinal =
          domain.neighbour (cell, offsets.cardinal_x, offsets.cardinal_y);
        const auto diagonal =
          domain.neighbour (cell, offsets.diagonal_x, offsets.diagonal_y);
        if (!cardinal || !diagonal)
          continue;
        const RoutingSurfaceElevation cardinal_height =
          spatial::get<routing_surface_elevation> (focus.row (*cardinal));
        const RoutingSurfaceElevation diagonal_height =
          spatial::get<routing_surface_elevation> (focus.row (*diagonal));
        const slope_t s1 = quantity_cast<terrain_slope> (
          (center - cardinal_height) / geometry.d1);
        const slope_t s2 = quantity_cast<terrain_slope> (
          (cardinal_height - diagonal_height) / geometry.d2);
        constexpr slope_t level = 0.0f * terrain_slope[mp_units::one];
        if (s1 <= level || s2 <= level)
          continue;

        // The steepest descent crosses the facet when its angle from the
        // cardinal edge, atan (s2 / s1), is short of the diagonal's,
        // atan (d2 / d1).
        if (!(s2 * geometry.d1 < s1 * geometry.d2))
          continue;
        const slope_t facet_slope =
          cr::hypot (s1.numerical_value_in (mp_units::one),
                     s2.numerical_value_in (mp_units::one)) *
          terrain_slope[mp_units::one];
        // The descent's direction cosines along the two facet edges.
        const float along =
          (s1 / facet_slope).numerical_value_in (mp_units::one);
        const float across =
          (s2 / facet_slope).numerical_value_in (mp_units::one);
        const Vec3 direction (along * geometry.u1_x + across * geometry.u2_x,
                              0.0f,
                              along * geometry.u1_z + across * geometry.u2_z);
        const slope_t score =
          route_score (facet_slope, direction, previous_tangent, persistence);
        if (score <= best_score)
          continue;
        best_score = score;
        best_facet = &geometry;
        best_s1 = s1;
        best_s2 = s2;

        best.route.arcs[0] = { .receiver = *cardinal,
                               .fraction =
                                 1.0f * flow_fraction[mp_units::one] };
        best.route.arcs[1] = { .receiver = *diagonal,
                               .fraction =
                                 0.0f * flow_fraction[mp_units::one] };
        best.route.arc_count = 2;
        best.route.receiver_interpolation =
          std::clamp ((geometry.d1 * s2 / (s1 * geometry.d2))
                        .numerical_value_in (mp_units::one),
                      0.0f,
                      1.0f) *
          facet_coordinate[mp_units::one];
        best.route.run = geometry.d1 / along;
        best.unit_direction = direction;
        best.slope = facet_slope;
      }

      if (best_facet) {
        const FlowFraction diagonal_fraction = quantity_cast<flow_fraction> (
          cr::atan2 (best_s2.numerical_value_in (mp_units::one),
                     best_s1.numerical_value_in (mp_units::one)) *
          u::rad / best_facet->extent);
        best.route.arcs[0].fraction =
          1.0f * flow_fraction[mp_units::one] - diagonal_fraction;
        best.route.arcs[1].fraction = diagonal_fraction;
        best.direction = normalized_angle (cr::atan2 (best.unit_direction[2],
                                                      best.unit_direction[0])) *
                         drainage_direction[mp_units::angular::radian];
      }
      return best;
    }

    std::vector<CellIndex>
    accumulate (const TerrainCellDomain& lattice,
                std::span<const FractionalFlowRoute> routes,
                std::span<const Vec3> unit_directions,
                std::span<FractionalContributingArea> areas,
                std::span<ChannelTangent> tangents,
                std::span<ChannelAreaFlux> area_fluxes) {
      spatial::LargeVector<std::uint32_t> donors (lattice.size (), 0);
      for (std::size_t offset = 0; offset < routes.size (); ++offset) {
        const FractionalFlowRoute& route = routes[offset];
        constexpr FlowFraction none = 0.0f * flow_fraction[mp_units::one];
        constexpr FlowFraction whole = 1.0f * flow_fraction[mp_units::one];
        FlowFraction total_fraction = none;
        for (std::uint8_t arc = 0; arc < route.arc_count; ++arc) {
          const FractionalFlowArc& flow = route.arcs[arc];
          if (flow.receiver == lattice.index (offset) ||
              flow.receiver.value >= lattice.size () ||
              !std::isfinite (flow.fraction.numerical_value_in (one)) ||
              flow.fraction <= none)
            throw std::logic_error ("invalid fractional drainage arc");
          total_fraction += flow.fraction;
          ++donors[lattice.offset (flow.receiver)];
        }
        if (route.arc_count != 0 &&
            abs (total_fraction - whole) > 1e-6f * flow_fraction[one])
          throw std::logic_error (
            "fractional drainage route does not conserve flow");
      }

      // Every cell after its donors, the lowest ready index first, which
      // sweeps the lattice nearly in sequence for the walks that follow.
      LowestReady ready (lattice.size ());
      for (std::uint32_t cell = 0; cell < lattice.size (); ++cell)
        if (donors[cell] == 0)
          ready.push (cell);

      std::vector<CellIndex> order;
      order.reserve (lattice.size ());
      std::vector<Vec3> incoming_area_flux (lattice.size (), Vec3 ());
      while (!ready.empty ()) {
        const CellIndex cell { ready.pop () };
        order.push_back (cell);
        const FractionalFlowRoute& route = routes[cell.value];
        const float area_m2 = areas[cell.value].numerical_value_in (
          mp_units::si::metre * mp_units::si::metre);
        Vec3 combined = incoming_area_flux[cell.value];
        if (!route.empty ())
          combined += area_m2 * unit_directions[cell.value];
        Vec3 tangent;
        if (length2 (combined) > 1e-12f)
          tangent = normalized (combined);
        const Vec3 outgoing_area_flux = area_m2 * tangent;
        tangents[cell.value] = tangent * channel_tangent[mp_units::one];
        area_fluxes[cell.value] =
          outgoing_area_flux *
          channel_area_flux[mp_units::si::metre * mp_units::si::metre];
        for (std::uint8_t arc = 0; arc < route.arc_count; ++arc) {
          const FractionalFlowArc& flow = route.arcs[arc];
          const float fraction =
            flow.fraction.numerical_value_in (mp_units::one);
          areas[flow.receiver.value] += fraction * areas[cell.value];
          incoming_area_flux[flow.receiver.value] +=
            fraction * outgoing_area_flux;
          if (--donors[flow.receiver.value] == 0)
            ready.push (flow.receiver.value);
        }
      }
      if (order.size () != lattice.size ())
        throw std::logic_error ("fractional drainage routing contains a cycle");
      return order;
    }
  }

  TerrainCellDomain::TerrainCellDomain (TerrainDomain domain)
      : m_domain (std::move (domain)) {}

  std::size_t TerrainCellDomain::offset (CellIndex index) const {
    if (index.value >= size ())
      throw std::out_of_range ("cell is outside terrain lattice domain");
    return index.value;
  }

  CellIndex TerrainCellDomain::index (std::size_t offset) const {
    if (offset >= size ())
      throw std::out_of_range ("offset is outside terrain lattice domain");
    return CellIndex { static_cast<std::uint32_t> (offset) };
  }

  std::optional<CellIndex>
  TerrainCellDomain::neighbour (CellIndex index, int columns, int rows) const {
    const std::size_t cell = offset (index);
    int x = static_cast<int> (cell % width ()) + columns;
    int y = static_cast<int> (cell / width ()) + rows;
    x = wrap_index (x, static_cast<int> (width ()));
    y = wrap_index (y, static_cast<int> (height ()));
    return CellIndex { static_cast<std::uint32_t> (
      static_cast<std::size_t> (y) * width () + static_cast<std::size_t> (x)) };
  }

  FractionalFlowDomain::FractionalFlowDomain (
    TerrainCellDomain lattice,
    std::vector<FractionalFlowRoute> routes,
    std::vector<CellIndex> topological_order)
      : m_lattice (std::move (lattice)), m_routes (std::move (routes)),
        m_topological_order (std::move (topological_order)) {
    if (m_routes.size () != size () || m_topological_order.size () != size ())
      throw std::invalid_argument (
        "fractional flow domain data does not match terrain lattice");
  }

  namespace {
    FractionalDrainage analyze_fractional_drainage_impl (
      const FloodField& flood,
      const LakeCensus& census,
      std::span<const ChannelTangent> previous_tangent,
      ChannelPersistence persistence,
      const FractionalRouteBackend* backend) {
      MOPPE_PROFILE_ZONE ("analyze_fractional_drainage");
      const TerrainDomain& grid = flood.domain ();
      if (census.cell_count () != grid.width () * grid.height ())
        throw std::invalid_argument (
          "fractional drainage inputs do not share one terrain lattice");
      if ((!previous_tangent.empty () &&
           previous_tangent.size () != grid.width () * grid.height ()) ||
          !std::isfinite (persistence.numerical_value_in (mp_units::one)) ||
          persistence < 0.0f * channel_persistence[mp_units::one] ||
          persistence >= 1.0f * channel_persistence[mp_units::one])
        throw std::invalid_argument (
          "fractional drainage channel memory is invalid");

      TerrainCellDomain lattice (grid);
      RoutingSurface surface (lattice);
      const std::span<const SurfaceElevation> levels = flood.water_levels ();
      auto& elevations = spatial::get<routing_surface_elevation> (surface);
      for (std::size_t offset = 0; offset < lattice.size (); ++offset)
        elevations[offset] = RoutingSurfaceElevation (
          surface_elevation_value (levels[offset]) *
          routing_surface_elevation[mp_units::si::metre]);

      // The wet receiver tree supplies flat lake routes and proven depression
      // spills, where continuous downhill direction is undefined. All strict
      // dry-land descent uses D-infinity.
      const WetDrainageRouting wet = route_wet_drainage (flood, census);
      std::vector<FractionalFlowRoute> routes (lattice.size ());
      spatial::LargeVector<DrainageDirection> directions (
        lattice.size (), 0.0f * drainage_direction[mp_units::angular::radian]);
      spatial::LargeVector<slope_t> slopes (
        lattice.size (), 0.0f * terrain_slope[mp_units::one]);
      spatial::LargeVector<Vec3> unit_directions (lattice.size (), Vec3 ());

      if (backend) {
        backend->select_dry_routes (grid,
                                    levels,
                                    previous_tangent,
                                    persistence,
                                    flood.ocean,
                                    census.membership ().values (),
                                    routes,
                                    directions,
                                    slopes);
        for (std::size_t offset = 0; offset < lattice.size (); ++offset)
          unit_directions[offset] = direction_vector (directions[offset]);
      } else {
        // Each dry cell's route reads the surface and writes only its own
        // row, so the cells divide among threads without changing a bit.
        const DInfinityStencil stencil (grid);
        parallel_for (
          lattice.size (), 4096, [&] (std::size_t begin, std::size_t end) {
            for (std::size_t offset = begin; offset < end; ++offset) {
              if (flood.ocean[offset] ||
                  census.body_at (lattice.index (offset)) != LakeCensus::dry)
                continue;
              const CellIndex cell = lattice.index (offset);
              const RouteReading reading = d_infinity_route (
                surface,
                cell,
                previous_tangent.empty ()
                  ? ChannelTangent (Vec3 () * channel_tangent[mp_units::one])
                  : previous_tangent[offset],
                persistence,
                stencil);
              routes[offset] = reading.route;
              directions[offset] = reading.direction;
              unit_directions[offset] = reading.unit_direction;
              slopes[offset] = reading.slope;
            }
          });
      }

      for (std::size_t offset = 0; offset < lattice.size (); ++offset) {
        if (flood.ocean[offset])
          continue;
        const CellIndex cell = lattice.index (offset);
        RouteReading reading { .route = routes[offset],
                               .direction = directions[offset],
                               .unit_direction = unit_directions[offset],
                               .slope = slopes[offset] };
        if (reading.route.empty () && wet.receiver[offset] != cell) {
          const CellIndex receiver = wet.receiver[offset];
          const auto delta = receiver_offset (cell, receiver, lattice);
          reading.route = single_route (receiver, delta[0], delta[1], grid);
          reading.direction = direction_for_offset (delta[0], delta[1], grid);
          reading.unit_direction =
            offset_unit_vector (delta[0], delta[1], grid);
          reading.slope = wet.slope[offset];
        }
        routes[offset] = reading.route;
        directions[offset] = reading.direction;
        unit_directions[offset] = reading.unit_direction;
        slopes[offset] = reading.slope;
      }

      spatial::LargeVector<FractionalContributingArea> areas (
        lattice.size (),
        quantity_cast<fractional_contributing_area> (grid.cell_area ()));
      spatial::LargeVector<ChannelTangent> tangents (
        lattice.size (), Vec3 () * channel_tangent[mp_units::one]);
      spatial::LargeVector<ChannelAreaFlux> area_fluxes (
        lattice.size (),
        Vec3 () * channel_area_flux[mp_units::si::metre * mp_units::si::metre]);
      std::vector<CellIndex> order = accumulate (
        lattice, routes, unit_directions, areas, tangents, area_fluxes);
      return FractionalDrainage (FractionalFlowDomain (std::move (lattice),
                                                       std::move (routes),
                                                       std::move (order)),
                                 std::move (directions),
                                 std::move (slopes),
                                 std::move (areas),
                                 std::move (tangents),
                                 std::move (area_fluxes));
    }
  }

  FractionalDrainage
  analyze_fractional_drainage (const FloodField& flood,
                               const LakeCensus& census,
                               std::span<const ChannelTangent> previous_tangent,
                               ChannelPersistence persistence) {
    return analyze_fractional_drainage_impl (
      flood, census, previous_tangent, persistence, nullptr);
  }

  FractionalDrainage
  analyze_fractional_drainage (const FloodField& flood,
                               const LakeCensus& census,
                               std::span<const ChannelTangent> previous_tangent,
                               ChannelPersistence persistence,
                               const FractionalRouteBackend& backend) {
    return analyze_fractional_drainage_impl (
      flood, census, previous_tangent, persistence, &backend);
  }
}
