#include <moppe/game/snow.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/walker.hh>

namespace moppe::game {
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
    const bool dry_world = gravity_scale < wet_world_gravity;
    const meters_t depth =
      dry_world ? -10.0f * u::m
                : water_surface_at (world, surface, water, feet, time) -
                    position_value (feet)[1] * u::m;
    advance (
      dt, surface, depth, obstacles, water, swim_lift, gravity_scale, snow);
  }

  AvatarSkeleton pose_avatar (const WalkerPose& source,
                              seconds_t time,
                              bool carrying_basket,
                              Footing footing) {
    if (!footing.surface || source.swimming)
      return pose_on_ground (
        source, time, carrying_basket, nullptr, {}, nullptr, footing.immersion);
    mov::WalkingGround ground (*footing.surface);
    const auto mantle = powder_layer (footing.snow);
    if (mantle)
      ground.contact = [&] (plan_position_t at) {
        return mov::mesh_contact (*footing.surface, at, mantle);
      };
    return pose_on_ground (source,
                           time,
                           carrying_basket,
                           &ground,
                           footing.origin,
                           footing.obstacles);
  }
}
