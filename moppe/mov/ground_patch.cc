#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/mov/ground_patch.hh>
#include <moppe/mov/road_top.hh>
#include <moppe/profile.hh>
#include <moppe/spatial/finite.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

namespace moppe::mov {
  WalkingGround::WalkingGround (const map::SurfaceGeometry& surface)
      : height ([&surface] (plan_position_t at) {
          return ground_height (
                   surface, plan_value (at).x (), plan_value (at).z ()) *
                 u::m;
        }),
        contact ([&surface] (plan_position_t at) {
          return mesh_contact (surface, at);
        }),
        ice (
          [&surface] (position_t at) { return ice_height_at (surface, at); }) {}

  namespace {
    // A replacement cache can start over at the same revision. The other
    // attachments can change the ground even outside the fine window.
    std::uint64_t attachment_revision = 0;
    const map::SurfaceGeometry* refinement_surface = nullptr;
    const terrain::FineTerrainCache* the_refinement = nullptr;
    const map::SurfaceGeometry* roads_surface = nullptr;
    const terrain::RoadSurface* the_roads = nullptr;
    const map::SurfaceGeometry* ice_surface = nullptr;
    IceHeightFn the_ice {};
    const map::SurfaceGeometry* earthworks_surface = nullptr;
    const terrain::SiteEarthworks* the_earthworks = nullptr;
    const map::SurfaceGeometry* floors_surface = nullptr;
    FloorHeightFn the_floors {};

    auto fine_snapshot (const map::SurfaceGeometry& surface) {
      const auto* cache = attached_refinement (surface);
      return cache ? cache->snapshot () : nullptr;
    }

    terrain::SurfaceElevation
    base_elevation (const map::SurfaceGeometry& surface,
                    plan_position_t at,
                    const terrain::FineTerrainSnapshot* fine) {
      if (fine) {
        if (const auto refined = fine->sample_height (at))
          return *refined;
      }
      return spatial::sample<terrain::surface_elevation> (
        surface, at_height (at, 0.f * u::m));
    }

    terrain::SurfaceElevation
    base_elevation (const map::SurfaceGeometry& surface, plan_position_t at) {
      return base_elevation (surface, at, fine_snapshot (surface).get ());
    }
  }

  void attach_refinement (const map::SurfaceGeometry& surface,
                          const terrain::FineTerrainCache* cache) {
    ++attachment_revision;
    refinement_surface = cache ? &surface : nullptr;
    the_refinement = cache;
  }

  const terrain::FineTerrainCache*
  attached_refinement (const map::SurfaceGeometry& surface) {
    return &surface == refinement_surface ? the_refinement : nullptr;
  }

  void attach_roads (const map::SurfaceGeometry& surface,
                     const terrain::RoadSurface* roads) {
    ++attachment_revision;
    roads_surface = roads ? &surface : nullptr;
    the_roads = roads;
  }

  const terrain::RoadSurface*
  attached_roads (const map::SurfaceGeometry& surface) {
    return &surface == roads_surface ? the_roads : nullptr;
  }

  void attach_ice (const map::SurfaceGeometry& surface,
                   IceHeightFn ice_height) {
    ++attachment_revision;
    ice_surface = ice_height ? &surface : nullptr;
    the_ice = std::move (ice_height);
  }

  void attach_earthworks (const map::SurfaceGeometry& surface,
                          const terrain::SiteEarthworks* earthworks) {
    ++attachment_revision;
    earthworks_surface =
      (earthworks && !earthworks->empty ()) ? &surface : nullptr;
    the_earthworks =
      (earthworks && !earthworks->empty ()) ? earthworks : nullptr;
  }

  void attach_floors (const map::SurfaceGeometry& surface,
                      FloorHeightFn floor_height) {
    ++attachment_revision;
    floors_surface = floor_height ? &surface : nullptr;
    the_floors = std::move (floor_height);
  }

  std::optional<meters_t> ice_height_at (const map::SurfaceGeometry& surface,
                                         const position_t& at) {
    if (&surface != ice_surface || !the_ice)
      return std::nullopt;
    const auto pt = plan (at);
    const auto ice = the_ice (pt);
    if (ice <= base_elevation (surface, pt))
      return std::nullopt;
    return terrain::surface_elevation_value (ice) * u::m;
  }

  bool on_frozen_ice (const map::SurfaceGeometry& surface,
                      const position_t& at) {
    return ice_height_at (surface, at).has_value ();
  }

  // A row of tyre samples crosses many fewer mesh faces on a large
  // world. Remember the corners of the last quad for this build only.
  struct BankCorners {
    struct Vertex {
      plan_position_t at;
      meters_t height;
    };
    std::array<Vertex, 4> saved;
    std::size_t count = 0;
  };

  static GroundContact read_triangle (const map::SurfaceGeometry& surface,
                                      plan_position_t at,
                                      const terrain::FineTerrainSnapshot* fine,
                                      const terrain::RoadSurface* roads,
                                      const GroundOffset& offset,
                                      BankCorners* cache);

