#ifndef MOPPE_GAME_VEHICLE_RENDER_HH
#define MOPPE_GAME_VEHICLE_RENDER_HH

#include <moppe/game/frame_view.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/cloth.hh>
#include <moppe/shared/outfit.hh>

#include <array>

namespace moppe {
  namespace game {
    void render_bike_helmet (render::Renderer& r,
                             const Mat4& helmet,
                             position_t origin,
                             uint64_t motion_base);

    // A pedal, measured from the bike origin. Both the pedal cage and
    // the foot target follow this path, even when the bike leans.
    displacement_t pedal_centre (const displacement_t& bracket,
                                 const displacement_t& crank_end,
                                 meters_t outboard,
                                 radians_t crank,
                                 int side);

    // Rotation about the MX 17's raked steering head, for its bars,
    // front wheel, lamp, and the rider's hand targets.
    Mat4 bike_steering_rotation (radians_t fork);

    // The two fork clamps followed by the two grab strap mounts, left
    // then right. The glider can turn independently of the bike it carries.
    std::array<position_t, 4> bike_lift_points (const VehiclePose& bike);

    // Capsules in the same machine-local frame as motocross_rider.
    // The rear tyre shares the suspension travel of its drawn mesh.
    std::array<ClothCollider, 8> motocross_obstacles (const VehiclePose& bike);

    enum class BikeVariant { Standard, Miniature, MiniatureFar };

    // The drawing half of the old Vehicle::render, split out so the
    // simulation stays renderer-free.  Reads one immutable vehicle pose;
    // the bike's rigid assemblies (models/bike.blend) are baked meshes
    // drawn straight through the renderer. A ridden bike carries the
    // hiker, skinned into the frame's draw list.
    void render_vehicle (render::Renderer& r,
                         render::DrawList& dl,
                         const VehiclePose& vehicle,
                         bool ridden,
                         uint64_t motion_base,
                         Outfit outfit,
                         bool from_the_seat,
                         seconds_t time = {},
                         BikeVariant variant = BikeVariant::Standard);

    // The exhaust lick, a baked cone under a breathing scale, and the
    // jump-jet plumes, soft sprites facing the camera.  Additive glow must
    // blend over the already-drawn solids, so the caller invokes this
    // after playing the world draw list (alongside the star halos), not at
    // vehicle draw time.
    void render_vehicle_flames (render::Renderer& r,
                                const VehiclePose& vehicle,
                                const position_t& camera,
                                seconds_t time,
                                uint64_t motion_base);
  }
}

#endif
