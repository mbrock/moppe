#include <moppe/game/frame_view.hh>

#include <moppe/game/camp.hh>
#include <moppe/game/lunar_realm.hh>
#include <moppe/game/weather.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/water_column.hh>

#include <algorithm>
#include <cmath>
#include <limits>

namespace moppe::game {
  namespace {
    // Keep the walk camera running under the shot. Moving away can
    // dissolve back into that actual view without resetting its spring,
    // the walker's heading or the chosen first/third person mode.
    void supper_camera (FrameCamera& camera,
                        const Pan& pan,
                        play_time_t now,
                        proportion_t close) {
      if (close <= proportion_t {})
        return;
      const seconds_t age = seconds_between (now, pan.since);
      const auto weight = close.numerical_value_in (one);
      const auto ratio = camera.aspect.numerical_value_in (one);
      const auto yaw = pan.yaw.numerical_value_in (u::rad) * u::rad;
      const auto out =
        unit_direction (Vec3 (libm::cos (yaw), 0, libm::sin (yaw)));
      // Bend round the near shoulder. Crossing the handle on the way
      // in would take the eye straight through the cook's rucksack.
      const auto left =
        unit_direction (Vec3 (-libm::sin (yaw), 0, libm::cos (yaw)));
      const auto across = pan.watch_from_right ? -left : left;
      const auto up = unit_direction (Vec3 (0, 1, 0));
      const auto room = std::clamp (.96f / ratio, 1.f, 2.45f);
      const auto track = along (out, .295f * u::m) +
                         along (across, .255f * u::m) +
                         along (up, .461f * u::m);
      const auto lift = 4.f * weight * (1.f - weight);
      const auto start =
        quantity_cast<isq::displacement> (camera.position - pan.place) +
        camera.eye_residual;
      const auto offset = start * (1.f - weight) + track * (room * weight) +
                          along (across, 1.04f * u::m * lift) +
                          along (up, .37f * u::m * lift);
      const auto eye = pan.place + quantity_cast<isq::position_vector> (offset);
      const auto follow = pan_motion (age, pan.turn_at);
      // Follow the wrist, which eases into and out of the toss. Following
      // the food would snap the lens at both launch and catch.
      const auto above = .023f * u::m + .58f * follow.lift;
      // Work in the pan frame to keep the slow push steady even tens
      // of kilometres from the world origin.
      const auto aim = along (up, above) + along (out, .043f * u::m) - offset;
      const auto close_dir =
        direction_of (quantity_cast<isq::displacement> (aim));
      const auto dir = direction_value (camera.forward) * (1.f - weight) +
                       direction_value (close_dir) * weight;
      if (length2 (dir) < 1.e-6f)
        return;
      camera.position = eye;
      camera.eye_residual = eye_residual (pan.place, offset, eye);
      camera.forward = unit_direction (normalized (dir));
      camera.view = Mat4::look_at (Vec3 (),
                                   direction_value (camera.forward),
                                   Vec3 (0, 1, 0)) *
                    Mat4::translation (-position_value (eye));
      const auto settle = band (1.f * u::s, 8.5f * u::s, age);
      const auto lens = (49.f - 7.f * settle.numerical_value_in (one)) * u::deg;
      camera.field_of_view += (lens - camera.field_of_view) * weight;
    }

    // Chase lens opens from 64 deg on foot to 70 deg parked/slow driving and
    // up to 86 deg flat out.
    constexpr degrees_t CHASE_SPEED_WIDENING = 22.0f * u::deg;
    // Keep the historical art-direction calculations bit-for-bit aligned
    // with the game loop while moving them behind the presentation seam.
    constexpr radians_t art_half_turn = 3.14159f * u::rad;

    // The sine of the sun's elevation, which the light's art direction
    // reads.
    magnitude_t sun_elevation_for (proportion_t sun_height) {
      return libm::sin ((sun_height.numerical_value_in (one) - 0.5f) *
                        art_half_turn) *
             one;
    }

    proportion_t daylight_for (proportion_t sun_height) {
      return daylight_for_elevation (
        scalar_value (sun_elevation_for (sun_height)));
    }

    proportion_t golden_light_for (proportion_t sun_height) {
      return golden_light_for_elevation (
        scalar_value (sun_elevation_for (sun_height)));
    }

    FrameVisibility visibility_for (const FrameViewInput& input,
                                    const FrameView& view) {
      const bool cinematic = input.scene == FrameSceneMode::Cinematic;

      const bool on_moon = input.session.logic ().m_on_moon;
      FrameVisibility visibility;
      visibility.cinematic = cinematic;
      visibility.undergrowth = input.graphics.undergrowth && !on_moon;
      visibility.ocean = input.graphics.ocean && !on_moon;
      visibility.underwater =
        visibility.ocean && view.camera_water_level &&
        position_value (view.camera.position)[1] <
          terrain::surface_elevation_value (*view.camera_water_level);
      visibility.depth_of_field =
        input.graphics.depth_of_field && !on_moon && !visibility.underwater &&
        view.depth_of_field.max_blur > 0.35f * u::pt &&
        (view.depth_of_field.near_strength > 0.01f * proportion[one] ||
         view.depth_of_field.far_strength > 0.01f * proportion[one]);
      visibility.motion_blur =
        input.graphics.motion_blur &&
        view.motion_blur_amount > 0.01f * proportion[one];
      visibility.vehicle_effects = input.graphics.vehicle_effects;
      visibility.star_effects = input.graphics.star_effects && !on_moon;
      visibility.game_hud = !cinematic && !input.hide_hud;
      visibility.cinematic_hud = cinematic && !input.hide_hud;
      return visibility;
    }

  }

