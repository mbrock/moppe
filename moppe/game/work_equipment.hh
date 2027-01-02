#pragma once

#include <moppe/game/vehicle_equip.hh>
#include <moppe/gfx/mat4.hh>

#include <array>

namespace moppe::game {
  // The mesh and the contact hull ride the same joint frames.
  struct Outrigger {
    Mat4 beam, jack;
  };
  std::array<Outrigger, 4> outriggers (const Mat4&, const CraneTruckEquip&);
  Mat4 bin_lifter (const Mat4&, const GarbageTruckEquip&);
  struct TimberArm {
    Mat4 column, boom, grapple;
  };
  TimberArm timber_arm (const Mat4&, const TimberTruckEquip&);
  struct HarvesterArm {
    Mat4 boom, stick, head;
  };
  HarvesterArm harvester_arm (const Mat4&, const HarvesterEquip&);
  struct HeldStem {
    position_t butt, crown;
    meters_t radius;
  };
  HeldStem held_stem (const Mat4& head, const CarriedTree& tree);
}
