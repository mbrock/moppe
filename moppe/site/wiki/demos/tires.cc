#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/rigid_bike.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  const map::SurfaceGeometry& test_track ();

  void tires (const Lanes& controls, Trace& samples) {
    const Vec3 start (0, meters_value (mov::RigidBike::ride_height), 0);
    const Vec3 forward (0, 0, 1);
    mov::RigidBike bike (test_track (), {}, start, forward);
    bike.place (start, forward, Vec3 (0, 1, 0), Vec3 (0, 0, 12));
    const auto brake = controls[1] * control_signal[one];
    samples.push_back ({ 240, controls[0] / 2 });
    for (int i = 0; i <= 240; ++i) {
      if (i)
        bike.step ({ .skid = i > 60 ? brake : control_signal_t {} },
                   mov::machine_step);
      const auto rim =
        abs (bike.wheel_spin_rate ()) * bike.rig ().wheel_radius / u::rad;
      samples.push_back (
        { bike.velocity ()[2] / 15.f, speed_value (rim) / 15.f });
    }
  }
}
