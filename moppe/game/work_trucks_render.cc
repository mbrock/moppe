// The garbage truck (sopbil), the timber truck (timmerbil) and the crane
// truck (kranbil), drawn from their Blender models
// (tools/figure/garbage_truck.py, timber_truck.py and crane_truck.py, all on
// the lorry of tools/figure/lorry.py): the cab, wheels, and riders as a
// car's, the bin lifter tipping over the hopper, the timber crane slewing
// over a load of logs, and the telescopic boom with its rope and hook.
#include <moppe/game/special_vehicles_render.hh>

#include <moppe/game/car_render.hh>
#include <moppe/game/crane_truck.hh>
#include <moppe/game/crane_truck_model.hh>
#include <moppe/game/garbage_truck_model.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/school_bus_model.hh>
#include <moppe/game/timber_truck_model.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/model_mesh.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace moppe::game {
  namespace {
    namespace work_truck_parts {
      using namespace mesh_primitives;

      // The lorry both trucks are built on, read from either model: they
      // share the cab, the seats, the steering, and the wheels' places.
#define MOPPE_LORRY_MODEL(NS)                                                  \
  CarModel {                                                                   \
    .steering_ratio = 4.5f * scale_factor[one],                                \
    .steering_hub = displacement (NS::steering_hub),                           \
    .steering_column = displacement (NS::steering_column),                     \
    .grip_left = displacement (NS::grip_left),                                 \
    .grip_right = displacement (NS::grip_right),                               \
    .seat_driver = displacement (NS::seat_driver),                             \
    .seat_passenger = displacement (NS::seat_passenger),                       \
    .pedal_left = displacement (NS::pedal_left),                               \
    .pedal_right = displacement (NS::pedal_right),                             \
    .footrest_left = displacement (NS::footrest_left),                         \
    .footrest_right = displacement (NS::footrest_right),                       \
    .wheels = { displacement (NS::wheel_fl),                                   \
                displacement (NS::wheel_fr),                                   \
                displacement (NS::wheel_rl),                                   \
                displacement (NS::wheel_rr) },                                 \
    .lean = -0.06f * u::rad, .sole_tilt = 0.42f * grade[one],                  \
    .knee_ahead = 0.58f * scale_factor[one],                                   \
    .knee_out = 0.14f * scale_factor[one],                                     \
  }

      template <typename Model>
      CarMeshes bake_lorry (render::Renderer& r, const VehiclePaint* style) {
        return CarMeshes {
          .body = { { model_mesh::bake_body (r, Model::body, style) },
                    { model_mesh::bake (r, Model::seats) },
                    { model_mesh::bake (r, Model::column) } },
          .steering_wheel = model_mesh::bake (r, Model::steering_wheel),
          .wheel = model_mesh::bake_wheel (r, Model::wheel, style),
          .rear_wheel = model_mesh::bake_wheel (r, Model::wheel_rear, style),
          .glass = { { model_mesh::bake (r, Model::glass) } },
        };
      }

      struct SchoolBusModel {
        static constexpr const auto& body = school_bus_model::body;
        static constexpr const auto& seats = school_bus_model::seats;
        static constexpr const auto& column = school_bus_model::column;
        static constexpr const auto& steering_wheel =
          school_bus_model::steering_wheel;
        static constexpr const auto& wheel = school_bus_model::wheel;
        static constexpr const auto& wheel_rear = school_bus_model::wheel_rear;
        static constexpr const auto& glass = school_bus_model::glass;
      };

      struct GarbageModel {
        static constexpr const auto& body = garbage_truck_model::body;
        static constexpr const auto& seats = garbage_truck_model::seats;
        static constexpr const auto& column = garbage_truck_model::column;
        static constexpr const auto& steering_wheel =
          garbage_truck_model::steering_wheel;
        static constexpr const auto& wheel = garbage_truck_model::wheel;
        static constexpr const auto& wheel_rear =
          garbage_truck_model::wheel_rear;
        static constexpr const auto& glass = garbage_truck_model::glass;
      };

      struct CraneModel {
        static constexpr const auto& body = crane_truck_model::body;
        static constexpr const auto& seats = crane_truck_model::seats;
        static constexpr const auto& column = crane_truck_model::column;
        static constexpr const auto& steering_wheel =
          crane_truck_model::steering_wheel;
        static constexpr const auto& wheel = crane_truck_model::wheel;
        static constexpr const auto& wheel_rear = crane_truck_model::wheel_rear;
        static constexpr const auto& glass = crane_truck_model::glass;
      };

      struct TimberModel {
        static constexpr const auto& body = timber_truck_model::body;
        static constexpr const auto& seats = timber_truck_model::seats;
        static constexpr const auto& column = timber_truck_model::column;
        static constexpr const auto& steering_wheel =
          timber_truck_model::steering_wheel;
        static constexpr const auto& wheel = timber_truck_model::wheel;
        static constexpr const auto& wheel_rear =
          timber_truck_model::wheel_rear;
        static constexpr const auto& glass = timber_truck_model::glass;
      };

      JeepRiders seated (const Riders& who) {
        return {
          .driver = who.driver.has_value (),
          .passenger = who.passenger.has_value (),
          .driver_outfit = who.driver.value_or (Outfit::blue_jacket),
          .passenger_outfit = who.passenger.value_or (Outfit::blue_jacket),
          .passenger_avatar = who.passenger_avatar,
          .passenger_headless = who.passenger_headless,
          .passenger_body = who.passenger_body,
        };
      }

      Mat4 truck_frame (const CarPose& pose) {
        return model_mesh::body_frame (pose.position, pose.forward, pose.up) *
               Mat4::scaling (Vec3 (1.0f, 1.0f, 1.0f) *
                              pose.scale.numerical_value_in (one));
      }

      // The amber beacons' flash: a reflector turning past, `phase` apart.
      proportion_t
      flash (seconds_t time, radians_per_second_t rate, radians_t phase) {
        const radians_t a = radians_t (rate * time) + phase;
        return std::pow (0.5f + 0.5f * libm::sin (a), 2.5f) * proportion[one];
      }

      void draw_beacons (render::Renderer& renderer,
                         const Mat4& frame,
                         std::span<const displacement_t> beacons,
                         const position_t& camera,
                         seconds_t time,
                         radians_per_second_t rate) {
        SpriteBatch batch (renderer);
        auto& dl = batch.list ();
        for (std::size_t i = 0; i < beacons.size (); ++i) {
          const proportion_t k =
            flash (time, rate, static_cast<float> (i) * 2.1f * u::rad);
          emit_halo (
            dl,
            camera,
            position (frame.transform_point (displacement_value (beacons[i]))),
            (0.45f + 0.55f * k.numerical_value_in (one)) * u::m,
            DisplayColor (1.0f, 0.56f, 0.08f),
            (0.28f + 0.65f * k.numerical_value_in (one)) * proportion[one]);
        }
        batch.draw ();
      }
    }
  }

  void render_school_bus (const FleetScene& scene,
                          const CarPose& pose,
                          const Riders& who,
                          std::uint64_t base) {
    using namespace work_truck_parts;
    static const CarModel model = MOPPE_LORRY_MODEL (school_bus_model);
    const auto& meshes = model_mesh::styled_cache<CarMeshes> (
      scene.r,
      model_mesh::active_vehicle_style (),
      [&] (const VehiclePaint* style) {
        return bake_lorry<SchoolBusModel> (scene.r, style);
      });
    render_car (scene.r, scene.dl, pose, seated (who), base, model, meshes);
  }

  void render_crane_truck (const FleetScene& scene,
                           const CarPose& pose,
                           const Riders& who,
                           const CraneTruckEquip& equip,
                           std::uint64_t base) {
    using namespace work_truck_parts;
    namespace m = crane_truck_model;
    render::Renderer& r = scene.r;
    static const CarModel model = MOPPE_LORRY_MODEL (crane_truck_model);
    struct Meshes {
      CarMeshes car;
      render::MeshPtr turntable, boom, middle, tip, ram, rod, hook, rope,
        outrigger, jack;
    };
    const Meshes& meshes = model_mesh::styled_cache<Meshes> (
      r, model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        return Meshes {
          .car = bake_lorry<CraneModel> (r, style),
          .turntable = model_mesh::bake_body (r, m::turntable, style),
          .boom = model_mesh::bake_body (r, m::boom, style),
          .middle = model_mesh::bake (r, m::boom_middle),
          .tip = model_mesh::bake_body (r, m::boom_tip, style),
          .ram = model_mesh::bake (r, m::ram),
          .rod = model_mesh::bake (r, m::ram_rod),
          .hook = model_mesh::bake (r, m::hook),
          .rope = model_mesh::bake (r, m::rope),
          .outrigger = model_mesh::bake_body (r, m::outrigger, style),
          .jack = model_mesh::bake (r, m::jack),
        };
      });
    render_car (r, scene.dl, pose, seated (who), base, model, meshes.car);

    const Mat4 frame = truck_frame (pose);
    const CranePose crane = crane_pose (equip);
    const auto shift = [] (meters_t x, meters_t y, meters_t z) {
      return Mat4::translation (displacement_value (displacement (x, y, z)));
    };
    constexpr meters_t still {};
    const Mat4 boom = frame * crane.boom;
    r.draw_mesh (*meshes.turntable, frame * crane.turntable, base + 20);
    r.draw_mesh (*meshes.boom, boom, base + 21);
    r.draw_mesh (*meshes.middle,
                 boom * shift (still, still, 0.5f * crane.extension),
                 base + 22);
    r.draw_mesh (
      *meshes.tip, boom * shift (still, still, crane.extension), base + 23);

    // The lift ram lies between its foot on the turntable and its head
    // under the boom, both in the plane the boom swings in.
    const displacement_t foot = displacement (m::ram_foot - m::crane_base);
    const displacement_t head =
      displacement ((Mat4::translation (m::crane_hinge - m::crane_base) *
                     Mat4::rotation (-crane.luff, Vec3 (1, 0, 0)))
                      .transform_point (m::ram_head - m::crane_hinge));
    const Mat4 along_ram = Mat4::rotation (
      -libm::atan2 (y_of (head - foot), z_of (head - foot)), Vec3 (1, 0, 0));
    const Mat4 table = frame * crane.turntable;
    r.draw_mesh (*meshes.ram,
                 table * Mat4::translation (displacement_value (foot)) *
                   along_ram,
                 base + 24);
    r.draw_mesh (*meshes.rod,
                 table * Mat4::translation (displacement_value (head)) *
                   along_ram,
                 base + 25);

    // The hook hangs plumb, or holds its load's ring.
    const position_t tip =
      position (frame.transform_point (displacement_value (crane.tip)));
    const position_t throat =
      equip.load && scene.sling
        ? scene.sling->ring
        : tip - as_move (displacement (still, equip.line, still));
    const displacement_t rope = quantity_cast<isq::displacement> (tip - throat);
    const Mat4 hook = model_mesh::body_frame (
      throat,
      unit_direction (normalized (boom.transform_vector (Vec3 (0, 0, 1)))),
      direction_of (rope));
    r.draw_mesh (*meshes.hook, hook, base + 26);
    const meters_t block = y_of (displacement (m::hook_top - m::crane_tip)) +
                           CraneTruckEquip::stowed_line;
    const meters_t bare =
      std::max<meters_t> (rope.magnitude () - block, 0.01f * u::m);
    r.draw_mesh (*meshes.rope,
                 hook * shift (still, block, still) *
                   Mat4::scaling (Vec3 (1, meters_value (bare), 1)),
                 base + 27);

    // The beams slide out first and then the jacks go down.
    const meters_t slid (
      0.95f * u::m *
      band (0.0f * proportion[one], 0.2f * proportion[one], equip.raised));
    const meters_t down (
      0.60f * u::m *
      band (0.18f * proportion[one], 0.38f * proportion[one], equip.raised));
    int leg = 0;
    for (const displacement_t& at :
         { displacement (m::outrigger_front_left),
           displacement (m::outrigger_front_right),
           displacement (m::outrigger_rear_left),
           displacement (m::outrigger_rear_right) }) {
      const radians_t outward = (x_of (at) > still ? 0.0f : PI) * u::rad;
      const Mat4 beam = frame * Mat4::translation (displacement_value (at)) *
                        Mat4::rotation (outward, Vec3 (0, 1, 0)) *
                        shift (slid, still, still);
      r.draw_mesh (*meshes.outrigger, beam, base + 28 + leg);
      r.draw_mesh (
        *meshes.jack, beam * shift (still, -down, still), base + 32 + leg);
      ++leg;
    }
  }

  void render_crane_truck_beacons (render::Renderer& renderer,
                                   const CarPose& pose,
                                   const CraneTruckEquip& equip,
                                   const position_t& camera,
                                   seconds_t time) {
    using namespace work_truck_parts;
    namespace m = crane_truck_model;
    if (!equip.working ())
      return;
    const std::array beacons { displacement (m::beacon_left),
                               displacement (m::beacon_right) };
    draw_beacons (renderer,
                  truck_frame (pose),
                  beacons,
                  camera,
                  time,
                  8.0f * u::rad / u::s);
  }

  void render_garbage_truck (const FleetScene& scene,
                             const CarPose& pose,
                             const Riders& who,
                             const GarbageTruckEquip& equip,
                             std::uint64_t base) {
    using namespace work_truck_parts;
    namespace m = garbage_truck_model;
    render::Renderer& r = scene.r;
    static const CarModel model = MOPPE_LORRY_MODEL (garbage_truck_model);
    struct Meshes {
      CarMeshes car;
      render::MeshPtr lifter, bin;
    };
    const Meshes& meshes = model_mesh::styled_cache<Meshes> (
      r, model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        return Meshes {
          .car = bake_lorry<GarbageModel> (r, style),
          .lifter = model_mesh::bake (r, m::lifter),
          .bin = model_mesh::bake (r, m::bin),
        };
      });
    render_car (r, scene.dl, pose, seated (who), base, model, meshes.car);

    // The lifter tips its bin up behind the sill and over into the hopper
    // as the compactor cycles; the bin is there only while it does.
    const proportion_t phase = equip.compactor_phase;
    const radians_t tip =
      2.1f * libm::sin (3.14159265f * phase.numerical_value_in (one) * u::rad) *
      u::rad;
    const Mat4 lifter = truck_frame (pose) *
                        Mat4::translation (m::lifter_pivot) *
                        Mat4::rotation (tip, Vec3 (1.0f, 0.0f, 0.0f));
    r.draw_mesh (*meshes.lifter, lifter, base + 20);
    if (equip.compacting || phase > proportion_t {})
      r.draw_mesh (*meshes.bin, lifter, base + 21);
  }

  void render_garbage_truck_beacons (render::Renderer& renderer,
                                     const CarPose& pose,
                                     const GarbageTruckEquip& equip,
                                     const position_t& camera,
                                     seconds_t time) {
    using namespace work_truck_parts;
    namespace m = garbage_truck_model;
    if (!equip.lights_on)
      return;
    const std::array beacons { displacement (m::beacon_left),
                               displacement (m::beacon_right),
                               displacement (m::beacon_rear) };
    draw_beacons (renderer,
                  truck_frame (pose),
                  beacons,
                  camera,
                  time,
                  9.5f * u::rad / u::s);
  }

  void render_timber_truck (const FleetScene& scene,
                            const CarPose& pose,
                            const Riders& who,
                            const TimberTruckEquip& equip,
                            std::uint64_t base) {
    using namespace work_truck_parts;
    namespace m = timber_truck_model;
    render::Renderer& r = scene.r;
    static const CarModel model = MOPPE_LORRY_MODEL (timber_truck_model);
    struct Meshes {
      CarMeshes car;
      render::MeshPtr column, boom, grapple;
      std::array<render::MeshPtr, 3> logs;
    };
    const Meshes& meshes = model_mesh::styled_cache<Meshes> (
      r, model_mesh::active_vehicle_style (), [&r] (const VehiclePaint* style) {
        return Meshes {
          .car = bake_lorry<TimberModel> (r, style),
          .column = model_mesh::bake_body (r, m::crane_column, style),
          .boom = model_mesh::bake_body (r, m::crane_boom, style),
          .grapple = model_mesh::bake_body (r, m::crane_grapple, style),
          .logs = { model_mesh::bake (r, m::log_pine),
                    model_mesh::bake (r, m::log_birch),
                    model_mesh::bake (r, m::log_spruce) },
        };
      });
    render_car (r, scene.dl, pose, seated (who), base, model, meshes.car);

    // The column slews about its base; the boom, lying forward over the
    // load at rest, lifts about the column's top (a negative pitch raises
    // it); the grapple hangs plumb from the boom's tip.
    const Mat4 frame = truck_frame (pose);
    const Mat4 column = frame * Mat4::translation (m::crane_base) *
                        Mat4::rotation (equip.crane_yaw, Vec3 (0, 1, 0));
    const Mat4 boom = column *
                      Mat4::translation (m::crane_hinge - m::crane_base) *
                      Mat4::rotation (equip.boom_pitch, Vec3 (1, 0, 0));
    const Mat4 grapple = boom *
                         Mat4::translation (m::crane_tip - m::crane_hinge) *
                         Mat4::rotation (-equip.boom_pitch, Vec3 (1, 0, 0));
    r.draw_mesh (*meshes.column, column, base + 20);
    r.draw_mesh (*meshes.boom, boom, base + 21);
    r.draw_mesh (*meshes.grapple, grapple, base + 22);

    // The load, bottom row first, on the bunks between the stakes: pine,
    // birch, and spruce in turn, each a little slimmer than the last and
    // turned so that no two lie alike.
    static constexpr std::array<std::pair<meters_t, meters_t>, 10> slots { {
      { -0.68f * u::m, 1.18f * u::m },
      { -0.22f * u::m, 1.18f * u::m },
      { 0.24f * u::m, 1.18f * u::m },
      { 0.68f * u::m, 1.18f * u::m },
      { -0.46f * u::m, 1.56f * u::m },
      { 0.00f * u::m, 1.56f * u::m },
      { 0.46f * u::m, 1.56f * u::m },
      { -0.24f * u::m, 1.94f * u::m },
      { 0.24f * u::m, 1.94f * u::m },
      { 0.00f * u::m, 2.30f * u::m },
    } };
    static_assert (slots.size () == TimberTruckEquip::max_logs);
    const std::size_t n = std::min (equip.log_count, slots.size ());
    for (std::size_t i = 0; i < n; ++i) {
      const auto [x, y] = slots[i];
      const scale_factor_t girth =
        (1.0f - 0.05f * static_cast<float> (i % 3)) * scale_factor[one];
      const Mat4 log = frame *
                       Mat4::translation (Vec3 (
                         meters_value (x), meters_value (y), m::load[2])) *
                       Mat4::rotation (static_cast<float> (i) * 1.3f * u::rad,
                                       Vec3 (0, 0, 1)) *
                       Mat4::scaling (Vec3 (girth.numerical_value_in (one),
                                            girth.numerical_value_in (one),
                                            1.0f));
      r.draw_mesh (*meshes.logs[i % 3], log, base + 30 + i);
    }
  }

  void render_timber_truck_beacons (render::Renderer& renderer,
                                    const CarPose& pose,
                                    const TimberTruckEquip& equip,
                                    const position_t& camera,
                                    seconds_t time) {
    using namespace work_truck_parts;
    namespace m = timber_truck_model;
    if (!equip.lights_on)
      return;
    const std::array beacons { displacement (m::beacon_left),
                               displacement (m::beacon_right) };
    draw_beacons (renderer,
                  truck_frame (pose),
                  beacons,
                  camera,
                  time,
                  10.0f * u::rad / u::s);
  }
}