  static meters_t
  ground_height_with_pads (const map::SurfaceGeometry& surface,
                           plan_position_t at,
                           const terrain::SiteEarthworks* pads,
                           const terrain::FineTerrainSnapshot* fine,
                           BankCorners* cache = nullptr) {
    if (!std::isfinite (meters_value (x_of (at))) ||
        !std::isfinite (meters_value (z_of (at))))
      return 0.0f * u::m;
    const terrain::SurfaceElevation field = base_elevation (surface, at, fine);
    auto h = field;
    if (&surface == roads_surface) {
      const auto road = the_roads->nearest (at);
      // The pavement and bridge deck have their own profiles. Off the
      // shoulder, the rendered bank spans at least 1.45 mesh cells.
      // On a large world that can lift it metres above the source field.
      // Seat the same road section on the triangle under the wheels.
      const meters_t edge_of_tread = road.half_width + road.shoulder;
      const bool on_bank =
        road.found &&
        (road.kind == terrain::Road::Kind::Road || road.benched) &&
        (road.benched || abs (road.across) > edge_of_tread);
      if (on_bank) {
        const auto bank =
          read_triangle (surface, at, fine, the_roads, {}, cache).height;
        // Leave the road index continuously at its finite search radius.
        constexpr auto edge = terrain::RoadSurface::reach;
        const auto t = band (edge - 1.5f * u::m, edge, abs (road.across));
        h += (bank - meters_t (field.delta_from_zero ())) *
             (1.f - t.numerical_value_in (one));
      }
      const auto ribbon = the_roads->section (road, h);
      // The bank can stand proud of a narrow tread on a coarse hillside.
      // The depth buffer and mesh_contact both keep the upper surface.
      h = on_bank ? std::max (ribbon, h) : ribbon;
    }
    if (pads)
      h = pads->ground (at, h);
    if (&surface == floors_surface && the_floors) {
      if (const auto floor = the_floors (at))
        h = std::max (h, *floor);
    }
    if (&surface == ice_surface && the_ice) {
      const terrain::SurfaceElevation ice = the_ice (at);
      if (ice > h)
        h = ice;
    }
    return terrain::surface_elevation_value (h) * u::m;
  }

  namespace {
    // Match terrain-road-height in the near field. The mesh is cut
    // below the road ribbon, with at least 1.45 cells of verge.
    terrain::SurfaceElevation road_vertex (const terrain::RoadSurface& roads,
                                           plan_position_t at,
                                           terrain::SurfaceElevation field,
                                           meters_t cell) {
      terrain::RoadSurface::DeckClearance deck;
      const auto road = roads.nearest (at, &deck);
      if (!road.found ||
          (road.kind != terrain::Road::Kind::Road && !road.benched))
        return field;
      const meters_t half = road.half_width;
      const meters_t tread = half + road.shoulder;
      const meters_t across = abs (road.across);
      const auto hold = [across] (meters_t a, meters_t b) {
        return 1.f - band (a, b, across).numerical_value_in (one);
      };
      const auto under_deck = [&] (terrain::SurfaceElevation bank) {
        if (deck.beyond >= cell)
          return bank;
        // Match the near mesh's clearance even on the last triangle
        // before the planks. Lower the bank, never fill the river.
        const auto under = deck.height - .26f * u::m;
        const auto fade = band (.72f * cell, cell, deck.beyond);
        return bank + (std::min (bank, under) - bank) *
                        (1.f - fade.numerical_value_in (one));
      };
      if (road.bridge || road.tunnel)
        return under_deck (field);
      const auto toe =
        terrain::RoadSurface::blend * (road.benched ? 1.6f : 1.f);
      const auto weight = hold (tread, tread + std::max (toe, 1.45f * cell));
      // Every formed tread has a batter. Ease the cut out at a free
      // end, where no ribbon covers the soil beyond the last mitre.
      const auto covered = band (meters_t {}, cell, road.to_end);
      const meters_t cut = covered.numerical_value_in (one) *
                           std::min (1.f * u::m, .12f * cell) *
                           hold (half - .3f * u::m, half + .7f * cell);
      if (road.benched)
        return under_deck (field + (road.bench_height - cut - field) * weight);
      const meters_t sink =
        weight *
        (cut + .05f * u::m * hold (half - 1.f * u::m, half - .4f * u::m));
      const meters_t camber =
        roads.formation ().crown.numerical_value_in (one) *
        std::min (across, half);
      return under_deck (field +
                         (road.centre - camber - sink - field) * weight);
    }
  }

  GroundContact mesh_triangle (const map::SurfaceGeometry& surface,
                               plan_position_t at,
                               const terrain::FineTerrainSnapshot* fine,
                               const terrain::RoadSurface* roads,
                               const GroundOffset& offset) {
    return read_triangle (surface, at, fine, roads, offset, nullptr);
  }

  static GroundContact read_triangle (const map::SurfaceGeometry& surface,
                                      plan_position_t at,
                                      const terrain::FineTerrainSnapshot* fine,
                                      const terrain::RoadSurface* roads,
                                      const GroundOffset& offset,
                                      BankCorners* cache) {
    if (!std::isfinite (meters_value (x_of (at))) ||
        !std::isfinite (meters_value (z_of (at))))
      return {};
    // Near terrain vertices sit every quarter coarse cell. They fall
    // *between* fine texels. Sample those vertices first, then interpolate
    // the strip's triangle (diagonal from +x to +z), not the four texels
    // around the foot. The vertex samples already include earthworks.
    const meters_t dx = surface.domain ().spacing_x () * .25f;
    const meters_t dz = surface.domain ().spacing_z () * .25f;
    const auto cell = [] (meters_t x, meters_t step) {
      return std::floor ((x / step).numerical_value_in (one)) * step;
    };
    meters_t x = cell (x_of (at), dx);
    meters_t z = cell (z_of (at), dz);
    const bool upper = (x_of (at) - x) / dx + (z_of (at) - z) / dz > 1.f * one;
    if (upper) {
      x += dx;
      z += dz;
    }
    const auto vertex = [&] (meters_t vx, meters_t vz) {
      if (cache) {
        const auto n = std::min (cache->count, cache->saved.size ());
        for (std::size_t i = 0; i < n; ++i) {
          const auto& v = cache->saved[i];
          if (vx == x_of (v.at) && vz == z_of (v.at))
            return v.height;
        }
      }
      const auto pt = plan_position (vx, vz);
      auto field = base_elevation (surface, pt, fine);
      if (offset)
        field += offset (pt);
      const meters_t y ((roads ? road_vertex (*roads, pt, field, dx) : field)
                          .delta_from_zero ());
      if (cache)
        cache->saved[cache->count++ % cache->saved.size ()] = { pt, y };
      return y;
    };
    const meters_t h = vertex (x, z);
    const meters_t sx = upper ? -dx : dx;
    const meters_t sz = upper ? -dz : dz;
    const auto gx = (vertex (x + sx, z) - h) / sx;
    const auto gz = (vertex (x, z + sz) - h) / sz;
    const meters_t height = h + gx * (x_of (at) - x) + gz * (z_of (at) - z);
    return {
      height,
      unit_direction (normalized (
        Vec3 (-gx.numerical_value_in (one), 1.f, -gz.numerical_value_in (one))))
    };
  }