  degrees_t gameplay_field_of_view (const FrameViewInput& input) {
    const GameLogicState& logic = input.session.logic ();
    if (input.capture_field_of_view)
      return *input.capture_field_of_view;
    if (logic.m_cam_mode == CAM_HELMET)
      return input.selected_camera.field_of_view;
    return CHASE_FIELD_OF_VIEW +
           CHASE_SPEED_WIDENING * logic.m_fov_k.numerical_value_in (one);
  }

  direction_t sun_direction_for (proportion_t sun_height) {
    return authored_sun_direction (sun_height);
  }

  void sun_light_colors_for (proportion_t sun_height,
                             DisplayColor& diffuse,
                             DisplayColor& specular) {
    const proportion_t daylight = daylight_for (sun_height);
    const proportion_t golden = golden_light_for (sun_height);
    const blend_weight_t golden_w =
      golden.numerical_value_in (one) * blend_weight[one];
    const DisplayColor warm (1.0f, 0.60f, 0.30f);
    const DisplayColor ivory (1.0f, 0.99f, 0.96f);
    const DisplayColor sun_color = mix_display (ivory, warm, golden_w);

    diffuse = scale_display (
      sun_color,
      (0.10f + 0.98f * daylight.numerical_value_in (one)) * scale_factor[one]);
    specular = scale_display (
      mix_display (DisplayColor (0.92f, 0.95f, 1.0f),
                   DisplayColor (1.0f, 0.86f, 0.70f),
                   golden_w),
      (0.15f + 0.85f * daylight.numerical_value_in (one)) * scale_factor[one]);
  }

  DisplayColor horizon_color_for (proportion_t sun_height) {
    const blend_weight_t daylight =
      daylight_for (sun_height).numerical_value_in (one) * blend_weight[one];
    const blend_weight_t warmth =
      golden_light_for (sun_height).numerical_value_in (one) * 0.16f *
      blend_weight[one];
    const DisplayColor day_horizon (0.55f, 0.68f, 0.84f);
    const DisplayColor night_horizon (0.035f, 0.045f, 0.09f);
    const DisplayColor warm_horizon (0.92f, 0.58f, 0.32f);
    return mix_display (
      mix_display (night_horizon, day_horizon, daylight), warm_horizon, warmth);
  }

  VehiclePose pose (const mov::Vehicle& vehicle) {
    return {
      .position = vehicle.render_position (),
      .render_orientation = vehicle.render_orientation (),
      .render_normal = vehicle.render_normal (),
      .rear_wheel_drop = vehicle.rear_wheel_drop (),
      .front_wheel_drop = vehicle.front_wheel_drop (),
      .wheel_spin = vehicle.wheel_spin (),
      .fork = vehicle.fork_angle (),
      .thrust = vehicle.thrust (),
      .boost_level = vehicle.boost_level (),
      .boost_drive = vehicle.boost_drive (),
      .crank = vehicle.crank (),
      .rider_lean = vehicle.rider_lean (),
      .rider_tension = vehicle.rider_tension (),
    };
  }

  CarPose pose (const mov::Car& car) {
    return {
      .position = car.position (),
      .forward = car.forward (),
      .up = car.up (),
      .wheel_drop = { car.wheel_drop (0),
                      car.wheel_drop (1),
                      car.wheel_drop (2),
                      car.wheel_drop (3) },
      .steer = car.steer (),
      .wheel_spin = car.wheel_spin (),
      .velocity = car.velocity (),
    };
  }

  std::optional<CanteenPose> canteen_pose (const Canteen& canteen,
                                           play_time_t total_time) {
    const seconds_t drink_age =
      seconds_between (total_time, canteen.drank_time);
    if (drink_age >= 0.0f * u::s && drink_age < Canteen::drink_duration) {
      return CanteenPose {
        .mode = CanteenPose::Mode::drinking,
        .filtered = true,
        .progress =
          (drink_age / Canteen::drink_duration).numerical_value_in (one) *
          proportion[one],
      };
    }
    if (canteen.state == Canteen::State::filtering) {
      return CanteenPose {
        .mode = CanteenPose::Mode::filtering,
        .filtered = false,
        .progress = canteen.filter_progress,
      };
    }
    if (canteen.state == Canteen::State::raw ||
        canteen.state == Canteen::State::filtered) {
      return CanteenPose {
        .mode = CanteenPose::Mode::carrying,
        .filtered = canteen.state == Canteen::State::filtered,
        .progress = canteen.filter_progress,
      };
    }
    return std::nullopt;
  }

