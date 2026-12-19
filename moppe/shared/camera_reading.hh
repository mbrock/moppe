#pragma once

#include <moppe/gfx/mat4.hh>

namespace moppe::game {
  // A camera has already been selected by the application before composing a
  // frame.  Keeping its view matrix here preserves cinematics' banked camera
  // while still letting FrameView apply riding-only shake afterward.
  struct FrameCameraReading {
    position_t position {};
    direction_t forward = unit_direction (Vec3 (0, 0, 1));
    Mat4 view {};
    degrees_t field_of_view = 70.0f * u::deg;
    displacement_t eye_residual {};
  };

  // At 70 km a float steps nearly 8 mm. Keep the low part of a dolly
  // move in its local frame until the renderer subtracts the high part.
  inline displacement_t
  eye_residual (position_t origin, displacement_t local, position_t eye) {
    return local - quantity_cast<isq::displacement> (eye - origin);
  }
}