  meters_t terrain_floor (const map::SurfaceGeometry& surface,
                          plan_position_t at,
                          meters_t subject) {
    const auto* roads = attached_roads (surface);
    const auto mesh =
      mesh_triangle (surface, at, fine_snapshot (surface).get (), roads);
    return road_top (roads, at, mesh.height, subject);
  }

  GroundContact mesh_contact (const map::SurfaceGeometry& surface,
                              plan_position_t at,
                              const GroundOffset& offset) {
    if (!std::isfinite (meters_value (x_of (at))) ||
        !std::isfinite (meters_value (z_of (at))))
      return {};
    const auto* roads = attached_roads (surface);
    const GroundContact mesh = mesh_triangle (
      surface, at, fine_snapshot (surface).get (), roads, offset);
    const meters_t height = mesh.height;
    // Separate surfaces span the triangles below them. Never interpolate
    // a house floor, bridge deck or the edge of a lake into the hillside.
    meters_t top = road_top (roads, at, height);
    if (&surface == floors_surface && the_floors)
      if (const auto floor = the_floors (at))
        top = std::max (top, meters_t (floor->delta_from_zero ()));
    if (&surface == ice_surface && the_ice) {
      const meters_t ice (the_ice (at).delta_from_zero ());
      if (ice >= top)
        return { ice };
    }
    if (top > height)
      return { top,
               unit_direction (ground_normal (surface,
                                              meters_value (x_of (at)),
                                              meters_value (z_of (at)))) };
    return mesh;
  }

  float ground_height (const map::SurfaceGeometry& surface, float x, float z) {
    return meters_value (ground_height_with_pads (
      surface,
      moppe::plan_position (x, z),
      &surface == earthworks_surface ? the_earthworks : nullptr,
      fine_snapshot (surface).get ()));
  }

  Vec3 ground_normal (const map::SurfaceGeometry& surface, float x, float z) {
    if (!std::isfinite (x) || !std::isfinite (z))
      return Vec3 (0, 1, 0);
    const position_t at = moppe::position (Vec3 (x, 0, z));
    const plan_position_t pt = plan (at);
    if (&surface == ice_surface && the_ice) {
      const terrain::SurfaceElevation field = base_elevation (surface, pt);
      if (the_ice (pt) > field)
        return Vec3 (0, 1, 0);
    }
    const bool has_floor =
      &surface == floors_surface && the_floors && the_floors (pt).has_value ();
    const bool has_earthwork =
      &surface == earthworks_surface && the_earthworks &&
      the_earthworks->sample (pt, base_elevation (surface, pt)).weight >
        0.0f * proportion[one];
    if (has_floor || has_earthwork) {
      constexpr meters_t step = 0.25f * u::m;
      const meters_t hx0 =
        ground_height (surface, x - meters_value (step), z) * u::m;
      const meters_t hx1 =
        ground_height (surface, x + meters_value (step), z) * u::m;
      const meters_t hz0 =
        ground_height (surface, x, z - meters_value (step)) * u::m;
      const meters_t hz1 =
        ground_height (surface, x, z + meters_value (step)) * u::m;
      return normalized (
        Vec3 (((hx0 - hx1) / (2.0f * step)).numerical_value_in (one),
              1.0f,
              ((hz0 - hz1) / (2.0f * step)).numerical_value_in (one)));
    }
    if (&surface == roads_surface) {
      // Use the road normal only when a neighbouring tread changes height.
      constexpr meters_t step = 0.25f * u::m;
      bool formed = false;
      const auto height = [&] (meters_t dx, meters_t dz) {
        const plan_position_t near =
          moppe::plan_position (x_of (pt) + dx, z_of (pt) + dz);
        const terrain::SurfaceElevation field = base_elevation (surface, near);
        const terrain::SurfaceElevation bed = the_roads->ground (near, field);
        formed |= bed != field;
        return bed;
      };
      const terrain::ElevationChange across =
        height (-step, 0.f * u::m) - height (step, 0.f * u::m);
      const terrain::ElevationChange along =
        height (0.f * u::m, -step) - height (0.f * u::m, step);
      if (formed)
        return normalized (
          Vec3 ((across / (2.f * step)).numerical_value_in (one),
                1.f,
                (along / (2.f * step)).numerical_value_in (one)));
    }
    if (&surface == refinement_surface && the_refinement) {
      if (const auto refined = the_refinement->sample_normal (pt))
        return refined->numerical_value_in (one);
    }
    const auto normal =
      map::ground_normal_at (surface, at).numerical_value_in (one);
    return length2 (normal) > 1e-8f ? normalized (normal) : Vec3 (0, 1, 0);
  }

  namespace {
    // Integer subdivision of the terrain lattice: at least 2 so every other
    // sample hits a lattice vertex, and finer on coarse worlds (e.g. 2.44 m
    // spacing -> /3 = 0.81 m) so road crowns and terrain folds stay smooth.
    meters_t patch_step (meters_t lattice_spacing) {
      const scale_factor_t sub =
        std::max (
          2.0f,
          std::ceil (
            (lattice_spacing / (0.85f * u::m)).numerical_value_in (one))) *
        scale_factor[one];
      return lattice_spacing / sub.numerical_value_in (one);
    }
  }

  GroundPatch::GroundPatch (const map::SurfaceGeometry& surface, Params params)
      : m_surface (&surface), m_params (params),
        m_dx (patch_step (surface.domain ().spacing_x ())),
        m_dz (patch_step (surface.domain ().spacing_z ())) {}

  GroundPatch::GroundPatch (const SampledGround& ground, Params params)
      : m_height (ground.height), m_params (params), m_dx (ground.spacing),
        m_dz (ground.spacing) {}

