#include <moppe/game/snow.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/walker.hh>
#include <moppe/terrain/roads.hh>

namespace moppe::game {
  namespace {
    // At a portal the next footfall can be under several metres of
    // mountain even while the current one is outside. Resolve every
    // footprint, including the slope probes, at the walker's elevation.
    auto tunnel_at (const terrain::RoadSurface* roads, position_t feet) {
      return [roads, level = y_of (feet)] (plan_position_t at) {
        return roads && roads->has_tunnels ()
                 ? roads->inside_tunnel (at_height (at, level))
                 : std::nullopt;
      };
    }
  }

  void Walker::update (seconds_t dt,
                       const map::SurfaceGeometry& surface,
                       const WorldParams& world,
                       const mov::MoverScene* obstacles,
                       terrain::WaterView water,
                       play_time_t time,
                       control_signal_t swim_lift,
                       scale_factor_t gravity_scale,
                       proportion_t snow) {
    constexpr scale_factor_t wet_world_gravity = 0.5f * scale_factor[one];
    const position_t feet = position ();
    const auto* roads = mov::attached_roads (surface);
    const auto tunnel = tunnel_at (roads, feet);
    const bool dry_world =
      gravity_scale < wet_world_gravity || tunnel (plan (feet)).has_value ();
    const meters_t depth =
      dry_world ? -10.0f * u::m
                : water_surface_at (world, surface, water, feet, time) -
                    position_value (feet)[1] * u::m;
    mov::WalkingGround ground (surface);
    if (roads && roads->has_tunnels ())
      ground.height = [&] (plan_position_t at) {
        if (const auto bore = tunnel (at)) {
          // The interior query includes a margin for cameras. Stop the
          // capsule at the inner face of the driving collision wall.
          const meters_t floor (bore->floor.delta_from_zero ());
          if (abs (bore->across) > bore->half_width - .05f * u::m)
            return floor + terrain::RoadSurface::tunnel_wall_height;
          return floor;
        }
        return mov::ground_under (surface, at_height (at, meters_t {}));
      };
    advance (
      dt, ground, depth, obstacles, water, swim_lift, gravity_scale, snow);
  }

  AvatarSkeleton pose_avatar (const WalkerPose& source,
                              seconds_t time,
                              bool carrying_basket,
                              Footing footing) {
    if (!footing.surface || source.swimming)
      return pose_on_ground (source,
                             time,
                             carrying_basket,
                             nullptr,
                             {},
                             nullptr,
                             footing.immersion,
                             footing.scale);
    mov::WalkingGround ground (*footing.surface);
    const auto mantle = powder_layer (footing.snow);
    const auto world =
      footing.origin +
      scaled_by (source.position.delta_from_zero (), footing.scale);
    const auto* roads = mov::attached_roads (*footing.surface);
    const auto tunnel = tunnel_at (roads, world);
    // Measure the pose's clearance from the same floor as the mover.
    // The heightfield above the bore is the roof, even during a jump.
    if (roads && roads->has_tunnels ())
      ground.height = [&] (plan_position_t at) {
        if (const auto bore = tunnel (at))
          return meters_t (bore->floor.delta_from_zero ());
        return mov::ground_under (*footing.surface,
                                  at_height (at, meters_t {}));
      };
    ground.contact = [&] (plan_position_t at) {
      if (const auto bore = tunnel (at))
        return mov::GroundContact { meters_t (bore->floor.delta_from_zero ()),
                                    source.ground_normal };
      return mov::mesh_contact (*footing.surface, at, mantle);
    };
    return pose_on_ground (source,
                           time,
                           carrying_basket,
                           &ground,
                           footing.origin,
                           footing.obstacles,
                           {},
                           footing.scale);
  }
}
