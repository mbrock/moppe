#include <moppe/game/scene_lights.hh>

#include <moppe/game/bike_model.hh>
#include <moppe/game/bus.hh>
#include <moppe/game/bus_model.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/crane_truck_model.hh>
#include <moppe/game/fire_truck_model.hh>
#include <moppe/game/frame_view.hh>
#include <moppe/game/garbage_truck_model.hh>
#include <moppe/game/harvester_model.hh>
#include <moppe/game/ice_cream_truck_model.hh>
#include <moppe/game/jeep_model.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/monster_truck_model.hh>
#include <moppe/game/police_car_model.hh>
#include <moppe/game/rally_car_model.hh>
#include <moppe/game/school_bus_model.hh>
#include <moppe/game/snowmobile_model.hh>
#include <moppe/game/timber_truck_model.hh>
#include <moppe/game/tractor_model.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/caddy_model.hh>

#include <algorithm>

namespace moppe::game {
  namespace traffic {
    using Shape = render::LocalLight::Shape;

    // Left lens in model space (+X is the driver's left). A centre lens
    // still has separate indicators. Some meshes export no lens anchors.
    struct Lamps {
      displacement_t head, tail, front_turn, rear_turn, reverse;
      bool on;
      // Some reference points are inside the lamp housing. Allow for
      // its depth and a little clearance for the glass.
      meters_t clearance = .035f * u::m;

      Lamps (const Vec3& front, const Vec3& rear, bool enabled = true)
          : head (displacement (front)), tail (displacement (rear)),
            front_turn (head + displacement (Vec3 (.15f, 0, 0))),
            rear_turn (tail + displacement (rear[0] == 0 ? Vec3 (.13f, 0, 0)
                                                         : Vec3 (0, -.13f, 0))),
            reverse (tail +
                     displacement (Vec3 (0, rear[0] == 0 ? -.10f : -.23f, 0))),
            on (enabled) {}
    };

    Lamps lamps (Machine m, const FleetEquip& e) {
      switch (m) {
      case Machine::bike: {
        // The narrow running lights below the number plate and the
        // strip directly under the tail (tools/figure/bike.py).
        Lamps bike { bike_model::headlight, Vec3 (0, .585f, -.876f) };
        bike.clearance = .016f * u::m;
        return bike;
      }
      case Machine::mountain_bike:
        return { Vec3 (0, .60f, .42f), Vec3 (0, .59f, -.39f) };
      case Machine::long_john:
        return { Vec3 (0, .44f, .90f), Vec3 (0, .49f, -1.04f) };
      case Machine::snowmobile: {
        // The model starts at the snow, the pose at the bogie axle.
        const auto axle = displacement (
          meters_t {}, mov::snowmobile_rig.wheel_radius, meters_t {});
        Lamps sled { snowmobile_model::headlight - displacement_value (axle),
                     snowmobile_model::tail_light - displacement_value (axle) };
        sled.clearance = .008f * u::m;
        return sled;
      }
      case Machine::jeep:
        return { jeep_model::headlight_left, Vec3 (.50f, .56f, -1.80f) };
      case Machine::caddy: {
        // The model's anchors are at the reflector and tail assembly.
        // Centre each light on its own pane (tools/figure/caddy.py).
        Lamps car { caddy_model::headlight_left,
                    caddy_model::tail_light_left +
                      Vec3 (.002f, .009f, -.012f) };
        car.front_turn = displacement (Vec3 (.638f, .224f, 2.041f));
        car.rear_turn = car.tail + displacement (Vec3 (0, .088f, 0));
        car.reverse = car.tail - displacement (Vec3 (0, .073f, 0));
        car.clearance = .016f * u::m;
        return car;
      }
      case Machine::pickup:
        return { Vec3 (.67f, .54f, 2.41f), Vec3 (.826f, .61f, -2.46f) };
      case Machine::tractor:
        return { tractor_model::headlight_left, Vec3 (.62f, .72f, -1.17f) };
      case Machine::harvester:
        return { harvester_model::work_light_l,
                 Vec3 (.88f, .5f, -2.65f),
                 e.harvester.lights_on };
      case Machine::fire_truck:
        return { fire_truck_model::headlight_left,
                 fire_truck_model::taillight_left,
                 e.fire_truck.lights_on };
      case Machine::police_car:
        return { police_car_model::headlight_l,
                 police_car_model::taillight_l,
                 e.police_car.lights_on };
      case Machine::rally_car:
        return { rally_car_model::headlight_l,
                 rally_car_model::taillight_l,
                 e.rally_car.lights_on };
      case Machine::monster_truck:
        return { monster_truck_model::headlight_l,
                 monster_truck_model::taillight_l,
                 e.monster_truck.lights_on };
      case Machine::ice_cream_truck:
        return { ice_cream_truck_model::headlight_l,
                 ice_cream_truck_model::taillight_l,
                 e.ice_cream_truck.lights_on };
      case Machine::school_bus:
        return { school_bus_model::headlight_l,
                 school_bus_model::taillight_l,
                 e.school_bus_lights };
      case Machine::crane_truck:
        return { crane_truck_model::headlight_l,
                 crane_truck_model::taillight_l,
                 e.crane_truck.lights_on };
      case Machine::garbage_truck:
        return { garbage_truck_model::headlight_l,
                 garbage_truck_model::taillight_l,
                 e.garbage_truck.lights_on };
      case Machine::timber_truck:
        return { timber_truck_model::headlight_l,
                 timber_truck_model::taillight_l,
                 e.timber_truck.lights_on };
      default:
        std::unreachable ();
      }
    }