  meters_t GroundPatch::height (plan_position_t at) const {
    if (!m_surface)
      return m_height (at);
    return ground_height (
             *m_surface, plan_value (at).x (), plan_value (at).z ()) *
           u::m;
  }

  void GroundPatch::set_surface (const map::SurfaceGeometry& surface) {
    m_surface = &surface;
    m_height = {};
    m_samples.clear ();
    m_dx = patch_step (surface.domain ().spacing_x ());
    m_dz = patch_step (surface.domain ().spacing_z ());
    destroy ();
    cover (m_radius);
  }

  void GroundPatch::cover (meters_t radius) {
    m_radius = radius;
    // Keep the lattice and the normal rebuild cadence. The outer fifth
    // of each side is already spare; add only what the rig lacks.
    const auto step = std::min (m_dx, m_dz);
    const int extra =
      std::max (0,
                static_cast<int> (std::ceil (scalar_value (radius / step) -
                                             .2f * (m_nominal_samples - 1))));
    const int n = m_nominal_samples + 2 * extra;
    if (n == m_params.samples)
      return;
    m_column += (m_params.samples - n) / 2;
    m_row += (m_params.samples - n) / 2;
    m_params.samples = n;
    m_samples.clear ();
  }

  meters_t GroundPatch::obstacle_reach () const {
    // gather and gather_boxes visit a square, like the height field.
    return std::max (m_params.trunk_reach,
                     m_radius + m_params.recentre_distance);
  }

  GroundPatch::~GroundPatch () {
    forget ();
  }

  void GroundPatch::origin_for (const Vec3& p, int& column, int& row) const {
    if (!std::isfinite (p[0]) || !std::isfinite (p[2])) {
      column = 0;
      row = 0;
      return;
    }
    const int half = (m_params.samples - 1) / 2;
    column =
      static_cast<int> (std::floor (scalar_value (p[0] * u::m / m_dx))) - half;
    row =
      static_cast<int> (std::floor (scalar_value (p[2] * u::m / m_dz))) - half;
  }

  plan_position_t GroundPatch::corner () const {
    return plan_position (m_column * m_dx, m_row * m_dz);
  }

  plan_position_t GroundPatch::centre () const {
    const float half = 0.5f * (m_params.samples - 1);
    return plan_position ((m_column + half) * m_dx, (m_row + half) * m_dz);
  }

  terrain::FineTerrainSnapshot::HeightRevision GroundPatch::height_revision (
    const terrain::FineTerrainSnapshot* fine) const {
    if (!fine)
      return {};
    const int last = m_params.samples - 1;
    return fine->height_revision (
      corner (),
      plan_position ((m_column + last) * m_dx, (m_row + last) * m_dz));
  }

  void GroundPatch::forget () {
    m_obstacles = m_ground = b3_nullBodyId;
    m_rocks.clear ();
    if (m_height_field)
      b3DestroyHeightField (m_height_field);
    m_height_field = nullptr;
  }

  void GroundPatch::destroy () {
    for (const auto& rock : m_rocks)
      b3DestroyBody (rock.body);
    if (B3_IS_NON_NULL (m_obstacles))
      b3DestroyBody (m_obstacles);
    if (B3_IS_NON_NULL (m_ground))
      b3DestroyBody (m_ground);
    forget ();
  }

