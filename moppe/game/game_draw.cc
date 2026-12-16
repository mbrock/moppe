// Drawing the world each frame, layer by layer: the terrain and what grows
// and stands on it, the actors and their shadows, the water and the wakes,
// effects, and overlays such as the fingerposts and the scan.

#include <moppe/game/animal_render.hh>
#include <moppe/game/figure.hh>
#include <moppe/game/fishing.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/game.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/special_vehicles_render.hh>
#include <moppe/game/vehicle_lights.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/profile.hh>

namespace moppe {
  namespace game {
    namespace {
      // The ground as the scan reads it, in bare metres.
      GroundHeight scan_ground (const WorldGround& ground) {
        return [ground] (float x, float z) {
          return terrain::surface_elevation_value (
            ground.elevation (plan_position (x, z)));
        };
      }
    }

    void MoppeGame::draw_home_base_marker (render::DrawList& dl) const {
      dl.append (m_home_base_marker);
    }

    void MoppeGame::start_scan (duration_t ago) {
      m_scan.start (session ().walker ().position (),
                    logic ().m_total_time - ago,
                    m_mushrooms,
                    m_trunk_field,
                    scan_ground (world_ground ()));
    }

    bool MoppeGame::scan_visible () const {
      const auto& s = logic ();
      // A shaft from a scan can pass right through the cook or sleeper.
      // Let the action finish while the same scan continues to age.
      return m_scan.current ().showing (s.m_total_time) &&
             !m_interaction.trees () && !m_letters.filming () &&
             !s.m_camp.resting &&
             pan_focus (s.m_camp.pan, s.m_total_time) == proportion_t {} &&
             !line_out (s.m_fishing.line);
    }

    void MoppeGame::draw_scan (render::Renderer& r, const FrameView& frame) {
      ScanView view {
        frame.camera, point_view (), !frame.actors.helmet_camera, {}
      };
      if (pointing () && m_point.hovering && !m_point.orbiting &&
          !m_point.pull.dragging && !m_heads_up.using_gamepad &&
          !m_heads_up.on_chart (m_point.x, m_point.y))
        view.pointer.emplace (m_point.x, m_point.y);
      // Keep the pulse in depth-tested world light. Resolve its captions
      // with the display HUD, so TAA and scene scaling cannot blur them.
      m_scan.captions (r,
                       m_heads_up.hud,
                       logic ().m_total_time,
                       view,
                       session (),
                       m_mushrooms,
                       m_signs,
                       world_ground ().period ());
    }

    render::FrameParams MoppeGame::frame_params_for (const FrameView& frame) {
      const FrameLighting& lighting = frame.lighting;
      return {
        .view = frame.camera.view,
        .proj = frame.camera.projection,
        .camera_pos = frame.camera.position,
        .cam_right = frame.camera.right,
        .cam_up = frame.camera.up,
        .cam_forward = frame.camera.frame_forward,
        .clear_color = lighting.clear_color,
        .fog_scale = lighting.fog_scale,
        .sun_dir = lighting.sun_direction,
        .sun_diffuse = lighting.sun_diffuse,
        .sun_specular = lighting.sun_specular,
        .ambient = lighting.ambient,
        .exposure_bias = lighting.exposure_bias,
        .time = lighting.time,
        .cloud_cover = quantity_cast<proportion> (lighting.cloudiness),
        .mist = lighting.mist,
        .rain = lighting.rain,
        .sun_visibility = lighting.sun_visibility,
        .sky_sun_dir = lighting.sky_sun,
        .sky_moon_dir = lighting.sky_moon,
        .sky_pole = lighting.sky_pole,
        .sky_turn = lighting.sky_turn,
        .moonlight = lighting.moonlight,
        .lamp_pos = lighting.lamp_position,
        .lamp_reach = lighting.lamp_reach,
        .lamp_color = lighting.lamp_color,
        .lights = lighting.lights,
        .scene_scale = frame.graphics.scene_scale,
        .render_scale_override = frame.graphics.render_scale_override,
        .scene_megapixel_budget = frame.graphics.scene_megapixel_budget,
        .frame_rate_target = frame.graphics.target_frame_rate,
        .bloom = frame.graphics.bloom,
        .auto_exposure = frame.graphics.auto_exposure,
        .lens_flare = frame.graphics.lens_flare,
        .profile = true,
        .eye_residual = frame.camera.eye_residual,
      };
    }

    // The ground the animals stand on: the land, or a floor built on it.
    terrain::ElevationField MoppeGame::animal_ground () const {
      return [this] (plan_position_t at) {
        terrain::SurfaceElevation ground = world_ground ().elevation (at);
        if (const std::optional<terrain::SurfaceElevation> floor =
              floor_at (m_places.layout, at))
          ground = std::max (*floor, ground);
        if (const std::optional<terrain::SurfaceElevation> floor =
              base_floor_at (m_places.base, at))
          ground = std::max (*floor, ground);
        return ground;
      };
    }

    plan_extent_t MoppeGame::places_period () const {
      return m_places.layout.period;
    }

