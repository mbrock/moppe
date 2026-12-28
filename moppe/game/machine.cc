#include <moppe/game/machine.hh>

#include <moppe/game/bike_model.hh>
#include <moppe/game/helicopter_model.hh>
#include <moppe/game/jeep_model.hh>
#include <moppe/mov/boat.hh>
#include <moppe/mov/car.hh>
#include <moppe/mov/jet_ski.hh>
#include <moppe/mov/rigid_bike.hh>
#include <moppe/mov/tractor.hh>

namespace moppe::game {
  namespace {
    // Kept in a namespace of its own: the engine is a unity build.
    namespace machine_parts {
      // A point in a machine's frame: x to the left, y up, z forward.
      displacement_t local (float x, float y, float z) {
        return displacement (Vec3 (x, y, z));
      }

      Tyres tyres_of (const mov::CarRig& car) {
        return { displacement (car.front_track, 0.f * u::m, car.axle),
                 displacement (car.rear_track, 0.f * u::m, -car.axle),
                 car.wheel_radius,
                 car.wheel_radius };
      }

      Tyres tyres_of (const mov::BikeRig& bike) {
        return { displacement (0.f * u::m,
                               bike.front_radius () - bike.ride_height (),
                               bike.half_wheelbase),
                 displacement (0.f * u::m,
                               bike.wheel_radius - bike.ride_height (),
                               -bike.half_wheelbase),
                 bike.front_radius (),
                 bike.wheel_radius };
      }

      // The bumpers: the motorbike's wheels and rider, the jeep's tub, the
      // tractor's big rear wheels and its bonnet, the Caddy's long body,
      // the helicopter's cabin and tail boom, and the mountainbike's
      // wheels and rider.
      const Bumper bike_bumpers[] = {
        { local (0.0f, 0.05f, 0.45f), 0.36f * u::m },
        { local (0.0f, 0.1f, -0.5f), 0.38f * u::m },
        { local (0.0f, 0.85f, -0.15f), 0.32f * u::m },
      };
      const Bumper jeep_bumpers[] = {
        { local (0.0f, 0.5f, 1.15f), 0.85f * u::m },
        { local (0.0f, 0.5f, 0.0f), 0.9f * u::m },
        { local (0.0f, 0.5f, -1.15f), 0.85f * u::m },
      };
      const Bumper tractor_bumpers[] = {
        { local (0.0f, 0.8f, -0.8f), 1.0f * u::m },
        { local (0.0f, 0.75f, 0.85f), 0.75f * u::m },
      };
      // Its trailer's bed, from the tailgate to the headboard.
      const Bumper trailer_bumpers[] = {
        { local (0.0f, 0.85f, -0.6f), 0.8f * u::m },
        { local (0.0f, 0.85f, 0.15f), 0.8f * u::m },
        { local (0.0f, 0.85f, 0.9f), 0.8f * u::m },
      };
      const Bumper caddy_bumpers[] = {
        { local (0.0f, 0.45f, 1.3f), 0.82f * u::m },
        { local (0.0f, 0.45f, 0.0f), 0.85f * u::m },
        { local (0.0f, 0.5f, -1.4f), 0.82f * u::m },
      };
      const Bumper mountain_bike_bumpers[] = {
        { local (0.0f, 0.05f, 0.4f), 0.36f * u::m },
        { local (0.0f, 0.05f, -0.4f), 0.36f * u::m },
        { local (0.0f, 0.85f, -0.1f), 0.32f * u::m },
      };
      // The Long John's back wheel, its box, its front wheel, and the
      // rider over the back.
      const Bumper long_john_bumpers[] = {
        { local (0.0f, 0.0f, -0.95f), 0.36f * u::m },
        { local (0.0f, -0.05f, 0.3f), 0.4f * u::m },
        { local (0.0f, -0.05f, 0.9f), 0.3f * u::m },
        { local (0.0f, 0.8f, -0.6f), 0.3f * u::m },
      };
      // The boat's long narrow hull, keel to gunwale.
      const Bumper boat_bumpers[] = {
        { local (0.0f, 0.22f, -0.5f), 0.45f * u::m },
        { local (0.0f, 0.22f, 0.4f), 0.45f * u::m },
        { local (0.0f, 0.22f, 1.3f), 0.45f * u::m },
        { local (0.0f, 0.25f, 2.2f), 0.4f * u::m },
      };
      // The jet ski's hull, and its cowl and saddle over it.
      const Bumper jet_ski_bumpers[] = {
        { local (0.0f, 0.3f, -0.6f), 0.5f * u::m },
        { local (0.0f, 0.35f, 0.3f), 0.5f * u::m },
        { local (0.0f, 0.4f, 1.15f), 0.4f * u::m },
      };
      const Bumper shuttle_bumpers[] = {
        { local (0, 1.15f, 2.4f), 0.7f * u::m },
        { local (0, 1.25f, 0), 1.2f * u::m },
        { local (1.7f, 1.25f, -2.0f), 0.85f * u::m },
        { local (-1.7f, 1.25f, -2.0f), 0.85f * u::m },
      };
      const Bumper nasa_shuttle_bumpers[] = {
        { local (0.0f, 1.95f, 6.2f), 1.35f * u::m },
        { local (0.0f, 2.30f, 2.2f), 1.75f * u::m },
        { local (0.0f, 2.25f, -1.8f), 1.85f * u::m },
        { local (0.0f, 2.20f, -5.2f), 1.70f * u::m },
        { local (3.8f, 1.55f, -3.4f), 1.25f * u::m },
        { local (-3.8f, 1.55f, -3.4f), 1.25f * u::m },
      };
      const Bumper helicopter_bumpers[] = {
        { local (0.0f, 1.3f, 0.3f), 1.25f * u::m },
        { local (0.0f, 1.7f, -2.4f), 0.5f * u::m },
        { local (0.0f, 1.75f, -4.2f), 0.5f * u::m },
      };
      const Bumper fire_truck_bumpers[] = {
        { local (0.0f, 1.0f, 2.0f), 1.25f * u::m },
        { local (0.0f, 1.0f, 0.0f), 1.25f * u::m },
        { local (0.0f, 1.0f, -2.0f), 1.25f * u::m },
      };
      const Bumper pickup_bumpers[] = {
        { local (0.0f, 0.45f, 1.45f), 0.96f * u::m },
        { local (0.0f, 0.55f, 0.0f), 0.98f * u::m },
        { local (0.0f, 0.45f, -1.45f), 0.96f * u::m },
      };
      const Bumper harvester_bumpers[] = {
        { local (0.0f, 0.85f, 1.75f), 1.25f * u::m },
        { local (0.0f, 1.15f, 0.10f), 1.28f * u::m },
        { local (0.0f, 0.95f, -1.55f), 1.22f * u::m },
      };
      const Bumper rally_car_bumpers[] = {
        { local (0.0f, 0.30f, 1.35f), 0.88f * u::m },
        { local (0.0f, 0.42f, 0.0f), 0.92f * u::m },
        { local (0.0f, 0.32f, -1.35f), 0.88f * u::m },
      };
      const Bumper police_car_bumpers[] = {
        { local (0.0f, 0.28f, 1.50f), 0.88f * u::m },
        { local (0.0f, 0.48f, 0.0f), 0.96f * u::m },
        { local (0.0f, 0.30f, -1.52f), 0.88f * u::m },
      };
    }
  }

