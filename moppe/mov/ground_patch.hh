#ifndef MOPPE_MOV_GROUND_PATCH_HH
#define MOPPE_MOV_GROUND_PATCH_HH

#include <moppe/map/surface.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/terrain/fine_terrain_cache.hh>

#include <cstdint>
#include <functional>
#include <vector>

#include <box3d/box3d.h>

namespace moppe::mov {
  // A static height source independent of Moppe's toroidal map. The reader
  // must also handle patch samples beyond the edge of a finite site.
  struct SampledGround {
    meters_t spacing;
    std::function<meters_t (plan_position_t)> height;
  };

  // The ground a Box3D vehicle stands on: a square of the height field
  // around it as a static height-field shape, sampled at half the terrain
  // lattice spacing so that every other sample is a lattice node and the
  // facets follow the bilinear surface closely, and the trunks near it as
  // static capsules. The world is far too large to keep resident, so the
  // patch is rebuilt about the vehicle whenever it has strayed from the
  // middle, long before a wheel nears the edge.
  //
  // Overlapping patches can use different materials and sample spacing.
  // In a fleet only the owning rig should touch this patch.
  class GroundPatch {
  public:
    struct Params {
      friction_coefficient_t ground_friction =
        1.0f * isq::static_friction_coefficient[one];
      friction_coefficient_t obstacle_friction =
        0.3f * isq::static_friction_coefficient[one];
      float obstacle_restitution = 0.3f;
      // What the ground and the obstacles are, and what each meets.
      std::uint64_t ground_bit = 0, ground_mask = 0;
      std::uint64_t obstacle_bit = 0, obstacle_mask = 0;
      // Samples along a side, how far from the middle the vehicle may
      // stray, and how far from the middle trunks are gathered.
      int samples = 97;
      meters_t recentre_distance = 24.0f * u::m;
      meters_t trunk_reach = 72.0f * u::m;
    };

    GroundPatch (const map::SurfaceGeometry& surface, Params params);
    GroundPatch (const SampledGround& ground, Params params);
    meters_t height (plan_position_t at) const;
    ~GroundPatch ();
    GroundPatch (const GroundPatch&) = delete;
    GroundPatch& operator= (const GroundPatch&) = delete;

    // Rebinds the patch to a different terrain surface (e.g. Earth <-> Moon)
    // and resets its sample spacing and cached Box3D bodies.
    void set_surface (const map::SurfaceGeometry& surface);

    // Before rebuilding a resized rig, reserve ground under its furthest
    // contact even just before the next recentre.
    void cover (meters_t radius);

    // The patch origin, in samples, that would centre the patch on `p`.
    void origin_for (const Vec3& p, int& column, int& row) const;

    // Builds the patch at an origin in `world`, with `trunks`' obstacles
    // if there are any.
    void build (b3WorldId world, const TrunkField* trunks, int column, int row);
    // Rebuilds it about `p` if that has strayed from the middle, or if the
    // ground or nearby obstacles have changed since it was built.
    void recentre (b3WorldId world, const TrunkField* trunks, const Vec3& p);
    void destroy ();
    // A standalone patch may outlive a world already destroyed by its host.
    void forget ();
    void restrict_to (std::uint64_t owner) {
      m_params.ground_mask = m_params.obstacle_mask = owner;
    }

    int column () const noexcept {
      return m_column;
    }
    int row () const noexcept {
      return m_row;
    }
    b3BodyId ground () const noexcept {
      return m_ground;
    }
    // The trunks and the bridges' railings; null where none stands near.
    b3BodyId obstacles () const noexcept {
      return m_obstacles;
    }

  private:
    // The patch's first sample, and its middle, on the map.
    plan_position_t corner () const;
    plan_position_t centre () const;
    meters_t obstacle_reach () const;
    terrain::FineTerrainSnapshot::HeightRevision
    height_revision (const terrain::FineTerrainSnapshot* fine) const;
    // The decks into the ground, and the railings onto the obstacles'
    // body, made on first use.
    void add_bridges (const b3ShapeDef& ground,
                      const std::function<b3BodyId ()>& obstacles);
    // Rock tunnel roadways into the ground, and blasted rock walls/vault
    // onto obstacles.
    void add_tunnels (const b3ShapeDef& ground,
                      const std::function<b3BodyId ()>& obstacles);

    const map::SurfaceGeometry* m_surface = nullptr;
    std::function<meters_t (plan_position_t)> m_height;
    Params m_params;
    const int m_nominal_samples = m_params.samples;
    meters_t m_radius {};
    // The distance between samples, half the terrain lattice's.
    meters_t m_dx, m_dz;
    b3BodyId m_ground = b3_nullBodyId;
    b3BodyId m_obstacles = b3_nullBodyId;
    std::vector<TrunkField::RockBody> m_rocks;
    b3HeightFieldData* m_height_field = nullptr;
    // Unquantized Box3D input, reusable where successive patches overlap.
    // The compressed field itself has a different range at each origin.
    std::vector<float> m_samples;
    int m_column = 0, m_row = 0;
    std::uint64_t m_attachment_revision = 0;
    std::uint64_t m_refinement_revision = 0;
    terrain::FineTerrainSnapshot::HeightRevision m_heights {};
    std::uint64_t m_obstacle_revision = 0;
  };
}

#endif