    struct Driver {
      Mat4 front, rear;
      Lamps lamps;
      RoadSignals signals;
      bool stopped = false;
      displacement_t steering_shift {};

      position_t eye () const {
        return position (front.transform_point (
          Vec3 (0, meters_value (y_of (lamps.head) + .42f * u::m), 0)));
      }
    };

    constexpr auto dip_distance = 155.f * u::m;
    constexpr auto visible_distance = 165.f * u::m;

    bool in_sight (const Driver& driver,
                   const Driver& other,
                   const WorldGround& ground) {
      if (&driver == &other)
        return false;
      const auto from = driver.eye ();
      const displacement_t delta = other.eye () - from;
      const auto distance = delta.magnitude ();
      if (distance > dip_distance || distance < .1f * u::m)
        return false;
      const auto forward = driver.front.transform_vector (Vec3 (0, 0, 1));
      if (dot (forward, direction_value (direction_of (delta))) < .65f)
        return false;
      // Don't dip for a vehicle still hidden behind the crest.
      constexpr auto step = 5.f * u::m;
      for (auto d = step; d < distance; d += step) {
        const auto at =
          from + quantity_cast<isq::position_vector> (delta * (d / distance));
        if (terrain::surface_elevation_value (ground.elevation (plan (at))) *
              u::m >
            y_of (at))
          return false;
      }
      return true;
    }

    void illuminate (SceneLights& out,
                     const FrameLighting& lighting,
                     const Driver& d,
                     bool full) {
      const auto& l = d.lamps;
      const auto& signals = d.signals;
      const DisplayColor amber (1.65f, .78f, .08f);
      const DisplayColor white (1.f, .96f, .88f);
      // In daylight a brake lens stays bright, while its reflection
      // almost disappears on dry tarmac. Keep some throw through damp
      // air. Use the same exposure for a driver's lamps and a peer's.
      const auto day =
        std::clamp (lighting.daylight.numerical_value_in (one), 0.f, 1.f);
      const auto weather =
        std::clamp (lighting.mist.numerical_value_in (one) +
                      .36f * lighting.rain.numerical_value_in (one),
                    0.f,
                    1.f);
      const auto reflected = [&] (Shape shape) {
        const auto sunlit = shape == Shape::spill ? .025f : .042f;
        const auto floor = sunlit + .084f * weather;
        return (floor + (1.f - floor) * (1.f - day) * (1.f - day)) *
               scale_factor[one];
      };
      const bool single = x_of (l.tail) == meters_t {};
      for (int side : { 1, -1 }) {
        auto add = [&] (bool front,
                        displacement_t offset,
                        DisplayColor color,
                        meters_t reach,
                        Shape shape = Shape::spill,
                        scale_factor_t throw_scale = 1.f * scale_factor[one]) {
          const auto& frame = front ? d.front : d.rear;
          const auto direction = front ? 1.f : -1.f;
          auto lens = displacement_value (offset);
          lens[0] *= side;
          lens[2] += meters_value (l.clearance) * direction;
          const auto origin = position (frame.transform_point (Vec3 ()));
          auto local = displacement (frame.transform_vector (lens));
          if (front)
            local += d.steering_shift;
          const auto source =
            origin + quantity_cast<isq::position_vector> (local);
          out.add ({ source,
                     unit_direction (normalized (
                       frame.transform_vector (Vec3 (0, 0, direction)))),
                     reach,
                     color,
                     shape,
                     reflected (shape) * throw_scale.numerical_value_in (one),
                     eye_residual (origin, local, source) });
        };
        if (l.on && (side == 1 || x_of (l.head) != meters_t {}))
          add (true,
               l.head,
               DisplayColor (1.f, .86f, .64f),
               (full ? 84.f : 39.f) * u::m,
               full ? Shape::full : Shape::dipped);
        if ((l.on || signals.brake) && (side == 1 || !single)) {
          // A red signal is meant to be seen directly. Only a small
          // fraction of its light spills down onto the road. The brake
          // bulb is already seven times brighter in linear red.
          add (false,
               l.tail,
               signals.brake ? DisplayColor (1.65f, .16f, .06f)
                             : DisplayColor (.68f, .055f, .025f),
               (signals.brake ? 3.8f : 2.4f) * u::m,
               Shape::spill,
               (signals.brake ? .11f : .19f) * scale_factor[one]);
        }
        if (side == 1 ? signals.left : signals.right) {
          add (true, l.front_turn, amber, 3.f * u::m);
          add (false, l.rear_turn, amber, 3.f * u::m);
        }
        if (signals.reverse && (side == 1 || !single))
          add (false, l.reverse, white, 8.f * u::m);
      }
    }
  }