    void MoppeGame::cast_actor_shadows (render::Renderer& r,
                                        const FrameView& frame,
                                        const render::ShadowCascade& cascade) {
      MOPPE_PROFILE_ZONE ("frame.casters");
      m_caster_dl.clear ();
      r.begin_shadow_casters ();
      if (logic ().m_on_moon) {
        m_lunar_realm.cast_shadows (r, frame.camera.position);
        cast_nasa_shuttle_only (
          r, m_caster_dl, frame.actors.fleet, &logic ().m_equip);
        r.end_shadow_casters ();
        return;
      }
      // The bridges shade the river and the banks under them.
      m_bridges.draw (r, frame.camera.position);
      m_places.city.draw (r, frame.camera.position);
      m_places.railway.draw (r,
                             m_places.rail,
                             m_places.lift,
                             rail_frame_time (),
                             m_sky.sky ().clock,
                             frame.camera.position);
      m_places.convivial_landscape.cast_shadows (r, frame.camera.position);
      m_places.landscape.cast_shadows (r, frame.camera.position);
      m_places.base_landscape.cast_shadows (r, frame.camera.position);
      m_signs.cast_shadow (r);
      const FrameActors& actors = frame.actors;
      cast_fleet (r,
                  m_caster_dl,
                  actors.fleet,
                  &logic ().m_equip,
                  &cascade,
                  actors.preview_time.has_value ());
      m_places.bus_view.cast_shadows (
        r, m_places.bus, bus_time (logic ()), frame.camera.position);
      if (frame.scene != FrameSceneMode::Gameplay) {
        r.end_shadow_casters ();
        return;
      }
      render_animals (r,
                      session ().animals ().animals (),
                      animal_ground (),
                      frame.camera.position,
                      frame.camera.frame_forward,
                      frame.lighting.time,
                      70.0f * u::m,
                      places_period (),
                      0,
                      true);
      const auto& camp = logic ().m_camp;
      const auto load = hammock_load (camp, logic ().m_total_time);
      if (actors.walker && camp.hung && load > .001f * proportion[one]) {
        figure::cast_shadow (
          r,
          pose_settling (
            camp.hammock,
            camp.swing,
            resting_gaze (camp.hammock, camp.gaze_yaw, camp.gaze_pitch),
            frame.lighting.time,
            *actors.walker,
            load,
            { &surface (), &m_trunk_field }));
      } else if (actors.walker &&
                 place_rest_load (camp, logic ().m_total_time) >
                   .5f * proportion[one]) {
        figure::cast_shadow (r,
                             pose_place_rest (camp.place_rest,
                                              camp.gaze_yaw,
                                              camp.gaze_pitch,
                                              frame.lighting.time));
      } else if (actors.walker && !actors.walker->swimming) {
        const Basket& basket = logic ().m_basket;
        figure::cast_shadow (
          r,
          pose_avatar (*actors.walker,
                       actors.preview_time.value_or (frame.lighting.time),
                       basket.used < basket.picked.size (),
                       walker_footing (world_ground (), *actors.walker)));
      }
      m_company.cast_shadows (r, m_caster_dl, cascade, frame, world_ground ());
      r.end_shadow_casters ();
    }

    void MoppeGame::draw_world_layers (render::Renderer& r,
                                       const FrameView& frame) {
      const FrameVisibility& visibility = frame.visibility;
      if (m_graphics.terrain_shadows) {
        const auto shadow =
          m_terrain.local_shadow (frame.camera.position,
                                  frame.camera.frame_forward,
                                  frame.lighting.sun_direction,
                                  frame.lighting.sky_pole);
        cast_actor_shadows (
          r, frame, shadow.cascades[render::LocalShadowParams::near]);
        r.render_local_shadow (shadow);
      }
      // At this extreme altitude, drawing the far-plane dome after terrain
      // exposes depth precision at the horizon. Paint it first in the lab;
      // terrain then covers it deterministically. Gameplay retains the
      // cheaper depth-culled order after all opaque geometry.
      if (visibility.sky_before_terrain) {
        render::SkyParams sky;
        sky.time = frame.lighting.time;
        sky.sun_height = frame.lighting.sun_height;
        sky.cloudiness = quantity_cast<proportion> (frame.lighting.cloudiness);
        sky.sun_dir = frame.lighting.sun_direction;
        sky.fog_color = frame.lighting.fog_color;
        r.draw_sky (sky);
      }

      if (logic ().m_on_moon) {
        m_lunar_realm.draw (r, frame.camera.position, frame.lighting.time);
        return;
      }

      // Keep all opaque world geometry together before sky and blended
      // sward so hardware HSR and early-Z reject occluded terrain, sky,
      // and sward fragments behind boulders, forest crowns, and actors.
      m_terrain.render (r,
                        frame.camera.position,
                        frame.camera.projection * frame.camera.view,
                        frame.terrain_distance);
      m_bridges.draw (r, frame.camera.position);
      m_places.city.draw (r, frame.camera.position);
      m_places.railway.draw (r,
                             m_places.rail,
                             m_places.lift,
                             rail_frame_time (),
                             m_sky.sky ().clock,
                             frame.camera.position);
      m_boulders.draw (r);
      m_mushrooms.follow (logic ().m_basket);
      m_mushrooms.draw (r, frame.camera.position);
      m_forest.draw (r);
    }

