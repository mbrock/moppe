#include <moppe/game/loose_gear.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/mov/rig_world.hh>
#include <moppe/shared/mesh_primitives.hh>

namespace moppe::game {
  LooseGear::LooseGear (Load load,
                        b3WorldId world,
                        const map::SurfaceGeometry& surface,
                        position_t at)
      : kind (load) {
    // Like the rigs, meet all hulls but only our own copy of the terrain.
    const auto owner = std::uint64_t { 1 } << (63 - int (kind));
    patch = std::make_unique<mov::GroundPatch> (
      surface,
      mov::GroundPatch::Params { .ground_bit = 1,
                                 .ground_mask = owner,
                                 .obstacle_bit = 2,
                                 .obstacle_mask = owner });
    auto def = b3DefaultBodyDef ();
    def.type = b3_dynamicBody;
    def.position = mov::world_point (at);
    def.angularDamping = 1.6f;
    body = b3CreateBody (world, &def);
    auto shape = b3DefaultShapeDef ();
    shape.filter.categoryBits = mov::loose_bit | owner;
    shape.filter.maskBits = 1 | 2 | 4 | 8 | mov::loose_bit;
    shape.density = kind == Load::stone ? 2300.f
                    : kind == Load::log ? 540.f
                                        : 70.f;
    if (kind == Load::stone) {
      const b3Sphere ball { {}, .145f };
      b3CreateSphereShape (body, &shape, &ball);
    } else {
      const auto box = kind == Load::pot   ? b3MakeBoxHull (.10f, .12f, .10f)
                       : kind == Load::log ? b3MakeBoxHull (.11f, .11f, .32f)
                                           : b3MakeBoxHull (.15f, .18f, .15f);
      b3CreateHullShape (body, &shape, &box.base);
    }
  }

  position_t LooseGear::centre () const {
    return position (mov::from_b3 (b3Body_GetPosition (body)));
  }

  // Enclose the hull even when it tumbles. Gear stays world-sized.
  meters_t LooseGear::radius () const {
    const auto extent = b3Body_GetMaxExtent (body);
    return (kind == Load::stone ? extent.x : b3Length (extent)) * u::m;
  }

  void LooseGear::put_down (const Walker& walker,
                            const mov::TrunkField& trunks) {
    if (!packed ())
      return;
    // Release from waist height. Shorten the reach at a wall rather than
    // teleporting a packed object to the other side of it. Set it off to
    // one side so the hiker doesn't hide it from the chase camera.
    const auto size = walker.scale ().numerical_value_in (one);
    const auto r = radius ();
    const auto waist =
      along (mesh_primitives::world_up, std::max (.85f * u::m * size, r));
    const auto side = unit_direction (
      cross (Vec3 (0, 1, 0), direction_value (walker.facing ())));
    const auto reach =
      along (walker.facing (),
             .75f * u::m * size + r * (1.f - std::min (1.f, size))) -
      along (side, .72f * u::m * size);
    const mov::MoverScene scene (&trunks, b3Body_GetWorld (body));
    const auto clear =
      scene.cast_mover (walker.position (), waist, waist, r, reach);
    const auto at =
      walker.position () + quantity_cast<isq::position_vector> (
                             waist + reach * clear.numerical_value_in (one));
    b3Body_SetTransform (body, mov::world_point (at), b3Quat_identity);
    b3Body_Enable (body);
    b3Body_SetLinearVelocity (body, {});
    b3Body_SetAngularVelocity (body, {});
    b3Body_SetAwake (body, true);
  }