  using namespace machine_parts;

  const MachineKind& machine_kind (Machine machine) {
    // By Machine. The bumpers are laid over each machine's Box3D hulls;
    // the helicopter's rotor meets nothing, and nothing hangs from its
    // hook beneath it.
    struct Kinds {
      MachineKind bike {
        .name = "the bike",
        .take = "Ride",
        .at_hand = "Bike within reach",
        .leave = "Get off",
        .thumb = "Boost",
        .skids = true,
        .wheelies = true,
        .reach = 5.0f * u::m,
        .step_out = local (1.8f, 0.0f, 0.0f),
        // The motocross bike is life size, its reference point
        // between the axles at their height; the seated
        // rider's eyes are some 1.4 m over it.
        .view = { .eye = local (0.0f, 1.4f, 0.05f),
                  .pivot_height = 0.8f * u::m,
                  .distance = 5.0f * u::m,
                  .nearest = 1.8f * u::m,
                  .elevation = 15.0f * u::deg },
        .undergrowth_parting = 1.15f * u::m,
        .shadow_radius = 2.2f * u::m,
        .tyres = tyres_of (mov::trail90_rig),
        .mark_height = 1.6f * u::m,
        .bumpers = bike_bumpers,
        .centre = local (0.0f, 0.42f, 0.0f),
        // Front axle and the grab strap across the rear subframe.
        .front_tie = displacement (bike_model::front_axle),
        .back_tie = local (0.0f, 0.55f, -0.69f),
        .ring = local (0.0f, 2.1f, 0.0f),
        // The fork's top clamp and both ends of the grab strap.
        .legs = { displacement (bike_model::clamp_right),
                  displacement (bike_model::clamp_left),
                  displacement (bike_model::grab_right),
                  displacement (bike_model::grab_left) },
        .capture_camera = { .aim_height = 0.4f * u::m,
                            .distance = 4.5f * u::m },
      };
      MachineKind jeep {
        .name = "the jeep",
        .take = "Drive",
        .at_hand = "Jeep within reach",
        .leave = "Step out",
        .thumb = "Brake",
        .reach = 4.5f * u::m,
        // On the driver's side.
        .step_out = local (1.75f, 0.3f, -0.1f),
        .view = { .eye = local (0.0f, 0.78f, 0.08f),
                  .pivot_height = 0.9f * u::m,
                  .distance = 8.0f * u::m,
                  .nearest = 3.4f * u::m },
        // Beside the driver, the mirror of their seat.
        .passenger_seat = mov::jeep_rig.passenger_seat (),
        .undergrowth_parting = 1.7f * u::m,
        .shadow_radius = 3.4f * u::m,
        .tyres = tyres_of (mov::jeep_rig),
        .mark_height = 1.9f * u::m,
        .bumpers = jeep_bumpers,
        .centre = local (0.0f, 0.15f, 0.05f),
        .front_tie = local (0.0f, 0.35f, 1.95f),
        .back_tie = local (0.0f, 0.35f, -1.95f),
        .ring = local (0.0f, 2.8f, 0.05f),
        // Lifting eyes on the roll cage's top rails.
        .legs = { displacement (jeep_model::fore_left),
                  displacement (jeep_model::fore_right),
                  displacement (jeep_model::aft_left),
                  displacement (jeep_model::aft_right) },
        .slide = SlideDust { .offset = local (0, -0.3f, -1.2f),
                             .threshold = 3.0f * (u::m / u::s),
                             .rate = 0.25f * scale_factor[one],
                             .max_count = 3.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::jeep_rig.rear_track,
                  .rut_width = 0.14f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.00f * u::m,
                  .tail_z = -0.55f * u::m },
        .capture_camera = { .aim_height = 0.5f * u::m, .distance = 6.0f * u::m }
      };
      MachineKind tractor {
        .name = "the tractor",
        .take = "Drive the tractor",
        .at_hand = "Tractor within reach",
        .leave = "Climb down",
        .thumb = "Brake",
        .reach = 3.6f * u::m,
        // Down off the left side, ahead of the big wheel.
        .step_out = local (1.2f, 0.1f, 0.35f),
        // Back over the trailer.
        .view = { .eye = local (0.0f, 0.80f, 0.1f),
                  .pivot_height = 1.5f * u::m,
                  .distance = 8.5f * u::m,
                  .nearest = 3.0f * u::m },
        .undergrowth_parting = 1.8f * u::m,
        .shadow_radius = 2.8f * u::m,
        .tyres = { displacement (mov::Tractor::front_track,
                                 mov::Tractor::front_radius,
                                 mov::Tractor::front_axle),
                   displacement (mov::Tractor::rear_track,
                                 mov::Tractor::rear_radius,
                                 mov::Tractor::rear_axle),
                   mov::Tractor::front_radius,
                   mov::Tractor::rear_radius },
        .map_colour = { 0.70f, 0.12f, 0.08f },
        .mark_height = 2.4f * u::m,
        .driver_mark = 0.8f * u::m,
        .bumpers = tractor_bumpers,
        .centre = local (0.0f, 0.78f, -0.15f),
        // The front axle's beam, or the drawbar under the seat.
        .front_tie = local (0.0f, 0.45f, 1.55f),
        .back_tie = local (0.0f, 0.55f, -1.45f),
        .ring = local (0.0f, 3.4f, -0.15f),
        // The front axle's ends and the rear mudguards.
        .legs = { local (0.45f, 0.75f, 1.35f),
                  local (-0.45f, 0.75f, 1.35f),
                  local (0.75f, 1.25f, -0.75f),
                  local (-0.75f, 1.25f, -0.75f) },
        .towed_bumpers = trailer_bumpers,
        .slide = SlideDust { .offset = local (0, 0.1f, -0.8f),
                             .threshold = 2.5f * (u::m / u::s),
                             .rate = 0.30f * scale_factor[one],
                             .max_count = 3.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::Tractor::rear_track,
                  .rut_width = 0.14f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.00f * u::m,
                  .tail_z = -0.55f * u::m },
        .capture_camera = { .aim_height = 0.9f * u::m, .distance = 9.0f * u::m }
      };
      MachineKind caddy {
        .name = "the Caddy",
        .take = "Drive the Caddy",
        .at_hand = "Caddy within reach",
        .leave = "Step out",
        .thumb = "Brake",
        // From its cab.
        .reach_from = local (0.0f, 0.0f, 0.25f),
        .reach = 3.4f * u::m,
        // Out of the driver's door, on the left.
        .step_out = local (1.35f, 0.2f, 0.25f),
        .view = { .eye = local (0.0f, 0.81f, 0.112f),
                  .pivot_height = 1.0f * u::m,
                  .distance = 8.5f * u::m,
                  .nearest = 3.6f * u::m },
        .passenger_seat = mov::caddy_rig.passenger_seat (),
        .undergrowth_parting = 1.6f * u::m,
        .shadow_radius = 3.6f * u::m,
        .tyres = tyres_of (mov::caddy_rig),
        .map_colour = { 0.22f, 0.50f, 0.45f },
        .mark_height = 2.0f * u::m,
        .driver_mark = 1.0f * u::m,
        .bumpers = caddy_bumpers,
        .centre = local (0.0f, 0.24f, 0.30f),
        .front_tie = local (0.0f, 0.25f, 2.06f),
        .back_tie = local (0.0f, 0.25f, -2.22f),
        .ring = local (0.0f, 3.0f, 0.30f),
        // Front wings and the eyes on the camper's roof rails. The
        // old tie-downs on the bed pulled the lines through the windows.
        .legs = { local (0.72f, 0.62f, 1.70f),
                  local (-0.72f, 0.62f, 1.70f),
                  local (0.596f, 1.708f, -1.768f),
                  local (-0.596f, 1.708f, -1.768f) },
        .slide = SlideDust { .offset = local (0, -0.2f, -1.3f),
                             .threshold = 3.0f * (u::m / u::s),
                             .rate = 0.25f * scale_factor[one],
                             .max_count = 3.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::caddy_rig.rear_track,
                  .rut_width = 0.14f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.00f * u::m,
                  .tail_z = -0.55f * u::m },
        .capture_camera = { .aim_height = 0.5f * u::m, .distance = 7.5f * u::m }
      };
      MachineKind helicopter {
        .name = "the helicopter",
        .take = "Fly the helicopter",
        .at_hand = "Helicopter within reach",
        .leave = "Step out",
        .thumb = "Climb",
        .medium = Medium::air,
        // From its cabin, a little ahead of its mast.
        .reach_from = local (0.0f, 0.0f, 0.4f),
        .reach = 4.0f * u::m,
        // Out on the pilot's side, the right.
        .step_out = local (-2.0f, 0.3f, 0.4f),
        .view = { .eye = local (0.0f, 0.78f, 0.1f),
                  .pivot_height = 1.6f * u::m,
                  .distance = 12.0f * u::m,
                  .nearest = 5.0f * u::m,
                  .elevation = 21.0f * u::deg },
        // Beside the pilot, on the left.
        .passenger_seat = displacement (helicopter_model::seat_passenger),
        // The downwash flattens the grass under it.
        .undergrowth_parting = 4.0f * u::m,
        .shadow_radius = 4.5f * u::m,
        .map_colour = { 0.20f, 0.30f, 0.20f },
        .mark_height = 3.4f * u::m,
        .driver_mark = 1.0f * u::m,
        .bumpers = helicopter_bumpers,
        .centre = local (0.0f, 1.15f, 0.05f),
        .front_tie = local (0.0f, 0.3f, 1.6f),
        .back_tie = local (0.0f, 0.3f, -1.6f),
        .capture_camera = { .aim_height = 1.2f * u::m,
                            .distance = 11.0f * u::m,
                            .eye_lift = 0.8f * u::m },
      };
      MachineKind mountain_bike {
        .name = "the mountainbike",
        .take = "Ride the mountainbike",
        .at_hand = "Mountainbike within reach",
        .leave = "Get off",
        .thumb = "Hop",
        .pedalled = true,
        .skids = true,
        .reach = 2.4f * u::m,
        // Off on the left, as a cyclist gets off.
        .step_out = local (0.8f, 0.0f, 0.0f),
        // The bike is life size, its reference point between the axles
        // at their height; the rider's eyes are some 1.3 m over that.
        .view = { .eye = local (0.0f, 1.3f, 0.1f),
                  .pivot_height = 0.75f * u::m,
                  .distance = 4.6f * u::m,
                  .nearest = 1.6f * u::m,
                  .elevation = 15.0f * u::deg },
        .undergrowth_parting = 0.6f * u::m,
        .shadow_radius = 1.3f * u::m,
        .tyres = tyres_of (mov::mountain_bike_rig),
        .map_colour = { 0.06f, 0.30f, 0.22f },
        .mark_height = 1.5f * u::m,
        .driver_mark = 1.4f * u::m,
        .bumpers = mountain_bike_bumpers,
        .centre = local (0.0f, 0.55f, 0.0f),
        // The head tube, or the seat post.
        .front_tie = local (0.0f, 0.45f, 0.35f),
        .back_tie = local (0.0f, 0.5f, -0.25f),
        .ring = local (0.0f, 2.0f, 0.05f),
        .legs = { local (0.0f, 0.75f, 0.4f),
                  local (0.0f, 0.75f, 0.4f),
                  local (0.0f, 0.8f, -0.25f),
                  local (0.0f, 0.8f, -0.25f) },
        .capture_camera = { .aim_height = 0.55f * u::m,
                            .distance = 3.4f * u::m }
      };
      MachineKind boat {
        .name = "the boat",
        .take = "Take the boat out",
        .at_hand = "Boat within reach",
        .leave = "Step ashore",
        .thumb = "Flat out",
        .medium = Medium::water,
        // From its middle: it may lie a step out in the water.
        .reach_from = local (0.0f, 0.0f, 0.6f),
        .reach = 4.0f * u::m,
        .view = { .eye = local (0.0f, 0.85f, 0.1f),
                  .pivot_height = 1.0f * u::m,
                  .distance = 6.5f * u::m,
                  .nearest = 3.0f * u::m,
                  .elevation = 16.0f * u::deg },
        // The fore seat.
        .passenger_seat = mov::Boat::fore,
        .map_colour = { 0.62f, 0.48f, 0.30f },
        .mark_height = 1.4f * u::m,
        .driver_mark = 1.2f * u::m,
        .bumpers = boat_bumpers,
        .centre = local (0.0f, 0.2f, 0.15f),
        // The carrying handle on the bow, or the transom's top.
        .front_tie = local (0.0f, 0.45f, 2.65f),
        .back_tie = local (0.0f, 0.35f, -0.95f),
        .ring = local (0.0f, 2.2f, 0.6f),
        // The bow handle and the transom's corners.
        .legs = { local (0.0f, 0.45f, 2.65f),
                  local (0.0f, 0.45f, 2.65f),
                  local (0.4f, 0.36f, -0.9f),
                  local (-0.4f, 0.36f, -0.9f) },
        .capture_camera = { .aim_height = 0.5f * u::m, .distance = 7.0f * u::m }
      };
      MachineKind long_john {
        .name = "the Long John",
        .take = "Ride the Long John",
        .at_hand = "Long John within reach",
        .leave = "Get off",
        .pedalled = true,
        .skids = true,
        // From its saddle, behind its middle.
        .reach_from = local (0.0f, 0.0f, -0.7f),
        .reach = 2.4f * u::m,
        .step_out = local (0.8f, 0.0f, 0.0f),
        // The rider sits over the back wheel, some 0.7 m behind the
        // reference point midway between the axles, eyes 1.45 m over it;
        // the camera stands back far enough to take in the box ahead.
        .view = { .eye = local (0.0f, 1.45f, -0.6f),
                  .pivot_height = 0.8f * u::m,
                  .distance = 5.6f * u::m,
                  .nearest = 2.0f * u::m,
                  .elevation = 15.0f * u::deg },
        .undergrowth_parting = 0.8f * u::m,
        .shadow_radius = 2.0f * u::m,
        .tyres = tyres_of (mov::long_john_rig),
        .map_colour = { 0.58f, 0.575f, 0.57f },
        .mark_height = 1.5f * u::m,
        .driver_mark = 1.4f * u::m,
        .bumpers = long_john_bumpers,
        .centre = local (0.0f, 0.2f, -0.2f),
        // The front bulkhead, or the seat post.
        .front_tie = local (0.0f, 0.3f, 0.82f),
        .back_tie = local (0.0f, 0.4f, -0.72f),
        .ring = local (0.0f, 2.2f, 0.1f),
        // The bulkhead's top corners and the hoop's.
        .legs = { local (0.19f, 0.39f, 0.81f),
                  local (-0.19f, 0.39f, 0.81f),
                  local (0.25f, 0.63f, -0.15f),
                  local (-0.25f, 0.63f, -0.15f) },
        .capture_camera = { .aim_height = 0.55f * u::m,
                            .distance = 3.4f * u::m }
      };
      MachineKind jet_ski {
        .name = "the jet ski",
        .take = "Ride the jet ski",
        .at_hand = "Jet ski within reach",
        .leave = "Get off",
        .medium = Medium::water,
        // From its saddle; it too may lie a step out.
        .reach_from = local (0.0f, 0.0f, 0.1f),
        .reach = 3.6f * u::m,
        // Close and low behind it, as the thing is quick and small.
        .view = { .eye = local (0.0f, 0.72f, 0.12f),
                  .pivot_height = 1.0f * u::m,
                  .distance = 6.0f * u::m,
                  .nearest = 2.8f * u::m,
                  .elevation = 15.0f * u::deg },
        // Pillion, on the saddle's back half.
        .passenger_seat = mov::JetSki::saddle + local (0.0f, 0.03f, -0.5f),
        .map_colour = { 0.04f, 0.56f, 0.58f },
        .mark_height = 1.6f * u::m,
        .driver_mark = 1.3f * u::m,
        .bumpers = jet_ski_bumpers,
        .centre = local (0.0f, 0.24f, -0.12f),
        // The eye in the stem, or the grab handle behind the saddle.
        .front_tie = local (0.0f, 0.36f, 1.86f),
        .back_tie = local (0.0f, 0.52f, -0.94f),
        .ring = local (0.0f, 2.3f, -0.1f),
        // The eye in the stem and the grab handle's feet.
        .legs = { local (0.0f, 0.36f, 1.86f),
                  local (0.0f, 0.36f, 1.86f),
                  local (0.13f, 0.41f, -0.885f),
                  local (-0.13f, 0.41f, -0.885f) },
        .capture_camera = { .aim_height = 0.5f * u::m, .distance = 5.5f * u::m }
      };
      MachineKind snowmobile {
        .name = "the snowmobile",
        .take = "Ride the snowmobile",
        .at_hand = "Snowmobile within reach",
        .leave = "Get off",
        .thumb = "Brake",
        .reach = 3.0f * u::m,
        .step_out = local (1.2f, 0.1f, 0.0f),
        .view = { .eye = local (0.0f, .74f, .082f),
                  .pivot_height = 0.68f * u::m,
                  .distance = 5.6f * u::m,
                  .nearest = 2.4f * u::m },
        .passenger_seat = mov::snowmobile_rig.passenger_seat (),
        .undergrowth_parting = 1.1f * u::m,
        .shadow_radius = 1.8f * u::m,
        .map_colour = { 0.82f, 0.27f, 0.09f },
        .mark_height = 1.7f * u::m,
        .driver_mark = 1.3f * u::m,
        .bumpers = jet_ski_bumpers,
        .centre = local (0, 0.15f, 0),
        .front_tie = local (0, 0.15f, 1.1f),
        .back_tie = local (0, 0.25f, -1.3f),
        .ring = local (0, 2, 0),
        .legs = { local (0.4f, 0.15f, 1),
                  local (-0.4f, 0.15f, 1),
                  local (0.25f, 0.25f, -1),
                  local (-0.25f, 0.25f, -1) },
        .snow = { .rut_width = 0.25f * u::m,
                  .rut_depth = 0.165f * u::m,
                  .rear_axle_z = -1.03f * u::m,
                  .tail_z = -1.10f * u::m,
                  .tracked = true },
        .capture_camera = { .aim_height = 0.5f * u::m, .distance = 6.0f * u::m }
      };
      MachineKind fire_truck {
        .name = "the fire truck",
        .take = "Drive the fire truck",
        .at_hand = "Fire truck within reach",
        .leave = "Climb down",
        .thumb = "Brake",
        .reach = 5.5f * u::m,
        .step_out = local (2.1f, 0.2f, 1.6f),
        .view = { .eye = local (0.0f, 0.78f, 0.08f),
                  .pivot_height = 2.0f * u::m,
                  .distance = 11.5f * u::m,
                  .nearest = 5.0f * u::m,
                  .elevation = 16.0f * u::deg },
        .passenger_seat = mov::fire_truck_rig.passenger_seat (),
        .undergrowth_parting = 2.4f * u::m,
        .shadow_radius = 4.8f * u::m,
        .tyres = tyres_of (mov::fire_truck_rig),
        .map_colour = { 0.86f, 0.11f, 0.09f },
        .mark_height = 3.2f * u::m,
        .driver_mark = 3.0f * u::m,
        .bumpers = fire_truck_bumpers,
        .centre = local (0.0f, 0.55f, -0.10f),
        .front_tie = local (0.0f, 0.50f, 3.10f),
        .back_tie = local (0.0f, 0.50f, -3.15f),
        .ring = local (0.0f, 3.6f, -0.10f),
        .legs = { local (1.0f, 2.3f, 2.0f),
                  local (-1.0f, 2.3f, 2.0f),
                  local (1.0f, 2.3f, -2.5f),
                  local (-1.0f, 2.3f, -2.5f) },
        .slide = SlideDust { .offset = local (0, -0.35f, -1.85f),
                             .threshold = 2.8f * (u::m / u::s),
                             .rate = 0.30f * scale_factor[one],
                             .max_count = 4.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::fire_truck_rig.rear_track,
                  .rut_width = 0.22f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.85f * u::m,
                  .tail_z = -2.90f * u::m },
        .capture_camera = { .aim_height = 1.55f * u::m,
                            .distance = 10.5f * u::m,
                            .eye_lift = 0.9f * u::m }
      };
      MachineKind pickup {
        .name = "the pickup",
        .take = "Drive the pickup",
        .at_hand = "Pickup within reach",
        .leave = "Step out",
        .thumb = "Brake",
        .reach = 4.6f * u::m,
        .step_out = local (1.65f, 0.1f, 0.10f),
        .view = { .eye = local (0.0f, 0.72f, 0.06f),
                  .pivot_height = 1.45f * u::m,
                  .distance = 8.4f * u::m,
                  .nearest = 3.6f * u::m,
                  .elevation = 16.0f * u::deg },
        .passenger_seat = mov::pickup_rig.passenger_seat (),
        .undergrowth_parting = 1.9f * u::m,
        .shadow_radius = 3.5f * u::m,
        .tyres = tyres_of (mov::pickup_rig),
        .map_colour = { 0.10f, 0.36f, 0.78f },
        .mark_height = 2.3f * u::m,
        .driver_mark = 2.1f * u::m,
        .bumpers = pickup_bumpers,
        .centre = local (0.0f, 0.30f, 0.22f),
        .front_tie = local (0.0f, 0.18f, 2.46f),
        .back_tie = local (0.0f, 0.16f, -2.56f),
        .ring = local (0.0f, 2.85f, -0.10f),
        .legs = { local (0.85f, 0.72f, 1.80f),
                  local (-0.85f, 0.72f, 1.80f),
                  local (0.85f, 0.78f, -2.10f),
                  local (-0.85f, 0.78f, -2.10f) },
        .slide = SlideDust { .offset = local (0, -0.32f, -1.48f),
                             .threshold = 2.5f * (u::m / u::s),
                             .rate = 0.28f * scale_factor[one],
                             .max_count = 4.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::pickup_rig.rear_track,
                  .rut_width = 0.17f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.48f * u::m,
                  .tail_z = -2.20f * u::m },
        .capture_camera = { .aim_height = 0.95f * u::m,
                            .distance = 7.8f * u::m,
                            .eye_lift = 0.6f * u::m }
      };
      MachineKind harvester {
        .name = "the forest machine",
        .take = "Drive the forest machine",
        .at_hand = "Forest machine within reach",
        .leave = "Climb down",
        .thumb = "Brake",
        .reach = 5.4f * u::m,
        .step_out = local (1.95f, 0.2f, 0.35f),
        .view = { .eye = local (0.0f, 0.72f, 0.10f),
                  .pivot_height = 1.95f * u::m,
                  .distance = 11.4f * u::m,
                  .nearest = 4.8f * u::m,
                  .elevation = 18.0f * u::deg },
        .undergrowth_parting = 2.6f * u::m,
        .shadow_radius = 4.6f * u::m,
        .tyres = tyres_of (mov::harvester_rig),
        .map_colour = { 0.94f, 0.72f, 0.08f },
        .mark_height = 3.3f * u::m,
        .driver_mark = 2.9f * u::m,
        .bumpers = harvester_bumpers,
        .centre = local (0.0f, 0.56f, -0.05f),
        .front_tie = local (0.0f, 0.40f, 2.48f),
        .back_tie = local (0.0f, 0.60f, -2.42f),
        .ring = local (0.0f, 3.6f, 0.15f),
        .legs = { local (0.95f, 1.8f, 1.75f),
                  local (-0.95f, 1.8f, 1.75f),
                  local (0.95f, 1.8f, -1.95f),
                  local (-0.95f, 1.8f, -1.95f) },
        .slide = SlideDust { .offset = local (0, -0.52f, -1.72f),
                             .threshold = 2.2f * (u::m / u::s),
                             .rate = 0.32f * scale_factor[one],
                             .max_count = 5.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::harvester_rig.rear_track,
                  .rut_width = 0.30f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.72f * u::m,
                  .tail_z = -2.40f * u::m,
                  .tracked = true },
        .capture_camera = { .aim_height = 1.65f * u::m,
                            .distance = 11.5f * u::m,
                            .eye_lift = 1.1f * u::m }
      };
      MachineKind rally_car {
        .name = "the rally car",
        .take = "Drive the rally car",
        .at_hand = "Rally car within reach",
        .leave = "Step out",
        .thumb = "Handbrake",
        .reach = 4.4f * u::m,
        .step_out = local (1.55f, 0.1f, -0.15f),
        .view = { .eye = local (0.0f, 0.62f, 0.12f),
                  .pivot_height = 1.15f * u::m,
                  .distance = 7.4f * u::m,
                  .nearest = 3.2f * u::m,
                  .elevation = 14.5f * u::deg },
        .passenger_seat = mov::rally_car_rig.passenger_seat (),
        .undergrowth_parting = 1.85f * u::m,
        .shadow_radius = 3.2f * u::m,
        .tyres = tyres_of (mov::rally_car_rig),
        .map_colour = { 0.08f, 0.30f, 0.82f },
        .mark_height = 1.9f * u::m,
        .driver_mark = 1.7f * u::m,
        .bumpers = rally_car_bumpers,
        .centre = local (0.0f, 0.12f, 0.06f),
        .front_tie = local (0.0f, 0.06f, 2.08f),
        .back_tie = local (0.0f, 0.06f, -2.02f),
        .ring = local (0.0f, 2.5f, 0.0f),
        .legs = { local (0.82f, 0.44f, 1.50f),
                  local (-0.82f, 0.44f, 1.50f),
                  local (0.82f, 0.44f, -1.55f),
                  local (-0.82f, 0.44f, -1.55f) },
        .slide = SlideDust { .offset = local (0, -0.26f, -1.32f),
                             .threshold = 1.8f * (u::m / u::s),
                             .rate = 0.42f * scale_factor[one],
                             .max_count = 6.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::rally_car_rig.rear_track,
                  .rut_width = 0.16f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.32f * u::m,
                  .tail_z = -1.80f * u::m },
        .capture_camera = { .aim_height = 0.65f * u::m,
                            .distance = 6.6f * u::m }
      };
      MachineKind garbage_truck {
        .name = "the garbage truck",
        .take = "Drive the garbage truck",
        .at_hand = "Garbage truck within reach",
        .leave = "Climb down",
        .thumb = "Brake",
        .reach = 5.5f * u::m,
        .step_out = local (2.1f, 0.2f, 1.6f),
        .view = { .eye = local (0.0f, 0.80f, 0.08f),
                  .pivot_height = 2.0f * u::m,
                  .distance = 11.5f * u::m,
                  .nearest = 5.0f * u::m,
                  .elevation = 16.0f * u::deg },
        .passenger_seat = mov::fire_truck_rig.passenger_seat (),
        .undergrowth_parting = 2.4f * u::m,
        .shadow_radius = 4.8f * u::m,
        .tyres = tyres_of (mov::fire_truck_rig),
        .map_colour = { 0.14f, 0.56f, 0.24f },
        .mark_height = 3.2f * u::m,
        .driver_mark = 3.0f * u::m,
        .bumpers = fire_truck_bumpers,
        .centre = local (0.0f, 0.55f, -0.10f),
        .front_tie = local (0.0f, 0.50f, 3.10f),
        .back_tie = local (0.0f, 0.50f, -3.20f),
        .ring = local (0.0f, 3.6f, -0.10f),
        .legs = { local (1.0f, 2.3f, 2.0f),
                  local (-1.0f, 2.3f, 2.0f),
                  local (1.0f, 2.3f, -2.5f),
                  local (-1.0f, 2.3f, -2.5f) },
        .slide = fire_truck.slide,
        .snow = { .track_half_width = mov::fire_truck_rig.rear_track,
                  .rut_width = 0.22f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.85f * u::m,
                  .tail_z = -2.90f * u::m },
        .capture_camera = { .aim_height = 1.55f * u::m,
                            .distance = 10.5f * u::m,
                            .eye_lift = 0.9f * u::m }
      };
      MachineKind school_bus = [&] {
        auto bus = garbage_truck;
        bus.name = "the school bus";
        bus.take = "Drive the school bus";
        bus.at_hand = "School bus within reach";
        bus.map_colour = { 1.f, .65f, .02f };
        return bus;
      }();
      MachineKind crane_truck = [&] {
        auto crane = garbage_truck;
        crane.name = "the crane truck";
        crane.take = "Drive the crane truck";
        crane.at_hand = "Crane truck within reach";
        crane.map_colour = { .96f, .36f, .03f };
        crane.mark_height = 3.9f * u::m;
        crane.driver_mark = 3.9f * u::m;
        crane.view.pivot_height = 2.3f * u::m;
        crane.view.distance = 12.8f * u::m;
        crane.snow.tail_z = -3.5f * u::m;
        crane.capture_camera.distance = 12.0f * u::m;
        return crane;
      }();
      MachineKind timber_truck {
        .name = "the timber truck",
        .take = "Drive the timber truck",
        .at_hand = "Timber truck within reach",
        .leave = "Climb down",
        .thumb = "Brake",
        .reach = 5.6f * u::m,
        .step_out = local (2.1f, 0.2f, 1.7f),
        .view = { .eye = local (0.0f, 0.85f, 0.08f),
                  .pivot_height = 2.1f * u::m,
                  .distance = 12.2f * u::m,
                  .nearest = 5.2f * u::m,
                  .elevation = 16.0f * u::deg },
        .passenger_seat = mov::fire_truck_rig.passenger_seat (),
        .undergrowth_parting = 2.5f * u::m,
        .shadow_radius = 5.0f * u::m,
        .tyres = tyres_of (mov::fire_truck_rig),
        .map_colour = { 0.14f, 0.30f, 0.58f },
        .mark_height = 3.4f * u::m,
        .driver_mark = 3.1f * u::m,
        .bumpers = fire_truck_bumpers,
        .centre = local (0.0f, 0.60f, -0.20f),
        .front_tie = local (0.0f, 0.50f, 3.15f),
        .back_tie = local (0.0f, 0.50f, -3.55f),
        .ring = local (0.0f, 3.7f, -0.20f),
        .legs = { local (1.0f, 2.5f, 2.0f),
                  local (-1.0f, 2.5f, 2.0f),
                  local (1.0f, 2.5f, -2.8f),
                  local (-1.0f, 2.5f, -2.8f) },
        .slide = fire_truck.slide,
        .snow = { .track_half_width = mov::fire_truck_rig.rear_track,
                  .rut_width = 0.22f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.85f * u::m,
                  .tail_z = -3.30f * u::m },
        .capture_camera = { .aim_height = 1.65f * u::m,
                            .distance = 11.2f * u::m,
                            .eye_lift = 1.0f * u::m }
      };
      MachineKind plane {
        .name = "the plane",
        .take = "Fly the plane",
        .at_hand = "Plane within reach",
        .leave = "Step out",
        .thumb = "Climb",
        .medium = Medium::air,
        .reach = 5.5f * u::m,
        .step_out = local (2.2f, 0.1f, 0.2f),
        .view = { .eye = local (0.0f, 1.55f, 0.45f),
                  .pivot_height = 1.35f * u::m,
                  .distance = 12.2f * u::m,
                  .nearest = 5.4f * u::m,
                  .elevation = 16.0f * u::deg },
        .undergrowth_parting = 3.4f * u::m,
        .shadow_radius = 5.2f * u::m,
        .map_colour = { 0.94f, 0.24f, 0.18f },
        .mark_height = 2.8f * u::m,
        .driver_mark = 2.8f * u::m,
        .bumpers = helicopter_bumpers,
        .centre = local (0.0f, 1.15f, 0.20f),
        .front_tie = local (0.0f, 1.1f, 3.2f),
        .back_tie = local (0.0f, 0.9f, -3.6f),
        .ring = local (0.0f, 2.9f, 0.2f),
        .legs = { local (1.4f, 1.4f, 1.0f),
                  local (-1.4f, 1.4f, 1.0f),
                  local (1.4f, 1.4f, -1.6f),
                  local (-1.4f, 1.4f, -1.6f) },
        .capture_camera = { .aim_height = 1.3f * u::m,
                            .distance = 11.2f * u::m,
                            .eye_lift = 1.0f * u::m },
      };
      MachineKind monster_truck {
        .name = "the monster truck",
        .take = "Drive the monster truck",
        .at_hand = "Monster truck within reach",
        .leave = "Climb down",
        .thumb = "Brake",
        .reach = 5.4f * u::m,
        .step_out = local (2.2f, 0.2f, 0.4f),
        .view = { .eye = local (0.0f, 1.85f, 0.25f),
                  .pivot_height = 2.0f * u::m,
                  .distance = 10.6f * u::m,
                  .nearest = 4.6f * u::m,
                  .elevation = 16.0f * u::deg },
        .passenger_seat = mov::fire_truck_rig.passenger_seat (),
        .undergrowth_parting = 2.6f * u::m,
        .shadow_radius = 4.6f * u::m,
        .tyres = tyres_of (mov::fire_truck_rig),
        .map_colour = { 0.58f, 0.18f, 0.88f },
        .mark_height = 3.2f * u::m,
        .driver_mark = 3.0f * u::m,
        .bumpers = fire_truck_bumpers,
        .centre = local (0.0f, 0.95f, 0.0f),
        .front_tie = local (0.0f, 0.85f, 2.75f),
        .back_tie = local (0.0f, 0.85f, -2.75f),
        .ring = local (0.0f, 3.6f, 0.0f),
        .legs = { local (1.1f, 2.4f, 1.8f),
                  local (-1.1f, 2.4f, 1.8f),
                  local (1.1f, 2.4f, -1.8f),
                  local (-1.1f, 2.4f, -1.8f) },
        .slide = SlideDust { .offset = local (0, -0.55f, -1.85f),
                             .threshold = 2.4f * (u::m / u::s),
                             .rate = 0.35f * scale_factor[one],
                             .max_count = 5.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::fire_truck_rig.rear_track,
                  .rut_width = 0.34f * u::m,
                  .rut_depth = 0.14f * u::m,
                  .rear_axle_z = -1.75f * u::m,
                  .tail_z = -2.60f * u::m },
        .capture_camera = { .aim_height = 1.55f * u::m,
                            .distance = 9.8f * u::m,
                            .eye_lift = 0.8f * u::m }
      };
      MachineKind ice_cream_truck {
        .name = "the ice cream truck",
        .take = "Drive the ice cream truck",
        .at_hand = "Ice cream truck within reach",
        .leave = "Step out",
        .thumb = "Brake",
        .reach = 5.0f * u::m,
        .step_out = local (1.95f, 0.15f, 0.8f),
        .view = { .eye = local (0.0f, 1.15f, 0.65f),
                  .pivot_height = 1.9f * u::m,
                  .distance = 10.2f * u::m,
                  .nearest = 4.4f * u::m,
                  .elevation = 16.0f * u::deg },
        .passenger_seat = mov::pickup_rig.passenger_seat (),
        .undergrowth_parting = 2.1f * u::m,
        .shadow_radius = 4.2f * u::m,
        .tyres = tyres_of (mov::pickup_rig),
        .map_colour = { 0.96f, 0.44f, 0.64f },
        .mark_height = 3.5f * u::m,
        .driver_mark = 2.8f * u::m,
        .bumpers = pickup_bumpers,
        .centre = local (0.0f, 0.65f, 0.0f),
        .front_tie = local (0.0f, 0.40f, 2.55f),
        .back_tie = local (0.0f, 0.40f, -2.65f),
        .ring = local (0.0f, 3.8f, 0.0f),
        .legs = { local (0.95f, 2.3f, 1.8f),
                  local (-0.95f, 2.3f, 1.8f),
                  local (0.95f, 2.3f, -2.0f),
                  local (-0.95f, 2.3f, -2.0f) },
        .slide = SlideDust { .offset = local (0, -0.30f, -1.48f),
                             .threshold = 2.6f * (u::m / u::s),
                             .rate = 0.28f * scale_factor[one],
                             .max_count = 4.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::pickup_rig.rear_track,
                  .rut_width = 0.18f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.55f * u::m,
                  .tail_z = -2.40f * u::m },
        .capture_camera = { .aim_height = 1.45f * u::m,
                            .distance = 9.4f * u::m,
                            .eye_lift = 0.8f * u::m }
      };
      MachineKind spaceship {
        .name = "the survey shuttle",
        .take = "Fly the survey shuttle",
        .at_hand = "Survey shuttle within reach",
        .leave = "Leave shuttle",
        .thumb = "Climb",
        .medium = Medium::air,
        .reach = 5.2f * u::m,
        .step_out = local (2.5f, 0.1f, 1.4f),
        .view = { .eye = local (0, 2.23f, 0.72f),
                  .pivot_height = 1.3f * u::m,
                  .distance = 12.0f * u::m,
                  .nearest = 5.0f * u::m },
        .shadow_radius = 4.3f * u::m,
        .map_colour = { 0.95f, 0.53f, 0.18f },
        .mark_height = 3.5f * u::m,
        .driver_mark = 3.0f * u::m,
        .bumpers = shuttle_bumpers,
        .centre = local (0, 1.25f, -0.2f),
        .front_tie = local (0, 1, 3.2f),
        .back_tie = local (0, 1, -2.9f),
        .ring = local (0, 2.0f, -0.7f),
        .legs = { local (1, 1, 1),
                  local (-1, 1, 1),
                  local (1.7f, 1, -2),
                  local (-1.7f, 1, -2) },
        .capture_camera = { .aim_height = 1.2f * u::m,
                            .distance = 11.5f * u::m,
                            .eye_lift = 1.6f * u::m },
      };
      MachineKind nasa_shuttle { .name = "the NASA Space Shuttle",
                                 .take = "Fly the NASA Space Shuttle",
                                 .at_hand = "NASA Space Shuttle within reach",
                                 .leave = "Leave Space Shuttle",
                                 .thumb = "Climb",
                                 .medium = Medium::air,
                                 .reach = 9.5f * u::m,
                                 .step_out = local (4.8f, 0.1f, 3.2f),
                                 .view = { .eye = local (0.0f, 3.12f, 4.95f),
                                           .pivot_height = 2.6f * u::m,
                                           .distance = 22.5f * u::m,
                                           .nearest = 10.5f * u::m,
                                           .elevation = 16.0f * u::deg },
                                 .undergrowth_parting = 5.5f * u::m,
                                 .shadow_radius = 8.6f * u::m,
                                 .map_colour = { 0.10f, 0.34f, 0.78f },
                                 .mark_height = 7.8f * u::m,
                                 .driver_mark = 6.2f * u::m,
                                 .bumpers = nasa_shuttle_bumpers,
                                 .centre = local (0.0f, 2.15f, -0.45f),
                                 .front_tie = local (0.0f, 1.55f, 6.8f),
                                 .back_tie = local (0.0f, 1.85f, -6.2f),
                                 .ring = local (0.0f, 3.9f, -0.5f),
                                 .legs = { local (1.6f, 2.1f, 3.2f),
                                           local (-1.6f, 2.1f, 3.2f),
                                           local (3.2f, 1.9f, -3.6f),
                                           local (-3.2f, 1.9f, -3.6f) },
                                 .capture_camera = { .aim_height = 2.4f * u::m,
                                                     .distance = 21.0f * u::m,
                                                     .eye_lift =
                                                       3.2f * u::m } };
      MachineKind police_car {
        .name = "the police car",
        .take = "Drive the police car",
        .at_hand = "Police car within reach",
        .leave = "Step out",
        .thumb = "Handbrake",
        .reach = 4.6f * u::m,
        .step_out = local (1.6f, 0.1f, -0.2f),
        .view = { .eye = local (0.0f, .682f, .13f),
                  .pivot_height = 1.25f * u::m,
                  .distance = 8.0f * u::m,
                  .nearest = 3.4f * u::m,
                  .elevation = 14.5f * u::deg },
        .passenger_seat = mov::police_car_rig.passenger_seat (),
        .undergrowth_parting = 1.95f * u::m,
        .shadow_radius = 3.5f * u::m,
        .tyres = tyres_of (mov::police_car_rig),
        .map_colour = { 0.10f, 0.26f, 0.78f },
        .mark_height = 2.1f * u::m,
        .driver_mark = 1.9f * u::m,
        .bumpers = police_car_bumpers,
        .centre = local (0.0f, 0.15f, 0.0f),
        .front_tie = local (0.0f, 0.0f, 2.32f),
        .back_tie = local (0.0f, 0.0f, -2.30f),
        .ring = local (0.0f, 2.7f, 0.0f),
        .legs = { local (0.82f, 0.48f, 1.70f),
                  local (-0.82f, 0.48f, 1.70f),
                  local (0.82f, 0.50f, -1.75f),
                  local (-0.82f, 0.50f, -1.75f) },
        .slide = SlideDust { .offset = local (0, -0.26f, -1.33f),
                             .threshold = 2.2f * (u::m / u::s),
                             .rate = 0.35f * scale_factor[one],
                             .max_count = 5.0f * scale_factor[one] },
        .snow = { .track_half_width = mov::police_car_rig.rear_track,
                  .rut_width = 0.16f * u::m,
                  .rut_depth = 0.11f * u::m,
                  .rear_axle_z = -1.332f * u::m,
                  .tail_z = -2.20f * u::m },
        .capture_camera = { .aim_height = 0.7f * u::m, .distance = 7.2f * u::m }
      };
    };
    static const Kinds kinds;
    static constexpr const MachineKind* by_machine[] = {
#define MOPPE_MACHINE(name, ...) &kinds.name,
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
    };
    return *by_machine[static_cast<int> (machine)];
  }
}
