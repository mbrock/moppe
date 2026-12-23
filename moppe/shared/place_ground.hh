#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <moppe/map/surface.hh>
#include <moppe/terrain/domain.hh>
#include <moppe/terrain/fine_terrain_cache.hh>
#include <moppe/terrain/roads.hh>

namespace moppe::game {
  // What the planner reads of the world.
  struct PlaceGround {
    // The ground's elevation at a point, roads and all.
    terrain::ElevationField ground;
    // The still water's surface over a point, the sea's where none
    // stands there.
    terrain::ElevationField water;
    // Whether the water at a point is the sea's.
    terrain::PlanField<bool> sea;
    // How fast the water over a point runs, and which way.
    terrain::PlanField<terrain::WaterVelocity> current;
    // How much of a point the trees cover; may be empty.
    terrain::PlanField<map::ForestCover> forest;
    const terrain::RoadSurface* roads = nullptr;
    terrain::SurfaceElevation sea_level {};
    // The world's period (moppe/terrain/torus.hh); zero for none.
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
    // Structure fitting reads a single immutable triangle mesh. Other
    // samplers leave this empty and always resample their sites.
    std::shared_ptr<const terrain::FineTerrainSnapshot> refinement {};
    // Unrecovered human openings, excluding fire and active pasture.
    terrain::PlanField<proportion_t> opening {};
  };
}
