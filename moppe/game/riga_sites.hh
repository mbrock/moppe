#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/terrain/domain.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace moppe::terrain {
  struct RiverNetwork;
  struct RoadNetwork;
  class SiteEarthworks;
}

namespace moppe::game {
  struct PlaceGround;
  struct PlacesPlan;
  struct WorldGround;

  // The origin of an individual mesh, with the original heading baked
  // into its vertices. +Z looks towards the water or out of the gate.
  struct RigaFrame {
    position_t at {};
    direction_t forward = unit_direction (Vec3 (0, 0, 1));

    direction_t across () const;
    position_t world (displacement_t local) const;
    displacement_t local (position_t p, plan_extent_t period) const;
  };

  // Common survey fittings. Each +Z points out towards the operator. World
  // anchors let the two hosts use the same controls on different terrain.
  struct WaterTap {
    RigaFrame base;
    position_t spout;  // Coupling centre, open end points down.
    position_t handle; // Lever pivot, spindle points up.
  };

  struct Waterworks {
    RigaFrame well;  // Ground directly below the closed cover.
    RigaFrame rack;  // Centre of the hose coil on the storage wall.
    RigaFrame table; // Reclaimed workbench supporting the caged tank.
    // 0 at front beds, 1 below the playhouse, 2 at the washing station.
    std::array<WaterTap, 3> taps {};
    RigaFrame basin;  // Centre of the open rim, long dimension across X.
    position_t valve; // Centre of the underground lever.
    static constexpr meters_t lid_radius = .224f * u::m;
    static constexpr meters_t lid_height = .035f * u::m;
    static constexpr meters_t basin_width = .565f * u::m;
    static constexpr meters_t basin_depth = .365f * u::m;
    static constexpr meters_t basin_height = .286f * u::m;

    bool installed () const {
      return y_of (taps[0].spout) > y_of (taps[0].base.at);
    }
  };

  // Keep each site's parts and paths in the same unwrapped image.
  // Approach points are on the ground, at the walker's feet.
  struct FukusimaSite {
    RigaFrame yard, sauna, furnace, container, garden, picnic, camp;
    RigaFrame hammock, swing, bus, wall, corner, tail;
    RigaFrame fire, bar, pallets, treehouse;
    // Walking surfaces from the top of the steps to the raft centre.
    RigaFrame steps, boardwalk, pier;
    position_t arrival {};
    direction_t facing = unit_direction (Vec3 (0, 0, 1));
    std::vector<position_t> path;
    std::vector<position_t> approach;
    bool river = false;
    // On a dry map omit the dock, boardwalk and river steps.
    bool waterfront = true;
  };

  struct KalnaSite {
    RigaFrame plot, gate, container, workbench, playhouse, platforms;
    RigaFrame picnic, tunnel, beds, fences, house, hammock, streetfront;
    RigaFrame second_bed, rear_beds, sand, branches, bench, sheds;
    RigaFrame toilet;
    position_t arrival {};
    direction_t facing = unit_direction (Vec3 (0, 0, 1));
    std::vector<position_t> path;
    std::vector<position_t> approach;
    bool roadside = false;
    bool across_road = false;
    Waterworks water;
  };

  struct RigaSites {
    std::optional<FukusimaSite> fukusima;
    std::optional<KalnaSite> kalna;
  };

  // Fit each independent footing to the final, graded walking triangles.
  // Keep the temporary ground only while building the two sites.
  [[nodiscard]] PlaceGround fit_riga_sites (const WorldGround& ground,
                                            RigaSites& sites);

  // After planning the other buildings and railway, before indexing.
  [[nodiscard]] RigaSites plan_riga_sites (const WorldGround& ground,
                                           PlacesPlan& places,
                                           terrain::SiteEarthworks& works,
                                           position_t spawn,
                                           std::uint32_t seed);

  // The same survey on terrain supplied by a caller.
  [[nodiscard]] RigaSites plan_riga_sites (const PlaceGround& ground,
                                           const terrain::RiverNetwork& rivers,
                                           const terrain::RoadNetwork& roads,
                                           PlacesPlan& places,
                                           terrain::SiteEarthworks& works,
                                           position_t spawn,
                                           std::uint32_t seed);
}