  CarPose jeep_in_pickup_pose (const CarPose& pickup) {
    const direction_t ahead =
      unit_direction (normalized (direction_value (pickup.forward)));
    const direction_t left = unit_direction (normalized (
      cross (direction_value (pickup.up), direction_value (ahead))));
    const direction_t up =
      unit_direction (cross (direction_value (ahead), direction_value (left)));
    const meters_t ox =
      static_cast<float> (displacement_value (pickup_bed_jeep_offset)[0]) *
      u::m;
    const meters_t oy =
      static_cast<float> (displacement_value (pickup_bed_jeep_offset)[1]) *
      u::m;
    const meters_t oz =
      static_cast<float> (displacement_value (pickup_bed_jeep_offset)[2]) *
      u::m;
    const position_t at =
      pickup.position + quantity_cast<isq::position_vector> (along (left, ox)) +
      quantity_cast<isq::position_vector> (along (up, oy)) +
      quantity_cast<isq::position_vector> (along (ahead, oz));
    return {
      .position = at,
      .forward = ahead,
      .up = up,
      .wheel_drop = { 0.0f * u::m, 0.0f * u::m, 0.0f * u::m, 0.0f * u::m },
      .steer = 0.0f * u::rad,
      .wheel_spin = 0.0f * u::rad,
      .scale = pickup_bed_jeep_scale,
      .velocity = pickup.velocity,
    };
  }

  BoatPose pose (const mov::Boat& boat) {
    return {
      .position = boat.position (),
      .forward = boat.forward (),
      .up = boat.up (),
      .swing = boat.swing (),
      .tilt = boat.tilt (),
      .propeller = boat.propeller_angle (),
      .rpm = boat.rpm (),
      .velocity = boat.velocity (),
    };
  }

  JetSkiPose pose (const mov::JetSki& ski) {
    return {
      .position = ski.position (),
      .forward = ski.forward (),
      .up = ski.up (),
      .steer = ski.steer (),
      .lean = ski.lean (),
      .rpm = ski.rpm (),
      .velocity = ski.velocity (),
    };
  }

  TractorPose pose (const mov::Tractor& tractor) {
    return {
      .position = tractor.position (),
      .forward = tractor.forward (),
      .up = tractor.up (),
      .wheel_drop = { tractor.wheel_drop (0),
                      tractor.wheel_drop (1),
                      tractor.wheel_drop (2),
                      tractor.wheel_drop (3) },
      .steer = tractor.steer (),
      .front_spin = tractor.front_spin (),
      .rear_spin = tractor.rear_spin (),
      .trailer_position = tractor.trailer_position (),
      .trailer_forward = tractor.trailer_forward (),
      .trailer_up = tractor.trailer_up (),
      .trailer_wheel_drop = { tractor.trailer_wheel_drop (0),
                              tractor.trailer_wheel_drop (1) },
      .trailer_spin = tractor.trailer_spin (),
    };
  }

  HelicopterPose pose (const mov::Helicopter& helicopter) {
    return {
      .position = helicopter.position (),
      .forward = helicopter.forward (),
      .up = helicopter.up (),
      .rotor = helicopter.rotor_angle (),
      .tail = helicopter.tail_angle (),
    };
  }

  FleetPoses poses (const Fleet& fleet) {
    FleetPoses result;
    for_each_machine_across (
      [] (Machine, auto& out, const auto& body) { out = pose (body); },
      result,
      fleet);
    return result;
  }

  GliderPose glider_pose (const mov::Glider& glider) {
    return {
      .position = glider.position (),
      .heading = glider.nose (),
      .bank = glider.bank (),
      .bike_attached = glider.bike_attached (),
    };
  }

  PogoPose pogo_pose (const mov::Pogo& pogo, inclination_t look_pitch) {
    return {
      .position = pogo.position (),
      .heading = pogo.heading (),
      .compression = pogo.compression (),
      .charge = pogo.charge (),
      .pitch = pogo.pitch (),
      .roll = pogo.roll (),
      .look_pitch = look_pitch,
    };
  }

  ParachutePose parachute_pose (const mov::Parachute& parachute) {
    return {
      .position = parachute.position (),
      .heading = parachute.heading (),
      .opening = parachute.opening (),
      .sway_roll = parachute.sway_roll (),
      .sway_pitch = parachute.sway_pitch (),
      .turn = parachute.turn (),
      .flare = parachute.flare (),
    };
  }

  WalkerPose on_foot_pose (const GameSession& session, seconds_t time) {
    const auto& logic = session.logic ();
    WalkerPose pose = walker_pose (session.walker (), logic.m_look_pitch);
    pose.body = logic.m_body.pose ();
    // Suppress a scheduled tug in both the local and shared walking pose
    // when the outfit has no shoulder straps or the pack is on its peg.
    if (logic.m_customization.avatar.preset != Hiking::preset)
      pose.adjusting_pack =
        std::max (pose.adjusting_pack, logic.m_hiking.strap_pull ());
    if (logic.worn_avatar ().gardener () || logic.m_sauna.pack.assigned () ||
        logic.m_sauna.busy ())
      pose.adjusting_pack = {};
    if (logic.m_fire_hose)
      pose.hose = HosePose { .aim = logic.m_fire_hose_aim,
                             .spraying = logic.m_fire_hose_spraying };
    pose.canteen = canteen_pose (logic.m_canteen, logic.m_total_time);
    pose.holding_phone = logic.m_holding_phone;
    if (logic.m_doing == Doing::on_foot ()) {
      pose.carry = session.carry;
      pose.sitting = logic.m_sit;
      pose.flashlight = logic.m_flashlight && !logic.m_camp.resting &&
                        !pose.swimming && !logic.m_on_moon;
      if (!pose.carry.carried_by && pose.carry.load == Load::none) {
        pose.point_hand = logic.m_point_hand;
        pose.waving = logic.m_waving;
        pose.point_dir = logic.m_point_dir;
      }
    }
    const Camp& camp = logic.m_camp;
    if (camp.pan.on && !camp.resting) {
      tend_pan (pose,
                camp.pan.place,
                camp.pan.yaw,
                seconds_between (logic.m_total_time, camp.pan.since),
                camp.pan.turn_at);
    } else if (!camp.resting) {
      const auto since = seconds_between (logic.m_total_time, camp.ate_time);
      pose.bite =
        quantity_cast<proportion> (band (.11f * u::s, .76f * u::s, since) *
                                   band (1.59f * u::s, 1.03f * u::s, since));
    }
    const Basket& basket = logic.m_basket;
    if (!basket.last_egg && !basket.last_refused &&
        basket.used < basket.picked.size () && !logic.m_camp.resting)
      pose.pick_age = std::clamp (
        seconds_between (logic.m_total_time, basket.last_reach_time),
        seconds_t {},
        WalkerPose::pick_time);
    if (session.hauling ())
      pose.rope_end = session.rope_end ();
    pose.rod = rod_pose (logic.m_fishing.line, logic.m_total_time, time);
    return pose;
  }

