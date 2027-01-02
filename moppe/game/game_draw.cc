// Drawing the world each frame, layer by layer: the terrain and what grows
// and stands on it, the actors and their shadows, the water and the wakes,
// effects, and overlays such as the fingerposts and the scan.

#include <moppe/environment.hh>
#include <moppe/game/animal_render.hh>
#include <moppe/game/boarding.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/brygga_render.hh>
#include <moppe/game/effects_render.hh>
#include <moppe/game/fleet_render.hh>
#include <moppe/game/game.hh>
#include <moppe/game/garage_slab.hh>
#include <moppe/game/grass_floors.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/market_render.hh>
#include <moppe/game/player_render.hh>
#include <moppe/game/pogo_render.hh>
#include <moppe/game/riga_fx.hh>
#include <moppe/game/sauna_performance.hh>
#include <moppe/game/sauna_seat.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/showroom.hh>
#include <moppe/game/special_vehicles_render.hh>
#include <moppe/game/sprite_geometry.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/target_range_world.hh>
#include <moppe/game/vehicle_render.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/water_slide.hh>
#include <moppe/game/waterfowl.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/profile.hh>
#include <moppe/render/model_scale.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/shared/irrigation.hh>
#include <moppe/shared/mesh_primitives.hh>
#include <moppe/shared/sand_digger.hh>
#include <moppe/shared/sand_play.hh>

namespace moppe {
  namespace game {
    namespace {
      // The study walks three parallel tracks. Sample each track separately
      // so the same foot contacts drive the colour and shadow passes.
      void knivsta_walk (const FrameActors& actors,
                         const WorldGround& ground,
                         const auto& visit) {
        static const bool selected = [] {
          const auto* script = environment ("MOPPE_WALK");
          return script && std::string_view (script) == "knivsta";
        }();
        if (!selected || !actors.walker)
          return;
        for (const int side : { -1, 1 }) {
          auto w = *actors.walker;
          const auto right = unit_direction (
            cross (Vec3 (0, 1, 0), direction_value (w.heading)));
          w.position = ground.on_ground (
            plan (w.position + as_move (along (right, side * .84f * u::m))));
          w.stride_phase =
            fmod (w.stride_phase + (side < 0 ? .32f : .69f) * proportion[one],
                  1.f * proportion[one]);
          w.adjusting_pack = {};
          const AvatarCustomization style { .kind = AvatarKind::Gardener,
                                            .portrait = side < 0
                                                          ? Portrait::Cecilia
                                                          : Portrait::Marcel };
          visit (w, style, side < 0 ? 0x89000000u : 0x89000001u);
        }
      }

      // Leave outdoor things in the lounge. Work on a copy so walking
      // back through the door restores the player's chosen outfit.
      AvatarCustomization in_bath (AvatarCustomization look, bool inside) {
        if (inside) {
          look = look.dressed ();
          if (!look.gardener ())
            look.kind = AvatarKind::Hiker;
          if (look.hairstyle == HairStyle::Cap ||
              look.hairstyle == HairStyle::Yule)
            look.hairstyle = HairStyle::Cropped;
          look.cloak = Cloak::None;
          look.neckerchief = Neckerchief::None;
        }
        return look;
      }

      // Stop an interrupted pour at the actual turn of the wrist. The
      // return to standing fades that pose out. A fresh sit starts clean.
      seconds_t bench_pour_age (const Camp& camp, play_time_t now) {
        if (camp.rest_time > camp.steam_time) {
          if (camp.resting)
            return 100.f * u::s;
          const auto stopped =
            seconds_between (camp.rest_time, camp.steam_time);
          if (stopped < pour_release)
            return stopped;
        }
        return seconds_between (now, camp.steam_time);
      }

      PlayerRest player_rest (const GameLogicState& logic,
                              const MarketDay* day,
                              plan_extent_t period) {
        const auto& camp = logic.m_camp;
        const auto now = logic.m_total_time;
        auto seat = camp.place_rest;
        const bool sliding = water_park::riding (logic);
        if (sliding) {
          seat.seat = water_park::rider (logic);
          const auto& p = logic.m_riga.hola;
          const auto t = seconds_value (seconds_between (now, p.dipped));
          const auto duration =
            seconds_value (water_park::landing (p.cannonball));
          const auto f = std::clamp ((t - .23f) / (duration - .49f), 0.f, .99f);
          const auto a =
            water_park::chute (p.pool, f * proportion[one], p.cannonball);
          const auto b = water_park::chute (
            p.pool, (f + .01f) * proportion[one], p.cannonball);
          const auto delta = b - a;
          seat.forward = direction_of (
            along (spatial::left_of (seat.forward), x_of (delta)) +
            along (seat.forward, z_of (delta)));
        }
        return {
          .hung = camp.has_bed (),
          .hammock = camp.active_bed (),
          .hammock_load = hammock_load (camp, now),
          .swing = camp.swing,
          .gaze_yaw = camp.gaze_yaw,
          .gaze_pitch = camp.gaze_pitch,
          .place_rest = seat,
          .place_rest_load =
            sliding ? 1.f * proportion[one] : place_rest_load (camp, now),
          .pour_age = bench_pour_age (camp, now),
          .meal = camp.resting && camp.place_rest.fireside
                    ? market::guest_meal (day,
                                          logic.m_hospitality,
                                          bus_time (logic),
                                          camp.place_rest.seat,
                                          period)
                    : Spoonful {},
        };
      }

