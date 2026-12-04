#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/ground_patch.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

namespace moppe::mov {
  namespace {
    const map::SurfaceGeometry* refinement_surface = nullptr;
    const terrain::FineTerrainCache* the_refinement = nullptr;
    const map::SurfaceGeometry* roads_surface = nullptr;
    const terrain::RoadSurface* the_roads = nullptr;
    const map::SurfaceGeometry* ice_surface = nullptr;
    IceHeightFn the_ice {};

    terrain::SurfaceElevation
    base_elevation (const map::SurfaceGeometry& surface, plan_position_t at) {
      if (&surface == refinement_surface && the_refinement) {
        if (const auto refined = the_refinement->sample_height (at))
          return *refined;
      }
      return spatial::sample<terrain::surface_elevation> (
        surface, at_height (at, 0.f * u::m));
    }
  }

  void attach_refinement (const map::SurfaceGeometry& surface,
                          const terrain::FineTerrainCache* cache) {
    refinement_surface = cache ? &surface : nullptr;
    the_refinement = cache;
  }

  const terrain::FineTerrainCache*
  attached_refinement (const map::SurfaceGeometry& surface) {
    return &surface == refinement_surface ? the_refinement : nullptr;
  }

  void attach_roads (const map::SurfaceGeometry& surface,
                     const terrain::RoadSurface* roads) {
    roads_surface = roads ? &surface : nullptr;
    the_roads = roads;
  }

  const terrain::RoadSurface*
  attached_roads (const map::SurfaceGeometry& surface) {
    return &surface == roads_surface ? the_roads : nullptr;
  }

  void attach_ice (const map::SurfaceGeometry& surface,
                   IceHeightFn ice_height) {
    ice_surface = ice_height ? &surface : nullptr;
    the_ice = std::move (ice_height);
  }

  bool on_frozen_ice (const map::SurfaceGeometry& surface,
                      const position_t& at) {
    if (&surface != ice_surface || !the_ice)
      return false;
    const plan_position_t pt = plan (at);
    const terrain::SurfaceElevation field = base_elevation (surface, pt);
    return the_ice (pt) > field;
  }

  float ground_height (const map::SurfaceGeometry& surface, float x, float z) {
    const plan_position_t at = moppe::plan_position (x, z);
    const terrain::SurfaceElevation field = base_elevation (surface, at);
    terrain::SurfaceElevation h =
      &surface == roads_surface ? the_roads->ground (at, field) : field;
    if (&surface == ice_surface && the_ice) {
      const terrain::SurfaceElevation ice = the_ice (at);
      if (ice > h)
        h = ice;
    }
    return terrain::surface_elevation_value (h);
  }

