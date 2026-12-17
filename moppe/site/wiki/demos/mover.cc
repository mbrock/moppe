#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/character.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  void mover (const Lanes& controls, Trace& samples) {
    const mov::WalkingGround flat {
      [] (plan_position_t) { return meters_t {}; }, {}
    };
    const mov::Trunk tree { .axis = unit_direction (Vec3 (0, 1, 0)),
                            .height = 4.f * u::m,
                            .radius = .4f * u::m };
    mov::TrunkField field;
    field.set_trunks ({ tree }, {});
    field.focus ({});
    mov::Character walker, ghost;
    const auto start = position (Vec3 (-2.25f, 0, controls[1]));
    walker.spawn (start);
    ghost.spawn (start);
    const mov::CharacterIntent walk { .wish_velocity =
                                        velocity (Vec3 (2.4f, 0, 0)) };
    const int ticks = std::lround (controls[0] * 120);
    for (int i = 0; i < ticks; ++i) {
      walker.step (mov::machine_step, walk, flat, &field);
      ghost.step (mov::machine_step, walk, flat, nullptr);
    }
    const auto p = position_value (walker.position ());
    samples.push_back ({ p[0],
                         p[2],
                         position_value (ghost.position ())[0],
                         meters_value (mov::Character::radius) });
    samples.push_back ({ meters_value (tree.radius) });
  }
}