      // The roots of potential hammock trees stand on the terrain.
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
          !m_point.pull.dragging &&
          (m_point.pad || !m_heads_up.using_gamepad) &&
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
        .near_plane = frame.camera.near_plane,
        .far_plane = frame.camera.far_plane,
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
        .elapsed = frame.at - play_began,
        .cloud_cover = quantity_cast<proportion> (lighting.cloudiness),
        .mist = lighting.mist,
        .rain = lighting.rain,
        .wetness = lighting.wetness,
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
        .minimum_scene_share = frame.graphics.minimum_scene_share,
        .vegetation_detail = frame.graphics.vegetation_detail,
        .bloom = frame.graphics.bloom,
        .auto_exposure = frame.graphics.auto_exposure,
        .lens_flare = frame.graphics.lens_flare,
        .rock_view = frame.graphics.rock_view,
        .profile = true,
        .eye_residual = frame.camera.eye_residual,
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
      auto* trunks = r.begin_shadow_casters ();
      if (logic ().m_on_moon) {
        m_lunar_realm.cast_shadows (r, frame.camera.position);
        cast_nasa_shuttle_only (
          r, m_caster_dl, frame.actors.fleet, &logic ().m_equip);
        r.end_shadow_casters ();
        return;
      }
      if (trunks)
        m_forest.cast_trunks (*trunks, m_trunk_field, frame.camera.position);
      m_mushrooms.draw (r, frame.camera.position, true);
      // The bridges shade the river and the banks under them.
      m_bridges.draw (r, frame.camera.position);
      m_tunnels.draw (r, frame.camera.position, true);
      m_places.cliffs.draw (r, frame.camera.position);
      m_places.orchard.draw (r, frame.camera.position);
      m_places.city.draw (
        r, frame.camera.position, m_phone.preview (logic ().m_city_style));
      m_places.railway.draw (r,
                             m_places.rail,
                             m_places.lift,
                             rail_frame_time (),
                             m_sky.sky ().clock,
                             frame.camera.position,
                             true);
      m_places.convivial_landscape.cast_shadows (r, frame.camera.position);
      m_places.landscape.cast_shadows (r, frame.camera.position);
      if (const auto& day = m_places.layout.market;
          day && day->has_visitors ()) {
        m_caster_dl.clear (frame.camera.position);
        market::draw_visits (r,
                             m_caster_dl,
                             *day,
                             logic ().m_hospitality,
                             frame.actors,
                             world_ground (),
                             bus_time (logic ()),
                             frame.camera.position,
                             nullptr,
                             true);
        if (!m_caster_dl.empty ()) {
          r.draw_list (m_caster_dl);
          m_caster_dl.clear ();
        }
      }
      if (frame.actors.plank) {
        m_caster_dl.clear (frame.camera.position);
        draw_plank (m_caster_dl,
                    *m_places.shore->jetty,
                    m_places.landscape.pier_timber (),
                    *frame.actors.plank,
                    false,
                    logic ().m_shore_repair.place ==
                          ShoreRepair::Place::aboard &&
                        logic ().m_shore_repair.age >= WalkerPose::pick_time
                      ? &session ().boat ()
                      : nullptr);
        r.draw_list (m_caster_dl);
        m_caster_dl.clear ();
      }
      m_places.base_landscape.cast_shadows (r, frame.camera.position);
      if (m_run && length (plan (frame.camera.position) -
                           plan (m_run->site.at)) < 190.f * u::m) {
        m_caster_dl.clear (frame.camera.position);
        m_run->draw (r, m_caster_dl, frame.camera.position);
        if (!m_caster_dl.empty ())
          r.draw_list (m_caster_dl);
        m_caster_dl.clear ();
      }
      m_places.riga_landscape.draw (
        r, frame, true, m_places.riga, logic ().m_riga.yard);
      m_places.draw_sauna (
        r, frame, m_company.sauna_cast.scene (logic ().m_sauna), true);
      if (const auto& plot = m_places.riga.kalna;
          plot && plot->water.installed ()) {
        irrigation::draw (m_caster_dl,
                          logic ().m_riga.water,
                          plot->water,
                          frame.camera.position,
                          places_period (),
                          true);
        if (!m_caster_dl.empty ()) {
          r.draw_list (m_caster_dl);
          m_caster_dl.clear ();
        }
      }
      if (const auto& plot = m_places.riga.kalna;
          plot && plot->sand.local (frame.camera.position, places_period ())
                      .magnitude () < 22.f * u::m) {
        m_caster_dl.clear (frame.camera.position);
        sand::draw (
          m_caster_dl, logic ().m_sand, *plot, places_period (), true, &r);
        r.draw_list (m_caster_dl);
        m_caster_dl.clear ();
      }
      m_caster_dl.clear (frame.camera.position);
      if (logic ().m_cable.line.outing)
        draw_cable (r, frame.camera.position, true);
      draw_range_props (m_caster_dl,
                        m_heads_up.gallery,
                        frame.camera.position,
                        places_period (),
                        r);
      if (!m_caster_dl.empty ())
        r.draw_list (m_caster_dl);
      m_caster_dl.clear ();
      m_signs.cast_shadow (r);
      const FrameActors& actors = frame.actors;
      {
        const figure::ScopedAvatar owner (&logic ().m_customization.avatar);
        cast_fleet (r,
                    m_caster_dl,
                    actors.fleet,
                    &logic ().m_equip,
                    &cascade,
                    actors.preview_time.has_value ());
      }
      m_places.bus_view.cast_shadows (
        r, m_places.bus, bus_time (logic ()), frame.camera.position);
      if (frame.scene != FrameSceneMode::Gameplay) {
        r.end_shadow_casters ();
        return;
      }
      const auto ground = world_ground ();
      render_animals (r,
                      session ().animals ().animals (),
                      m_places.animal_floor (ground),
                      frame.camera.position,
                      frame.camera.frame_forward,
                      frame.environment.time,
                      70.0f * u::m,
                      places_period (),
                      0,
                      true);
      Companionship::HighFives greetings;
      {
        const auto style =
          actors.preview_time.has_value ()
            ? m_customizer.preview_style (logic ().m_customization.avatar)
            : in_bath (m_company.dressed (logic ().worn_avatar ()),
                       logic ().m_riga.in_hot_room);
        const figure::ScopedAvatar guard (&style);
        const auto time = actors.preview_time.value_or (frame.environment.time);
        const auto& basket = logic ().m_basket;
        const bool carrying =
          basket.used < basket.picked.size () && !logic ().m_riga.in_hot_room;
        const auto rest = player_rest (
          logic (), m_places.layout.market.get (), places_period ());
        const bool free = actors.walker && !m_boarding.figure &&
                          !logic ().m_sand.active && !rest.on_seat () &&
                          !rest.on_hammock ();
        greetings = m_company.high_fives (
          frame, ground, free ? &*actors.walker : nullptr, style, carrying);
        if (const auto& step = m_boarding.figure) {
          cast_rider_shadow (r, time, actors.fleet, step->machine, &*step);
        } else if (const auto driven = driven_machine (actors.active_mode)) {
          cast_rider_shadow (r, time, actors.fleet, *driven);
        } else if (logic ().m_sand.digger.riding && m_places.riga.kalna) {
          const auto& tray = logic ().m_sand;
          const auto& k = *m_places.riga.kalna;
          figure::cast_shadow (
            r, sand::rider (tray, k), sand::seat (tray, k).at, time);
        } else if (actors.walker && !logic ().m_sand.active) {
          const figure::ScopedGarments clothing (
            0,
            time,
            actors.walker->position,
            actors.walker->swimming,
            !actors.preview_time &&
              (logic ().m_sauna.under_roof || logic ().m_riga.in_hot_room),
            false);
          const auto pour = sauna_performance (
            m_places.sauna, logic ().m_sauna, actors.walker, places_period ());
          if (const auto hands = riga::handling (
                logic (), m_places.riga, world_ground (), actors, time))
            figure::cast_shadow (r, hands->body, actors.walker->position, time);
          else
            cast_player_shadow (r,
                                time,
                                world_ground (),
                                *actors.walker,
                                carrying,
                                rest,
                                pour ? &*pour : nullptr,
                                greetings.pose (0));
        }
      }
      knivsta_walk (actors,
                    world_ground (),
                    [&] (const auto& w, const auto& style, auto slot) {
                      const auto time = frame.environment.time;
                      const figure::ScopedAvatar guard (&style);
                      const figure::ScopedGarments clothing (
                        slot, time, w.position, false, false, false);
                      cast_player_shadow (
                        r, time, world_ground (), w, false, {});
                    });
      m_company.cast_shadows (
        r, m_caster_dl, cascade, frame, ground, greetings);
      r.end_shadow_casters ();
    }

    void MoppeGame::draw_world_layers (render::Renderer& r,
                                       const FrameView& frame) {
      const FrameVisibility& visibility = frame.visibility;
      if (!logic ().m_on_moon) {
        m_signs.settle (
          r,
          m_heads_up.hud.font (),
          m_sign_names,
          [this] (const plan_position_t& at) {
            return generated_world ().road_surface ().ground (
              at, world_ground ().elevation (at));
          },
          m_fine_terrain ? m_fine_terrain->revision () : 0);
        settle_signposts ();
      }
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
        sky.time = frame.environment.time;
        sky.sun_height = frame.lighting.sun_height;
        sky.cloudiness = quantity_cast<proportion> (frame.lighting.cloudiness);
        sky.sun_dir = frame.lighting.sun_direction;
        sky.fog_color = frame.lighting.fog_color;
        r.draw_sky (sky);
      }

