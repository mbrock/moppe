#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/rigid_bike.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  const map::SurfaceGeometry& test_track () {
    static const auto track = [] {
      map::SurfaceGeometry surface (terrain::TerrainDomain (
        64, 64, spatial_extent_in_metres (Vec3 (128, 0, 128))));
      map::rebuild_geometry (surface);
      return surface;
    }();
    return track;
  }

  void suspension (const Lanes& controls, Trace& samples) {
    mov::RigidBike::Params params;
    params.rig.damping_ratio = controls[1] * damping_ratio[one];
    const meters_t drop = controls[2] * .01f * u::m;
    const auto height = mov::RigidBike::ride_height + drop;
    mov::RigidBike bike (test_track (),
                         params,
                         Vec3 (0, meters_value (height), 0),
                         Vec3 (0, 0, 1));
    samples.push_back ({ 120, controls[0] });
    for (int i = 0; i <= 120; ++i) {
      if (i)
        bike.step ({}, mov::machine_step);
      const auto s = bike.state ();
      samples.push_back ({ s.chassis.position.rounded ()[1] / 1.25f,
                           s.rear_wheel.position.rounded ()[1] / 1.25f });
    }
  }
}