    void MoppeGame::draw_actor_layers (render::Renderer& r,
                                       const FrameView& frame) {
      // The world draw list, in the GL build's draw order.
      m_world_dl.clear (frame.camera.position);
      const FrameActors& actors = frame.actors;
      const auto local_avatar = actors.preview_time.has_value ()
                                  ? m_customization.avatar
                                  : m_company.dressed (m_customization.avatar);

      if (logic ().m_on_moon) {
        const bool helmet = actors.helmet_camera;
        const figure::ScopedStream stream (r, 0, frame.lighting.time);
        const figure::ScopedAvatar avatar_guard (&local_avatar);
        const figure::ScopedHeadless headless_guard (helmet);
        FleetRiders riders {};
        if (const std::optional<Machine> driven =
              driven_machine (actors.active_mode);
            driven && *driven == Machine::nasa_shuttle) {
          Riders& who =
            riders[static_cast<std::size_t> (Machine::nasa_shuttle)];
          who.from_the_seat = helmet;
          who.driver = m_company.outfit;
        }
        draw_nasa_shuttle_only ({ .r = r,
                                  .dl = m_world_dl,
                                  .time = frame.lighting.time,
                                  .blob = &m_blob,
                                  .surface = &m_lunar_realm.surface (),
                                  .equip = &logic ().m_equip,
                                  .vehicle_style = &m_customization.vehicle },
                                actors.fleet,
                                riders,
                                0);
        if (actors.walker && !helmet) {
          render_walker (
            m_world_dl,
            *actors.walker,
            frame.lighting.time,
            {},
            m_company.outfit,
            { &m_lunar_realm.surface (), &m_lunar_realm.trunks () },
            &m_blob);
        }
        if (actors.pogo) {
          m_blob.draw (m_world_dl,
                       m_lunar_realm.surface (),
                       actors.pogo->position +
                         quantity_cast<isq::position_vector> (
                           displacement (Vec3 (0, 0.5f, 0))),
                       0.85f * u::m);
          render_pogo (m_world_dl,
                       *actors.pogo,
                       frame.lighting.time,
                       m_company.outfit,
                       true);
        }
        r.draw_list (m_world_dl, 0x0001);
        return;
      }

      // Soft blob shadows under the movers.
      draw_home_base_marker (m_world_dl);
      m_signs.draw (r,
                    m_heads_up.hud.font (),
                    m_sign_names,
                    [this] (const plan_position_t& at) {
                      return generated_world ().road_surface ().ground (
                        at, world_ground ().elevation (at));
                    });

      // In first person the driver sees their own hands and knees.
      // On foot the camera can swing through the whole body.
      const bool helmet = actors.helmet_camera;
      FleetRiders riders {};
      if (const std::optional<Machine> driven =
            driven_machine (actors.active_mode)) {
        Riders& who = riders[static_cast<std::size_t> (*driven)];
        who.from_the_seat = helmet;
        who.driver = m_company.outfit;
      }
      const std::uint64_t my_id =
        m_company.link ? m_company.link->player () : 0;
      for (const RemotePeer& peer : m_company.peers) {
        if (!peer.snapshot)
          continue;
        if (const std::optional<Machine> seat =
              passenger_in (peer.snapshot->mode);
            seat && (peer.snapshot->ride_target == my_id ||
                     peer.snapshot->ride_target == 0)) {
          Riders& who = riders[static_cast<std::size_t> (*seat)];
          who.passenger = peer.outfit;
          who.passenger_avatar = peer.avatar ();
          who.passenger_headless = false;
        }
      }

      const Basket& basket = logic ().m_basket;
      m_basket_contents.clear ();
      for (std::size_t i = basket.used; i < basket.picked.size (); ++i)
        if (m_mushrooms.has_site (basket.picked[i]))
          m_basket_contents.push_back (m_mushrooms.site (basket.picked[i]));
      const Camp& camp = logic ().m_camp;
      const play_time_t now = logic ().m_total_time;
      m_pan_contents.clear ();
      if (camp.pan.on) {
        for (int i = 0; i < camp.pan.count; ++i)
          if (m_mushrooms.has_site (camp.pan.mushrooms[i]))
            m_pan_contents.push_back (m_mushrooms.site (camp.pan.mushrooms[i]));
      }

      const auto watching = pan_focus (camp.pan, now);
      const bool over_pan =
        actors.over_pan && !actors.preview_time.has_value ();
      // When the cook is almost on top of the fire the camera can be
      // looking through their legs. Keep an unobstructed view of supper.
      const bool in_the_way = over_pan && actors.walker &&
                              length (plan (actors.walker->position) -
                                      plan (camp.pan.place)) < .56f * u::m;
      const PlayerRenderState local_player {
        .owner_slot = 0,
        .outfit = m_company.outfit,
        .avatar_style = &local_avatar,
        .vehicle_style = &m_customization.vehicle,
        .headless = helmet || over_pan,
        .hide_walker = (helmet && !over_pan) || in_the_way,
        .fleet = &actors.fleet,
        .riders = riders,
        .equip = &logic ().m_equip,
        .timber = &logic ().m_equip.harvester,
        .helm_rod = actors.helm_rod,
        .sling = actors.sling,
        .heli_bucket = &m_heli_bucket,
        .fire_hose = &m_fire_hose,
        .fire_hose_spraying = logic ().m_fire_hose_spraying,
        .hung = camp.hung,
        .hammock = camp.hammock,
        .hammock_load = hammock_load (camp, now),
        .swing = camp.swing,
        .gaze_yaw = camp.gaze_yaw,
        .gaze_pitch = camp.gaze_pitch,
        .place_rest = camp.place_rest,
        .place_rest_load = place_rest_load (camp, now),
        .hearth_laid = hearth_laid (camp),
        .hearth = camp.hearth,
        .fire_burn = fire_burn (camp, now),
        .pan_on = camp.pan.on || watching > proportion_t {},
        .pan_place = camp.pan.place,
        .pan_yaw = camp.pan.yaw,
        .pan_cooked = pan_cooked (camp.pan, now),
        .pan_mushrooms = m_pan_contents,
        .pan_fish = camp.pan.on && camp.pan.has_fish ? &camp.pan.fish : nullptr,
        .pan_eggs = camp.pan.on ? camp.pan.eggs : 0,
        .pan_motion =
          pan_motion (seconds_between (now, camp.pan.since), camp.pan.turn_at),
        .walker = actors.walker ? &*actors.walker : nullptr,
        .basket = m_basket_contents,
        .pick_base =
          actors.walker
            ? pick_origin (m_mushrooms, *actors.walker, basket.picked)
            : std::nullopt,
        .glider = actors.glider ? &*actors.glider : nullptr,
        .pogo = actors.pogo ? &*actors.pogo : nullptr,
        .parachute = actors.parachute ? &*actors.parachute : nullptr,
      };
      draw_player (r,
                   m_world_dl,
                   actors.preview_time.value_or (frame.lighting.time),
                   m_blob,
                   surface (),
                   world_ground (),
                   local_player);

      m_places.draw (r, m_world_dl, frame, logic ());
      const auto& garage = m_places.base.vehicle_garage;
      if (garage.valid &&
          length (terrain::torus_offset (plan (garage.at),
                                         plan (frame.camera.position),
                                         m_places.base.period)) < 48.f * u::m)
        m_places.base_landscape.instruments.draw (r,
                                                  frame.camera.position,
                                                  m_heads_up.hud.font (),
                                                  m_terminal,
                                                  terminal_context ());
      m_places.base_landscape.draw_dynamic (
        m_world_dl,
        frame.camera.position,
        frame.garage_door_open,
        m_wildfire.wind_direction (frame.lighting.time),
        frame.lighting.time,
        radar_visual_state ());
      // Who rides the buses: this player, and the others, whose buses
      // keep the same time (Companionship::keep_time).
      m_bus_riders.clear ();
      if (actors.active_mode == Doing::on_the_bus ())
        m_bus_riders.push_back ({ .bus = logic ().m_bus,
                                  .seat = logic ().m_bus_seat,
                                  .outfit = m_company.outfit,
                                  .avatar = &local_avatar,
                                  .seen = true,
                                  .headless = helmet });
      for (const RemotePeer& peer : m_company.peers) {
        if (peer.snapshot && peer.snapshot->mode == Doing::on_the_bus ())
          m_bus_riders.push_back ({ .bus = peer.snapshot->bus,
                                    .seat = peer.snapshot->bus_seat,
                                    .outfit = peer.outfit,
                                    .avatar = peer.avatar () });
      }
      m_places.lift.draw_company (m_world_dl,
                                  m_places.rail,
                                  rail_frame_time (),
                                  frame.camera.position,
                                  actors.active_mode == Doing::on_the_ferry ()
                                    ? std::optional<Outfit> (m_company.outfit)
                                    : std::nullopt,
                                  logic ().m_seat_heading,
                                  &local_avatar,
                                  helmet);
      m_places.bus_view.draw (r,
                              m_places.bus,
                              bus_time (logic ()),
                              frame.camera.position,
                              0xb05000,
                              m_bus_riders);
      render_animals (r,
                      session ().animals ().animals (),
                      animal_ground (),
                      frame.camera.position,
                      frame.camera.frame_forward,
                      frame.lighting.time,
                      450.0f * u::m,
                      places_period (),
                      0x200000);
      render_birds (r,
                    session ().hens ().birds (),
                    frame.camera.position,
                    frame.camera.frame_forward,
                    frame.lighting.time,
                    90.0f * u::m,
                    m_places.layout.period,
                    0x300000);
      draw_nest_eggs (m_world_dl,
                      m_places.nests,
                      logic ().m_nests,
                      frame.camera.position,
                      m_places.layout.period);
      if (m_air_mail)
        m_air_mail->draw (
          { .r = r, .dl = m_world_dl, .time = m_air_mail->time });
      m_company.draw (r,
                      m_world_dl,
                      frame.lighting.time,
                      logic (),
                      m_mushrooms,
                      m_blob,
                      surface (),
                      world_ground ());
      m_wildfire.draw_char_and_embers (m_world_dl,
                                       frame.camera.position,
                                       frame.lighting.time,
                                       places_period ());

      r.draw_list (m_world_dl, 0x0001);
    }