  SceneLights::SceneLights () = default;
  SceneLights::~SceneLights () = default;

  void SceneLights::reset (std::size_t buses) {
    // Ourselves, companions, the two rescue vehicles and the timetable.
    const auto drivers = 1 + max_companions + 2 + buses;
    m_drivers.clear ();
    m_drivers.reserve (drivers);
    // Per side: head, tail, front and rear turn signals, reverse.
    constexpr auto sauna_sources = 12;
    m_sources.clear ();
    m_sources.reserve (sauna_sources + drivers * 2 * 5);
  }

  void SceneLights::add_fire (const FrameView& frame,
                              position_t hearth,
                              proportion_t burn,
                              scale_factor_t size) {
    if (burn <= .01f * proportion[one])
      return;
    const meters_t reach (fire_light_reach * size);
    const auto distance = (frame.camera.position - hearth).magnitude ();
    if (distance >= 3.f * reach)
      return;
    const auto fade =
      1.f - smoothstep (2.f, 3.f, scalar_value (distance / reach));
    const auto day = frame.lighting.daylight.numerical_value_in (one);
    add ({ fire_light_position (hearth),
           unit_direction (Vec3 (0, 1, 0)),
           reach,
           fire_light_color (burn, frame.environment.time),
           render::LocalLight::Shape::fire,
           size * (1.35f - .88f * day) * fade,
           {},
           false });
  }

  void SceneLights::add_city_car (Machine kind,
                                  const CarPose& car,
                                  RoadSignals signals) {
    const auto body = mesh_primitives::body_frame_for (car);
    // Keep low beams inside town. Other drivers still dip for these cars.
    m_drivers.push_back (
      { body, body, traffic::lamps (kind, {}), signals, true });
  }

