#pragma once

#include <moppe/shared/site_frame.hh>
#include <moppe/shared/waterworks.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace moppe::game {
  struct PlaceGround;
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
    // Road centre to the foot of the approach. Empty on isolated banks.
    std::vector<plan_position_t> driveway;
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
    // Road centre to the parking spot east of the pedestrian gate.
    std::vector<plan_position_t> driveway;
    // From parking into the public approach, tangent towards the gate.
    std::vector<position_t> door_walk;
    bool roadside = false;
    bool across_road = false;
    Waterworks water;
  };

  struct HolaSite {
    RigaFrame plot;
    position_t arrival;
    direction_t facing;
    std::vector<plan_position_t> driveway;
    std::vector<position_t> approach;
  };

  struct RigaSites {
    std::optional<FukusimaSite> fukusima;
    std::optional<KalnaSite> kalna;
    std::optional<HolaSite> hola;
  };
}