  void GroundPatch::build (b3WorldId world,
                           const TrunkField* trunks,
                           int column,
                           int row) {
    MOPPE_PROFILE_ZONE ("GroundPatch::build");
    const int n = m_params.samples;
    // Check the old footprint against the very snapshot we will sample.
    // The sample grid belongs to the terrain. A new Box3D world needs new
    // bodies, but can keep samples when restoring or re-parking a vehicle.
    // Rebinding the surface, changing attachments or refining a tile
    // invalidates them. A distant teleport has no overlap, even at a seam.
    const auto fine = m_surface ? fine_snapshot (*m_surface) : nullptr;
    const auto dc = std::int64_t (column) - m_column;
    const auto dr = std::int64_t (row) - m_row;
    const bool reuse = !m_samples.empty () && std::abs (dc) < n &&
                       std::abs (dr) < n &&
                       m_attachment_revision == attachment_revision &&
                       m_heights == height_revision (fine.get ());
    destroy ();
    m_column = column;
    m_row = row;
    m_attachment_revision = attachment_revision;
    m_refinement_revision = fine ? fine->revision : 0;
    m_heights = height_revision (fine.get ());
    m_obstacle_revision = trunks ? trunks->revision () : 0;
    // Cull once for the whole grid instead of checking every site at
    // every height sample. Keep the same road, pad, floor and ice order.
    const auto half = 0.5f * (n - 1);
    const auto pads =
      m_surface && m_surface == earthworks_surface && the_earthworks
        ? the_earthworks->overlapping (centre (), half * m_dx, half * m_dz)
        : terrain::SiteEarthworks {};
    m_samples.resize (n * n);
    BankCorners bank;
    meters_t lowest = 1e30f * u::m, highest = -1e30f * u::m;
    // Translate in place, reading ahead of the write in each axis. A
    // vehicle crossing the grid samples only the newly exposed strips.
    const int sx = reuse ? static_cast<int> (dc) : n;
    const int sz = reuse ? static_cast<int> (dr) : n;
    for (int z = 0; z < n; ++z) {
      const int j = sz < 0 ? n - 1 - z : z;
      for (int x = 0; x < n; ++x) {
        const int i = sx < 0 ? n - 1 - x : x;
        meters_t h;
        if (j + sz >= 0 && j + sz < n && i + sx >= 0 && i + sx < n) {
          h = m_samples[(j + sz) * n + i + sx] * u::m;
        } else {
          const auto at = plan_position ((column + i) * m_dx, (row + j) * m_dz);
          h = m_surface
                ? ground_height_with_pads (*m_surface,
                                           at,
                                           pads.empty () ? nullptr : &pads,
                                           fine.get (),
                                           &bank)
                : m_height (at);
        }
        m_samples[j * n + i] = meters_value (h);
        lowest = std::min (lowest, h);
        highest = std::max (highest, h);
      }
    }
    // Punch Box3D heightfield holes on every cell whose triangle volume
    // intersects a tunnel bore or portal mouth, including steep cells that
    // straddle the threshold from open approach road up onto the hillside,
    // while keeping high mountain overburden cells solid and skiable.
    std::vector<std::uint8_t> holes;
    if (m_surface && m_surface == roads_surface && the_roads &&
        the_roads->has_tunnels ()) {
      const meters_t patch_reach =
        0.5f * static_cast<float> (n - 1) * std::max (m_dx, m_dz) +
        16.0f * u::m;
      std::vector<terrain::RoadSurface::TunnelPiece> tunnel_pieces;
      for (const auto s :
           the_roads->tunnel_segments_near (centre (), patch_reach))
        the_roads->append_tunnel (tunnel_pieces, s, centre ());
      if (!tunnel_pieces.empty ()) {
        const int cells_x = n - 1;
        const int cells_z = n - 1;
        const meters_t cell_r = 0.75f * std::max (m_dx, m_dz);
        const meters_t crown_h = terrain::RoadSurface::tunnel_crown_height;
        holes.assign (static_cast<std::size_t> (cells_x) * cells_z, 0u);
        for (const auto& piece : tunnel_pieces) {
          const auto& [a, b, half_w] = piece.deck;
          const plan_displacement_t seg = plan (b) - plan (a);
          const meters_t seg_len = hypot (seg);
          if (seg_len < 1e-3f * u::m)
            continue;
          const plan_direction_t dir =
            plan_unit_direction (plan_value (seg) / meters_value (seg_len));
          const meters_t pad_a =
            piece.start_portal ? 0.35f * u::m : 0.6f * u::m;
          const meters_t pad_b = piece.end_portal ? 0.35f * u::m : 0.6f * u::m;
          const meters_t reach_w = half_w + 0.55f * u::m + cell_r;
          for (int z = 0; z < cells_z; ++z) {
            for (int x = 0; x < cells_x; ++x) {
              if (holes[static_cast<std::size_t> (z) * cells_x + x] ==
                  B3_HEIGHT_FIELD_HOLE)
                continue;
              const auto mid_pt =
                plan_position ((static_cast<float> (column + x) + 0.5f) * m_dx,
                               (static_cast<float> (row + z) + 0.5f) * m_dz);
              const plan_displacement_t rel = mid_pt - plan (a);
              const meters_t along_m =
                dot (plan_value (rel), plan_value (dir)) * u::m;
              if (along_m < -pad_a - cell_r ||
                  along_m > seg_len + pad_b + cell_r)
                continue;
              const meters_t across_m =
                abs (plan_value (rel).x () * plan_value (dir).z () -
                     plan_value (rel).z () * plan_value (dir).x ()) *
                u::m;
              if (across_m > reach_w)
                continue;
              const meters_t h00 = m_samples[z * n + x] * u::m;
              const meters_t h10 = m_samples[z * n + x + 1] * u::m;
              const meters_t h01 = m_samples[(z + 1) * n + x] * u::m;
              const meters_t h11 = m_samples[(z + 1) * n + x + 1] * u::m;
              const meters_t cell_min = std::min ({ h00, h10, h01, h11 });
              const meters_t cell_max = std::max ({ h00, h10, h01, h11 });
              const blend_weight_t t =
                std::clamp (
                  (along_m / seg_len).numerical_value_in (one), 0.0f, 1.0f) *
                blend_weight[one];
              const meters_t floor_y =
                y_of (a) + (y_of (b) - y_of (a)) * t.numerical_value_in (one);
              const meters_t ceil_y = floor_y + crown_h;
              // Outside the exact portal line only punch cells that actually
              // protrude above the roadway (steep portal-straddling triangles);
              // keep the flat open approach road heightfield intact!
              const bool outside_mouth =
                (piece.start_portal && along_m < 0.0f * u::m) ||
                (piece.end_portal && along_m > seg_len);
              const meters_t min_obstruct =
                outside_mouth ? floor_y + 0.25f * u::m : floor_y - 2.5f * u::m;
              if (cell_min <= ceil_y + 1.5f * u::m && cell_max >= min_obstruct)
                holes[static_cast<std::size_t> (z) * cells_x + x] =
                  B3_HEIGHT_FIELD_HOLE;
            }
          }
        }
      }
    }
    // Quantization spans only this patch, so the height steps stay at a
    // millimetre or so even on a mountainside.
    b3HeightFieldDef field {};
    field.heights = m_samples.data ();
    field.materialIndices = holes.empty () ? nullptr : holes.data ();
    field.scale = { meters_value (m_dx), 1.0f, meters_value (m_dz) };
    field.countX = n;
    field.countZ = n;
    field.globalMinimumHeight = meters_value (lowest - 1.0f * u::m);
    field.globalMaximumHeight = meters_value (highest + 1.0f * u::m);
    m_height_field = b3CreateHeightField (&field);

    b3BodyDef body = b3DefaultBodyDef ();
    body.type = b3_staticBody;
    const position_t origin = at_height (corner (), 0.0f * u::m);
    body.position = world_point (origin);
    m_ground = b3CreateBody (world, &body);
    b3ShapeDef shape = b3DefaultShapeDef ();
    shape.baseMaterial.friction =
      m_params.ground_friction.numerical_value_in (one);
    shape.filter.categoryBits = m_params.ground_bit;
    shape.filter.maskBits = m_params.ground_mask;
    b3CreateHeightFieldShape (m_ground, &shape, m_height_field);
    // Shape vertices are floats even in large-world mode. Keep the rails,
    // walls and trunks in the same small frame as the terrain.
    const auto obstacles = [&] {
      if (B3_IS_NULL (m_obstacles)) {
        b3BodyDef obstacle_body = b3DefaultBodyDef ();
        obstacle_body.type = b3_staticBody;
        obstacle_body.position = body.position;
        m_obstacles = b3CreateBody (world, &obstacle_body);
      }
      return m_obstacles;
    };
    if (m_surface) {
      add_bridges (shape, obstacles);
      add_tunnels (shape, obstacles);
    }

    if (!trunks)
      return;
    trunks->add_rocks (world, shape, centre (), obstacle_reach (), m_rocks);
    const position_t focus_at = at_height (centre (), 0.0f * u::m);
    const std::vector<Trunk> nearby =
      trunks->gather (focus_at, obstacle_reach ());
    const std::vector<SolidBox> nearby_boxes =
      trunks->gather_boxes (focus_at, obstacle_reach ());
    if (nearby.empty () && nearby_boxes.empty ())
      return;
    b3ShapeDef obstacle = b3DefaultShapeDef ();
    obstacle.baseMaterial.friction =
      m_params.obstacle_friction.numerical_value_in (one);
    obstacle.baseMaterial.restitution = m_params.obstacle_restitution;
    obstacle.filter.categoryBits = m_params.obstacle_bit;
    obstacle.filter.maskBits = m_params.obstacle_mask;
    if (!nearby.empty ()) {
      obstacles ();
      for (const Trunk& trunk : nearby) {
        if (!(trunk.radius > 0.0f * u::m) ||
            !std::isfinite (meters_value (trunk.radius)) ||
            !std::isfinite (meters_value (trunk.height)) ||
            !spatial::finite (trunk.root))
          continue;
        b3Capsule capsule;
        const displacement_t root = trunk.root - origin;
        capsule.center1 = to_b3 (root + along (trunk.axis, trunk.radius));
        capsule.center2 = to_b3 (root + along (trunk.axis, trunk.height));
        capsule.radius = meters_value (trunk.radius);
        b3CreateCapsuleShape (m_obstacles, &obstacle, &capsule);
      }
    }
    if (!nearby_boxes.empty ()) {
      for (const SolidBox& box : nearby_boxes) {
        const Vec3 he = extent_value (box.half_extents);
        if (!(he[0] > 0.0f && he[1] > 0.0f && he[2] > 0.0f) ||
            !std::isfinite (he[0]) || !std::isfinite (he[1]) ||
            !std::isfinite (he[2]) || !spatial::finite (box.center))
          continue;
        const b3Matrix3 basis { to_b3 (box.x_axis),
                                to_b3 (box.y_axis),
                                to_b3 (box.z_axis) };
        const b3Quat turn = b3NormalizeQuat (b3MakeQuatFromMatrix (&basis));
        const displacement_t local_center = box.center - origin;
        const b3BoxHull hull = b3MakeTransformedBoxHull (
          he[0], he[1], he[2], { to_b3 (local_center), turn });
        if (box.walkable_floor)
          b3CreateHullShape (m_ground, &shape, &hull.base);
        else
          b3CreateHullShape (obstacles (), &obstacle, &hull.base);
      }
    }
  }