      if (logic ().m_on_moon) {
        m_lunar_realm.draw (r, frame.camera.position, frame.environment.time);
        return;
      }

      // Keep all opaque world geometry together before sky and blended
      // sward so hardware HSR and early-Z reject occluded terrain, sky,
      // and sward fragments behind boulders, forest crowns, and actors.
      // Fill depth from nearby vaults before shading the hillside above
      // them. Portal cutouts in that hillside need fragment tests.
      m_tunnels.draw (r, frame.camera.position);
      m_places.cliffs.draw (r, frame.camera.position);
      m_places.orchard.draw (r, frame.camera.position);
      m_places.railway.draw (r,
                             m_places.rail,
                             m_places.lift,
                             rail_frame_time (),
                             m_sky.sky ().clock,
                             frame.camera.position);
      m_terrain.render (r,
                        frame.camera.position,
                        frame.camera.projection * frame.camera.view,
                        frame.terrain_distance);
      m_bridges.draw (r, frame.camera.position);
      m_places.city.draw (
        r, frame.camera.position, m_phone.preview (logic ().m_city_style));
      m_boulders.draw (r);
      m_mushrooms.draw (r, frame.camera.position);
      m_forest.draw (r);
    }

    void MoppeGame::draw_actor_layers (render::Renderer& r,
                                       const FrameView& frame) {
      // The world draw list, in the GL build's draw order.
      m_world_dl.clear (frame.camera.position);
      if (m_customizer.snow_scene ())
        m_customizer.draw_presents (m_world_dl.next (),
                                    logic ().m_customization.avatar.scale (),
                                    world_ground ());
      if (frame.actors.plank) {
        const auto rest = logic ().m_shore_repair.resting ();
        draw_plank (m_world_dl.next (),
                    *m_places.shore->jetty,
                    m_places.landscape.pier_timber (),
                    *frame.actors.plank,
                    rest && rest->fastened,
                    logic ().m_shore_repair.place ==
                          ShoreRepair::Place::aboard &&
                        logic ().m_shore_repair.age >= WalkerPose::pick_time
                      ? &session ().boat ()
                      : nullptr);
      }
      const auto& firefighting = session ().firefighting ();
      const FrameActors& actors = frame.actors;
      const auto local_avatar =
        actors.preview_time.has_value ()
          ? m_customizer.preview_style (logic ().m_customization.avatar)
          : in_bath (m_company.dressed (logic ().worn_avatar ()),
                     logic ().m_riga.in_hot_room);

      if (logic ().m_on_moon) {
        const bool helmet = actors.helmet_camera;
        const figure::ScopedStream stream (r, 0, frame.environment.time);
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
        draw_nasa_shuttle_only (
          { .r = r,
            .dl = m_world_dl.next (),
            .time = frame.environment.time,
            .blob = &m_blob,
            .surface = &m_lunar_realm.surface (),
            .equip = &logic ().m_equip,
            .vehicle_style = &logic ().m_customization.vehicle },
          actors.fleet,
          riders,
          0);
        const auto& patrol = logic ().m_patrol;
        if (actors.walker && patrol.awake) {
          auto& dl = m_world_dl.next ();
          const auto mm = .001f * u::m;
          auto box =
            [&] (int x, int y, int z, int w, int h, int d, DisplayColor c) {
              mesh_primitives::emit_box (dl,
                                         (x - w / 2) * mm,
                                         y * mm,
                                         (z - d / 2) * mm,
                                         (x + w / 2) * mm,
                                         (y + h) * mm,
                                         (z + d / 2) * mm,
                                         c);
            };
          for (const auto& scout : patrol.scouts)
            if (scout.armour) {
              render::DrawList::Object alien (dl);
              dl.translate (scout.at);
              const auto d = position_value (session ().walker ().position ()) -
                             position_value (scout.at);
              dl.rotate (libm::atan2 (d[0], d[2]), 0, 1, 0);
              dl.lit (false);
              constexpr DisplayColor green { .38f, 1.3f, .21f },
                violet { .46f, .14f, .92f }, ink { .04f, .02f, .13f },
                cyan { .2f, 2.f, 3.f };
              box (0, 480, 0, 800, 540, 540, violet);
              box (0, 980, 0, 1040, 480, 620, green);
              box (0, 1460, 0, 720, 120, 420, green);
              box (0,
                   690,
                   280,
                   470,
                   90,
                   40,
                   scout.armour == 2 ? cyan : DisplayColor { 3, .2f, .05f });
              for (int s : { -1, 1 }) {
                box (s * 243, 1110, 310, 230, 260, 90, ink);
                box (s * 225, 1260, 360, 68, 65, 20, cyan);
                box (s * 385, 1440, 0, 55, 320, 55, green);
                box (s * 385, 1720, 0, 128, 128, 128, cyan);
                box (s * 470, 660, 100, 160, 240, 600, green);
                box (s * 210, 300, 0, 240, 190, 340, ink);
                box (s * 210, 180, 0, 120, 120, 190, cyan);
              }
            }
          if (patrol.cooldown > .16f * u::s) {
            const auto from =
              session ().walker ().position () +
              as_move (along (mesh_primitives::world_up, 1.22f * u::m));
            for (int i = 1; i <= 38; i++) {
              render::DrawList::Object pulse (dl);
              dl.translate (from + (patrol.target +
                                    as_move (along (mesh_primitives::world_up,
                                                    1.f * u::m)) -
                                    from) *
                                     (i / 38.f));
              box (0, 0, 0, 100, 100, 100, { .1f, 3.f, 4.f });
            }
          }
        }
        const bool moon_pointing =
          actors.walker && (actors.walker->point_hand[0] > proportion_t {} ||
                            actors.walker->point_hand[1] > proportion_t {});
        if (actors.walker && (!helmet || moon_pointing)) {
          render_walker (
            m_world_dl.next (),
            *actors.walker,
            frame.environment.time,
            {},
            m_company.outfit,
            { &m_lunar_realm.surface (), &m_lunar_realm.trunks () },
            &m_blob);
        }
        if (actors.pogo) {
          m_blob.draw (m_world_dl.next (),
                       m_lunar_realm.surface (),
                       actors.pogo->position +
                         quantity_cast<isq::position_vector> (
                           displacement (Vec3 (0, 0.5f, 0))),
                       0.85f * u::m);
          render_pogo (m_world_dl.next (),
                       *actors.pogo,
                       frame.environment.time,
                       m_company.outfit,
                       true);
        }
        r.draw_list (m_world_dl.list (), 0x0001);
        return;
      }

      if (logic ().m_cable.line.outing)
        draw_cable (r, frame.camera.position, false);
      // Soft blob shadows under the movers.
      draw_home_base_marker (m_world_dl.next ());
      draw_range_props (m_world_dl.next (),
                        m_heads_up.gallery,
                        frame.camera.position,
                        places_period (),
                        r);
      if (m_heads_up.gallery.active && !m_company.watching)
        draw_range_weapon (m_world_dl.next (),
                           m_heads_up.gallery,
                           pointing_detail::Lens (frame.camera, r));
      m_signs.draw (r, frame.camera);

      // In first person the driver sees their own hands and knees.
      // On foot the camera can swing through the whole body.
      const bool helmet = actors.helmet_camera;
      FleetRiders riders {};
      if (const auto& step = m_boarding.figure) {
        Riders& who = riders[static_cast<std::size_t> (step->machine)];
        who.boarding = &*step;
        who.driver = m_company.outfit;
      } else if (const auto driven = driven_machine (actors.active_mode)) {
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
          who.passenger_headless =
            m_company.watching == peer.player && peer.snapshot->camera.helmet;
        }
      }

