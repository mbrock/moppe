#pragma once

#include <moppe/gfx/math.hh>

#include <cmath>

#include <box3d/box3d.h>

namespace moppe::mov {
  // Convert model-space dimensions at the Box3D boundary. The control
  // laws still see the same mass and a longer or shorter lever arm.
  struct RigScale {
    scale_factor_t factor = 1.f * scale_factor[one];

    float value () const {
      return factor.numerical_value_in (one);
    }

    b3BoxHull box (meters_t x, meters_t y, meters_t z, b3Vec3 centre) const {
      const auto k = value ();
      return b3MakeOffsetBoxHull (meters_value (x * k),
                                  meters_value (y * k),
                                  meters_value (z * k),
                                  b3MulSV (k, centre));
    }

    void capsule (b3BodyId body, const b3ShapeDef* def, b3Capsule shape) const {
      shape.center1 = b3MulSV (value (), shape.center1);
      shape.center2 = b3MulSV (value (), shape.center2);
      shape.radius *= value ();
      b3CreateCapsuleShape (body, def, &shape);
    }

    void suspend (b3WheelJointDef& def) const {
      def.base.localFrameA.p = b3MulSV (value (), def.base.localFrameA.p);
      def.lowerSuspensionLimit *= value ();
      def.suspensionHertz /= std::sqrt (value ());
      def.maxSteeringTorque *= value ();
    }

    void mass (b3BodyId body, b3MassData data) const {
      const auto k = value ();
      data.center = b3MulSV (k, data.center);
      data.inertia.cx = b3MulSV (k * k, data.inertia.cx);
      data.inertia.cy = b3MulSV (k * k, data.inertia.cy);
      data.inertia.cz = b3MulSV (k * k, data.inertia.cz);
      b3Body_SetMassData (body, data);
    }
  };
}