    void MoppeGame::draw_sky_and_undergrowth (render::Renderer& r,
                                              const FrameView& frame) {
      const FrameVisibility& visibility = frame.visibility;
      // Sky after all opaque world and actor geometry so depth testing and
      // TBDR HSR skip clouds behind terrain, trees, boulders, and buildings.
      if (visibility.sky_after_terrain) {
        render::SkyParams sky;
        sky.time = frame.lighting.time;
        sky.sun_height = frame.lighting.sun_height;
        sky.cloudiness = quantity_cast<proportion> (frame.lighting.cloudiness);
        sky.sun_dir = frame.lighting.sun_direction;
        sky.fog_color = frame.lighting.fog_color;
        r.draw_sky (sky);
      }

      // Undergrowth (blended sward canopy + grass blades) after all opaque
      // blockers so sward neither flushes TBDR HSR for trees/actors nor
      // shades pixels behind them.
      if (!visibility.undergrowth)
        return;
      meters_t interaction_radius = 0.0f * u::m;
      if (frame.scene == FrameSceneMode::Gameplay) {
        switch (frame.actors.active_mode.way) {
        case Doing::Way::foot:
          interaction_radius = 0.55f * u::m;
          break;
        case Doing::Way::pogo:
          interaction_radius = 0.65f * u::m;
          break;
        case Doing::Way::glider:
        case Doing::Way::parachute:
        case Doing::Way::passenger:
        case Doing::Way::train:
        case Doing::Way::ferry:
        case Doing::Way::bus:
          break;
        case Doing::Way::driving:
          interaction_radius =
            machine_kind (frame.actors.active_mode.machine).undergrowth_parting;
          break;
        }
      }
      render::UndergrowthParams undergrowth {
        .time = frame.lighting.time,
        .cloud_cover = quantity_cast<proportion> (frame.lighting.cloudiness),
        .reach = 64.0f * u::m,
        .interaction_position = frame.hud.subject_position,
        .interaction_radius = interaction_radius
      };
      // The two undergrowth masks cover a slab and a trodden yard.
      // Favour floors in the shot. At the trailhead the camera can
      // back into the fire station while looking at the garage.
      const auto gaze = direction_value (frame.camera.frame_forward);
      const auto eye = plan (frame.camera.position);
      const plan_extent_t period = m_places.layout.period;
      const auto subject =
        terrain::torus_offset (eye, plan (frame.hud.subject_position), period);
      const auto focus = length (subject) < 36.f * u::m ? eye + subject : eye;
      meters_t nearest[2] = { 150.0f * u::m, 150.0f * u::m };
      const auto clear_bare_rect = [&] (const position_t& b_at,
                                        const direction_t& b_fwd,
                                        meters_t hx,
                                        meters_t hz,
                                        bool yard,
                                        meters_t yard_margin = 0.0f * u::m,
                                        meters_t yard_shift = 0.95f * u::m) {
        const meters_t sx =
          terrain::whole_periods (meters_value (x_of (eye) - x_of (b_at)),
                                  meters_value (x_of (period))) *
          u::m;
        const meters_t sz =
          terrain::whole_periods (meters_value (z_of (eye) - z_of (b_at)),
                                  meters_value (z_of (period))) *
          u::m;
        const position_t at = b_at + quantity_cast<isq::position_vector> (
                                       displacement (sx, 0.0f * u::m, sz));
        const direction_t flat_fwd = [&] {
          const Vec3& raw = direction_value (b_fwd);
          const Vec3 flat (raw[0], 0.0f, raw[2]);
          return length2 (flat) > 1e-6f ? unit_direction (normalized (flat))
                                        : unit_direction (Vec3 (0, 0, 1));
        }();
        const direction_t along_dir = unit_direction (Vec3 (
          direction_value (flat_fwd)[2], 0.0f, -direction_value (flat_fwd)[0]));
        const auto offset = focus - plan (at);
        const meters_t along_x =
          abs (x_of (offset) * direction_value (flat_fwd)[2] -
               z_of (offset) * direction_value (flat_fwd)[0]);
        const meters_t along_z =
          abs (x_of (offset) * direction_value (flat_fwd)[0] +
               z_of (offset) * direction_value (flat_fwd)[2] -
               (yard ? yard_shift : 0.0f * u::m));
        const meters_t d = hypot (std::max (0.0f * u::m, along_x - hx),
                                  std::max (0.0f * u::m, along_z - hz));
        if (d >= nearest[yard])
          return;
        const auto ahead = -x_of (offset) * gaze[0] - z_of (offset) * gaze[2];
        const auto score =
          d + std::min (d * 4.f, std::max (meters_t {}, -2.f * ahead));
        if (score >= nearest[yard])
          return;
        nearest[yard] = score;
        if (yard) {
          undergrowth.yard_centre = at + quantity_cast<isq::position_vector> (
                                           along (flat_fwd, yard_shift));
          undergrowth.yard_along = along_dir;
          undergrowth.yard_half_x = hx;
          undergrowth.yard_half_z = hz;
          undergrowth.yard_margin = yard_margin;
        } else {
          undergrowth.bare_centre = at;
          undergrowth.bare_along = along_dir;
          undergrowth.bare_half_x = hx;
          undergrowth.bare_half_z = hz;
        }
      };
      const auto stations = m_places.rail.stops ();
      for (std::size_t i = 0; i < stations.size (); ++i) {
        const auto& stop = stations[i];
        const bool city = i % 2 == 0;
        clear_bare_rect (m_places.rail.point (stop.along),
                         stop.forward,
                         (city ? 145.0f : 11.0f) * u::m,
                         (city ? 155.0f : 26.0f) * u::m,
                         false);
      }
      for (const Farm& farm : m_places.layout.farms)
        for (const Building& b : farm.buildings) {
          if (farm.ruined || b.kind == Building::Kind::mill)
            continue;
          if (b.kind == Building::Kind::barn)
            clear_bare_rect (b.at,
                             b.forward,
                             6.15f * u::m,
                             5.1f * u::m,
                             true,
                             (farm.kept ? 9.0f : 0.0f) * u::m);
          else
            clear_bare_rect (
              b.at, b.forward, 3.75f * u::m, 2.75f * u::m, false);
        }
      if (m_places.base.garage.valid)
        clear_bare_rect (m_places.base.garage.at,
                         m_places.base.garage.forward,
                         garage_half_width + 0.5f * u::m,
                         garage_half_depth + 3.8f * u::m,
                         true,
                         7.5f * u::m);
      if (m_places.base.house.valid)
        clear_bare_rect (m_places.base.house.building.at,
                         m_places.base.house.building.forward,
                         3.75f * u::m,
                         2.75f * u::m,
                         false);
      if (m_places.base.helipad.valid)
        clear_bare_rect (m_places.base.helipad.at,
                         m_places.base.helipad.forward,
                         m_places.base.helipad.radius + 0.4f * u::m,
                         m_places.base.helipad.radius + 0.4f * u::m,
                         false);
      if (m_places.base.runway.valid) {
        const RunwayPlan& rw = m_places.base.runway;
        const position_t middle =
          rw.start + quantity_cast<isq::position_vector> (
                       along (rw.forward, rw.length / 2));
        clear_bare_rect (middle,
                         rw.forward,
                         rw.half_width + 0.7f * u::m,
                         rw.length / 2,
                         false);
      }
      if (m_places.base.vehicle_garage.valid) {
        const auto& vg = m_places.base.vehicle_garage;
        const position_t pad_mid =
          vg.at + quantity_cast<isq::position_vector> (
                    along (vg.forward, 0.5f * vehicle_garage_apron_depth));
        clear_bare_rect (pad_mid,
                         vg.forward,
                         vehicle_garage_half_width + 2.4f * u::m,
                         vehicle_garage_half_depth +
                           0.5f * vehicle_garage_apron_depth + 1.2f * u::m,
                         true,
                         2.0f * u::m,
                         0.0f * u::m);
      }
      if (m_places.base.launch_site.valid) {
        const auto& ls = m_places.base.launch_site;
        clear_bare_rect (ls.at,
                         ls.forward,
                         ls.half_extent + 0.8f * u::m,
                         ls.half_extent + 0.8f * u::m,
                         false);
      }
      if (m_places.base.nasa_site.valid) {
        const auto& ns = m_places.base.nasa_site;
        clear_bare_rect (ns.at,
                         ns.forward,
                         ns.half_extent + 0.8f * u::m,
                         ns.half_extent + 0.8f * u::m,
                         true,
                         1.8f * u::m,
                         0.0f * u::m);
      }
      for (const auto& prop : m_places.convivial.props)
        if (prop.kind == ConvivialPropKind::Garden)
          clear_bare_rect (prop.at,
                           prop.forward,
                           3.55f * u::m,
                           3.55f * u::m,
                           true,
                           0.35f * u::m,
                           0 * u::m);
      // Never let a patch of fern or tall grass stick through the pan.
      // Keep the building masks independent of this small clearing.
      meters_t nearest_fire = undergrowth.reach;
      const auto clear_fire = [&] (const position_t& spot) {
        const auto d = length (plan (spot) - eye);
        if (d < nearest_fire) {
          nearest_fire = d;
          undergrowth.hearth = spot;
          undergrowth.hearth_radius = 1.14f * u::m;
        }
      };
      if (hearth_laid (logic ().m_camp))
        clear_fire (logic ().m_camp.hearth);
      for (const auto& peer : m_company.snapshots ())
        if (peer.hearth_laid)
          clear_fire (peer.hearth);
      r.draw_undergrowth (undergrowth);
    }