  // A bridge's deck is a solid slab and its railings are walls: the height
  // field, a sample every metre or so, would round a deck a few samples
  // wide off into slopes down to the river, and has no railings at all.
  void GroundPatch::add_bridges (const b3ShapeDef& ground,
                                 const std::function<b3BodyId ()>& obstacles) {
    if (m_surface != roads_surface || the_roads->empty ())
      return;
    const meters_t period_x = m_surface->domain ().period_x ();
    const meters_t period_z = m_surface->domain ().period_z ();
    const plan_position_t center = centre ();
    const position_t origin = at_height (corner (), 0.0f * u::m);
    const meters_t reach =
      0.5f * (m_params.samples - 1) * std::max (m_dx, m_dz);
    const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    const auto span_frame = [&] (const position_t& a,
                                 const position_t& b,
                                 direction_t& x,
                                 direction_t& z,
                                 meters_t& span_len) {
      const displacement_t delta = quantity_cast<isq::displacement> (b - a);
      span_len = delta.magnitude ();
      if (span_len < 1e-3f * u::m)
        return false;
      x = unit_direction (displacement_value (delta) / meters_value (span_len));
      const displacement_t side =
        displacement (cross (direction_value (x), direction_value (world_up)));
      if (side.magnitude () < 1e-3f * u::m)
        return false;
      z = direction_of (side);
      return true;
    };
    const auto nearest_shift = [&] (const plan_position_t& mid_plan) {
      return plan_displacement (
        terrain::whole_periods (meters_value (x_of (center) - x_of (mid_plan)),
                                meters_value (period_x)) *
          u::m,
        terrain::whole_periods (meters_value (z_of (center) - z_of (mid_plan)),
                                meters_value (period_z)) *
          u::m);
    };
    const auto outside_patch = [&] (const plan_position_t& shifted_mid,
                                    meters_t span_len) {
      const plan_displacement_t d = shifted_mid - center;
      return std::max (abs (x_of (d)), abs (z_of (d))) > reach + span_len;
    };
    b3ShapeDef rail = ground;
    rail.filter.categoryBits = m_params.obstacle_bit;
    rail.filter.maskBits = m_params.obstacle_mask;
    rail.baseMaterial.friction =
      m_params.obstacle_friction.numerical_value_in (one);
    rail.baseMaterial.restitution = 0.1f;
    std::vector<terrain::RoadSurface::DeckPiece> sections;
    for (const auto s : the_roads->bridge_segments_near (center, reach))
      the_roads->append_deck (sections, s, center);
    for (const auto& section : sections) {
      const auto& [a, b, half] = section.deck;
      const auto mid_world =
        position ((position_value (a) + position_value (b)) * .5f);
      direction_t x = world_up, z = world_up;
      meters_t span_len {};
      if (!span_frame (a, b, x, z, span_len) ||
          outside_patch (plan (mid_world), span_len))
        continue;
      const direction_t y =
        unit_direction (cross (direction_value (z), direction_value (x)));
      const b3Matrix3 frame { to_b3 (x), to_b3 (y), to_b3 (z) };
      const b3Quat turn = b3MakeQuatFromMatrix (&frame);
      const displacement_t mid =
        quantity_cast<isq::displacement> (mid_world - origin);
      // Overlapping its neighbours a little, so no seam opens at a bend.
      const meters_t hl = 0.5f * span_len + 0.35f * u::m;
      const b3BoxHull deck = b3MakeTransformedBoxHull (
        meters_value (hl),
        0.25f,
        meters_value (half + 0.12f * u::m),
        { to_b3 (mid - moppe::along (y, 0.25f * u::m)), turn });
      b3CreateHullShape (m_ground, &ground, &deck.base);
      for (const auto& rail_part : section.edges) {
        const auto part = section.clip (rail_part);
        if (!part)
          continue;
        const auto& edge = *part;
        const auto from = edge.first.numerical_value_in (one);
        const auto to = edge.last.numerical_value_in (one);
        const auto half_run = .5f * (to - from) * span_len + .35f * u::m;
        const displacement_t wall_at =
          mid + moppe::along (x, .5f * (from + to - 1.f) * span_len) +
          moppe::along (y, 0.55f * u::m) +
          moppe::along (z,
                        static_cast<float> (edge.side) * (half + 0.3f * u::m));
        const b3BoxHull wall = b3MakeTransformedBoxHull (
          meters_value (half_run), 0.55f, 0.08f, { to_b3 (wall_at), turn });
        b3CreateHullShape (obstacles (), &rail, &wall.base);
      }
    }
    // A guardrail is a wall from below the road's edge to the beam's top,
    // its face at the beam's, slippery so that a car glances along it.
    b3ShapeDef guard = rail;
    guard.baseMaterial.friction = 0.15f;
    guard.baseMaterial.restitution = 0.05f;
    constexpr meters_t depth = 0.083f * u::m, thick = 0.1f * u::m;
    constexpr meters_t top = 0.16f * u::m;
    const meters_t bottom =
      -terrain::RoadSurface::guardrail_height - 0.4f * u::m;
    const auto guardrails = the_roads->guardrails ();
    for (const terrain::RoadSurface::GuardrailSpan span :
         the_roads->guardrail_spans_near (center, reach)) {
      const terrain::Guardrail::Post& p =
        guardrails[span.run].posts[span.post - 1];
      const terrain::Guardrail::Post& q = guardrails[span.run].posts[span.post];
      const plan_position_t& pa = p.at;
      const plan_position_t& qa = q.at;
      const plan_position_t seg_mid = plan_position (
        0.5f * (x_of (pa) + x_of (qa)), 0.5f * (z_of (pa) + z_of (qa)));
      const plan_displacement_t shift = nearest_shift (seg_mid);
      const position_t a = at_height (
        pa + shift, terrain::surface_elevation_value (p.rail) * u::m);
      const position_t b = at_height (
        qa + shift, terrain::surface_elevation_value (q.rail) * u::m);
      direction_t x = world_up, z = world_up;
      meters_t span_len {};
      if (!span_frame (a, b, x, z, span_len) ||
          outside_patch (seg_mid + shift, span_len))
        continue;
      const plan_direction_t& po = p.out;
      const plan_direction_t& qo = q.out;
      if (direction_value (z)[0] *
              (plan_value (po).x () + plan_value (qo).x ()) +
            direction_value (z)[2] *
              (plan_value (po).z () + plan_value (qo).z ()) <
          0.0f) {
        // Flip x alongside z so the right-handed frame keeps y pointing up.
        x = -x;
        z = -z;
      }
      const direction_t y =
        unit_direction (cross (direction_value (z), direction_value (x)));
      const b3Matrix3 frame { to_b3 (x), to_b3 (y), to_b3 (z) };
      const displacement_t mid = ((a - origin) + (b - origin)) * 0.5f +
                                 moppe::along (y, 0.5f * (top + bottom)) +
                                 moppe::along (z, thick - depth);
      const b3BoxHull wall = b3MakeTransformedBoxHull (
        meters_value (0.5f * span_len + 0.05f * u::m),
        meters_value (0.5f * (top - bottom)),
        meters_value (thick),
        { to_b3 (mid), b3MakeQuatFromMatrix (&frame) });
      b3CreateHullShape (obstacles (), &guard, &wall.base);
    }
  }

