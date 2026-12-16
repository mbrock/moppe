// The frame: render() in the pass order of the original GL build, the
// loading and game-over screens; the captures taken of it are
// frame_capture.hh's.

#include <moppe/game/game.hh>
#include <moppe/profile.hh>

namespace moppe {
  namespace game {
    std::uint64_t MoppeGame::upload_fine_terrain (render::Renderer& r,
                                                  bool prime) {
      if (!m_fine_terrain) {
        r.set_fine_terrain_window ({});
        return 0;
      }
      // Cover the central 3x3 immediately at spawn or after a cut. Stream
      // the rest without draining 64 tiles (~16 MiB) into one frame arena.
      using Cache = terrain::FineTerrainCache;
      const int budget = prime ? 9 : 4;
      Cache::ReadyTile tile;
      for (int i = 0; i < budget && m_fine_terrain->pop_ready_gpu_tile (tile);
           ++i)
        r.upload_fine_terrain_tile (tile.slot_x,
                                    tile.slot_z,
                                    static_cast<int> (Cache::tile_fine),
                                    *tile.heights);
      const auto window = m_fine_terrain->window_state ();
      r.set_fine_terrain_window ({
        .origin_tx = window.origin_tx,
        .origin_tz = window.origin_tz,
        .tile_coarse_cells = window.tile_coarse_cells,
        .window_side = window.window_side,
        .valid_mask = window.valid_mask,
      });
      return window.revision;
    }

