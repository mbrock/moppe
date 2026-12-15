#include <moppe/game/air_mail.hh>
#include <moppe/game/caddy_render.hh>
#include <moppe/game/helicopter_render.hh>
#include <moppe/game/opening.hh>
#include <moppe/game/police_car_render.hh>
#include <moppe/game/sling.hh>
#include <moppe/game/special_vehicles_render.hh>
#include <moppe/game/world_ground.hh>

#include <algorithm>
#include <cmath>
#include <random>

namespace moppe::game {
  AirMail AirMail::plan_flight (const WorldGround& ground,
                                const position_t& player,
                                unsigned seed) {
    std::minstd_rand rng (seed);
    const auto heading = static_cast<float> (rng () % 360) * u::deg;
    const auto course = forward_from (heading, 0.0f * u::deg);
    // Survey the flight corridor and both sides of the camera track.
    const auto center = plan (player);
    auto floor = ground.still_water (center);
    for (int x = -100; x <= 100; x += 10)
      for (int z = -100; z <= 100; z += 10) {
        const auto at =
          center + plan_displacement (
                     Vec2 (static_cast<float> (x), static_cast<float> (z)));
        floor =
          std::max ({ floor, ground.elevation (at), ground.still_water (at) });
      }
    // Take the high bits so neighbouring capture seeds vary the cargo.
    const auto pick = (3ULL * rng ()) / (1ULL + rng.max ());
    return { terrain::at_elevation (center, floor + 95.0f * u::m),
             course,
             static_cast<Cargo> (pick) };
  }