    namespace {
      // Fieldstone plinths can be half buried on one side and fully
      // exposed on the other. Use their real plan and sample the height
      // of the receiving pixel, so the shade follows the slope.
      void nearby_footings (render::GtaoParams& ao,
                            const PlacesPlan& places,
                            const TrailheadBasePlan& base) {
        const auto add = [&] (const position_t& at,
                              const direction_t& forward,
                              meters_t hw,
                              meters_t hd,
                              proportion_t shade) {
          constexpr meters_t reach = 58.f * u::m;
          const auto offset = terrain::torus_offset (
            plan (ao.camera_pos), plan (at), places.period);
          const displacement_t centre = displacement (
            x_of (offset), y_of (at) - y_of (ao.camera_pos), z_of (offset));
          const square_meters_t d2 = dot (centre, centre);
          if (d2 >= reach * reach)
            return;
          const meters_t d = sqrt (d2);
          const proportion_t fade =
            std::min (1.f * proportion[one],
                      quantity_cast<proportion> ((reach - d) / (20.f * u::m)));
          // Keep the closest when a row of homesteads wraps across a seam.
          auto& boxes = ao.footings;
          std::size_t i = ao.footing_count;
          while (i && dot (boxes[i - 1].centre, boxes[i - 1].centre) > d2) {
            if (i < boxes.size ())
              boxes[i] = boxes[i - 1];
            --i;
          }
          if (i < boxes.size ()) {
            boxes[i] = {
              centre, forward, hw, hd, shade * fade.numerical_value_in (one)
            };
            ao.footing_count = std::min (ao.footing_count + 1, boxes.size ());
          }
        };
        const auto building = [&] (const Building& b, bool ruin) {
          const auto shade = (ruin ? .58f : 1.f) * proportion[one];
          const plan_extent_t half = footing_half_size (b.kind);
          add (b.at, b.forward, x_of (half), z_of (half), shade);
        };
        for (const Farm& farm : places.farms)
          for (const Building& b : farm.buildings)
            building (b, farm.ruined);
        if (base.house.valid)
          building (base.house.building, false);
        if (base.garage.valid)
          add (base.garage.at,
               base.garage.forward,
               garage_half_width,
               garage_half_depth,
               .76f * proportion[one]);
        if (base.vehicle_garage.valid)
          add (base.vehicle_garage.at,
               base.vehicle_garage.forward,
               vehicle_garage_half_width,
               vehicle_garage_half_depth,
               .72f * proportion[one]);
      }