  FrameView compose_frame_view (const FrameViewInput& input) {
    const GameLogicState& logic = input.session.logic ();
    const bool cinematic = input.scene == FrameSceneMode::Cinematic;

    FrameView result;
    result.scene = input.scene;

    result.camera.position = input.selected_camera.position;
    result.camera.eye_residual = input.selected_camera.eye_residual;
    result.camera.forward = input.selected_camera.forward;
    result.camera.field_of_view = cinematic
                                    ? input.selected_camera.field_of_view
                                    : gameplay_field_of_view (input);
    result.camera.aspect = std::max (0.01f * aspect_ratio[one], input.aspect);
    result.camera.view = input.selected_camera.view;
    const proportion_t cooking =
      !cinematic && logic.m_doing == Doing::on_foot () &&
          !logic.m_camp.resting && !input.hide_player && !input.reveal_player
        ? pan_focus (logic.m_camp.pan, logic.m_total_time)
        : proportion_t {};
    supper_camera (
      result.camera, logic.m_camp.pan, logic.m_total_time, cooking);

    // Hard landings rotate only the reading of the riding camera.  The camera
    // body stays where simulation placed it, and cinematics/inspection views
    // are explicitly stable reference views.
    if (!input.spectator && input.scene == FrameSceneMode::Gameplay &&
        logic.m_shake > 0.005f * u::deg) {
      const position_t& camera = result.camera.position;
      const meters_t ground =
        terrain::surface_elevation_value (
          spatial::sample<terrain::surface_elevation> (
            input.surface, at_height (plan (camera), 0.0f * u::m))) *
        u::m;
      const meters_t clearance = y_of (camera) - ground;
      const proportion_t room =
        std::clamp (
          ((clearance - 2.0f * u::m) / (8.0f * u::m)).numerical_value_in (one),
          0.0f,
          1.0f) *
        proportion[one];
      // Degrees of roll and pitch the landing shakes the view by.
      const degrees_t pulse = logic.m_shake * room.numerical_value_in (one);
      const seconds_t shaken = logic.m_shake_time;
      const degrees_t roll =
        pulse * libm::sin (PI2 * (15.0f * u::rad / u::s) * shaken);
      const degrees_t pitch =
        pulse * 0.55f *
        libm::sin (PI2 * (19.0f * u::rad / u::s) * shaken + 0.7f * u::rad);
      result.camera.view = result.camera.view *
                           Mat4::rotation (roll, Vec3 (0, 0, 1)) *
                           Mat4::rotation (pitch, Vec3 (1, 0, 0));
    }

    const Mat4& view = result.camera.view;
    result.camera.right = unit_direction (
      Vec3 (view.element (0), view.element (4), view.element (8)));
    result.camera.up = unit_direction (
      Vec3 (view.element (1), view.element (5), view.element (9)));
    result.camera.frame_forward = unit_direction (
      Vec3 (-view.element (2), -view.element (6), -view.element (10)));

    const attenuation_t fog = input.world.fog_scale;
    result.terrain_distance =
      fog > 0.0f * isq::attenuation[one / u::m]
        ? (3.0f / attenuation_value (fog)) * u::m
        : std::numeric_limits<float>::infinity () * u::m;
    const meters_t default_far = render::camera_far_m * u::m;
    const meters_t altitude_far =
      std::max (0.0f * u::m, y_of (result.camera.position)) * 4.5f;
    const meters_t terrain_far =
      std::isfinite (meters_value (result.terrain_distance)) &&
          result.terrain_distance > default_far
        ? std::min (45000.0f * u::m, result.terrain_distance * 1.25f)
        : default_far;
    result.camera.far_plane =
      std::min (65000.0f * u::m, std::max (terrain_far, altitude_far));
    // At a driver's eye a 15 cm near plane cuts through the headliner,
    // shoulders and side window on a glance across the cabin. Reversed
    // depth lets us bring it inside the eye's clearance in first person.
    if (input.spectator ||
        (!cinematic && logic.m_cam_mode == CAM_HELMET && !input.reveal_player))
      result.camera.near_plane = .04f * u::m;
    if (!cinematic)
      result.camera.near_plane *= std::min (
        1.f, logic.m_customization.avatar.scale ().numerical_value_in (one));
    if (logic.m_sand.country.active)
      result.camera.near_plane = .008f * u::m;
    result.camera.projection =
      Mat4::perspective_reversed (result.camera.field_of_view,
                                  result.camera.aspect.numerical_value_in (one),
                                  meters_value (result.camera.near_plane),
                                  meters_value (result.camera.far_plane));

    const Weather& weather = logic.m_weather;
    // Lightning lights the cloud and the haze, and everything under it.
    const proportion_t flash =
      lightning_flash (weather.lightning, logic.m_total_time);
    const DisplayColor flashed_fog =
      mix_display (logic.m_fog,
                   DisplayColor (0.62f, 0.64f, 0.76f),
                   0.75f * flash.numerical_value_in (one) * blend_weight[one]);
    FrameLighting& lighting = result.lighting;
    lighting.fog_color = flashed_fog;
    lighting.clear_color = flashed_fog;
    lighting.fog_scale =
      input.world.fog_scale * weather.fog_density.numerical_value_in (one);
    lighting.mist = weather.mist;
    // A storm ends within the 1.35–3.35 km layer in sky.lisp.
    // Fade only precipitation at this eye. The storm below continues.
    const blend_weight_t fall =
      std::clamp (
        ((3100.0f * u::m - y_of (result.camera.position)) / (850.0f * u::m))
          .numerical_value_in (one),
        0.0f,
        1.0f) *
      blend_weight[one];
    lighting.rain = weather.rain * fall.numerical_value_in (one);
    lighting.wetness = weather.wetness;
    const SkyReading sky =
      input.sky ? *input.sky : Almanac ().held (input.graphics.sun_height);
    lighting.sun_direction = sky.light;
    lighting.sun_specular =
      scale_display (sky.light_specular, 0.5f * weather.sunlight);
    lighting.sun_diffuse = scale_display (sky.light_diffuse, weather.sunlight);
    // A blue sky lights the shade blue. Cloud and mist scatter every
    // colour alike, so the light under them is nearly grey.
    const blend_weight_t overcast =
      0.85f *
      smoothstep (0.35f, 0.85f, logic.m_cloudiness.numerical_value_in (one)) *
      blend_weight[one];
    const blend_weight_t misty =
      0.70f * std::min (weather.mist.numerical_value_in (one), 1.0f) *
      blend_weight[one];
    const blend_weight_t veiled =
      sky.daylight.numerical_value_in (one) * std::max (overcast, misty);
    const DisplayColor skylight =
      mix_display (sky.ambient, DisplayColor (0.425f, 0.44f, 0.455f), veiled);
    lighting.ambient =
      mix_display (scale_display (skylight, weather.skylight),
                   DisplayColor (0.85f, 0.88f, 1.05f),
                   0.7f * flash.numerical_value_in (one) * blend_weight[one]);
    lighting.sky_sun = sky.sun;
    lighting.sky_moon = sky.moon;
    lighting.sky_pole = sky.pole;
    lighting.sky_turn = sky.turn;
    lighting.moonlight = sky.moonlight;
    lighting.daylight = sky.daylight;
    result.at = logic.m_total_time;
    const auto time = value_cast<float> (result.at - play_began);
    lighting.sun_height = sky.sun_height;
    lighting.cloudiness = logic.m_cloudiness;
    lighting.sun_visibility = logic.m_flare;

    if (logic.m_on_moon) {
      // Unfiltered Apollo solar light in pure pitch-black starry vacuum:
      // holding sky_sun below the horizon silences Earth's atmospheric blue
      // scatter & cyan limb while keeping the Milky Way and stars crisp.
      lighting.sun_direction = LunarRealm::sun_direction ();
      lighting.sun_diffuse = DisplayColor (1.22f, 1.21f, 1.18f);
      lighting.sun_specular = DisplayColor (1.06f, 1.05f, 1.01f);
      lighting.ambient = DisplayColor (0.085f, 0.090f, 0.100f);
      lighting.fog_color = DisplayColor (0.0f, 0.0f, 0.0f);
      lighting.clear_color = DisplayColor (0.0f, 0.0f, 0.0f);
      lighting.fog_scale = 0.0f * isq::attenuation[one / u::m];
      lighting.mist = 0.0f * proportion[one];
      lighting.rain = 0.0f * scale_factor[one];
      lighting.wetness = 0.0f * proportion[one];
      lighting.cloudiness = 0.0f * cloud_cover[one];
      lighting.daylight = 1.0f * proportion[one];
      lighting.sky_sun = unit_direction (Vec3 (0.0f, -0.5f, 0.0f));
      lighting.sky_moon = unit_direction (Vec3 (0.0f, -1.0f, 0.0f));
      lighting.moonlight = 0.0f * proportion[one];
      lighting.sun_visibility = 0.0f * proportion[one];
      lighting.lamp_reach = 0.0f * u::m;
    }

    result.environment.fog_color = lighting.fog_color;
    result.environment.fog_scale = lighting.fog_scale;
    result.environment.sun_dir = lighting.sun_direction;
    result.environment.camera_pos = result.camera.position;
    result.environment.cam_right = result.camera.right;
    result.environment.cam_up = result.camera.up;
    result.environment.cam_forward = result.camera.frame_forward;
    result.environment.time = time;

    if (!logic.m_on_moon) {
      const WaterColumn column (
        input.surface, input.water, result.camera.position);
      result.camera_water_level =
        column.visible_level (input.world.water_level, result.at);
    }

    result.graphics = {
      .scene_scale = input.graphics.scene_scale,
      .render_scale_override = input.graphics.render_scale_override,
      .scene_megapixel_budget = input.graphics.scene_megapixel_budget,
      .target_frame_rate = input.graphics.target_frame_rate,
      .minimum_scene_share = input.graphics.minimum_scene_share,
      .vegetation_detail = input.graphics.vegetation_detail,
      .bloom = input.graphics.bloom,
      .auto_exposure = input.graphics.auto_exposure,
      .lens_flare = input.graphics.lens_flare,
      .rock_view = input.graphics.rock_view,
      .contact_view = input.graphics.contact_view,
    };

    result.actors.fleet = poses (input.session.fleet ());
    // Both sides of a mount need the same phase, including the frame
    // where the active machine changes and the camera is recomposed.
    const auto body_pose = logic.m_body.pose ();
    for_each_machine (result.actors.fleet,
                      [&] (Machine, auto& seat) { seat.body = body_pose; });
    if (logic.m_jeep_in_pickup)
      result.actors.fleet.jeep =
        jeep_in_pickup_pose (result.actors.fleet.pickup);
    if (logic.m_sling.hooked) {
      const Machine load = logic.m_sling.load;
      const MachineBody body = input.session.machine_body (load);
      SlingPose sling;
      sling.hook = input.session.helicopter ().point (sling_hook ());
      sling.ring = body.point (machine_kind (load).ring);
      const std::array<displacement_t, 4> legs = machine_kind (load).legs;
      for (std::size_t i = 0; i < legs.size (); ++i)
        sling.legs[i] = body.point (legs[i]);
      sling.taut = logic.m_sling.stretch > -0.05f * u::m;
      result.actors.sling = sling;
    } else if (const auto load = logic.m_equip.crane_truck.load) {
      // The crane draws its own rope down to the hook, which holds the
      // ring.
      const MachineBody body = input.session.machine_body (*load);
      const MachineKind& kind = machine_kind (*load);
      SlingPose sling;
      sling.ring = body.point (kind.ring);
      sling.hook = sling.ring;
      for (std::size_t i = 0; i < kind.legs.size (); ++i)
        sling.legs[i] = body.point (kind.legs[i]);
      sling.taut = true;
      result.actors.sling = sling;
    }
    if (logic.m_doing == Doing::gliding ()) {
      result.actors.glider = glider_pose (input.session.glider ());
      result.actors.glider->body = body_pose;
    }
    if (logic.m_doing == Doing::pogoing ()) {
      result.actors.pogo =
        pogo_pose (input.session.pogo (), logic.m_look_pitch);
      result.actors.pogo->body = body_pose;
      if (logic.m_fire_hose)
        result.actors.pogo->hose =
          HosePose { .aim = logic.m_fire_hose_aim,
                     .spraying = logic.m_fire_hose_spraying };
    }
    if (logic.m_doing == Doing::parachuting ()) {
      result.actors.parachute = parachute_pose (input.session.parachute ());
      result.actors.parachute->body = body_pose;
    }
    if (logic.m_doing == Doing::on_foot ())
      result.actors.walker = on_foot_pose (input.session, time);
    if (logic.m_doing == Doing::driving (Machine::boat))
      result.actors.helm_rod =
        rod_pose (logic.m_fishing.line, logic.m_total_time, time);
    result.actors.active_mode = logic.m_doing;
    result.actors.camera_mode = logic.m_cam_mode;
    // A room can squeeze the chase boom right into the rucksack. Keep
    // the local pose (including its cast shadow) but use the helmet view's
    // body visibility until there's room for the shoulders again.
    bool inside_body = false;
    if (!cinematic && result.actors.walker && !logic.m_camp.resting) {
      const auto& feet = result.actors.walker->position;
      const auto& eye = result.camera.position;
      const auto size =
        logic.m_customization.avatar.scale ().numerical_value_in (one);
      const meters_t y = std::clamp (
        y_of (eye) - y_of (feet), .35f * size * u::m, 1.76f * size * u::m);
      const displacement_t offset =
        eye - at_height (plan (feet), y_of (feet) + y);
      inside_body = dot (offset, offset) < pow<2> (.70f * size * u::m);
    }
    result.actors.over_pan = cooking > .94f * proportion[one];
    result.actors.helmet_camera =
      input.hide_player ||
      (!input.reveal_player && (logic.m_cam_mode == CAM_HELMET || inside_body));

    const kilometres_per_hour_t speed = input.session.subject_speed_kmh ();
    FrameHud& hud = result.hud;
    hud.speed = speed;
    if (logic.m_doing == Doing::gliding ()) {
      const mov::rate_of_climb_t lift =
        input.session.glider ().air_mass_lift ();
      hud.boost_ready =
        std::clamp ((lift / (4.0f * rate_of_climb_speed[u::m / u::s]))
                      .numerical_value_in (one),
                    0.0f,
                    1.0f) *
        proportion[one];
      hud.vertical_speed = input.session.glider ().vertical_speed ();
    } else if (logic.m_doing == Doing::parachuting ()) {
      const mov::rate_of_climb_t lift =
        input.session.parachute ().air_mass_lift ();
      hud.boost_ready =
        std::clamp ((lift / (4.0f * rate_of_climb_speed[u::m / u::s]))
                      .numerical_value_in (one),
                    0.0f,
                    1.0f) *
        proportion[one];
      hud.vertical_speed = input.session.parachute ().vertical_speed ();
    } else if (logic.m_doing == Doing::pogoing ()) {
      hud.boost_ready = input.session.pogo ().charge ();
    } else {
      hud.boost_ready = logic.m_doing == Doing::driving (Machine::bike)
                          ? input.session.bike ().boost_charge ()
                          : 1.0f * proportion[one];
    }
    hud.health =
      logic.m_health.numerical_value_in (one) / 100.0f * proportion[one];
    hud.odometer =
      static_cast<float> (logic.m_odometer.numerical_value_in (u::m)) * u::m;
    hud.lives = logic.m_lives;
    hud.stars = input.session.stars ().collected ();
    hud.score = logic.m_score;
    hud.airtime = logic.m_jump_airtime;
    hud.spin =
      radians_value (logic.m_jump_peak_spin) * 180.0f / 3.14159265f * u::deg;
    hud.landed_airtime = logic.m_landed_airtime;
    hud.landed_spin = logic.m_landed_spin;
    hud.landed_points = logic.m_landed_points;
    hud.landed_clean = logic.m_landed_clean;
    hud.landed_age = logic.m_landed_age;
    hud.wheelie = logic.m_wheelie_m;
    hud.last_wheelie = logic.m_last_wheelie_m;
    hud.last_wheelie_points = logic.m_last_wheelie_points;
    hud.best_wheelie = logic.m_best_wheelie_m;
    hud.wheelie_age = logic.m_wheelie_age;
    hud.on_foot = logic.m_doing == Doing::on_foot ();
    hud.gliding = logic.m_doing == Doing::gliding () ||
                  logic.m_doing == Doing::parachuting ();
    hud.frame_time = logic.m_frame_time;
    hud.subject_position = input.session.subject_position ();
    hud.subject_heading = input.session.subject_heading ();
    hud.heading = std::atan2 (direction_value (hud.subject_heading)[0],
                              direction_value (hud.subject_heading)[2]) *
                  moppe::heading[u::rad];

    const meters_t subject_distance =
      length (position_value (result.camera.position) -
              position_value (hud.subject_position)) *
      u::m;
    result.depth_of_field =
      input.override_depth_of_field
        ? *input.override_depth_of_field
        : (cinematic ? FrameDepthOfField {}
                     : depth_of_field_for (logic.m_doing,
                                           logic.m_cam_mode,
                                           speed,
                                           subject_distance,
                                           logic.m_look_pitch));
    if (cooking > .8f * proportion[one] && !input.override_depth_of_field) {
      const auto range = length (position_value (logic.m_camp.pan.place) -
                                 position_value (result.camera.position)) *
                         u::m;
      result.depth_of_field = {
        .focus_distance = .668f * range,
        .max_blur = 10.f * u::pt *
                    band (.8f * proportion[one], 1.f * proportion[one], cooking)
                      .numerical_value_in (one),
        .far_strength = 1.f * proportion[one],
      };
    }
    result.motion_blur_amount = cinematic
                                  ? input.cinematic_motion_blur
                                  : motion_blur_for (logic.m_doing, speed);

    if (cinematic) {
      result.overlay.cinematic_prompt_alpha =
        std::clamp (
          1.0f -
            std::max (0.0f, seconds_value (input.cinematic_elapsed) - 4.0f) /
              2.0f,
          0.0f,
          0.72f) *
        proportion[one];
    }

    result.garage_door_open = logic.m_garage_door_open;
    result.base_alarm_active = input.base_alarm_active;
    result.visibility = visibility_for (input, result);
    return result;
  }