  void LooseGear::prepare (const mov::TrunkField* trunks,
                           const Walker& walker,
                           Carry& carry) {
    if (packed () || (carry.load != kind && !b3Body_IsAwake (body)))
      return;
    patch->recentre (
      b3Body_GetWorld (body), trunks, position_value (centre ()));
    if (carry.load != kind)
      return;
    // A damped spring, not a transform: a wall can stop the load and
    // pull it out of the hands. Release preserves its momentum.
    const auto up = mesh_primitives::world_up;
    const auto size = walker.scale ().numerical_value_in (one);
    const auto r = radius ();
    const auto forward = std::max (.46f * u::m * size, r + .1f * u::m * size);
    const auto grip = along (walker.facing (), forward) +
                      along (up, std::max (1.14f * u::m * size, r));
    carry.centre = centre () - walker.position ();
    const auto error = grip - carry.centre;
    if (error.magnitude () >
        2.4f * u::m * size + 2.f * r * (1.f - std::min (1.f, size))) {
      carry = {};
      return;
    }
    constexpr auto response = 19.f / u::s;
    const auto limit = 65.f * u::m / pow<2> (u::s) * std::max (1.f, size);
    const auto acceleration =
      error * response * response +
      (walker.velocity () - mov::linear_velocity (body)) * (2.f * response) +
      along (up, standard_gravity * pow<2> (u::s)) / pow<2> (u::s);
    const auto force =
      acceleration * (b3Body_GetMass (body) * u::kg) *
      scalar_value (limit / std::max (limit, acceleration.magnitude ()));
    b3Body_ApplyForceToCenter (
      body, mov::to_b3 (force.numerical_value_in (u::N)), true);
  }

  void LooseGear::draw (render::DrawList& dl) const {
    const auto q = mov::array_of (b3Body_GetRotation (body));
    dl.push ();
    dl.mult (Mat4::basis (mov::rotated (q, Vec3 (1, 0, 0)),
                          mov::rotated (q, Vec3 (0, 1, 0)),
                          mov::rotated (q, Vec3 (0, 0, 1)),
                          position_value (centre ())));
    draw_load (dl, kind);
    dl.pop ();
  }

  void draw_load (render::DrawList& dl, Load kind) {
    using namespace mesh_primitives;
    constexpr auto mm = .001f * u::m;
    if (kind == Load::pot) {
      draw_coffee_pot (dl);
    } else if (kind == Load::pail) {
      constexpr DisplayColor zinc { .69f, .73f, .77f };
      emit_cyl_y (dl,
                  m0,
                  m0,
                  -180 * mm,
                  175 * mm,
                  132 * mm,
                  175 * mm,
                  22,
                  { .82f, .18f, .06f });
      emit_cyl_y (dl, m0, m0, 164 * mm, 181 * mm, 182 * mm, 182 * mm, 22, zinc);
      emit_cyl_y (dl,
                  m0,
                  m0,
                  181 * mm,
                  182 * mm,
                  162 * mm,
                  162 * mm,
                  22,
                  { .18f, .05f, .025f });
      emit_cyl_y (
        dl, m0, m0, -180 * mm, -164 * mm, 138 * mm, 138 * mm, 22, zinc);
      for (int side : { -1, 1 })
        emit_cyl_y (
          dl, side * 174 * mm, m0, 115 * mm, 300 * mm, 6 * mm, 6 * mm, 8, zinc);
      dl.rotate (90.f * u::deg, 0, 1, 0);
      emit_cyl_z (dl,
                  m0,
                  300 * mm,
                  -180 * mm,
                  180 * mm,
                  12 * mm,
                  12 * mm,
                  10,
                  zinc,
                  zinc);
    } else if (kind == Load::log) {
      constexpr DisplayColor end { .87f, .64f, .34f };
      emit_cyl_z (dl,
                  m0,
                  m0,
                  -320 * mm,
                  320 * mm,
                  119 * mm,
                  110 * mm,
                  11,
                  { .31f, .16f, .08f },
                  end);
      emit_cyl_z (dl,
                  m0,
                  m0,
                  -321 * mm,
                  321 * mm,
                  74 * mm,
                  68 * mm,
                  11,
                  end,
                  { .64f, .40f, .20f });
    } else if (kind == Load::stone) {
      dl.color (.43f, .44f, .46f);
      dl.scale (1.18f, .96f, 1.f);
      dl.sphere (150 * mm, 8, 5);
    }
  }
}