      struct PostBasis {
        direction_t forward;
        Vec3 right_span;
        Vec3 up_span;
      };

      PostBasis post_basis (const FrameCamera& camera) {
        const Mat4& view = camera.view;
        const direction_t right = unit_direction (
          Vec3 (view.at (0, 0), view.at (1, 0), view.at (2, 0)));
        const direction_t up = unit_direction (
          Vec3 (view.at (0, 1), view.at (1, 1), view.at (2, 1)));
        const direction_t forward = unit_direction (
          Vec3 (-view.at (0, 2), -view.at (1, 2), -view.at (2, 2)));
        const scale_factor_t half_tangent =
          tan (camera.field_of_view * 0.5f) * scale_factor[one];
        return {
          .forward = forward,
          .right_span =
            direction_value (right) * (half_tangent.numerical_value_in (one) *
                                       camera.aspect.numerical_value_in (one)),
          .up_span =
            direction_value (up) * half_tangent.numerical_value_in (one),
        };
      }
    }

    void MoppeGame::apply_scene_occlusion (render::Renderer& r,
                                           const FrameView& frame) {
      // Ambient occlusion runs on the opaque scene before translucent
      // water, glass, wakes, glows, and rain blend over it, so background
      // depth creases never darken translucent surfaces in front of them.
      if (frame.visibility.underwater)
        return;
      const PostBasis basis = post_basis (frame.camera);
      render::GtaoParams ao {
        .camera_pos = frame.camera.position,
        .forward = basis.forward,
        .right_span = basis.right_span,
        .up_span = basis.up_span,
        .far_plane = frame.camera.far_plane,
      };
      if (!logic ().m_on_moon)
        nearby_footings (ao, m_places.layout, m_places.base);
      r.apply_gtao (ao);
    }