  FrameDepthOfField depth_of_field_for (Doing mode,
                                        CamMode cam_mode,
                                        kilometres_per_hour_t speed,
                                        meters_t subject_distance,
                                        inclination_t look_pitch) {
    const proportion_t look_up =
      std::clamp (
        (look_pitch.numerical_value_in (u::rad) + 0.10f) / 0.45f, 0.0f, 1.0f) *
      proportion[one];
    FrameDepthOfField out {};

    if (mode.way == Doing::Way::foot) {
      if (cam_mode == CAM_HELMET) {
        out.focus_distance =
          8.5f * u::m + 7.5f * u::m * look_up.numerical_value_in (one);
        out.max_blur = 2.0f * u::pt;
        out.near_strength = 0.25f * proportion[one];
        out.far_strength = 0.42f * proportion[one];
        return out;
      }
      const meters_t base_focus =
        std::clamp (subject_distance * 1.55f, 5.5f * u::m, 14.0f * u::m);
      out.focus_distance =
        base_focus + 7.0f * u::m * look_up.numerical_value_in (one);
      out.max_blur = 2.8f * u::pt;
      out.near_strength = 0.45f * proportion[one];
      out.far_strength = 0.62f * proportion[one];
      return out;
    }

    if (mode.way == Doing::Way::glider || mode.way == Doing::Way::parachute)
      return out;

    if (mode.way == Doing::Way::driving &&
        machine_kind (mode.machine).medium == Medium::air)
      return out;

    // Ground/water vehicles: intimate focus when parked or creeping along a
    // trail, smoothly racking forward to a crisp hyperfocal horizon at speed
    // while preserving subtle near-foreground kinetic feathering.
    const proportion_t pace =
      std::clamp (
        (speed.numerical_value_in (si::kilo<si::metre> / si::hour) - 12.0f) /
          60.0f,
        0.0f,
        1.0f) *
      proportion[one];
    const meters_t parked_focus =
      std::clamp (subject_distance * 1.65f, 6.0f * u::m, 14.0f * u::m);
    out.focus_distance = parked_focus +
                         22.0f * u::m * pace.numerical_value_in (one) +
                         5.0f * u::m * look_up.numerical_value_in (one);
    out.max_blur = 2.8f * u::pt - 0.6f * u::pt * pace.numerical_value_in (one);
    out.near_strength =
      (0.40f + 0.15f * pace.numerical_value_in (one)) * proportion[one];
    out.far_strength =
      0.52f * (1.0f - pace.numerical_value_in (one)) * proportion[one];
    return out;
  }

