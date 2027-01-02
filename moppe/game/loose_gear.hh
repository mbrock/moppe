#pragma once

#include <moppe/mov/ground_patch.hh>
#include <moppe/shared/walker_pose.hh>

#include <memory>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  struct WorldGround;

  struct LooseGear {
    Load kind;
    b3BodyId body;
    std::unique_ptr<mov::GroundPatch> patch;

    LooseGear (Load, b3WorldId, const map::SurfaceGeometry&, position_t);
    position_t centre () const;
    meters_t radius () const;
    bool packed () const {
      return !b3Body_IsEnabled (body);
    }
    void put_down (const Walker&, const mov::TrunkField&);
    void prepare (const mov::TrunkField*, const Walker&, Carry&);
    void draw (render::DrawList&) const;
  };

  void draw_load (render::DrawList&, Load);
  void draw_coffee_pot (render::DrawList&);
}