    void MoppeGame::draw_actor_glows (render::Renderer& r,
                                      const FrameView& frame) {
      if (logic ().m_on_moon) {
        m_lunar_realm.draw_glows (
          r, frame.camera.position, frame.lighting.time);
        render_nasa_shuttle_glows (r,
                                   frame.actors.fleet.nasa_shuttle,
                                   logic ().m_equip.nasa_shuttle,
                                   frame.camera.position,
                                   frame.lighting.time);
        return;
      }
      if (m_air_mail)
        m_air_mail->glow (r, frame.camera.position);
      draw_vehicle_lamps (r, frame);
      // World dusk lanterns and station beacons glow in both gameplay and
      // opening/cinematic flyovers.
      m_places.base_landscape.draw_glows (r,
                                          frame.camera.position,
                                          frame.lighting.daylight,
                                          frame.lighting.time,
                                          frame.base_alarm_active,
                                          radar_visual_state ());
      m_places.convivial_landscape.draw_glows (
        r, frame.camera.position, frame.lighting.daylight, frame.lighting.time);
      m_places.landscape.draw_window_glows (
        r, frame.camera.position, frame.lighting.daylight, frame.lighting.time);
      m_places.bus_view.draw_glows (
        r, frame.camera.position, frame.lighting.daylight, frame.lighting.time);
      m_bridges.draw_glows (
        r, frame.camera.position, frame.lighting.daylight, frame.lighting.time);
      const FrameVisibility& visibility = frame.visibility;
      if (frame.scene != FrameSceneMode::Gameplay)
        return;
      const FrameActors& actors = frame.actors;
      const bool helmet = actors.helmet_camera;

      const auto now = logic ().m_total_time;
      if (visibility.vehicle_effects &&
          (logic ().m_snow.revision () || logic ().m_ice_trail.visible (now) ||
           (actors.walker && actors.walker->runners.skating ()) ||
           std::ranges::any_of (m_company.peers, [now] (const RemotePeer& p) {
             return p.ice_trail.visible (now) ||
                    (p.snapshot && p.snapshot->walker &&
                     p.snapshot->walker->runners.skating ());
           }))) {
        m_world_dl.clear (frame.camera.position);
        const auto ice = [&] (const IceTrail& trail, const WalkerPose* w) {
          trail.draw (m_world_dl, now);
          if (w && w->runners.skating () &&
              r.in_scene (w->position, 2.f * u::m))
            if (const auto level = mov::ice_height_at (surface (), w->position))
              draw_skate_shadow (m_world_dl, *w, *level);
        };
        ice (logic ().m_ice_trail, actors.walker ? &*actors.walker : nullptr);
        for (const auto& peer : m_company.peers)
          ice (peer.ice_trail,
               peer.snapshot && peer.snapshot->walker ? &*peer.snapshot->walker
                                                      : nullptr);
        session ().dust ().draw_powder (m_world_dl, frame.environment);
        if (!m_world_dl.empty ())
          r.draw_list (m_world_dl);
      }

      // Additive glow after the solid list, water, and occlusion, so it
      // blends un-darkened over everything already drawn: exhaust and
      // jump-jet flames, fires, star halos, and scan overlays.
      m_places.landscape.draw_beacon_fires (r,
                                            frame.camera.position,
                                            logic ().m_beacon_burn,
                                            frame.lighting.daylight,
                                            frame.lighting.time);
      draw_player_glows (
        r,
        frame,
        PlayerGlowState {
          .owner_slot = 0,
          .show_bike_flames =
            visibility.vehicle_effects &&
            !(helmet && actors.active_mode == Doing::driving (Machine::bike)),
          .fleet = &actors.fleet,
          .equip = &logic ().m_equip,
          .water_cannon = &m_water_cannon,
          .heli_bucket = &m_heli_bucket,
          .hearth_laid = hearth_laid (logic ().m_camp),
          .hearth = logic ().m_camp.hearth,
          .fire_burn = fire_burn (logic ().m_camp, logic ().m_total_time),
        });
      m_wildfire.draw_flames_and_smoke (r,
                                        frame.camera.position,
                                        frame.lighting.daylight,
                                        frame.lighting.time,
                                        places_period ());
      m_company.draw_glows (r, frame, visibility.vehicle_effects);
      if (visibility.star_effects)
        session ().stars ().render (r, frame.environment);
      if (scan_visible ())
        m_scan.glow (r,
                     logic ().m_total_time,
                     frame.camera.position,
                     scan_ground (world_ground ()),
                     m_mushrooms);
    }