      const Basket& basket = logic ().m_basket;
      m_basket_contents.clear ();
      for (std::size_t i = basket.used; i < basket.picked.size (); ++i)
        if (m_mushrooms.has_site (basket.picked[i]))
          m_basket_contents.push_back (m_mushrooms.site (basket.picked[i]));
      if (!actors.preview_time && !m_basket_contents.empty () &&
          logic ().m_riga.in_hot_room && m_places.riga.fukusima) {
        const auto& cabin = m_places.riga.fukusima->sauna;
        const auto by_door =
          cabin.world (displacement (Vec3 (7.41f, .18f, -1.86f)));
        render_basket_set_down (m_world_dl.next (),
                                terrain::nearest_image (by_door,
                                                        frame.camera.position,
                                                        places_period ()),
                                cabin.forward,
                                m_basket_contents);
        m_basket_contents.clear ();
      }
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
      const auto pour = sauna_performance (
        m_places.sauna, logic ().m_sauna, actors.walker, places_period ());
      const auto hands = riga::handling (logic (),
                                         m_places.riga,
                                         world_ground (),
                                         actors,
                                         frame.environment.time);
      std::optional<WalkerPose> seated;
      std::optional<AvatarSkeleton> rider;
      const auto& sand_box = logic ().m_sand;
      if (const auto& k = m_places.riga.kalna;
          k && sand_box.digger.riding && !sand_box.country.visitor) {
        const auto saddle = sand::seat (logic ().m_sand, *k);
        seated =
          WalkerPose { .position = saddle.at, .heading = saddle.forward };
        rider = sand::rider (logic ().m_sand, *k);
      } else if (k && sand_box.crew.catching) {
        RigaFrame place;
        rider = sand::detail::catcher (sand_box, *k, place);
        seated = WalkerPose { .position = place.at, .heading = place.forward };
      }
      for (const auto& item : session ().gear)
        if (!item.packed () &&
            (item.centre () - frame.camera.position).magnitude () < 80.f * u::m)
          item.draw (m_world_dl.next ());
      const bool pointing_hand =
        actors.walker && (actors.walker->point_hand[0] > proportion_t {} ||
                          actors.walker->point_hand[1] > proportion_t {});
      PlayerRenderState local_player {
        .owner_slot = 0,
        .outfit = m_company.outfit,
        .avatar_style = &local_avatar,
        .vehicle_style = &logic ().m_customization.vehicle,
        .headless = !seated && (helmet || over_pan),
        .hide_walker =
          !seated && ((helmet && !over_pan && !pointing_hand) || in_the_way),
        .indoors = !actors.preview_time &&
                   (logic ().m_sauna.under_roof || logic ().m_riga.in_hot_room),
        .fleet = &actors.fleet,
        .riders = riders,
        .equip = &logic ().m_equip,
        .timber = &logic ().m_equip.harvester,
        .helm_rod = actors.helm_rod,
        .sling = actors.sling,
        .heli_bucket = &firefighting.heli_bucket,
        .fire_hose = &firefighting.fire_hose,
        .fire_hose_spraying = logic ().m_fire_hose_spraying,
        .rest = player_rest (
          logic (), m_places.layout.market.get (), places_period ()),
        .hot_stones = camp.hot_stones,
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
        .walker = sand_box.country.visitor              ? nullptr
                  : seated                              ? &*seated
                  : actors.walker && !m_boarding.figure ? &*actors.walker
                                                        : nullptr,
        .performance = pour ? &*pour : nullptr,
        .basket = m_basket_contents,
        .pick_base =
          actors.walker
            ? pick_origin (m_mushrooms, *actors.walker, basket.picked)
            : std::nullopt,
        .glider = actors.glider ? &*actors.glider : nullptr,
        .pogo = actors.pogo ? &*actors.pogo : nullptr,
        .parachute = actors.parachute ? &*actors.parachute : nullptr,
        .posed = rider   ? &*rider
                 : hands ? &hands->body
                         : nullptr,
      };
      const bool free = !local_player.posed && !local_player.hide_walker &&
                        !local_player.rest.on_seat () &&
                        !local_player.rest.on_hammock () &&
                        !(pour && pour->handling ());
      const auto greetings =
        m_company.high_fives (frame,
                              world_ground (),
                              free ? local_player.walker : nullptr,
                              local_avatar,
                              !local_player.basket.empty ());
      if (free)
        local_player.posed = greetings.pose (0);
      draw_player (r,
                   m_world_dl.next (),
                   actors.preview_time.value_or (frame.environment.time),
                   m_blob,
                   surface (),
                   world_ground (),
                   local_player);
      knivsta_walk (actors,
                    world_ground (),
                    [&] (const auto& w, const auto& style, auto slot) {
                      draw_player (r,
                                   m_world_dl.next (),
                                   frame.environment.time,
                                   m_blob,
                                   surface (),
                                   world_ground (),
                                   { .owner_slot = slot,
                                     .avatar_style = &style,
                                     .walker = &w });
                    });
      if (hands && !local_player.hide_walker && local_player.walker)
        riga::props (m_world_dl.next (), local_player.walker->position, *hands);