    void MoppeGame::render (render::Renderer& r) {
      MOPPE_PROFILE_FRAME ();
      MOPPE_PROFILE_ZONE ("MoppeGame::render");
      m_studio.poll (*this);
      if (!m_ready) {
        render_loading (r);
        return;
      }
      if (logic ().m_game_over) {
        render_game_over (r);
        return;
      }

      const aspect_ratio_t aspect =
        (static_cast<float> (r.width_pts ()) / std::max (1, r.height_pts ())) *
        aspect_ratio[one];
      FrameView frame =
        compose_frame_view (frame_view_input (aspect.numerical_value_in (one)));
      const bool on_moon = logic ().m_on_moon;
      if (on_moon) {
        m_lunar_realm.ensure_meshes (r, m_heads_up.hud.font ());
      } else {
        m_company.light_fire (frame);
        m_places.light_beacons (frame, logic ().m_beacon_burn);
        m_places.light_barn (frame);
        m_wildfire.light_scene (frame, frame.lighting.time, places_period ());
      }
      if (m_customizer.open ())
        m_customizer.stage_preview (frame);
      // A cut is a new view: the temporal history of the last one would
      // only smear into it.
      FrameWorkers::Batch batch (m_stream_workers);
      const bool teleport_cut = std::exchange (m_teleport_cut, false);
      const bool story_cut = m_letters.cut ();
      if (m_opening.take_cut () || m_rescue_cutscene.take_cut () ||
          teleport_cut || story_cut)
        r.reset_temporal_state ();
      if (!on_moon) {
        // The rescue camera can stream while the script drives. Returning
        // control still primes the player's ground and nearby obstacles.
        const bool prime = teleport_cut && !m_rescue_cutscene.active ();
        if (m_fine_terrain) {
          MOPPE_PROFILE_ZONE ("stream.fine_and_sites");
          if (prime) {
            MOPPE_PROFILE_ZONE ("stream.prime");
            m_fine_terrain->prime_around (plan (frame.camera.position), 1);
          } else
            m_fine_terrain->update_focus (plan (frame.camera.position));
          m_fine_terrain->refine_queued ();
          const auto revision = upload_fine_terrain (r, prime);
          std::optional<PlacesLandscape::Stream> stream;
          if (!prime && !m_capture.taking_still () && batch.parallel ())
            stream.emplace (
              batch, frame.camera.position, session ().subject_position ());
          m_places.settle_sites (r,
                                 world_ground (),
                                 m_trunk_field,
                                 logic ().m_camp,
                                 revision,
                                 stream);
        }

        {
          MOPPE_PROFILE_ZONE ("stream.forest");
          m_forest.update_streaming (r,
                                     frame.camera.position,
                                     session ().subject_position (),
                                     m_trunk_field,
                                     prime,
                                     &batch);
        }
        {
          MOPPE_PROFILE_ZONE ("stream.boulders");
          m_boulders.update_streaming (r,
                                       frame.camera.position,
                                       session ().subject_position (),
                                       m_trunk_field,
                                       prime,
                                       &batch);
        }
        {
          MOPPE_PROFILE_ZONE ("stream.mushrooms");
          m_mushrooms.update_streaming (m_studio.camera_active ()
                                          ? frame.camera.position
                                          : session ().subject_position (),
                                        prime);
        }
      }

      const bool captured =
        m_capture.before_frame (r,
                                frame,
                                seconds (static_cast<float> (
                                  seconds_into_play (logic ().m_total_time))),
                                m_sky.sky ().sun_height,
                                m_opening.active ());
      m_studio.before_frame (r);
      render::FrameParams params = frame_params_for (frame);
      if (m_letters.filming () && frame.depth_of_field.max_blur > points_t {} &&
          !m_studio.camera_active ()) {
        params.sight_depth = std::max (
          meters_t {}, frame.depth_of_field.focus_distance - .18f * u::m);
      } else if (point_view () && !m_opening.active () &&
                 !m_way_back.active () && !m_customizer.open () &&
                 !m_studio.camera_active () && !m_rescue_cutscene.active () &&
                 !m_air_mail) {
        const auto depth = [&] (position_t at) {
          return dot (position_value (at) -
                        position_value (frame.camera.position),
                      direction_value (params.cam_forward)) *
                 u::m;
        };
        auto z = depth (session ().subject_position ());
        if (m_point.focusing > seconds_t {})
          z = std::max (z, depth (m_point.subject));
        params.sight_depth = std::max (meters_t {}, z - .18f * u::m);
        // The glint on the dial casts a warm patch onto the object.
        // Leave an existing campfire's local light alone.
        if (m_point.focusing > seconds_t {} &&
            params.lamp_reach <= meters_t {}) {
          const auto strength =
            std::min (1.f, scalar_value (m_point.focusing / (.33f * u::s)));
          const auto across = along (params.cam_right, .68f * u::m);
          const auto toward = along (params.cam_forward, -.89f * u::m);
          const auto lift = displacement (Vec3 (0, 1.28f, 0));
          params.lamp_pos =
            m_point.subject +
            quantity_cast<isq::position_vector> (across + toward + lift);
          params.lamp_reach = 5.2f * u::m;
          params.lamp_color = scale_display (DisplayColor (1.12f, .92f, .68f),
                                             strength * scale_factor[one]);
        }
      }
      const SnowPack& snow = logic ().m_snow;
      auto corner = SnowPack::tile_at (plan (frame.camera.position));
      for (int& axis : corner)
        axis -= SnowPack::window / 2;
      if (snow.revision () != m_snow_revision ||
          (snow.revision () && corner != m_snow_origin)) {
        const bool any = snow.read (corner, m_snow_pixels);
        if (!any)
          m_snow_pixels.clear ();
        const meters_t tile = SnowPack::tile * SnowPack::spacing;
        r.set_snow_relief (plan_position (corner[0] * tile, corner[1] * tile),
                           SnowPack::window * tile,
                           SnowPack::depth,
                           SnowPack::pixels,
                           m_snow_pixels);
        m_snow_revision = snow.revision ();
        m_snow_origin = corner;
      }
      if (!m_capture.keeping_pace ())
        params.frame_rate_target = 0.0f * u::Hz;
      const auto finish_streaming = [&] {
        MOPPE_PROFILE_ZONE ("stream.finish");
        batch.finish ();
        m_places.finish_sites (r, m_trunk_field);
      };
      bool drawing;
      {
        MOPPE_PROFILE_ZONE ("frame.begin");
        drawing = r.begin_frame (params);
      }
      if (!drawing) {
        // A missing drawable skips presentation, but simulation still
        // needs this revision's colliders before its next step.
        finish_streaming ();
        return;
      }
      {
        MOPPE_PROFILE_ZONE ("frame.world");
        draw_world_layers (r, frame);
      }
      {
        MOPPE_PROFILE_ZONE ("frame.actors");
        draw_actor_layers (r, frame);
      }
      {
        MOPPE_PROFILE_ZONE ("frame.undergrowth");
        draw_sky_and_undergrowth (r, frame);
      }
      {
        MOPPE_PROFILE_ZONE ("frame.effects");
        apply_scene_occlusion (r, frame);

        draw_water_surfaces (r, frame);
        r.draw_model_glass ();
        draw_boat_wakes (r, frame);
        draw_actor_glows (r, frame);
        draw_effect_layers (r, frame);
      }
      {
        MOPPE_PROFILE_ZONE ("frame.hud");
        m_scan.clear_tags ();
        if (m_scan.current ().showing (logic ().m_total_time) &&
            frame.visibility.game_hud && !m_heads_up.hud.hidden () &&
            !m_heads_up.wheel.open () && !m_heads_up.map.open () &&
            !m_heads_up.multiplayer_open && !m_phone.open () &&
            !m_terminal.open () && !m_customizer.open () &&
            logic ().m_doing == Doing::on_foot ())
          draw_scan (r, frame);
        m_heads_up.draw (r, hud_world (), m_opening, frame);
        if (m_letters.carried () && !m_heads_up.wheel.open () &&
            !m_heads_up.map.open () && !m_heads_up.multiplayer_open &&
            !m_phone.open () && !m_customizer.open () && !m_terminal.open () &&
            !m_studio.camera_active () && !m_air_mail && !m_opening.active () &&
            !m_rescue_cutscene.active () && !m_way_back.active () &&
            !logic ().m_on_moon &&
            (m_letters.reel () ||
             (!m_heads_up.hud.hidden () &&
              (m_letters.filming () || frame.visibility.game_hud))))
          draw_letter (r);
        if (m_point.enabled) {
          m_point.view = frame.camera;
          if (frame.visibility.game_hud &&
              (!m_heads_up.hud.hidden () || m_heads_up.wheel.open ()))
            draw_pointer (r, frame.camera);
        }
      }
      {
        MOPPE_PROFILE_ZONE ("frame.end");
        r.end_frame ();
      }
      finish_streaming ();
      m_studio.on_frame_presented (*this);
      m_capture.after_frame (captured);
    }