    void MoppeGame::draw_water_surfaces (render::Renderer& r,
                                         const FrameView& frame) {
      const FrameVisibility& visibility = frame.visibility;

      // The lab keeps the game's painted water while the map is the game's
      // own; a rebuilt map invalidates the water sheets, so they disappear
      // until the lab's own analysis draws ribbons.
      if (visibility.ocean) {
        render::OceanParams ocean;
        ocean.time = frame.lighting.time;
        ocean.fog_color = frame.lighting.fog_color;
        ocean.fog_scale = frame.lighting.fog_scale;
        const meters_t half_x =
          0.5f * extent_value (world ().map_size)[0] * u::m;
        const meters_t half_z =
          0.5f * extent_value (world ().map_size)[2] * u::m;
        // The camera from the world's middle, seen from above.
        ocean.world_offset =
          displacement (x_of (frame.camera.position) - half_x,
                        0.0f * u::m,
                        z_of (frame.camera.position) - half_z);
        r.draw_ocean (ocean);
      }

      // Running channels are part of the same clipped water-level field as
      // lakes and the sea. Only vertical nickpoint geometry is separate;
      // ordinary reaches never draw an overlapping ribbon here.
      m_waterfall_surface.draw (r, frame.camera.position);
      m_places.city.draw_water (r, frame.camera.position);
      m_places.convivial_landscape.draw_water (r, frame.camera.position);
    }

    void MoppeGame::draw_boat_wakes (render::Renderer& r,
                                     const FrameView& frame) {
      if (!frame.visibility.ocean)
        return;
      const auto sheets = generated_world ().water_view ();
      const seconds_t time = frame.lighting.time;
      const auto level = [&] (const position_t& at) {
        return water_surface_at (
          world (), surface (), sheets, at, seconds_value (time));
      };
      bool fishing = false;
      const auto float_rings = [&] (const auto& actor) {
        const auto& rod = actor.walker ? actor.walker->rod : actor.helm_rod;
        if (!rod || !r.in_scene (rod->water, 1.f * u::m) ||
            (rod->water - frame.camera.position).magnitude () > 28.f * u::m)
          return;
        if (!fishing) {
          m_world_dl.clear (frame.camera.position);
          fishing = true;
        }
        draw_fishing_rings (m_world_dl, *rod, level (rod->water), time);
      };
      float_rings (frame.actors);
      for (const auto& peer : m_company.peers)
        if (peer.snapshot)
          float_rings (*peer.snapshot);
      if (fishing && !m_world_dl.empty ())
        r.draw_list (m_world_dl);
      const std::vector<BoatWakes::PeerCraft> crafts = m_company.peer_crafts ();
      m_wakes.draw (
        r,
        frame.actors.fleet.boat,
        frame.actors.fleet.jet_ski,
        m_places.lift.boat (
          m_places.rail, rail_frame_time (), frame.camera.position),
        crafts,
        level,
        [&] (const position_t& at) {
          return terrain::surface_elevation_value (
                   world_ground ().elevation (plan (at))) *
                 u::m;
        },
        time,
        m_sky.sky ().daylight);
    }

    void MoppeGame::draw_effect_layers (render::Renderer& r,
                                        const FrameView& frame) {
      const FrameVisibility& visibility = frame.visibility;

      // Sun shafts march the camera-local shadow map, so the beams carry
      // the same tree and terrain shapes as the ground shadows. Underwater
      // frames get their own grade instead. Both shade the jittered scene,
      // so they come before its reconstruction.
      const bool sun_up =
        direction_value (frame.lighting.sun_direction)[1] > 0.02f;
      if (!logic ().m_on_moon && !visibility.underwater &&
          (sun_up || !frame.lighting.lights.empty ())) {
        const PostBasis basis = post_basis (frame.camera);
        r.apply_light_shafts ({
          .camera_pos = frame.camera.position,
          .forward = basis.forward,
          .right_span = basis.right_span,
          .up_span = basis.up_span,
          .sun_dir = frame.lighting.sun_direction,
          .sun_color = frame.lighting.sun_diffuse,
          .strength = (sun_up ? 0.55f : 0.f) * one,
        });
      }

      // Grade near the waterline as well as below it: the shader decides
      // per pixel whether the near plane is wet, before reconstruction
      // accumulates the boundary with the rest of the jittered scene.
      if (visibility.ocean && frame.camera_water_level &&
          y_of (frame.camera.position) <
            terrain::surface_elevation_value (*frame.camera_water_level) *
                u::m +
              1.0f * u::m)
        r.apply_underwater ({
          .water_level =
            terrain::surface_elevation_value (*frame.camera_water_level) * u::m,
          .far_plane = frame.camera.far_plane,
        });

      // Reconstruction consumes the scene's colour, depth, and motion;
      // depth of field and motion blur operate on its full-size result.
      r.reconstruct_scene ();
      if (visibility.depth_of_field)
        r.apply_depth_of_field ({
          .focus_distance = frame.depth_of_field.focus_distance,
          .max_blur = frame.depth_of_field.max_blur,
          .near_strength = frame.depth_of_field.near_strength,
          .far_strength = frame.depth_of_field.far_strength,
          .far_plane = frame.camera.far_plane,
        });
      if (visibility.motion_blur)
        r.apply_motion_blur (frame.motion_blur_amount.numerical_value_in (one));
    }
  }
}