  proportion_t motion_blur_for (Doing mode, kilometres_per_hour_t speed) {
    // From the speed it begins at to the speed at which it is whole, and
    // how long it is then.
    struct Ramp {
      kilometres_per_hour_t from, to;
      proportion_t share;
    };
    constexpr auto kmh_unit = u::km / u::h;
    constexpr auto share_unit = proportion[one];
    Ramp ramp {};
    switch (mode.way) {
    case Doing::Way::foot:
    case Doing::Way::parachute:
      return 0.0f * proportion[one];
    case Doing::Way::glider:
      ramp = { 65.0f * kmh_unit, 145.0f * kmh_unit, 0.45f * share_unit };
      break;
    case Doing::Way::pogo:
      ramp = { 32.0f * kmh_unit, 65.0f * kmh_unit, 0.58f * share_unit };
      break;
    case Doing::Way::passenger:
    case Doing::Way::train:
    case Doing::Way::market:
    case Doing::Way::ferry:
    case Doing::Way::bus:
      ramp = { 45.0f * kmh_unit, 105.0f * kmh_unit, 0.62f * share_unit };
      break;
    case Doing::Way::driving:
      switch (mode.machine) {
      case Machine::boat:
        // It planes at some 26 km/h, flat out on still water.
        ramp = { 15.0f * kmh_unit, 26.0f * kmh_unit, 0.90f * share_unit };
        break;
      case Machine::jet_ski:
      case Machine::snowmobile:
        // Low and fast over water or snow.
        ramp = { 26.0f * kmh_unit, 58.0f * kmh_unit, 0.88f * share_unit };
        break;
      case Machine::bike:
        // Engaging speed feel during lively riding (45-105 km/h) and boost.
        ramp = { 45.0f * kmh_unit, 120.0f * kmh_unit, 0.80f * share_unit };
        break;
      case Machine::mountain_bike:
      case Machine::long_john:
        ramp = { 22.0f * kmh_unit, 52.0f * kmh_unit, 0.62f * share_unit };
        break;
      case Machine::jeep:
      case Machine::caddy:
      case Machine::fire_truck:
      case Machine::pickup:
      case Machine::garbage_truck:
      case Machine::school_bus:
      case Machine::crane_truck:
      case Machine::timber_truck:
      case Machine::monster_truck:
      case Machine::ice_cream_truck:
        ramp = { 42.0f * kmh_unit, 105.0f * kmh_unit, 0.68f * share_unit };
        break;
      case Machine::rally_car:
      case Machine::police_car:
        ramp = { 48.0f * kmh_unit, 130.0f * kmh_unit, 0.82f * share_unit };
        break;
      case Machine::tractor:
      case Machine::harvester:
        ramp = { 28.0f * kmh_unit, 55.0f * kmh_unit, 0.42f * share_unit };
        break;
      case Machine::helicopter:
      case Machine::plane:
      case Machine::spaceship:
      case Machine::nasa_shuttle:
        ramp = { 80.0f * kmh_unit, 210.0f * kmh_unit, 0.48f * share_unit };
        break;
      }
      break;
    }
    return ramp.share *
           std::clamp (((speed - ramp.from) / (ramp.to - ramp.from))
                         .numerical_value_in (one),
                       0.0f,
                       1.0f);
  }

  proportion_t sun_visibility_target (const FrameView& view,
                                      const WorldParams&,
                                      const map::SurfaceGeometry& surface) {
    const position_t& camera = view.camera.position;
    const direction_t& sun = view.lighting.sun_direction;
    proportion_t visibility = 1.0f * proportion[one];
    if (view.visibility.underwater)
      visibility = 0.0f * proportion[one];
    else {
      for (int i = 1; i <= 40; ++i) {
        const meters_t distance = (90.0f * static_cast<float> (i)) * u::m;
        const position_t sample =
          camera + quantity_cast<isq::position_vector> (along (sun, distance));
        if (!(std::isfinite (meters_value (x_of (sample))) &&
              std::isfinite (meters_value (z_of (sample)))))
          break;
        if (terrain::surface_elevation_value (
              spatial::sample<terrain::surface_elevation> (
                surface, at_height (plan (sample), 0.0f * u::m))) *
              u::m >
            y_of (sample)) {
          visibility = 0.0f * proportion[one];
          break;
        }
      }
    }
    // The moon dazzles no one.
    return visibility * view.lighting.daylight.numerical_value_in (one) *
           (1.0f - 0.65f * view.lighting.cloudiness.numerical_value_in (one));
  }
}