  void GroundPatch::add_tunnels (const b3ShapeDef& ground,
                                 const std::function<b3BodyId ()>& obstacles) {
    if (m_surface != roads_surface || !the_roads || !the_roads->has_tunnels ())
      return;
    const plan_position_t center = centre ();
    const position_t origin = at_height (corner (), 0.0f * u::m);
    const meters_t reach =
      0.5f * (m_params.samples - 1) * std::max (m_dx, m_dz) + 16.0f * u::m;
    const direction_t world_up = unit_direction (Vec3 (0.0f, 1.0f, 0.0f));
    std::vector<terrain::RoadSurface::TunnelPiece> pieces;
    for (const auto s : the_roads->tunnel_segments_near (center, reach))
      the_roads->append_tunnel (pieces, s, center);
    if (pieces.empty ())
      return;
    b3ShapeDef wall_def = ground;
    wall_def.filter.categoryBits = m_params.obstacle_bit;
    wall_def.filter.maskBits = m_params.obstacle_mask;
    wall_def.baseMaterial.friction =
      m_params.obstacle_friction.numerical_value_in (one);
    wall_def.baseMaterial.restitution = 0.08f;
    for (const auto& piece : pieces) {
      const auto& [a, b, half_w] = piece.deck;
      const displacement_t delta = quantity_cast<isq::displacement> (b - a);
      const meters_t span_len = delta.magnitude ();
      if (span_len < 1e-3f * u::m)
        continue;
      const direction_t x =
        unit_direction (displacement_value (delta) / meters_value (span_len));
      const displacement_t side =
        displacement (cross (direction_value (x), direction_value (world_up)));
      if (side.magnitude () < 1e-3f * u::m)
        continue;
      const direction_t z = direction_of (side);
      const direction_t y =
        unit_direction (cross (direction_value (z), direction_value (x)));
      const b3Matrix3 frame { to_b3 (x), to_b3 (y), to_b3 (z) };
      const b3Quat turn = b3MakeQuatFromMatrix (&frame);
      // Keep the tunnel floor flush at both portals (never projecting a
      // downhill bore slope upward into an uphill approach road), plus add a
      // gentle downward-tucked apron ramp bridging any punched portal cell.
      const meters_t ext_start =
        piece.start_portal ? 0.35f * u::m : 0.65f * u::m;
      const meters_t ext_end = piece.end_portal ? 0.35f * u::m : 0.65f * u::m;
      const position_t mid_world =
        position ((position_value (a) + position_value (b)) * 0.5f);
      const displacement_t mid =
        quantity_cast<isq::displacement> (mid_world - origin) +
        moppe::along (x, 0.5f * (ext_end - ext_start));
      const meters_t floor_hl = 0.5f * (span_len + ext_start + ext_end);
      const b3BoxHull floor_hull = b3MakeTransformedBoxHull (
        meters_value (floor_hl),
        0.35f,
        meters_value (half_w + 0.55f * u::m),
        { to_b3 (mid - moppe::along (y, 0.35f * u::m)), turn });
      b3CreateHullShape (m_ground, &ground, &floor_hull.base);

      // Downward-tucked transition aprons outside open portals so tyres never
      // drop into a punched boundary cell or snag on an upward-projecting lip.
      const auto emit_portal_apron = [&] (const position_t& portal_pt,
                                          const direction_t& outward) {
        const direction_t flat_out = unit_direction (normalized (Vec3 (
          direction_value (outward)[0], 0.0f, direction_value (outward)[2])));
        const direction_t ramp_x = unit_direction (
          normalized (direction_value (flat_out) - Vec3 (0.0f, 0.14f, 0.0f)));
        const direction_t ramp_z = direction_of (displacement (
          cross (direction_value (ramp_x), direction_value (world_up))));
        const direction_t ramp_y = unit_direction (
          cross (direction_value (ramp_z), direction_value (ramp_x)));
        const b3Matrix3 rframe { to_b3 (ramp_x),
                                 to_b3 (ramp_y),
                                 to_b3 (ramp_z) };
        const b3Quat rturn = b3MakeQuatFromMatrix (&rframe);
        const meters_t ramp_hl = 1.6f * u::m;
        const displacement_t ramp_mid =
          quantity_cast<isq::displacement> (portal_pt - origin) +
          moppe::along (ramp_x, ramp_hl - 0.15f * u::m) -
          moppe::along (ramp_y, 0.37f * u::m);
        const b3BoxHull apron =
          b3MakeTransformedBoxHull (meters_value (ramp_hl),
                                    0.35f,
                                    meters_value (half_w + 0.55f * u::m),
                                    { to_b3 (ramp_mid), rturn });
        b3CreateHullShape (m_ground, &ground, &apron.base);
      };
      if (piece.start_portal)
        emit_portal_apron (a, -x);
      if (piece.end_portal)
        emit_portal_apron (b, x);

      // Blasted-rock side walls and vaulted ceiling along the bore.
      const displacement_t bore_mid =
        quantity_cast<isq::displacement> (mid_world - origin);
      const meters_t wall_hl = 0.5f * span_len + 0.45f * u::m;
      const meters_t wall_h = terrain::RoadSurface::tunnel_wall_height;
      const meters_t crown_h = terrain::RoadSurface::tunnel_crown_height;
      for (const int s : { -1, 1 }) {
        const displacement_t wall_at =
          bore_mid + moppe::along (y, 0.5f * (wall_h + 0.6f * u::m)) +
          moppe::along (z, static_cast<float> (s) * (half_w + 0.35f * u::m));
        const b3BoxHull wall_hull = b3MakeTransformedBoxHull (
          meters_value (wall_hl),
          meters_value (0.5f * (wall_h + 0.6f * u::m)),
          0.40f,
          { to_b3 (wall_at), turn });
        b3CreateHullShape (obstacles (), &wall_def, &wall_hull.base);
      }
      const displacement_t roof_at =
        bore_mid + moppe::along (y, crown_h + 0.35f * u::m);
      const b3BoxHull roof_hull =
        b3MakeTransformedBoxHull (meters_value (wall_hl),
                                  0.40f,
                                  meters_value (half_w + 0.65f * u::m),
                                  { to_b3 (roof_at), turn });
      b3CreateHullShape (obstacles (), &wall_def, &roof_hull.base);
    }
  }

