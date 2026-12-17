#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/rig_world.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  void sharedworld (const Lanes& controls, Trace& samples) {
    mov::PhysicsWorld first, second;
    const bool shared = controls[1] != 0;
    auto ball = [] (mov::PhysicsWorld& world, speed_t speed) {
      auto body = b3DefaultBodyDef ();
      body.type = b3_dynamicBody;
      body.position.x = speed > speed_t {} ? 1 : 5;
      body.linearVelocity.x = speed_value (speed);
      const auto id = b3CreateBody (world.id (), &body);
      const auto shape = b3DefaultShapeDef ();
      const b3Sphere sphere { {}, .5f };
      b3CreateSphereShape (id, &shape, &sphere);
      return id;
    };
    const auto a = ball (first, 4.f * u::m / u::s);
    const auto b = ball (shared ? first : second, -4.f * u::m / u::s);
    samples.push_back ({ 120, controls[0] });
    for (int i = 0; i <= 120; ++i) {
      if (i) {
        first.step (mov::machine_step);
        if (!shared)
          second.step (mov::machine_step);
      }
      samples.push_back ({ float (b3Body_GetPosition (a).x) / 6,
                           float (b3Body_GetPosition (b).x) / 6 });
    }
  }
}