  AirMail::Shot AirMail::shot () const {
    const auto ramp = [&] (seconds_t start, seconds_t span) {
      return std::clamp (
        seconds_value (time - start) / seconds_value (span), 0.0f, 1.0f);
    };
    const auto ease = [&] (seconds_t start, seconds_t span) {
      const auto t = ramp (start, span);
      return t * t * (3.0f - 2.0f * t);
    };

    // Free fall for 2.5 seconds, then brake to a stop in one second.
    const auto fall = std::clamp (time - 4.0f * u::s, 0.0f * u::s, 2.5f * u::s);
    const auto brake =
      std::clamp (time - 6.5f * u::s, 0.0f * u::s, 1.0f * u::s);
    const meters_t drop =
      standard_gravity *
      (0.5f * fall * fall + fall * brake - 1.25f * brake * brake);
    const auto launch = std::max (time - 9.0f * u::s, 0.0f * u::s);
    const meters_t climb = 1.5f * standard_gravity * launch * launch;
    const meters_t run = (time - 6.0f * u::s) * (12.0f * u::m / u::s) + climb;
    const auto& f = direction_value (course);
    const direction_t right = unit_direction (Vec3 (f[2], 0, -f[0]));
    const direction_t up = unit_direction (Vec3 (0, 1, 0));
    const auto at = [&] (meters_t ahead, meters_t side, meters_t lift) {
      return origin +
             quantity_cast<isq::position_vector> (
               along (course, ahead) + along (right, side) + along (up, lift));
    };

    // The pilot notices late, dives after the tumbling load and catches
    // it just as the car finishes a full end-over-end rotation.
    const auto tumble = ease (4.0f * u::s, 2.9f * u::s);
    const auto swing = std::sin (seconds_value (time) * 2.2f);
    const radians_t pitch = (0.11f * swing + 2.0f * PI * tumble) * u::rad;
    const auto c = std::cos (radians_value (pitch));
    const auto s = std::sin (radians_value (pitch));
    const meters_t y = climb - drop;
    CarPose load;
    load.forward = unit_direction (f * c - direction_value (up) * s);
    load.up = unit_direction (direction_value (up) * c + f * s);
    // CarPose is at tyre level. Rotate around the cabin instead.
    const meters_t pivot = cargo == Cargo::Police ? 0.75f * u::m : 1.2f * u::m;
    load.position =
      at (run, 0.0f * u::m, y + pivot) -
      quantity_cast<isq::position_vector> (along (load.up, pivot));
    load.wheel_spin = seconds_value (time) * 4.0f * u::rad;
    const auto lag =
      ease (4.0f * u::s, 1.65f * u::s) - ease (5.65f * u::s, 0.95f * u::s);
    const Machine machine = cargo == Cargo::Police ? Machine::police_car
                            : cargo == Cargo::Monster
                              ? Machine::monster_truck
                              : Machine::ice_cream_truck;
    const auto& kind = machine_kind (machine);
    HelicopterPose helicopter;
    helicopter.forward = course;
    helicopter.position = at (run,
                              0.0f * u::m,
                              y + sling_line + y_of (kind.ring) -
                                y_of (sling_hook ()) + 12.0f * lag * u::m);
    helicopter.rotor = time * (35.0f * u::rad / u::s);
    helicopter.tail = 4.0f * helicopter.rotor;
    std::optional<SlingPose> sling;
    if (time < 4.0f * u::s || time >= 6.9f * u::s) {
      const MachineBody body { machine, load.position, load.forward, load.up };
      sling.emplace ();
      sling->hook =
        MachineBody { Machine::helicopter, helicopter.position, course }.point (
          sling_hook ());
      sling->ring = body.point (kind.ring);
      for (std::size_t i = 0; i < kind.legs.size (); ++i)
        sling->legs[i] = body.point (kind.legs[i]);
      sling->taut = true;
    }

    // Keep the camera on the same side of the flight line across cuts.
    const int index = shot_index ();
    auto eye = at (run + 16.0f * u::m,
                   (36.0f - 17.0f * ramp (0.0f * u::s, 3.0f * u::s)) * u::m,
                   14.0f * u::m);
    auto target = at (run + 2.0f * u::m, 0.0f * u::m, y + 4.5f * u::m);
    auto lens = 39.0f * u::deg;
    if (index == 3) {
      eye = at (24.0f * u::m, 18.0f * u::m, -50.0f * u::m);
      const auto follow = std::min (climb, 24.0f * u::m);
      target =
        at (run - climb + follow, 0.0f * u::m, follow - drop + 4.0f * u::m);
      lens = 54.0f * u::deg;
    } else if (index == 2) {
      eye = at (run - 11.0f * u::m, 29.0f * u::m, y + 13.0f * u::m);
      target = at (run, 0.0f * u::m, y + (4.5f + 6.0f * lag) * u::m);
      lens = (50.0f - 21.0f * ease (6.0f * u::s, 2.4f * u::s)) * u::deg;
    } else if (index == 1) {
      eye = at (run + 6.0f * u::m, 10.0f * u::m, y + 3.0f * u::m);
      target = at (run, 0.0f * u::m, y + 1.5f * u::m);
      lens = 43.0f * u::deg;
    }
    const auto look =
      direction_of (quantity_cast<isq::displacement> (target - eye));
    return { { .position = eye,
               .forward = look,
               .view = Mat4::look_at (position_value (eye),
                                      position_value (target),
                                      direction_value (up)),
               .field_of_view = lens },
             helicopter,
             load,
             sling };
  }

  void AirMail::draw (const FleetScene& scene) const {
    const auto frame = shot ();
    render_helicopter (
      scene, frame.helicopter, { .driver = Outfit::ochre_jacket }, 0xA10000);
    if (frame.sling)
      render_sling (scene.dl, *frame.sling);
    switch (cargo) {
    case Cargo::IceCream:
      render_ice_cream_truck (scene, frame.load, {}, {}, 0xA11000);
      break;
    case Cargo::Police:
      render_police_car (scene, frame.load, {}, 0xA11000);
      break;
    case Cargo::Monster:
      render_monster_truck (scene, frame.load, {}, {}, 0xA11000);
      break;
    }
  }

  void AirMail::glow (render::Renderer& r, const position_t& eye) const {
    const auto frame = shot ();
    switch (cargo) {
    case Cargo::IceCream:
      render_ice_cream_truck_glows (r, frame.load, {}, eye, time);
      break;
    case Cargo::Police:
      render_police_car_lights (r, frame.load, { .beacons = true }, eye, time);
      break;
    case Cargo::Monster:
      render_monster_truck_glows (r, frame.load, {}, eye, time);
      break;
    }
  }
}