  Vec3 ground_normal (const map::SurfaceGeometry& surface, float x, float z) {
    const position_t at = moppe::position (Vec3 (x, 0, z));
    const plan_position_t pt = plan (at);
    if (&surface == ice_surface && the_ice) {
      const terrain::SurfaceElevation field = base_elevation (surface, pt);
      if (the_ice (pt) > field)
        return Vec3 (0, 1, 0);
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
      : m_surface (surface), m_params (params),
        m_dx (patch_step (surface.domain ().spacing_x ())),
        m_dz (patch_step (surface.domain ().spacing_z ())) {}

  GroundPatch::~GroundPatch () {
    forget ();
  }

  void GroundPatch::origin_for (const Vec3& p, int& column, int& row) const {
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

  void GroundPatch::forget () {
    m_obstacles = m_ground = b3_nullBodyId;
    if (m_height_field)
      b3DestroyHeightField (m_height_field);
    m_height_field = nullptr;
  }

  void GroundPatch::destroy () {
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
    const int n = m_params.samples;
    m_column = column;
    m_row = row;
    m_refinement_revision = &m_surface == refinement_surface && the_refinement
                              ? the_refinement->revision ()
                              : 0;
    std::vector<float> heights (n * n);
    float lowest = 1e30f, highest = -1e30f;
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        const float h = surface_elevation_at (
          m_surface,
          meters_value (static_cast<float> (column + i) * m_dx),
          meters_value (static_cast<float> (row + j) * m_dz));
        heights[j * n + i] = h;
        lowest = std::min (lowest, h);
        highest = std::max (highest, h);
      }
    // Quantization spans only this patch, so the height steps stay at a
    // millimetre or so even on a mountainside.
    b3HeightFieldDef field {};
    field.heights = heights.data ();
    field.scale = { meters_value (m_dx), 1.0f, meters_value (m_dz) };
    field.countX = n;
    field.countZ = n;
    field.globalMinimumHeight = lowest - 1.0f;
    field.globalMaximumHeight = highest + 1.0f;
    m_height_field = b3CreateHeightField (&field);

    b3BodyDef body = b3DefaultBodyDef ();
    body.type = b3_staticBody;
    body.position = to_b3 (lift (plan_value (corner ())));
    m_ground = b3CreateBody (world, &body);
    b3ShapeDef shape = b3DefaultShapeDef ();
    shape.baseMaterial.friction =
      m_params.ground_friction.numerical_value_in (one);
    shape.filter.categoryBits = m_params.ground_bit;
    shape.filter.maskBits = m_params.ground_mask;
    b3CreateHeightFieldShape (m_ground, &shape, m_height_field);
    // The obstacles are trunks and railings: the body that holds them,
    // at the world's origin, is made only where some stand, after the
    // ground, in the same order every time.
    const auto obstacles = [&] {
      if (B3_IS_NULL (m_obstacles)) {
        b3BodyDef obstacle_body = b3DefaultBodyDef ();
        obstacle_body.type = b3_staticBody;
        m_obstacles = b3CreateBody (world, &obstacle_body);
      }
      return m_obstacles;
    };
    add_bridges (shape, obstacles);

    if (!trunks)
      return;
    const std::vector<Trunk> nearby =
      trunks->gather (at_height (centre (), 0.0f * u::m), m_params.trunk_reach);
    if (nearby.empty ())
      return;
    obstacles ();
    b3ShapeDef obstacle = b3DefaultShapeDef ();
    obstacle.baseMaterial.friction =
      m_params.obstacle_friction.numerical_value_in (one);
    obstacle.baseMaterial.restitution = m_params.obstacle_restitution;
    obstacle.filter.categoryBits = m_params.obstacle_bit;
    obstacle.filter.maskBits = m_params.obstacle_mask;
    for (const Trunk& trunk : nearby) {
      b3Capsule capsule;
      capsule.center1 = to_b3 (position_value (trunk.point (trunk.radius)));
      capsule.center2 = to_b3 (position_value (trunk.point (trunk.height)));
      capsule.radius = meters_value (trunk.radius);
      b3CreateCapsuleShape (m_obstacles, &obstacle, &capsule);
    }
  }

  // A bridge's deck is a solid slab and its railings are walls: the height
  // field, a sample every metre or so, would round a deck a few samples
  // wide off into slopes down to the river, and has no railings at all.
  void GroundPatch::add_bridges (const b3ShapeDef& ground,
                                 const std::function<b3BodyId ()>& obstacles) {
    if (&m_surface != roads_surface || the_roads->empty ())
      return;
    const float period_x =
      m_surface.domain ().period_x ().numerical_value_in (u::m);
    const float period_z =
      m_surface.domain ().period_z ().numerical_value_in (u::m);
    const plan_position_t center = centre ();
    const Vec3 origin = lift (plan_value (corner ()));
    const Vec3 middle = lift (plan_value (center));
    const meters_t reach =
      0.5f * (m_params.samples - 1) * std::max (m_dx, m_dz);
    const float half = meters_value (the_roads->formation ().deck_half_width);
    b3ShapeDef rail = ground;
    rail.filter.categoryBits = m_params.obstacle_bit;
    rail.filter.maskBits = m_params.obstacle_mask;
    rail.baseMaterial.friction =
      m_params.obstacle_friction.numerical_value_in (one);
    rail.baseMaterial.restitution = 0.1f;
    const auto rows = the_roads->segment_rows ();
    constexpr std::size_t stride = terrain::RoadSurface::rows_per_segment;
    for (const std::uint32_t s :
         the_roads->bridge_segments_near (center, reach)) {
      const auto& [ax, az, bx, bz] = rows[stride * s];
      const auto& [ha, hb, along, kind] = rows[stride * s + 1];
      (void)along;
      (void)kind;
      // The segment's image nearest the patch.
      const float mx = 0.5f * (ax + bx), mz = 0.5f * (az + bz);
      const float ox = terrain::whole_periods (middle[0] - mx, period_x);
      const float oz = terrain::whole_periods (middle[2] - mz, period_z);
      const Vec3 a (ax + ox, ha, az + oz), b (bx + ox, hb, bz + oz);
      const float length = moppe::length (b - a);
      if (length < 1e-3f || std::max (std::abs (mx + ox - middle[0]),
                                      std::abs (mz + oz - middle[2])) >
                              meters_value (reach) + length)
        continue;
      const Vec3 x = (b - a) / length;
      const Vec3 z = normalized (cross (x, Vec3 (0.0f, 1.0f, 0.0f)));
      const Vec3 y = cross (z, x);
      const b3Matrix3 frame { to_b3 (x), to_b3 (y), to_b3 (z) };
      const b3Quat turn = b3MakeQuatFromMatrix (&frame);
      const Vec3 mid = (a + b) * 0.5f - origin;
      // Overlapping its neighbours a little, so no seam opens at a bend.
      const float hl = 0.5f * length + 0.35f;
      const b3BoxHull deck = b3MakeTransformedBoxHull (
        hl, 0.25f, half + 0.12f, { to_b3 (mid - y * 0.25f), turn });
      b3CreateHullShape (m_ground, &ground, &deck.base);
      for (const float side : { -1.0f, 1.0f }) {
        const b3BoxHull wall = b3MakeTransformedBoxHull (
          hl,
          0.55f,
          0.08f,
          { to_b3 (origin + mid + y * 0.55f + z * (side * (half + 0.3f))),
            turn });
        b3CreateHullShape (obstacles (), &rail, &wall.base);
      }
    }
    // A guardrail is a wall from below the road's edge to the beam's top,
    // its face at the beam's, slippery so that a car glances along it.
    b3ShapeDef guard = rail;
    guard.baseMaterial.friction = 0.15f;
    guard.baseMaterial.restitution = 0.05f;
    constexpr float depth = 0.083f, thick = 0.1f;
    const float top = 0.16f;
    const float bottom =
      -meters_value (terrain::RoadSurface::guardrail_height) - 0.4f;
    const auto guardrails = the_roads->guardrails ();
    for (const terrain::RoadSurface::GuardrailSpan span :
         the_roads->guardrail_spans_near (center, reach)) {
      const terrain::Guardrail::Post& p =
        guardrails[span.run].posts[span.post - 1];
      const terrain::Guardrail::Post& q = guardrails[span.run].posts[span.post];
      const plan_position_t& pa = p.at;
      const plan_position_t& qa = q.at;
      const float mx = 0.5f * (plan_value (pa).x () + plan_value (qa).x ());
      const float mz = 0.5f * (plan_value (pa).z () + plan_value (qa).z ());
      const float ox = terrain::whole_periods (middle[0] - mx, period_x);
      const float oz = terrain::whole_periods (middle[2] - mz, period_z);
      const Vec3 a (plan_value (pa).x () + ox,
                    terrain::surface_elevation_value (p.rail),
                    plan_value (pa).z () + oz);
      const Vec3 b (plan_value (qa).x () + ox,
                    terrain::surface_elevation_value (q.rail),
                    plan_value (qa).z () + oz);
      const float length = moppe::length (b - a);
      if (length < 1e-3f || std::max (std::abs (mx + ox - middle[0]),
                                      std::abs (mz + oz - middle[2])) >
                              meters_value (reach) + length)
        continue;
      const Vec3 x = (b - a) / length;
      Vec3 z = normalized (cross (x, Vec3 (0.0f, 1.0f, 0.0f)));
      const plan_direction_t& po = p.out;
      const plan_direction_t& qo = q.out;
      if (z[0] * (plan_value (po).x () + plan_value (qo).x ()) +
            z[2] * (plan_value (po).z () + plan_value (qo).z ()) <
          0.0f)
        z = -z;
      const Vec3 y = cross (z, x);
      const b3Matrix3 frame { to_b3 (x), to_b3 (y), to_b3 (z) };
      const Vec3 mid =
        (a + b) * 0.5f + y * (0.5f * (top + bottom)) + z * (thick - depth);
      const b3BoxHull wall = b3MakeTransformedBoxHull (
        0.5f * length + 0.05f,
        0.5f * (top - bottom),
        thick,
        { to_b3 (mid), b3MakeQuatFromMatrix (&frame) });
      b3CreateHullShape (obstacles (), &guard, &wall.base);
    }
  }

  void GroundPatch::recentre (b3WorldId world,
                              const TrunkField* trunks,
                              const Vec3& p) {
    const plan_displacement_t off = plan_position (plan (p)) - centre ();
    const scale_factor_t margin =
      0.3f * static_cast<float> (m_params.samples - 1) * scale_factor[one];
    const meters_t limit_x = std::min (m_params.recentre_distance,
                                       margin.numerical_value_in (one) * m_dx);
    const meters_t limit_z = std::min (m_params.recentre_distance,
                                       margin.numerical_value_in (one) * m_dz);
    const std::uint64_t rev = &m_surface == refinement_surface && the_refinement
                                ? the_refinement->revision ()
                                : 0;
    if (rev == m_refinement_revision && abs (x_of (off)) < limit_x &&
        abs (z_of (off)) < limit_z)
      return;
    int column = 0, row = 0;
    origin_for (p, column, row);
    destroy ();
    build (world, trunks, column, row);
  }
}
