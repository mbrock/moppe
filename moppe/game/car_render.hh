#ifndef MOPPE_GAME_CAR_RENDER_HH
#define MOPPE_GAME_CAR_RENDER_HH

#include <moppe/game/frame_view.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/outfit.hh>

#include <optional>
#include <vector>

namespace moppe::game {
  struct AvatarCustomization;
  struct AvatarSkeleton;

  // Who is seen sitting in a car, and what each wears.
  struct JeepRiders {
    bool driver = false;
    bool passenger = false;
    Outfit driver_outfit = Outfit::blue_jacket;
    Outfit passenger_outfit = Outfit::blue_jacket;
    const AvatarCustomization* passenger_avatar = nullptr;
    bool passenger_headless = false;
    BodyPose passenger_body {};
  };

  // What a four-wheeled car's drawing reads of its model (the jeep's and
  // the Caddy's, exported from Blender): where the steering wheel turns
  // and is held, where its two front seats are and their occupants' feet
  // rest, where its wheels are, and how its hiker sits.
  struct CarModel {
    // The steering wheel turns this many times as far as the road wheels.
    scale_factor_t steering_ratio;
    // Points of the model, as offsets from its origin.
    displacement_t steering_hub, steering_column;
    displacement_t grip_left, grip_right;
    displacement_t seat_driver, seat_passenger;
    displacement_t pedal_left, pedal_right;
    displacement_t footrest_left, footrest_right;
    // Front left, front right, rear left, rear right.
    displacement_t wheels[4];
    // How far back the hiker sits, how far the soles tip up to the pedals
    // (rise over run), and how far the knees point ahead and out, as
    // shares of up.
    radians_t lean;
    grade_t sole_tilt;
    scale_factor_t knee_ahead;
    scale_factor_t knee_out;
    // Narrow cabs need the elbows tucked below the window ledges.
    scale_factor_t elbow_out = 1.f * scale_factor[one];
  };

  // A car's baked meshes: the parts fixed to its body, each at its hinge
  // when it has one, in the order drawn; the steering wheel about its hub;
  // the right-hand wheel model, turned about for the left; and the
  // see-through parts, drawn last over what stands behind them.
  struct CarMeshes {
    struct Part {
      render::MeshPtr mesh;
      std::optional<displacement_t> hinge;
      // Zero for fixed parts. Panel and side glass pivot together.
      int door_side = 0;
    };
    std::vector<Part> body;
    render::MeshPtr steering_wheel;
    render::MeshPtr wheel;
    // The rear pair's, when they differ (the bus's twins).
    render::MeshPtr rear_wheel;
    // Set false when a caller draws its own rear undercarriage (e.g. bogie).
    bool draw_rear_wheels = true;
    std::vector<Part> glass;
    // The hand or card rotates about its spindle in the dash.
    struct Gauge {
      render::MeshPtr moving;
      displacement_t spindle;
    };
    std::optional<Gauge> speedometer;
    std::optional<Gauge> compass;
    // The same wheel on a fixed carrier facing aft, sharing rim paint.
    std::optional<displacement_t> spare;
  };

  // The car drawn through the renderer, each wheel on its spring and the
  // front pair turned with the steering, and its riders, the hiker
  // seated with the driver's hands on the wheel, skinned into `dl`.
  void render_car (render::Renderer& r,
                   render::DrawList& dl,
                   const CarPose& car,
                   JeepRiders riders,
                   uint64_t motion_base,
                   const CarModel& model,
                   const CarMeshes& meshes);

  AvatarSkeleton seated_driver (const CarPose& car, const CarModel& model);

  // A passenger alone, seated in `model`'s passenger seat of `car`,
  // skinned into `dl`: one more rider than render_car seats.
  void seat_car_passenger (render::DrawList& dl,
                           const CarPose& car,
                           const CarModel& model,
                           Outfit outfit,
                           const AvatarCustomization* avatar = nullptr,
                           bool headless = false,
                           proportion_t wave = {},
                           const BodyPose& vitals = {});
}

#endif