      m_places.draw (r, m_world_dl.next (), frame, logic ());
      m_places.city.draw_streets (
        r,
        m_world_dl.next (),
        world_ground (),
        logic ().m_doing == Doing::on_foot () ? &session ().walker () : nullptr,
        frame.camera.position,
        frame.environment.time);
      if (const auto& day = m_places.layout.market;
          day && day->has_visitors ()) {
        m_bus_riders.clear ();
        if (actors.active_mode == Doing::on_market_run ())
          m_bus_riders.push_back ({ .bus = logic ().m_bus,
                                    .outfit = m_company.outfit,
                                    .avatar = &local_avatar,
                                    .headless = helmet,
                                    .body = logic ().m_body.pose () });
        for (const RemotePeer& peer : m_company.peers)
          if (peer.snapshot && peer.snapshot->mode == Doing::on_market_run ())
            m_bus_riders.push_back ({ .bus = peer.snapshot->bus,
                                      .outfit = peer.outfit,
                                      .avatar = peer.avatar () });
        market::draw_visits (r,
                             m_world_dl.next (),
                             *day,
                             logic ().m_hospitality,
                             frame.actors,
                             world_ground (),
                             bus_time (logic ()),
                             frame.camera.position,
                             &m_blob,
                             false,
                             m_bus_riders);
      }
      riga::furnishings (m_world_dl.next (),
                         logic (),
                         m_places.riga,
                         places_period (),
                         m_company.snapshots ());
      if (const auto& plot = m_places.riga.kalna;
          plot && plot->water.installed ())
        irrigation::draw (m_world_dl.next (),
                          logic ().m_riga.water,
                          plot->water,
                          frame.camera.position,
                          places_period ());
      if (const auto& plot = m_places.riga.kalna;
          plot && (logic ().m_sand.active ||
                   plot->sand.local (frame.camera.position, places_period ())
                       .magnitude () < 42.f * u::m))
        sand::draw (m_world_dl.next (),
                    logic ().m_sand,
                    *plot,
                    places_period (),
                    false,
                    &r);
      if (const auto& p = logic ().m_sand.country;
          p.active && m_places.riga.kalna) {
        const auto tray = sand::frame (*m_places.riga.kalna);
        const auto bike = [&] (const country::Bike& b, int slot) {
          const auto a = country::angle (b.x);
          const auto lane = slot == 1 ? -1 : slot == 2 ? 1 : 0;
          const auto at =
            sand::detail::swing (a, country::radius + lane * 38 * country::mm);
          const auto tangent =
            direction_value (tray.across ()) * libm::sin (a) -
            direction_value (tray.forward) * libm::cos (a);
          VehiclePose pose;
          constexpr auto tyre = 11 * country::mm;
          constexpr auto scale = 60.f / 1792.f;
          // The tyre contact line stays put while the chassis moves on
          // its springs. The rider's existing leg and arm IK follows it.
          const auto gap = b.y - country::height (p.course, b.x);
          const auto lift =
            b.aboard ? 0.f
                     : smoothstep (0.f, 14.f, scalar_value (gap / country::mm));
          const bool local = &b == &p.bike;
          const auto stroke =
            local ? scalar_value (p.preload / country::pump) : 0.f;
          const auto press = std::sin (PI * stroke);
          const auto t = seconds_value (p.landed);
          const auto soak = local && t < .19f ? 1.65f * std::sin (t * 33.f) *
                                                  std::exp (-12.f * t)
                                              : 0.f;
          const auto load =
            stroke > 0.f ? press : soak * p.impact.numerical_value_in (one);
          const auto travel = (.057f * lift - .104f * load) * u::m;
          pose.front_wheel_drop = pose.rear_wheel_drop = travel;
          pose.rider_lean =
            (.36f * press - .23f * lift - .15f * soak) * control_signal[one];
          pose.rider_tension = std::clamp (load, 0.f, 1.f) * proportion[one];
          pose.position = tray.world (displacement (
            x_of (at),
            country::chassis (p.course, b) + tyre + travel * scale,
            z_of (at)));
          pose.render_orientation = unit_direction (
            tangent * libm::cos (b.tilt) + Vec3 (0, libm::sin (b.tilt), 0));
          pose.wheel_spin = scalar_value (b.x / tyre) * u::rad;
          auto& dl = m_world_dl.next ();
          const render::DrawList::Object object (dl);
          const render::ModelScale tiny (pose.position,
                                         scale * scale_factor[one]);
          tiny.apply (dl);
          const figure::ScopedStream rider (
            r, 0x4b350000u + slot, frame.environment.time);
          render_vehicle (r,
                          dl,
                          pose,
                          true,
                          0x4b350000ULL + 64 * slot,
                          static_cast<Outfit> (slot + 1),
                          false,
                          frame.environment.time,
                          p.wide || p.driving ? BikeVariant::MiniatureFar
                                              : BikeVariant::Miniature);
        };
        if (!p.driving)
          bike (p.bike, 0);
        for (int i = 0; i < p.count; ++i)
          bike (p.friends[i], p.driving && p.count == 1 ? 0 : i + 1);
      }
      m_places.draw_sauna (
        r, frame, m_company.sauna_cast.scene (logic ().m_sauna), false);
      const auto& garage = m_places.base.vehicle_garage;
      if (garage.valid &&
          length (terrain::torus_offset (plan (garage.at),
                                         plan (frame.camera.position),
                                         m_places.base.period)) < 48.f * u::m) {
        draw_collection (
          { .r = r, .dl = m_world_dl.next (), .time = frame.environment.time },
          terrain::nearest_image (
            garage.at, frame.camera.position, places_period ()),
          garage.forward,
          session ().badges ());
        m_places.base_landscape.instruments.draw (r,
                                                  frame.camera.position,
                                                  m_heads_up.hud.font (),
                                                  m_terminal,
                                                  terminal_context ());
      }
      m_places.base_landscape.draw_dynamic (
        m_world_dl.next (),
        frame.camera.position,
        frame.garage_door_open,
        WildfireSystem::wind_direction (frame.environment.time),
        frame.environment.time,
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
                                  .headless = helmet,
                                  .body = logic ().m_body.pose () });
      for (const RemotePeer& peer : m_company.peers) {
        if (peer.snapshot && peer.snapshot->mode == Doing::on_the_bus ())
          m_bus_riders.push_back ({ .bus = peer.snapshot->bus,
                                    .seat = peer.snapshot->bus_seat,
                                    .outfit = peer.outfit,
                                    .avatar = peer.avatar () });
      }
      m_places.lift.draw_company (m_world_dl.next (),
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
      const auto ground = world_ground ();
      if (m_run && length (plan (frame.camera.position) -
                           plan (m_run->site.at)) < 190.f * u::m)
        m_run->draw (r, m_world_dl.next (), frame.camera.position);
      sky::draw (m_world_dl.next (),
                 logic ().m_flocks,
                 frame.camera,
                 places_period (),
                 bus_time (logic ()),
                 &ground,
                 [&] (position_t at) {
                   return water_surface_at (world (),
                                            surface (),
                                            generated_world ().water_view (),
                                            at,
                                            frame.at);
                 });
      render_animals (r,
                      session ().animals ().animals (),
                      m_places.animal_floor (ground),
                      frame.camera.position,
                      frame.camera.frame_forward,
                      frame.environment.time,
                      450.0f * u::m,
                      places_period (),
                      0x200000);
      render_birds (r,
                    session ().hens ().birds (),
                    frame.camera.position,
                    frame.camera.frame_forward,
                    frame.environment.time,
                    90.0f * u::m,
                    m_places.layout.period,
                    0x300000);
      draw_nest_eggs (m_world_dl.next (),
                      m_places.nests,
                      logic ().m_nests,
                      frame.camera.position,
                      m_places.layout.period);
      if (m_air_mail)
        m_air_mail->draw (
          { .r = r, .dl = m_world_dl.next (), .time = m_air_mail->time });
      m_company.draw (r,
                      m_world_dl.next (),
                      frame.environment.time,
                      logic (),
                      m_places.riga.kalna ? &*m_places.riga.kalna : nullptr,
                      m_mushrooms,
                      m_blob,
                      surface (),
                      world_ground (),
                      greetings);
      firefighting.wildfire.draw_char_and_embers (m_world_dl.next (),
                                                  frame.camera.position,
                                                  frame.environment.time,
                                                  places_period ());

      r.draw_list (m_world_dl.list (), 0x0001);
    }

    void MoppeGame::draw_sky_and_undergrowth (render::Renderer& r,
                                              const FrameView& frame) {
      const FrameVisibility& visibility = frame.visibility;
      // Sky after all opaque world and actor geometry so depth testing and
      // TBDR HSR skip clouds behind terrain, trees, boulders, and buildings.
      if (visibility.sky_after_terrain) {
        render::SkyParams sky;
        sky.time = frame.environment.time;
        sky.sun_height = frame.lighting.sun_height;
        sky.cloudiness = quantity_cast<proportion> (frame.lighting.cloudiness);
        sky.sun_dir = frame.lighting.sun_direction;
        sky.fog_color = frame.lighting.fog_color;
        r.draw_sky (sky);
      }

      // Undergrowth (blended sward canopy + grass blades) after all opaque
      // blockers so sward neither flushes TBDR HSR for trees/actors nor
      // shades pixels behind them.
      if (visibility.undergrowth)
        r.draw_undergrowth ();
    }

    render::UndergrowthParams
    MoppeGame::undergrowth_for (const FrameView& frame) {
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
        case Doing::Way::market:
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
        .time = frame.environment.time,
        .cloud_cover = quantity_cast<proportion> (frame.lighting.cloudiness),
        .reach = 64.0f * u::m,
        .interaction_position = frame.hud.subject_position,
        .interaction_radius = interaction_radius
      };
      const auto eye = plan (frame.camera.position);
      GrassFloors floors (
        undergrowth, frame.camera.position, m_places.layout.period);
      if (m_run && length (eye - plan (m_run->site.at)) < 190.f * u::m) {
        // The two straights and the chord of the bend cover the timber.
        // Allow for the curve bowing a metre either side of its chord.
        const auto clear = [&] (meters_t a, meters_t b, meters_t width) {
          const auto point = [&] (meters_t z) {
            return m_run->site.world (
              displacement (Toboggan::line (z), m_run->deck (z), z));
          };
          const auto from = point (a), to = point (b);
          floors.add (from + (to - from) / 2.f,
                      direction_of (to - from),
                      width,
                      length (plan (to) - plan (from)) / 2 + 1.f * u::m,
                      .45f * u::m);
        };
        clear (Toboggan::start, Toboggan::bend, 2.2f * u::m);
        clear (Toboggan::bend, -20.f * u::m, 3.3f * u::m);
        clear (-20.f * u::m, {}, 2.2f * u::m);
      }
      if (const auto& hut = m_places.sauna) {
        // A woodland sauna has a tended yard where the jetty would be.
        // Leave the short meadow intact, but keep the tall hazel stools
        // out of the sightline between the approach and the door.
        const auto yard = (hut->waterside ? 2.4f : 12.f) * u::m;
        floors.add (
          hut->world (displacement (1.08f * u::m, meters_t {}, meters_t {})),
          hut->forward,
          3.74f * u::m,
          2.8f * u::m,
          yard,
          .825f * u::m);
        floors.add (
          hut->world (displacement (-2.55f * u::m, meters_t {}, 2.96f * u::m)),
          hut->forward,
          2.15f * u::m,
          1.13f * u::m,
          yard);
        if (hut->landing > meters_t {})
          floors.add (hut->world (displacement (sauna_layout::landing_x,
                                                meters_t {},
                                                sauna_layout::deck_end +
                                                  .5f * hut->landing)),
                      hut->forward,
                      .82f * u::m,
                      .5f * hut->landing);
      }
      // Short turf around the activity areas, bare soil under floors.
      // Leave wild plants in the gaps and beyond the garden fence.
      const auto tend =
        [&] (const RigaFrame& site, int x, int z, int w, int d, int margin) {
          constexpr auto mm = .001f * u::m;
          floors.add (site.world (displacement (x * mm, {}, z * mm)),
                      site.forward,
                      w * mm / 2,
                      d * mm / 2,
                      margin * mm);
        };
      if (const auto& s = m_places.riga.fukusima) {
        tend (s->sauna, 4640, -3316, 16600, 6990, 9800);
        tend (s->container, 0, 1717, 6820, 5980, 3810);
        tend (s->bus, 2440, 0, 10640, 6190, 4500);
        tend (s->bar, 0, 1880, 6420, 3810, 5390);
        tend (s->fire, 0, 0, 2010, 2100, 4120);
        tend (s->treehouse, -900, 0, 7900, 5730, 5600);
        if (s->waterfront) {
          const auto run = length (plan (s->boardwalk.at) - plan (s->steps.at));
          floors.add (s->steps.world (displacement ({}, {}, run * .5f)),
                      s->steps.forward,
                      1.28f * u::m,
                      run * .5f,
                      1.f * u::m);
        }
      }
      if (const auto& s = m_places.riga.hola) {
        if (const auto& t = s->terraces) {
          tend (s->plot, 4300, 4500, 35000, 9600, 1500);
          tend (s->plot, -5000, -5500, 12000, 11600, 1200);
          tend (t->lodge, -5500, 14600, 15400, 11000, 1200);
          for (std::size_t i = 0; i < t->rooms.size (); ++i) {
            const auto& f = t->rooms[i];
            const auto r = hola::tents[i].radius * hola::mm;
            floors.add (f.at, f.forward, r, r, 1.5f * u::m);
          }
          if (!t->pier.empty ()) {
            const auto half =
              length (plan (t->pier.back ()) - plan (t->pier.front ())) / 2;
            floors.add (t->pier.front (),
                        s->facing,
                        1.15f * u::m,
                        half,
                        .3f * u::m,
                        half);
          }
        } else
          tend (s->plot, 0, 0, 50000, 40000, 2500);
      }
      if (const auto& s = m_places.riga.kalna) {
        tend (s->house, 0, 0, 7240, 11900, 15000);
        tend (yard::room (*s, yard::store), 0, 674, 6210, 4900, 12600);
        tend (s->picnic, 0, 0, 2890, 2220, 14800);
        // The sandbox, steps and playhouse share one bare play area.
        // Leave 30 cm around the rim for stems swaying in the wind.
        tend (sand::frame (*s), -280, -1570, 3430, 5790, 14800);
        tend (s->tunnel, 0, 0, 3210, 2130, 10400);
        tend (s->beds, -730, 1240, 2430, 3650, 17700);
        if (s->water.installed ()) {
          // Keep the low service lid and the fittings visible from
          // the street without flattening the rest of the verge.
          tend (s->water.well, 0, 220, 1410, 1700, 4070);
          tend (s->water.table, 0, 277, 2060, 1630, 6300);
        }
      }
      const auto stations = m_places.rail.stops ();
      for (std::size_t i = 0; i < stations.size (); ++i) {
        const auto& stop = stations[i];
        const bool city = i % 2 == 0;
        floors.add (m_places.rail.point (stop.along),
                    stop.forward,
                    (city ? 145.0f : 11.0f) * u::m,
                    (city ? 155.0f : 26.0f) * u::m);
      }
      for (const Farm& farm : m_places.layout.farms)
        for (const Building& b : farm.buildings) {
          if (farm.ruined || b.kind == Building::Kind::mill)
            continue;
          if (b.kind == Building::Kind::barn)
            floors.add (b.at,
                        b.forward,
                        6.15f * u::m,
                        5.1f * u::m,
                        (farm.kept ? 9.0f : 0.0f) * u::m,
                        .95f * u::m);
          else
            floors.add (b.at, b.forward, 3.75f * u::m, 2.75f * u::m);
        }
      if (m_places.base.garage.valid)
        floors.add (m_places.base.garage.at,
                    m_places.base.garage.forward,
                    garage_half_width + 0.5f * u::m,
                    garage_half_depth + 3.8f * u::m,
                    7.5f * u::m,
                    .95f * u::m);
      if (m_places.base.house.valid)
        floors.add (m_places.base.house.building.at,
                    m_places.base.house.building.forward,
                    3.75f * u::m,
                    2.75f * u::m);
      if (m_places.base.helipad.valid)
        floors.add (m_places.base.helipad.at,
                    m_places.base.helipad.forward,
                    m_places.base.helipad.radius + 0.4f * u::m,
                    m_places.base.helipad.radius + 0.4f * u::m);
      if (m_places.base.runway.valid) {
        const RunwayPlan& rw = m_places.base.runway;
        const position_t middle =
          rw.start + quantity_cast<isq::position_vector> (
                       along (rw.forward, rw.length / 2));
        floors.add (
          middle, rw.forward, rw.half_width + 0.7f * u::m, rw.length / 2);
      }
      if (m_places.base.vehicle_garage.valid) {
        const auto& vg = m_places.base.vehicle_garage;
        const auto f = direction_value (vg.forward);
        const auto side = unit_direction (Vec3 (f[2], 0.f, -f[0]));
        const auto centre = vg.at + quantity_cast<isq::position_vector> (
                                      along (side, garage_slab::centre_x));
        floors.add (centre,
                    vg.forward,
                    garage_slab::half_x + 1.f * u::m,
                    garage_slab::half_z + 1.f * u::m,
                    2.f * u::m,
                    garage_slab::centre_z);
      }
      if (m_places.base.launch_site.valid) {
        const auto& ls = m_places.base.launch_site;
        floors.add (ls.at,
                    ls.forward,
                    ls.half_extent + 0.8f * u::m,
                    ls.half_extent + 0.8f * u::m);
      }
      if (m_places.base.nasa_site.valid) {
        const auto& ns = m_places.base.nasa_site;
        floors.add (ns.at,
                    ns.forward,
                    ns.half_extent + 0.8f * u::m,
                    ns.half_extent + 0.8f * u::m,
                    1.8f * u::m);
      }
      for (const auto& prop : m_places.convivial.props)
        if (prop.kind == ConvivialPropKind::Garden)
          floors.add (
            prop.at, prop.forward, 3.55f * u::m, 3.55f * u::m, 0.35f * u::m);
      if (const auto& bench = m_places.layout.tree_bench) {
        const auto fringe = bench->outer () + .24f * u::m;
        floors.add (bench->root, bench->opening, fringe, fringe, .44f * u::m);
      }
      if (m_places.shore) {
        // The same analytic floor distance keeps reeds off the deck
        // and leaves a trodden fringe at the foot of the bench.
        const auto& seat = m_places.convivial.props[m_places.shore->seat];
        floors.add (seat.at,
                    seat.forward,
                    1.28f * u::m,
                    .62f * u::m,
                    1.3f * u::m,
                    .22f * u::m);
      }
      // Allow for each rowboat's small swing on its painter.
      for (const auto& boat : m_places.landscape.moored_boats ())
        floors.add (
          boat.origin, boat.out, 1.02f * u::m, 2.26f * u::m, .18f * u::m);
      for (const auto& j : m_places.layout.stages)
        if (j.fitted)
          floors.add (j.root,
                      j.out,
                      j.half_width + .38f * u::m,
                      j.length / 2 + .4f * u::m,
                      .7f * u::m,
                      j.length / 2);
      if (const auto& yard = m_places.layout.boatyard) {
        const auto& j = yard->jetty;
        if (const auto& roof = yard->workshop)
          floors.add (j.root,
                      j.out,
                      roof->span / 2 + .26f * u::m,
                      (roof->front - roof->back ()) / 2 + .36f * u::m,
                      .58f * u::m,
                      (roof->front + roof->back ()) / 2);
      }
      if (const auto& day = m_places.layout.market) {
        for (const auto& pair : day->neighbours)
          if (const auto& seat = pair.bench)
            floors.add (seat->at,
                        seat->forward,
                        1.18f * u::m,
                        .731f * u::m,
                        .41f * u::m,
                        .21f * u::m);
        for (const auto& h : day->halls) {
          if (const auto& a = h.arcade)
            for (const auto& k : a->bents)
              floors.add (k.frame.at,
                          k.frame.forward,
                          k.half_span + .19f * u::m,
                          1.41f * u::m,
                          .63f * u::m);
          const auto& b = h.bay;
          const auto floor =
            h.frame.world (displacement ({}, b.bench.top - .865f * u::m, {}));
          floors.add (floor,
                      h.frame.forward,
                      b.span / 2 + .26f * u::m,
                      (b.front - b.back ()) / 2 + .36f * u::m,
                      .74f * u::m,
                      (b.front + b.back ()) / 2);
        }
      }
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
      return undergrowth;
    }

    namespace {
      // Fieldstone plinths can be half buried on one side and fully
      // exposed on the other. Use their real plan and sample the height
      // of the receiving pixel, so the shade follows the slope.
      void nearby_footings (render::OpaqueLighting& ao,
                            const position_t& eye,
                            const PlacesPlan& places,
                            const TrailheadBasePlan& base) {
        const auto add = [&] (const position_t& at,
                              const direction_t& forward,
                              meters_t hw,
                              meters_t hd,
                              proportion_t shade) {
          constexpr meters_t reach = 58.f * u::m;
          const auto offset =
            terrain::torus_offset (plan (eye), plan (at), places.period);
          const displacement_t centre =
            displacement (x_of (offset), y_of (at) - y_of (eye), z_of (offset));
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
    }

    void MoppeGame::light_opaque_scene (render::Renderer& r,
                                        const FrameView& frame) {
      // Ambient occlusion runs on the opaque scene before translucent
      // water, glass, wakes, glows, and rain blend over it, so background
      // depth creases never darken translucent surfaces in front of them.
      if (frame.visibility.underwater)
        return;
      render::OpaqueLighting lighting {
        .near_plane = frame.camera.near_plane,
        .far_plane = frame.camera.far_plane,
        .use_terrain = !logic ().m_on_moon,
      };
      if (lighting.use_terrain)
        nearby_footings (
          lighting, frame.camera.position, m_places.layout, m_places.base);
      r.light_opaque_scene (lighting);
    }

    void MoppeGame::draw_actor_glows (render::Renderer& r,
                                      const FrameView& frame) {
      if (logic ().m_on_moon) {
        m_lunar_realm.draw_glows (
          r, frame.camera.position, frame.environment.time);
        render_nasa_shuttle_glows (r,
                                   frame.actors.fleet.nasa_shuttle,
                                   logic ().m_equip.nasa_shuttle,
                                   frame.camera.position,
                                   frame.environment.time);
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
                                          frame.environment.time,
                                          frame.base_alarm_active,
                                          radar_visual_state ());
      m_places.convivial_landscape.draw_glows (r,
                                               frame.camera.position,
                                               frame.lighting.daylight,
                                               frame.environment.time);
      m_places.landscape.draw_window_glows (r,
                                            frame.camera.position,
                                            frame.lighting.daylight,
                                            frame.environment.time);
      m_places.bus_view.draw_glows (r,
                                    frame.camera.position,
                                    frame.lighting.daylight,
                                    frame.environment.time);
      m_bridges.draw_glows (r,
                            frame.camera.position,
                            frame.lighting.daylight,
                            frame.environment.time);
      m_tunnels.draw_glows (r,
                            frame.camera.position,
                            frame.lighting.daylight,
                            frame.environment.time);
      m_places.railway.draw_glows (r,
                                   frame.camera.position,
                                   places_period (),
                                   frame.lighting.daylight,
                                   frame.environment.time);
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
          draw_ice_trail (m_world_dl.next (), trail, now);
          if (w && w->runners.skating () &&
              r.in_scene (w->position, 2.f * u::m))
            if (const auto level = mov::ice_height_at (surface (), w->position))
              draw_skate_shadow (m_world_dl.next (), *w, *level);
        };
        ice (logic ().m_ice_trail, actors.walker ? &*actors.walker : nullptr);
        for (const auto& peer : m_company.peers)
          ice (peer.ice_trail,
               peer.snapshot && peer.snapshot->walker ? &*peer.snapshot->walker
                                                      : nullptr);
        if (!m_world_dl.list ().empty ())
          r.draw_list (m_world_dl.list ());
      }

      if (visibility.vehicle_effects &&
          !session ().dust ().emissions ().empty ())
        draw_dust (r,
                   m_world_dl.next (),
                   session ().dust (),
                   frame.environment,
                   places_period ());

      if (const auto& car = logic ().m_cable; car.supper > seconds_t {}) {
        const auto pot = car.bottom + as_move (along (car.forward, 6.f * u::m));
        SpriteBatch steam (r, SpriteBatch::Kind::smoke, pot);
        for (int i = 0; i < 16; ++i) {
          const auto t =
            std::fmod (.45f * seconds_value (car.supper) + i / 16.f, 1.f);
          const auto curl =
            car.supper * (2.f * u::rad / u::s) - t * 7.f * u::rad;
          const auto drift =
            along (car.right, (.04f + .11f * t) * u::m * libm::sin (curl));
          mesh_primitives::emit_halo (
            steam.list (),
            frame.camera.position,
            pot +
              as_move (drift + displacement (Vec3 (0, 1.22f + .69f * t, 0))),
            (.075f + .12f * t) * u::m,
            { 1.f, .91f, .78f },
            .18f * (1.f - t) * proportion[one]);
        }
        steam.draw ();
      }

      // Additive glow after the solid list, water, and occlusion, so it
      // blends un-darkened over everything already drawn: exhaust and
      // jump-jet flames, fires, star halos, and scan overlays.
      m_places.landscape.draw_beacon_fires (r,
                                            frame.camera.position,
                                            logic ().m_beacon_burn,
                                            frame.lighting.daylight,
                                            frame.environment.time);
      if (const auto hearth =
            market::cooking_fire (m_places.layout.market.get (),
                                  logic ().m_hospitality,
                                  bus_time (logic ()),
                                  places_period (),
                                  frame.camera.position,
                                  [&] (plan_position_t p) {
                                    return y_of (world_ground ().on_ground (p));
                                  }))
        draw_fire (r,
                   hearth->at,
                   frame.camera.position,
                   hearth->burn,
                   frame.environment.time);
      riga::effects (r, frame, logic (), m_places.riga, places_period ());
      m_places.riga_landscape.glow (r, frame);
      if (logic ().m_burning > seconds_t {} &&
          logic ().m_doing == Doing::on_foot ())
        draw_fire (r,
                   session ().walker ().position (),
                   frame.camera.position,
                   std::min (1.f, seconds_value (logic ().m_burning) * 2.f) *
                     proportion[one],
                   frame.environment.time);
      const auto& firefighting = session ().firefighting ();
      draw_player_glows (
        r,
        frame,
        PlayerGlowState {
          .owner_slot = 0,
          .driven = driven_machine (actors.active_mode),
          .show_bike_flames =
            visibility.vehicle_effects &&
            !(helmet && actors.active_mode == Doing::driving (Machine::bike)),
          .fleet = &actors.fleet,
          .equip = &logic ().m_equip,
          .water_cannon = &firefighting.water_cannon,
          .heli_bucket = &firefighting.heli_bucket,
          .hearth_laid = hearth_laid (logic ().m_camp),
          .hearth = logic ().m_camp.hearth,
          .fire_burn = fire_burn (logic ().m_camp, logic ().m_total_time),
        });
      // The thrown water belongs to the hearth once released. Its plume
      // finishes even if the hiker has already left the seat.
      if (const auto& camp = logic ().m_camp; camp.steam_contact)
        draw_vapour (r,
                     Vapour::steam,
                     camp.hot_stones,
                     frame.camera.position,
                     WildfireSystem::wind_direction (frame.environment.time),
                     frame.lighting.daylight,
                     steam_age (camp, logic ().m_total_time));
      firefighting.wildfire.draw_flames_and_smoke (r, frame, places_period ());
      m_company.draw_glows (r, frame, visibility.vehicle_effects);
      if (visibility.star_effects)
        draw_stars (r, session ().stars (), frame.environment);
      if (scan_visible ())
        m_scan.glow (r,
                     logic ().m_total_time,
                     frame.camera.position,
                     world_ground (),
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
      const seconds_t time = frame.environment.time;
      const auto level = [&] (const position_t& at) {
        return water_surface_at (world (), surface (), sheets, at, frame.at);
      };
      m_world_dl.clear (frame.camera.position);
      sky::draw_wakes (m_world_dl.next (),
                       logic ().m_flocks,
                       frame.camera.position,
                       places_period (),
                       bus_time (logic ()),
                       level);
      const auto float_rings = [&] (const auto& actor) {
        const auto& rod = actor.walker ? actor.walker->rod : actor.helm_rod;
        if (!rod || !r.in_scene (rod->water, 1.f * u::m) ||
            (rod->water - frame.camera.position).magnitude () > 28.f * u::m)
          return;
        draw_fishing_rings (m_world_dl.next (), *rod, level (rod->water), time);
      };
      float_rings (frame.actors);
      for (const auto& peer : m_company.peers)
        if (peer.snapshot)
          float_rings (*peer.snapshot);
      if (!m_world_dl.list ().empty ())
        r.draw_list (m_world_dl.list ());
      m_wakes.draw (
        r,
        frame.actors.fleet.boat,
        frame.actors.fleet.jet_ski,
        m_places.lift.boat (
          m_places.rail, rail_frame_time (), frame.camera.position),
        m_company.snapshots (),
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

      if (!logic ().m_on_moon)
        draw_sauna_effects_layer (r, frame);
      // Sun shafts march the camera-local shadow map, so the beams carry
      // the same tree and terrain shapes as the ground shadows. Underwater
      // frames get their own grade instead. Both shade the jittered scene,
      // so they come before its reconstruction.
      const bool sun_up =
        direction_value (frame.lighting.sun_direction)[1] > 0.02f;
      if (!logic ().m_on_moon && !visibility.underwater &&
          (sun_up || !frame.lighting.lights.empty ())) {
        r.apply_light_shafts ({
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
          .near_plane = frame.camera.near_plane,
          .far_plane = frame.camera.far_plane,
        });

      // Reconstruction consumes the scene's colour, depth, and motion;
      // depth of field and motion blur operate on its full-size result.
      {
        MOPPE_PROFILE_ZONE ("frame.reconstruct");
        r.reconstruct_scene ();
      }
      if (visibility.depth_of_field)
        r.apply_depth_of_field ({
          .focus_distance = frame.depth_of_field.focus_distance,
          .max_blur = frame.depth_of_field.max_blur,
          .near_strength = frame.depth_of_field.near_strength,
          .far_strength = frame.depth_of_field.far_strength,
          .near_plane = frame.camera.near_plane,
          .far_plane = frame.camera.far_plane,
        });
      if (visibility.motion_blur)
        r.apply_motion_blur (frame.motion_blur_amount.numerical_value_in (one));
    }
  }
}