    void MoppeGame::render_loading (render::Renderer& r) {
      const points_t width = static_cast<float> (r.width_pts ()) * u::pt;
      const points_t height = static_cast<float> (r.height_pts ()) * u::pt;

      // Take the finished world now, but run the heavy finishing work
      // after this frame is submitted, so the panel first shows what is
      // about to happen.
      std::unique_ptr<GeneratedWorld> completed =
        m_loading.take_completed_world ();
      if (completed)
        m_loading.report ("Finishing the world",
                          "Growing forests and planning the first journey");

      const LoadingStatus loading = m_loading.status ();

      // A fixed camera watching the sky is the whole scene; the panel
      // below carries the actual information.
      const position_t eye = position (Vec3 (0.0f, 34.0f, 0.0f));
      const position_t target = position (Vec3 (0.0f, 27.0f, -100.0f));
      render::FrameParams fp;
      // The loading screen sizes the same render targets the game will use.
      // Leaving the budget off here would build a full-drawable set only to
      // replace it on the first world frame.
      fp.scene_scale = m_graphics.scene_scale;
      fp.render_scale_override = m_graphics.render_scale_override;
      fp.scene_megapixel_budget = m_graphics.scene_megapixel_budget;
      fp.view = Mat4::look_at (
        position_value (eye), position_value (target), Vec3 (0, 1, 0));
      fp.proj = Mat4::perspective_reversed (
        64.0f * u::deg,
        (width / std::max (1.0f * u::pt, height)).numerical_value_in (one),
        render::camera_near_m,
        render::camera_far_m);
      fp.camera_pos = eye;
      const proportion_t loading_sun_height = 0.70f * proportion[one];
      fp.clear_color = horizon_color_for (loading_sun_height);
      fp.sun_dir = direction_of (displacement (Vec3 (0.82f, 0.58f, 0.0f)));
      sun_light_colors_for (
        loading_sun_height, fp.sun_diffuse, fp.sun_specular);
      fp.ambient = DisplayColor (0.58f, 0.55f, 0.48f);
      fp.time = loading.elapsed;
      fp.exposure_bias = 1.0f * scale_factor[one];
      fp.sun_visibility = 0.32f * proportion[one];
      if (!r.begin_frame (fp)) {
        // The world must not be dropped just because no frame started.
        if (completed)
          finish_loading (r, std::move (completed));
        return;
      }

      render::SkyParams sky;
      sky.time = fp.time;
      sky.sun_height = loading_sun_height;
      sky.cloudiness = 0.14f * proportion[one];
      sky.sun_dir = fp.sun_dir;
      sky.fog_color = fp.clear_color;
      r.draw_sky (sky);

      m_heads_up.dl.clear ();
      m_heads_up.text.clear ();
      render::DrawState state;
      state.blend = true;
      state.depth_test = false;
      state.depth_write = false;
      state.cull = false;
      m_heads_up.dl.state (state);
      m_heads_up.dl.lit (false);
      m_heads_up.dl.fogged (false);

      // No panel: a soft dusk rises from the bottom edge behind a few
      // lines of type, and the sky stays the picture.
      if (m_heads_up.hud.font ()) {
        const points_t scrim = std::min (height, 300.0f * u::pt);
        const auto pt = [] (points_t v) {
          return v.numerical_value_in (u::pt);
        };
        m_heads_up.dl.begin (render::Prim::Quads);
        m_heads_up.dl.color (0.0f, 0.02f, 0.03f, 0.0f);
        m_heads_up.dl.vertex (0.0f, pt (height - scrim));
        m_heads_up.dl.vertex (pt (width), pt (height - scrim));
        m_heads_up.dl.color (0.0f, 0.02f, 0.03f, 0.42f);
        m_heads_up.dl.vertex (pt (width), pt (height));
        m_heads_up.dl.vertex (0.0f, pt (height));
        m_heads_up.dl.end ();

        const points_t left = 44.0f * u::pt;
        const points_t content_width =
          std::min (520.0f * u::pt, width - 2.0f * left);
        const points_t bottom = height - 44.0f * u::pt;
        const auto style =
          [] (points_t size, opacity_t alpha, scale_factor_t tracking) {
            render::TextStyle s;
            s.size = size.numerical_value_in (u::pt);
            s.red = s.green = s.blue = 0.96f;
            s.alpha = alpha.numerical_value_in (one);
            s.tracking = tracking.numerical_value_in (one);
            s.tabular_figures = true;
            return s;
          };

        std::ostringstream eyebrow;
        eyebrow << "SEED " << loading.seed;
        m_heads_up.hud.draw_shaded (m_heads_up.text,
                                    left,
                                    bottom - 118.0f * u::pt,
                                    eyebrow.str (),
                                    style (9.0f * u::pt,
                                           0.62f * opacity[one],
                                           0.16f * scale_factor[one]));
        m_heads_up.hud.draw_shaded (m_heads_up.text,
                                    left,
                                    bottom - 86.0f * u::pt,
                                    loading.title,
                                    style (27.0f * u::pt,
                                           0.96f * opacity[one],
                                           0.0f * scale_factor[one]));
        m_heads_up.hud.draw_shaded (m_heads_up.text,
                                    left,
                                    bottom - 62.0f * u::pt,
                                    loading.detail,
                                    style (14.0f * u::pt,
                                           0.74f * opacity[one],
                                           0.01f * scale_factor[one]));

        // The rail fills only with a real measurement; stages that cannot
        // measure themselves show their text and nothing else.
        const auto fill_rect =
          [this, &pt] (points_t x, points_t y, points_t w, points_t h) {
            m_heads_up.dl.begin (render::Prim::Quads);
            m_heads_up.dl.vertex (pt (x), pt (y));
            m_heads_up.dl.vertex (pt (x + w), pt (y));
            m_heads_up.dl.vertex (pt (x + w), pt (y + h));
            m_heads_up.dl.vertex (pt (x), pt (y + h));
            m_heads_up.dl.end ();
          };
        const points_t rail_y = bottom - 44.0f * u::pt;
        m_heads_up.dl.color (0.96f, 0.96f, 0.96f, 0.16f);
        fill_rect (left, rail_y, content_width, 1.0f * u::pt);
        if (loading.progress) {
          const proportion_t done = *loading.progress;
          m_heads_up.dl.color (0.96f, 0.96f, 0.96f, 0.78f);
          fill_rect (left,
                     rail_y,
                     content_width *
                       std::clamp (done.numerical_value_in (one), 0.0f, 1.0f),
                     1.0f * u::pt);
          std::ostringstream percent;
          percent << static_cast<int> (
                       std::lround (done.numerical_value_in (one) * 100.0f))
                  << '%';
          m_heads_up.hud.draw_shaded (m_heads_up.text,
                                      left + content_width,
                                      rail_y - 8.0f * u::pt,
                                      percent.str (),
                                      style (9.0f * u::pt,
                                             0.62f * opacity[one],
                                             0.06f * scale_factor[one]),
                                      render::TextAlign::Right);
        }

        const std::size_t history_end =
          loading.events.empty () ? 0 : loading.events.size () - 1;
        const std::size_t history_begin = history_end > 2 ? history_end - 2 : 0;
        points_t line_y = bottom - 20.0f * u::pt;
        for (std::size_t i = history_begin; i < history_end; ++i) {
          const LoadingEvent& event = loading.events[i];
          std::ostringstream line;
          line << std::fixed << std::setprecision (1)
               << event.elapsed.numerical_value_in (si::second) << " s   "
               << event.title;
          m_heads_up.hud.draw_shaded (m_heads_up.text,
                                      left,
                                      line_y,
                                      line.str (),
                                      style (10.0f * u::pt,
                                             0.46f * opacity[one],
                                             0.02f * scale_factor[one]));
          line_y += 16.0f * u::pt;
        }
      }

      r.draw_hud_text (m_heads_up.text);
      r.draw_hud (m_heads_up.dl);
      r.end_frame ();

      // The frame announcing the finish is on its way to the display;
      // now do the finishing work.
      if (completed)
        finish_loading (r, std::move (completed));
    }

    void MoppeGame::render_game_over (render::Renderer& r) {
      render::FrameParams fp;
      fp.scene_scale = m_graphics.scene_scale;
      fp.render_scale_override = m_graphics.render_scale_override;
      fp.scene_megapixel_budget = m_graphics.scene_megapixel_budget;
      fp.clear_color = DisplayColor (0, 0, 0);
      fp.view = Mat4 ();
      fp.proj = Mat4 ();
      if (!r.begin_frame (fp))
        return;

      m_heads_up.dl.clear ();
      m_heads_up.text.clear ();
      m_heads_up.hud.draw_game_over (
        m_heads_up.dl,
        m_heads_up.text,
        static_cast<float> (r.width_pts ()) * u::pt,
        static_cast<float> (r.height_pts ()) * u::pt);
      m_heads_up.hud.publish_offers ();
      r.draw_hud_text (m_heads_up.text);
      r.draw_hud (m_heads_up.dl);
      r.end_frame ();
    }

  }
}