  void GroundPatch::recentre (b3WorldId world,
                              const TrunkField* trunks,
                              const Vec3& p) {
    if (!std::isfinite (p[0]) || !std::isfinite (p[2]))
      return;
    const plan_displacement_t off = plan_position (plan (p)) - centre ();
    const scale_factor_t margin =
      0.3f * static_cast<float> (m_nominal_samples - 1) * scale_factor[one];
    const meters_t limit_x = std::min (m_params.recentre_distance,
                                       margin.numerical_value_in (one) * m_dx);
    const meters_t limit_z = std::min (m_params.recentre_distance,
                                       margin.numerical_value_in (one) * m_dz);
    const auto revision = trunks ? trunks->revision () : 0;
    if (m_height_field && attachment_revision == m_attachment_revision &&
        abs (x_of (off)) < limit_x && abs (z_of (off)) < limit_z &&
        (revision == m_obstacle_revision ||
         (trunks && !trunks->changed_since (
                      m_obstacle_revision, centre (), obstacle_reach ())))) {
      m_obstacle_revision = revision;
      const auto* cache =
        m_surface ? attached_refinement (*m_surface) : nullptr;
      if (!cache || cache->revision () == m_refinement_revision)
        return;
      const auto fine = cache->snapshot ();
      if (height_revision (fine.get ()) == m_heights) {
        m_refinement_revision = fine ? fine->revision : 0;
        return;
      }
    }
    int column = 0, row = 0;
    origin_for (p, column, row);
    build (world, trunks, column, row);
  }
}