  void SceneLights::add_traffic (const FrameView& frame,
                                 const GameSession& session,
                                 std::span<const CompanionSnapshot> peers,
                                 const BusLine& line,
                                 plan_extent_t period,
                                 const WorldGround& ground,
                                 bool rescue) {
    auto& drivers = m_drivers;
    const auto& state = session.logic ();
    auto vehicle = [&] (Doing mode,
                        const FleetPoses& fleet,
                        const FleetEquip& equip,
                        RoadSignals signals) {
      if (!driven_machine (mode) ||
          machine_kind (mode.machine).medium != Medium::land)
        return;
      visit (fleet, mode.machine, [&] (Machine m, const auto& p) {
        const auto lenses = traffic::lamps (m, equip);
        if constexpr (std::same_as<decltype (p), const VehiclePose&>) {
          const auto body =
            model_mesh::body_frame (
              p.position, p.render_orientation, p.render_normal) *
            Mat4::rotation (p.lean, Vec3 (0, 0, 1)) *
            Mat4::scaling (Vec3 (1, 1, 1) * p.scale.numerical_value_in (one));
          const auto pivot = m == Machine::bike
                               ? bike_model::steering_head
                               : displacement_value (lenses.head);
          const auto turn = m == Machine::bike
                              ? bike_steering_rotation (p.fork)
                              : Mat4::rotation (-p.fork, Vec3 (0, 1, 0));
          // Keep the pivot correction local. Multiplying its translation
          // into a 70 km world matrix would round the movement twice.
          const auto shift =
            body.transform_vector (pivot - turn.transform_vector (pivot));
          drivers.push_back ({ body * turn,
                               body,
                               lenses,
                               signals,
                               false,
                               displacement (shift) });
        } else if constexpr (requires { p.steer; }) {
          const auto body = [&] {
            if constexpr (std::same_as<decltype (p), const CarPose&>)
              return mesh_primitives::body_frame_for (p);
            else
              return model_mesh::body_frame (p.position, p.forward, p.up);
          }();
          auto rear = body;
          if constexpr (requires { p.trailer_position; })
            rear = model_mesh::body_frame (
              p.trailer_position, p.trailer_forward, p.trailer_up);
          drivers.push_back ({ body, rear, lenses, signals });
        }
      });
    };
    vehicle (
      state.m_doing, frame.actors.fleet, state.m_equip, state.signals ());
    for (const auto& peer : peers)
      vehicle (peer.mode, peer.fleet, peer.equip, peer.signals);
    const auto now = bus_time (state);
    const bool blink = int (seconds_into_play (now) / .34) % 2 == 0;
    if (rescue)
      for (auto m : { Machine::fire_truck, Machine::harvester }) {
        if (driven_machine (state.m_doing) == m)
          continue;
        const auto& car = m == Machine::fire_truck ? session.fleet ().fire_truck
                                                   : session.fleet ().harvester;
        const auto k = car.state ();
        auto signals = road_signals (
          m,
          { .turn = k.turn,
            .go = k.drive,
            .boost = (k.brake ? 1.f : 0.f) * proportion[one] },
          quantity_cast<isq::speed> (dot (car.velocity (), car.forward ())));
        if (!blink)
          signals.left = signals.right = false;
        vehicle (
          Doing::driving (m), frame.actors.fleet, state.m_equip, signals);
      }
    line.each_bus (now, [&] (std::size_t i, BusPose bus) {
      bus.position =
        terrain::nearest_image (bus.position, frame.camera.position, period);
      const auto body = bus_frame (bus);
      traffic::Driver driver { body,
                               body,
                               { bus_model::headlight_left,
                                 bus_model::tail_light_left },
                               {},
                               bus.at_stop.has_value () };
      // A bus beyond the lens may still make another driver dip.
      // Keep that full neighbourhood (and a metre for rounding) but
      // don't sample the future timetable for the rest of the world.
      if ((driver.eye () - frame.camera.position).magnitude () >
          traffic::visible_distance + traffic::dip_distance + 1.f * u::m)
        return;
      const auto next = line.bus_at (i, now + 1.5 * u::s);
      const bool departing = bus.at_stop && next && !next->at_stop;
      const bool slowing = next && next->speed < bus.speed;
      const bool arriving = slowing && bus.speed < 6.f * u::m / u::s;
      const auto turn = next ? next->steer : bus.steer;
      driver.signals = {
        .brake = slowing || bus.at_stop.has_value (),
        .left = blink && (departing ||
                          (!arriving && !bus.at_stop && turn < -.16f * u::rad)),
        .right = blink && (arriving || (!bus.at_stop && turn > .16f * u::rad))
      };
      drivers.push_back (driver);
    });
    const auto night = frame.lighting.daylight < .44f * proportion[one];
    for (const auto& d : drivers) {
      if ((d.eye () - frame.camera.position).magnitude () >
          traffic::visible_distance)
        continue;
      const bool full = night && !d.stopped &&
                        std::ranges::none_of (drivers, [&] (const auto& other) {
                          return traffic::in_sight (d, other, ground);
                        });
      traffic::illuminate (*this, frame.lighting, d, full);
    }
  }

  void draw_vehicle_lamps (render::Renderer& renderer, const FrameView& frame) {
    if (frame.lighting.lights.empty ())
      return;
    const auto eye = frame.camera.position;
    const auto sun =
      smoothstep (.42f, .95f, frame.lighting.daylight.numerical_value_in (one));
    SpriteBatch batch (renderer, SpriteBatch::Kind::glow, eye);
    auto& dl = batch.list ();
    for (const auto& l : frame.lighting.lights) {
      if (!l.lens)
        continue;
      const displacement_t delta =
        quantity_cast<isq::displacement> (eye - l.source) - l.residual;
      const auto distance = delta.magnitude ();
      if (distance < .1f * u::m)
        continue;
      const auto facing =
        dot (direction_value (direction_of (delta)), direction_value (l.axis));
      if (facing <= 0.f)
        continue;
      const auto weight = smoothstep (0.f, .58f, facing) * proportion[one];
      const bool head = l.shape != traffic::Shape::spill;
      // The hot centre and its penumbra sit in the plane of the glass.
      // A billboard turning to face the camera swings one edge through
      // the body and leaves a dark slice across the light in profile.
      // Work in the lens's local frame even at the far end of an 80 km
      // map, and let the bloom pass add the glow in camera space.
      const auto radius = (head ? .095f : .060f) * u::m + .0025f * distance;
      const auto core = head ? DisplayColor (1.f, .97f, .89f) : l.color;
      dl.push ();
      dl.translate (l.source);
      dl.translate (l.residual);
      // In full sun the running lights stay visible but they no longer
      // flare across the bike's number plate. Keep brake signals clear.
      const auto centre = weight * (head ? 1.f - .55f * sun : 1.f);
      const auto halo = weight * (.13f - .11f * sun);
      mesh_primitives::emit_disc (dl, l.axis, {}, radius, core, centre);
      mesh_primitives::emit_disc (dl, l.axis, {}, radius * 3.1f, l.color, halo);
      dl.pop ();
    }
    batch.draw ();
  }
}
