#include <moppe/correct_math.hh>
#include <moppe/game/city_model.hh>
#include <moppe/game/lift_bridge.hh>
#include <moppe/game/mesh_primitives.hh>
#include <moppe/game/railway.hh>
#include <moppe/game/scene_lights.hh>
#include <moppe/game/world_ground.hh>

#include <iostream>

namespace moppe::game {
  void
  build_train_car (render::DrawList&, bool locomotive, bool distant, bool rear);

  // One reusable four-metre panel. A full lap has over 130,000 sleepers;
  // only the formation and the supports need their own survey geometry.
  static render::MeshPtr track_panel (render::Renderer& renderer) {
    using namespace mesh_primitives;
    using u::m;
    render::DrawList dl;
    const DisplayColor iron (.34f, .23f, .17f), zinc (.71f, .74f, .75f);
    for (int j = -5; j <= 5; j += 2) {
      const auto z = (j / 3.f) * m;
      emit_box (dl,
                -1.3f * m,
                -.3f * m,
                z - .115f * m,
                1.3f * m,
                -.16f * m,
                z + .115f * m,
                DisplayColor (.57f, .54f, .49f));
      for (int side : { -1, 1 }) {
        const auto x = side * .75f * m;
        emit_box (dl,
                  x - .15f * m,
                  -.16f * m,
                  z - .1f * m,
                  x + .15f * m,
                  -.135f * m,
                  z + .1f * m,
                  iron);
        for (int edge : { -1, 1 }) {
          const auto clip = x + edge * .095f * m;
          emit_box (dl,
                    clip - .03f * m,
                    -.14f * m,
                    z - .055f * m,
                    clip + .03f * m,
                    -.09f * m,
                    z + .055f * m,
                    DisplayColor (.54f, .32f, .19f));
        }
      }
    }
    for (int side : { -1, 1 }) {
      const auto x = side * .75f * m;
      emit_box (dl,
                x - .07f * m,
                -.135f * m,
                -2.02f * m,
                x + .07f * m,
                -.115f * m,
                2.02f * m,
                iron);
      emit_box (dl,
                x - .023f * m,
                -.115f * m,
                -2.02f * m,
                x + .023f * m,
                -.05f * m,
                2.02f * m,
                iron);
      emit_box (dl,
                x - .045f * m,
                -.05f * m,
                -2.02f * m,
                x + .045f * m,
                m0,
                2.02f * m,
                zinc);
    }
    emit_box (dl,
              -.014f * m,
              5.53f * m,
              -2.04f * m,
              .014f * m,
              5.558f * m,
              2.04f * m,
              iron);
    return renderer.create_mesh (dl);
  }

  void Railway::plan (const BusLine& line, PlacesPlan& layout) {
    using u::m;
    if (line.empty ())
      return;
    auto cells = [] (meters_t span) {
      return static_cast<std::size_t> (span.numerical_value_in (m) / 4) + 1;
    };
    layout.track.resize (cells (x_of (layout.period)) *
                         cells (z_of (layout.period)));
    for (meters_t s {}; s < line.length (); s += 2.0f * m) {
      // Leave forest and boulders untouched on the mountain ridge above a
      // railway tunnel interior while clearing right up to the portal mouths.
      bool buried = false;
      for (const BusLine::Tunnel& t : line.tunnels ())
        if (s > t.start + 12.0f * m && s < t.end - 12.0f * m) {
          buried = true;
          break;
        }
      if (buried)
        continue;
      const auto p = line.point (s);
      for (int i = -2; i <= 2; ++i)
        for (int j = -2; j <= 2; ++j)
          layout.track[layout.track_cell (
            position (position_value (p) + Vec3 (3 * i, 0, 3 * j)))] = true;
    }
    for (const auto& stop : line.stops ())
      for (int i = -3; i <= 2; ++i)
        layout.clearings.push_back (
          { line.point (stop.along + i * 12.0f * m), 14.0f * m });
  }

  void Railway::rebuild (render::Renderer& r,
                         const WorldGround& ground,
                         const BusLine& line,
                         const LiftBridge& lift) {
    begin_rebuild (r, ground, line, lift).finish ();
  }

  BuildSteps Railway::begin_rebuild (render::Renderer& r,
                                     const WorldGround& ground,
                                     const BusLine& line,
                                     const LiftBridge& lift) {
    using namespace mesh_primitives;
    using u::m;
    m_track.clear ();
    m_tunnel_lamps.clear ();
    m_piers.clear ();
    m_platforms.clear ();
    if (line.empty ())
      co_return;
    render::DrawList dl;
    for (bool distant : { false, true }) {
      auto& train = distant ? m_distant : m_express;
      const auto car = [&] (bool engine, bool rear) {
        dl.clear ();
        build_train_car (dl, engine, distant, rear);
        return r.create_mesh (dl);
      };
      train.engine = car (true, false);
      train.coach = car (false, false);
      train.tail = car (true, true);
    }
    m_panel = track_panel (r);
    const DisplayColor stone (.64f, .61f, .55f), steel (.23f, .26f, .28f),
      teal (.06f, .29f, .31f), yellow (1, .74f, .12f);
    // A clock alongside each station name, facing both approaches. Keep
    // the hands separate so changing the time never rebuilds the face.
    dl.clear ();
    const DisplayColor enamel (.98f, .95f, .81f), ink (.05f, .09f, .14f);
    emit_cyl_z (
      dl, m0, m0, -.105f * m, .105f * m, .46f * m, .46f * m, 48, teal, ink);
    emit_cyl_z (
      dl, m0, m0, -.12f * m, .12f * m, .413f * m, .413f * m, 48, steel, enamel);
    emit_box (dl,
              -.038f * m,
              .44f * m,
              -.038f * m,
              .038f * m,
              .88f * m,
              .038f * m,
              steel);
    emit_box (
      dl, -.08f * m, .8f * m, -.05f * m, 1.09f * m, .9f * m, .05f * m, steel);
    for (int i = 0; i < 60; ++i) {
      const auto width = (i % 5 == 0 ? .019f : .007f) * m;
      const auto low = (i % 5 == 0 ? .294f : .365f) * m;
      dl.push ();
      dl.rotate (tau * (i / 60.f), axis_z);
      emit_box (dl, -width, low, -.13f * m, width, .39f * m, .13f * m, ink);
      dl.pop ();
    }
    m_clock = r.create_mesh (dl);
    dl.clear ();
    emit_box (dl,
              -.025f * m,
              -.06f * m,
              .14f * m,
              .025f * m,
              .245f * m,
              .154f * m,
              ink);
    m_hour = r.create_mesh (dl);
    dl.clear ();
    emit_box (
      dl, -.014f * m, -.08f * m, .16f * m, .014f * m, .35f * m, .174f * m, ink);
    emit_cyl_z (dl,
                m0,
                m0,
                .175f * m,
                .19f * m,
                .042f * m,
                .042f * m,
                16,
                ink,
                DisplayColor (1, .16f, .08f));
    m_minute = r.create_mesh (dl);
    if (!m_font)
      m_font = render::Font::load (r, "fonts/Geomini-SemiBold.ttf");
    render::TextList names;
    // The boarding point is on the platform, above the town pavement.
    for (const auto& stop : line.stops ()) {
      const auto door = position (terrain::torus_position_value (stop.sign));
      dl.clear ();
      dl.mult (
        model_mesh::body_frame (position (Vec3 ()), stop.forward, world_up));
      const auto left = unit_direction (
        cross (direction_value (world_up), direction_value (stop.forward)));
      // Double-sided enamel boards hang across the platform. The Slug
      // outlines are set in millimetres before placing them in the world.
      for (int end : { -1, 1 }) {
        const auto z = end * 9.f * m;
        for (int side : { -1, 1 }) {
          const auto x = side * 1.45f * m;
          emit_box (dl,
                    x - .03f * m,
                    3.1f * m,
                    z - .03f * m,
                    x + .03f * m,
                    4.6f * m,
                    z + .03f * m,
                    steel);
        }
        emit_box (dl,
                  -2.f * m,
                  2.5f * m,
                  z - .08f * m,
                  2.f * m,
                  3.16f * m,
                  z + .08f * m,
                  DisplayColor (.025f, .14f, .21f));
        emit_box (dl,
                  -2.f * m,
                  2.47f * m,
                  z - .08f * m,
                  2.f * m,
                  2.51f * m,
                  z + .08f * m,
                  yellow);
        if (!m_font->ok ())
          continue;
        for (int face : { -1, 1 }) {
          const auto first = names.quads ().size ();
          m_font->draw (
            names, 0, 0, stop.name, { .size = 345 }, render::TextAlign::Center);
          const auto base =
            door + quantity_cast<isq::position_vector> (
                     along (stop.forward, z + face * .105f * m) +
                     along (world_up, 2.71f * m));
          names.place (position_value (base),
                       direction_value (left) * (face * .001f),
                       direction_value (world_up) * .001f,
                       first);
        }
      }
      // Follow the ground from the concourse out to the shop pavements.
      const auto site = [&] (int x, int z) {
        return moppe::plan (door) + moppe::plan (along (left, x * m)) +
               moppe::plan (along (stop.forward, z * m));
      };
      // Fold the flights alongside the platform so a high viaduct can
      // still be reached without crossing the street or the shops.
      const auto tread = [&] (meters_t x,
                              meters_t z,
                              meters_t y,
                              meters_t width,
                              meters_t depth) {
        const auto center = door + quantity_cast<isq::position_vector> (
                                     along (left, x) + along (stop.forward, z) +
                                     along (world_up, y - .2f * m));
        const auto at = moppe::plan (center);
        if (y_of (door) + y <
            y_of (terrain::at_elevation (at, ground.elevation (at))) - .3f * m)
          return false;
        emit_box (dl,
                  x - width,
                  y - .4f * m,
                  z - depth,
                  x + width,
                  y,
                  z + depth,
                  stone);
        m_platforms.push_back (
          { center,
            left,
            world_up,
            stop.forward,
            spatial_extent_in_metres (
              Vec3 (meters_value (width), .2f, meters_value (depth))),
            true });
        return true;
      };
      meters_t level {};
      for (int flight = 0;; ++flight) {
        const bool back = flight % 2;
        if (!tread (
              6.f * m, (back ? 7.6f : 0.f) * m, level, 2.3f * m, 1.1f * m))
          break;
        bool landed = false;
        for (int i = 0; i < 18; ++i) {
          level -= .165f * m;
          const auto offset = (i + .5f) * .3f * m;
          if (!tread ((back ? 7.15f : 4.85f) * m,
                      back ? 6.5f * m - offset : 1.1f * m + offset,
                      level,
                      1.15f * m,
                      .15f * m)) {
            landed = true;
            break;
          }
        }
        if (landed)
          break;
      }
      dl.begin (render::Prim::Quads);
      dl.normal (world_up);
      const auto corner = [&] (int x, int z) {
        const auto h =
          terrain::at_elevation (site (x, z), ground.elevation (site (x, z)));
        dl.vertex (
          displacement (x * m, y_of (h) - y_of (door) + .16f * m, z * m));
      };
      for (int z = -25; z < 25; ++z)
        for (int x = 3; x < 6; ++x) {
          const auto p = site (x, z);
          if (ground.water_depth (p) > m0 || ground.on_road (p, 1.0f * m, true))
            continue;
          const bool band = x == 5 || z % 10 == 0;
          dl.color (band ? stone : DisplayColor (.41f, .40f, .38f));
          corner (x, z);
          corner (x, z + 1);
          corner (x + 1, z + 1);
          corner (x + 1, z);
        }
      dl.end ();
      m_track.push_back ({ door, r.create_mesh (dl) });
      co_await std::suspend_always {};
    }
    // Railway rock tunnel geometry constants: horseshoe vault clearing the
    // 5.55 m overhead catenary wire with room for crown insulators.
    constexpr int rail_arch_segs = 16;
    constexpr meters_t rail_tun_hw = 3.6f * m;
    constexpr meters_t rail_tun_wall = 3.4f * m;
    constexpr meters_t rail_tun_arch = 3.4f * m;
    constexpr meters_t rail_tun_crown = rail_tun_wall + rail_tun_arch;
    const DisplayColor rail_granite (.25f, .25f, .245f),
      rail_granite_pale (.34f, .335f, .32f), rail_dado (.31f, .31f, .30f),
      rail_portal_conc (.43f, .425f, .41f), rail_portal_trim (.32f, .32f, .31f),
      rail_lamp_amber (1.0f, .76f, .34f);
    const auto rail_arch = [=] (int idx) -> std::pair<meters_t, meters_t> {
      constexpr int ws = 4;
      constexpr int vs = rail_arch_segs - 2 * ws;
      if (idx <= ws) {
        const blend_weight_t t =
          (static_cast<float> (idx) / static_cast<float> (ws)) *
          blend_weight[one];
        return { -rail_tun_hw,
                 -0.35f * m +
                   (rail_tun_wall + 0.35f * m) * t.numerical_value_in (one) };
      }
      if (idx >= rail_arch_segs - ws) {
        const blend_weight_t t = (static_cast<float> (rail_arch_segs - idx) /
                                  static_cast<float> (ws)) *
                                 blend_weight[one];
        return { rail_tun_hw,
                 -0.35f * m +
                   (rail_tun_wall + 0.35f * m) * t.numerical_value_in (one) };
      }
      const blend_weight_t v =
        (static_cast<float> (idx - ws) / static_cast<float> (vs)) *
        blend_weight[one];
      const scale_factor_t us =
        (2.0f * v.numerical_value_in (one) - 1.0f) * scale_factor[one];
      return { rail_tun_hw * us.numerical_value_in (one),
               rail_tun_wall +
                 rail_tun_arch * (1.0f - us.numerical_value_in (one) *
                                           us.numerical_value_in (one)) };
    };
    const auto emit_rail_quad = [] (render::DrawList& out,
                                    const displacement_t& p0,
                                    const displacement_t& p1,
                                    const displacement_t& p2,
                                    const displacement_t& p3,
                                    const direction_t& want_n,
                                    DisplayColor col) {
      const bool flip =
        dot (cross (displacement_value (p1 - p0), displacement_value (p2 - p0)),
             direction_value (want_n)) < 0.0f;
      out.normal (want_n);
      out.begin (render::Prim::Quads);
      out.color (col);
      if (!flip) {
        out.vertex (p0);
        out.vertex (p1);
        out.vertex (p2);
        out.vertex (p3);
      } else {
        out.vertex (p0);
        out.vertex (p3);
        out.vertex (p2);
        out.vertex (p1);
      }
      out.end ();
    };
    const auto rail_hash = [] (std::uint32_t k) -> proportion_t {
      k ^= k >> 16;
      k *= 0x7feb352dU;
      k ^= k >> 15;
      k *= 0x846ca68bU;
      k ^= k >> 16;
      return (static_cast<float> (k & 0xffffU) / 65535.0f) * proportion[one];
    };
    // Build monumental railway tunnel portals & JÄRNVÄGSTUNNEL signboards.
    for (const BusLine::Tunnel& tun : line.tunnels ()) {
      const meters_t tun_len = tun.end - tun.start;
      if (tun_len < 16.0f * m)
        continue;
      const position_t pa = line.point (tun.start);
      const position_t pb = line.point (tun.end);
      std::cerr << "moppe: railway: a rock tunnel at "
                << meters_value (x_of (pa)) << ' ' << meters_value (y_of (pa))
                << ' ' << meters_value (z_of (pa)) << " to "
                << meters_value (x_of (pb)) << ' ' << meters_value (y_of (pb))
                << ' ' << meters_value (z_of (pb)) << " (length "
                << meters_value (tun_len) << " m)\n";
      const int rounded =
        static_cast<int> (std::lround (meters_value (tun_len) / 5.0f) * 5);
      const std::string label =
        "JÄRNVÄGSTUNNEL " + std::to_string (rounded) + " m";
      for (const bool is_start : { true, false }) {
        const meters_t s_portal = is_start ? tun.start : tun.end;
        const position_t p_at = line.point (s_portal);
        const direction_t track_fwd = line.direction (s_portal);
        const direction_t outward = is_start ? -track_fwd : track_fwd;
        const direction_t side_r = unit_direction (normalized (
          cross (direction_value (outward), direction_value (world_up))));
        dl.clear ();
        const meters_t collar_depth = 4.4f * m;
        const meters_t outer_w = rail_tun_hw + 2.8f * m;
        const meters_t outer_h = rail_tun_crown + 2.15f * m;
        const meters_t footing_y = -3.0f * m;
        const displacement_t front_c = along (outward, 0.7f * m);
        const displacement_t back_c = front_c - along (outward, collar_depth);
        for (int k = 0; k < rail_arch_segs; ++k) {
          auto [ix0, iy0] = rail_arch (k);
          auto [ix1, iy1] = rail_arch (k + 1);
          if (k == 0)
            iy0 = footing_y;
          if (k + 1 == rail_arch_segs)
            iy1 = footing_y;
          const auto outer_pt = [&] (meters_t ix, meters_t iy) {
            if (iy < rail_tun_wall * 0.90f)
              return std::pair { ix < 0.0f * m ? -outer_w : outer_w,
                                 std::max (footing_y, iy) };
            const scale_factor_t u =
              std::clamp (
                (ix / rail_tun_hw).numerical_value_in (one), -1.0f, 1.0f) *
              scale_factor[one];
            return std::pair { u.numerical_value_in (one) * outer_w, outer_h };
          };
          auto [ox0, oy0] = outer_pt (ix0, iy0);
          auto [ox1, oy1] = outer_pt (ix1, iy1);
          const displacement_t fi0 =
            front_c + along (side_r, ix0) + displacement ({}, iy0, {});
          const displacement_t fi1 =
            front_c + along (side_r, ix1) + displacement ({}, iy1, {});
          const displacement_t fo0 =
            front_c + along (side_r, ox0) + displacement ({}, oy0, {});
          const displacement_t fo1 =
            front_c + along (side_r, ox1) + displacement ({}, oy1, {});
          const displacement_t bi0 =
            back_c + along (side_r, ix0) + displacement ({}, iy0, {});
          const displacement_t bi1 =
            back_c + along (side_r, ix1) + displacement ({}, iy1, {});
          const displacement_t bo0 =
            back_c + along (side_r, ox0) + displacement ({}, oy0, {});
          const displacement_t bo1 =
            back_c + along (side_r, ox1) + displacement ({}, oy1, {});
          emit_rail_quad (dl, fi0, fi1, fo1, fo0, outward, rail_portal_conc);
          emit_rail_quad (dl, bi0, bi1, bo1, bo0, -outward, rail_portal_trim);
          const direction_t rim_n =
            (oy0 >= outer_h - 0.05f * m && oy1 >= outer_h - 0.05f * m)
              ? world_up
              : (ox0 < 0.0f * m ? -side_r : side_r);
          emit_rail_quad (dl, fo0, fo1, bo1, bo0, rim_n, rail_portal_trim);
          const displacement_t soffit_mid = (fi0 + fi1 + bi0 + bi1) * 0.25f;
          const displacement_t inward_v = (front_c + back_c) * 0.5f +
                                          displacement ({}, 2.4f * m, {}) -
                                          soffit_mid;
          const direction_t soffit_n = inward_v.magnitude () > 1e-4f * m
                                         ? direction_of (inward_v)
                                         : world_up;
          emit_rail_quad (dl, fi0, bi0, bi1, fi1, soffit_n, rail_portal_trim);
        }
        // Coping brow, wing-walls, and Swedish railway-teal & yellow signboard.
        dl.push ();
        dl.mult (
          model_mesh::body_frame (position (Vec3 ()), outward, world_up));
        emit_box (dl,
                  -(outer_w + 0.28f * m),
                  outer_h,
                  0.7f * m - collar_depth - 0.25f * m,
                  outer_w + 0.28f * m,
                  outer_h + 0.55f * m,
                  0.98f * m,
                  rail_portal_trim);
        for (const int s : { -1, 1 }) {
          const meters_t wx =
            static_cast<float> (s) * (rail_tun_hw + 1.15f * m);
          emit_box (dl,
                    wx - 0.90f * m,
                    footing_y,
                    0.7f * m,
                    wx + 0.90f * m,
                    3.6f * m,
                    5.2f * m,
                    rail_granite);
          emit_box (dl,
                    wx + static_cast<float> (s) * 0.55f * m - 0.75f * m,
                    footing_y,
                    4.8f * m,
                    wx + static_cast<float> (s) * 0.55f * m + 0.75f * m,
                    1.9f * m,
                    8.0f * m,
                    rail_granite_pale);
        }
        render::TextStyle sign_style;
        sign_style.size = 0.40f;
        sign_style.red = 0.97f;
        sign_style.green = 0.96f;
        sign_style.blue = 0.92f;
        sign_style.tracking = 0.04f;
        const meters_t measured = (m_font && m_font->ok ())
                                    ? m_font->measure (label, sign_style) * m
                                    : 4.8f * m;
        const meters_t sign_hw =
          std::max (2.4f * m, 0.5f * measured + 0.45f * m);
        const meters_t sign_y = rail_tun_crown + 1.05f * m;
        emit_box (dl,
                  -sign_hw - 0.08f * m,
                  sign_y - 0.45f * m,
                  0.70f * m,
                  sign_hw + 0.08f * m,
                  sign_y + 0.45f * m,
                  0.84f * m,
                  yellow);
        emit_box (dl,
                  -sign_hw,
                  sign_y - 0.39f * m,
                  0.74f * m,
                  sign_hw,
                  sign_y + 0.39f * m,
                  0.88f * m,
                  DisplayColor (.025f, .14f, .21f));
        dl.pop ();
        if (m_font && m_font->ok ()) {
          const auto first_q = names.quads ().size ();
          const meters_t cap = m_font->cap_height (sign_style.size) * m;
          m_font->draw (names,
                        0.0f,
                        0.5f * meters_value (cap),
                        label,
                        sign_style,
                        render::TextAlign::Center);
          const position_t text_pos =
            p_at +
            quantity_cast<isq::position_vector> (along (outward, 0.92f * m) +
                                                 displacement ({}, sign_y, {}));
          const position_t text_wrapped =
            position (terrain::torus_position_value (
              text_pos.point_for (terrain::torus_origin, line.period ())));
          names.place (position_value (text_wrapped),
                       -direction_value (side_r),
                       direction_value (world_up),
                       first_q,
                       true);
        }
        m_tunnel_lamps.push_back (
          { p_at + quantity_cast<isq::position_vector> (
                     along (outward, 0.95f * m) +
                     displacement ({}, rail_tun_crown + 0.15f * m, {})),
            true });
        m_track.push_back ({ p_at, r.create_mesh (dl) });
      }
    }
    m_names = names.empty () ? nullptr : r.create_world_text (names);
    // Start at the far abutment and finish at the near one. Only the
    // movable deck fills the intervening gap, even at the world seam.
    const auto start = lift.active () ? lift.centre () + lift.half_span () : m0;
    const auto run =
      line.length () - (lift.active () ? 2 * lift.half_span () : m0);
    const int count =
      static_cast<int> (std::ceil (run.numerical_value_in (m) / 4));
    const auto stride = run / count;
    meters_t last_pier = start - 24.0f * m;
    for (int first = 0; first < count; first += 48) {
      dl.clear ();
      const auto origin = line.point (start + first * stride);
      std::vector<Mat4> panels;
      panels.reserve (48);
      for (int i = first; i < std::min (first + 48, count); ++i) {
        const auto s = start + i * stride;
        const auto a = line.point (s), b = line.point (s + stride);
        const auto mid =
          position ((position_value (a) + position_value (b)) * 0.5f);
        const auto forward =
          direction_of (quantity_cast<isq::displacement> (b - a));
        const auto half =
          length (position_value (b) - position_value (a)) * 0.5f * m;
        dl.push ();
        const auto frame = model_mesh::body_frame (
          position (position_value (mid) - position_value (origin)),
          forward,
          world_up);
        dl.mult (frame);
        panels.push_back (frame *
                          Mat4::scaling (Vec3 (1, 1, meters_value (half) / 2)));
        auto beam =
          [&] (meters_t x, meters_t y, meters_t w, meters_t h, DisplayColor c) {
            emit_box (dl,
                      x - w / 2,
                      y,
                      -half - 0.035f * m,
                      x + w / 2,
                      y + h,
                      half + 0.035f * m,
                      c);
          };
        const auto at = moppe::plan (mid);
        const auto root = terrain::at_elevation (at, ground.elevation (at));
        const auto rise = y_of (mid) - y_of (root);
        const bool in_tunnel = line.in_tunnel (s + stride * 0.5f);
        constexpr meters_t pier_cap_depth = 2.25f * m;
        const bool room_for_pier = !in_tunnel && rise > pier_cap_depth;
        const bool bridge =
          !in_tunnel && (room_for_pier || ground.water_depth (at) > m0 ||
                         ground.on_road (at, 5.0f * m, true));
        if (in_tunnel) {
          // Crushed ballast bed + raised concrete service walkways inside the
          // blasted-granite railway rock tunnel bore.
          beam (
            m0, -.42f * m, 4.2f * m, .16f * m, DisplayColor (.30f, .28f, .26f));
          for (const int side : { -1, 1 }) {
            beam (static_cast<float> (side) * 2.85f * m,
                  -.42f * m,
                  1.55f * m,
                  .52f * m,
                  rail_dado);
          }
          // Vaulted blasted-granite rock bore + light-tight exterior shell.
          const std::uint32_t ring_seed =
            0x6c8e9cf5U ^ static_cast<std::uint32_t> (i * 2654435761U);
          const meters_t z0 = -half - 0.04f * m;
          const meters_t z1 = half + 0.04f * m;
          for (int k = 0; k < rail_arch_segs; ++k) {
            auto [x0, y0] = rail_arch (k);
            auto [x1, y1] = rail_arch (k + 1);
            const auto jitter_pt =
              [&] (int ring_idx, int seg_idx, meters_t bx, meters_t by) {
                const bool dado = seg_idx <= 2 || seg_idx >= rail_arch_segs - 2;
                const meters_t rx = bx;
                const meters_t ry = by - 2.6f * m;
                const meters_t rlen = hypot (plan_displacement (rx, ry));
                if (dado || seg_idx == 0 || seg_idx == rail_arch_segs ||
                    rlen < 0.05f * m)
                  return std::pair { bx, by };
                const proportion_t h =
                  rail_hash (0x517cc1b7U ^
                             static_cast<std::uint32_t> (ring_idx * 73856093) ^
                             static_cast<std::uint32_t> (seg_idx * 19349663));
                const meters_t j =
                  (h.numerical_value_in (one) - 0.5f) * 0.34f * m;
                return std::pair {
                  bx + (rx / rlen).numerical_value_in (one) * j,
                  by + (ry / rlen).numerical_value_in (one) * j
                };
              };
            auto [ax0, ay0] = jitter_pt (i, k, x0, y0);
            auto [ax1, ay1] = jitter_pt (i, k + 1, x1, y1);
            auto [bx0, by0] = jitter_pt (i + 1, k, x0, y0);
            auto [bx1, by1] = jitter_pt (i + 1, k + 1, x1, y1);
            const displacement_t p00 = displacement (ax0, ay0, z0);
            const displacement_t p01 = displacement (ax1, ay1, z0);
            const displacement_t p10 = displacement (bx0, by0, z1);
            const displacement_t p11 = displacement (bx1, by1, z1);
            const displacement_t mid_f = (p00 + p01 + p10 + p11) * 0.25f;
            const displacement_t to_in =
              displacement (m0, 2.6f * m, m0) - mid_f;
            const direction_t in_n =
              to_in.magnitude () > 1e-4f * m ? direction_of (to_in) : world_up;
            const bool dado = k <= 1 || k >= rail_arch_segs - 2;
            const proportion_t hv =
              rail_hash (ring_seed ^ static_cast<std::uint32_t> (k * 37));
            const scale_factor_t sh =
              (0.86f + 0.22f * hv.numerical_value_in (one)) * scale_factor[one];
            const DisplayColor base =
              dado ? rail_dado
                   : (hv > 0.62f * proportion[one] ? rail_granite_pale
                                                   : rail_granite);
            emit_rail_quad (
              dl, p00, p10, p11, p01, in_n, scale_display (base, sh));
            // Outward shadow-blocking shell 0.08 m outside the rock wall.
            const displacement_t out_off = along (-in_n, 0.08f * m);
            emit_rail_quad (dl,
                            p00 + out_off,
                            p10 + out_off,
                            p11 + out_off,
                            p01 + out_off,
                            -in_n,
                            rail_portal_trim);
          }
          // Overhead catenary crown hanger + warm amber tunnel wall lamp every
          // ~24 m.
          if (i % 6 == 0) {
            emit_box (dl,
                      -.05f * m,
                      5.54f * m,
                      -.05f * m,
                      .05f * m,
                      rail_tun_crown - 0.05f * m,
                      .05f * m,
                      steel);
            for (int j = 0; j < 4; ++j)
              emit_cyl_y (dl,
                          m0,
                          m0,
                          (5.88f + j * .08f) * m,
                          (5.92f + j * .08f) * m,
                          .09f * m,
                          .09f * m,
                          8,
                          teal);
            const int lamp_side = ((i / 6) % 2 == 0) ? 1 : -1;
            const meters_t lx = static_cast<float> (lamp_side) * 3.15f * m;
            const meters_t ly = 3.85f * m;
            emit_box (dl,
                      lx - 0.14f * m,
                      ly - 0.10f * m,
                      -0.30f * m,
                      lx + 0.14f * m,
                      ly + 0.10f * m,
                      0.30f * m,
                      steel);
            dl.lit (false);
            emit_box (
              dl,
              lx - static_cast<float> (lamp_side) * 0.14f * m - 0.06f * m,
              ly - 0.08f * m,
              -0.24f * m,
              lx - static_cast<float> (lamp_side) * 0.14f * m + 0.06f * m,
              ly + 0.08f * m,
              0.24f * m,
              rail_lamp_amber);
            dl.lit (true);
            const position_t lamp_world =
              origin + quantity_cast<isq::position_vector> (
                         displacement (frame.transform_point (Vec3 (
                           meters_value (lx - static_cast<float> (lamp_side) *
                                                0.24f * m),
                           meters_value (ly),
                           0.0f))));
            m_tunnel_lamps.push_back ({ lamp_world, false });
          }
        } else if (bridge) {
          beam (m0, -.68f * m, 4.5f * m, .35f * m, stone);
          for (int side : { -1, 1 }) {
            beam (side * 1.45f * m, -1.5f * m, .28f * m, .83f * m, steel);
            beam (side * 1.45f * m, -1.54f * m, .56f * m, .09f * m, teal);
            beam (side * 2.16f * m, -.35f * m, .17f * m, .28f * m, stone);
            beam (side * 2.16f * m, .87f * m, .06f * m, .06f * m, steel);
            emit_box (dl,
                      side * 2.16f * m - .04f * m,
                      -.1f * m,
                      -.04f * m,
                      side * 2.16f * m + .04f * m,
                      .9f * m,
                      .04f * m,
                      steel);
          }
        } else {
          // Keep the low bed within the ballast footprint. The terrain
          // can fall away on either side or give way to a street.
          beam (m0,
                -rise - 1.0f * m,
                4.0f * m,
                rise + .66f * m,
                DisplayColor (.4f, .35f, .29f));
        }
        // Contact wire at the pantograph shoe. The lift span is a dead
        // section; the train coasts between the two abutments.
        if (!in_tunnel && i % 10 == 0) {
          const auto base = bridge ? -.35f * m : -rise - 1.5f * m;
          emit_box (dl,
                    -2.2f * m,
                    base,
                    -.11f * m,
                    -2.02f * m,
                    6.6f * m,
                    .11f * m,
                    steel);
          emit_box (dl,
                    -2.15f * m,
                    6.24f * m,
                    -.06f * m,
                    .45f * m,
                    6.36f * m,
                    .06f * m,
                    steel);
          emit_box (dl,
                    -.035f * m,
                    5.54f * m,
                    -.035f * m,
                    .035f * m,
                    6.28f * m,
                    .035f * m,
                    steel);
          for (int j = 0; j < 4; ++j)
            emit_cyl_y (dl,
                        m0,
                        m0,
                        (5.88f + j * .08f) * m,
                        (5.92f + j * .08f) * m,
                        .09f * m,
                        .09f * m,
                        8,
                        teal);
        }
        if (!in_tunnel)
          beam (
            m0, -.38f * m, 4.f * m, .14f * m, DisplayColor (.34f, .31f, .29f));
        if (room_for_pier && s - last_pier >= 22.0f * m &&
            !ground.on_road (at, 7.0f * m, true)) {
          last_pier = s;
          emit_box (dl,
                    -.94f * m,
                    -rise - 3.0f * m,
                    -.8f * m,
                    .94f * m,
                    -1.5f * m,
                    .8f * m,
                    stone);
          emit_box (dl,
                    -1.92f * m,
                    -pier_cap_depth,
                    -1.12f * m,
                    1.92f * m,
                    -1.49f * m,
                    1.12f * m,
                    stone);
          m_piers.push_back ({ root, world_up, rise, 1.0f * m });
        }
        for (const auto& stop : line.stops ()) {
          const auto d = terrain::minimum_image_delta (
            s + stride / 2 - stop.along, line.length ());
          if (d < -37.0f * m || d > 25.0f * m)
            continue;
          beam (5.3f * m, -1.5f * m, 7.0f * m, 2.5f * m, stone);
          const auto lateral = unit_direction (normalized (
            cross (direction_value (world_up), direction_value (forward))));
          const auto up = unit_direction (
            cross (direction_value (forward), direction_value (lateral)));
          m_platforms.push_back (
            { mid + quantity_cast<isq::position_vector> (
                      along (lateral, 5.3f * m) - along (up, .25f * m)),
              lateral,
              up,
              forward,
              spatial_extent_in_metres (
                Vec3 (3.5f, 1.25f, meters_value (half) + .035f)),
              true });
          beam (2.25f * m, 1.0f * m, .3f * m, .025f * m, yellow);
          beam (1.92f * m, 1.f * m, .22f * m, .016f * m, enamel);
          // Tactile paving, transverse joints and recessed strip lights.
          for (int j = 0; j < 4; ++j)
            beam ((2.51f + .06f * j) * m,
                  1.f * m,
                  .034f * m,
                  .018f * m,
                  DisplayColor (.76f, .73f, .67f));
          emit_box (dl,
                    2.8f * m,
                    1.f * m,
                    -.015f * m,
                    8.6f * m,
                    1.006f * m,
                    .015f * m,
                    steel);
          for (int j : { -1, 1 }) {
            const auto z = half * (.5f * j);
            emit_box (dl,
                      4.6f * m,
                      4.85f * m,
                      z - .72f * m,
                      4.84f * m,
                      5.f * m,
                      z + .72f * m,
                      ink);
            emit_box (dl,
                      4.62f * m,
                      4.83f * m,
                      z - .69f * m,
                      4.82f * m,
                      4.86f * m,
                      z + .69f * m,
                      enamel);
          }
          if (i % 2 && abs (d) > 6.f * m) {
            dl.push ();
            dl.translate (panel_point (7.6f * m, 1.f * m, m0));
            dl.rotate (-tau / 4, world_up);
            model_mesh::record (dl, city_model::bench);
            dl.pop ();
            m_platforms.push_back (
              { mid + quantity_cast<isq::position_vector> (
                        along (lateral, 7.6f * m) + along (up, 1.38f * m)),
                lateral,
                up,
                forward,
                spatial_extent_in_metres (Vec3 (.3f, .38f, .94f)),
                false });
          }
          if (abs (d) > 3.f * m) {
            beam (8.7f * m, 1.0f * m, .2f * m, .45f * m, stone);
            beam (8.7f * m, 2.05f * m, .09f * m, .08f * m, teal);
            emit_box (dl,
                      8.65f * m,
                      1.4f * m,
                      -.05f * m,
                      8.75f * m,
                      2.1f * m,
                      .05f * m,
                      teal);
          }
          beam (5.8f * m, 5.0f * m, 6.4f * m, .32f * m, teal);
          beam (2.7f * m, 4.9f * m, .2f * m, .12f * m, yellow);
          for (int j = 0; j < 6; ++j)
            beam ((3.2f + j * .8f) * m,
                  4.94f * m,
                  .13f * m,
                  .07f * m,
                  DisplayColor (.67f, .43f, .24f));
          beam (8.95f * m, 5.05f * m, .14f * m, .14f * m, yellow);
          emit_box (dl,
                    2.85f * m,
                    4.72f * m,
                    -.09f * m,
                    8.7f * m,
                    5.f * m,
                    .09f * m,
                    steel);
          if (i % 2 == 0 && abs (d) > 3.0f * m &&
              !ground.on_road (at, 12.0f * m, true)) {
            emit_box (dl,
                      7.4f * m,
                      -rise - 3.0f * m,
                      -.28f * m,
                      8.0f * m,
                      5.0f * m,
                      .28f * m,
                      teal);
            m_piers.push_back ({ root + quantity_cast<isq::position_vector> (
                                          along (lateral, 7.7f * m)),
                                 world_up,
                                 rise + 5.0f * m,
                                 .34f * m });
          }
        }
        dl.pop ();
      }
      m_track.push_back ({ origin, r.create_mesh (dl), std::move (panels) });
      co_await std::suspend_always {};
    }
    // The survey crosses the seam. TrunkField places periodic copies of
    // canonical shapes, even when the track mesh belongs to the next lap.
    const auto canonical = [&] (position_t p) {
      return position (terrain::torus_position_value (
        p.point_for (terrain::torus_origin, line.period ())));
    };
    for (auto& pier : m_piers)
      pier.root = canonical (pier.root);
    for (auto& floor : m_platforms)
      floor.center = canonical (floor.center);
    for (auto& lamp : m_tunnel_lamps)
      lamp.at = canonical (lamp.at);
  }

  void Railway::draw_glows (render::Renderer& renderer,
                            const position_t& camera,
                            plan_extent_t period,
                            proportion_t daylight,
                            seconds_t time) const {
    using u::m;
    if (m_tunnel_lamps.empty () || x_of (period) <= 0.0f * m ||
        z_of (period) <= 0.0f * m)
      return;
    const scale_factor_t dusk =
      (1.0f - 0.55f * daylight.numerical_value_in (one)) * scale_factor[one];
    SpriteBatch batch (renderer);
    auto& dl = batch.list ();
    bool any = false;
    std::size_t idx = 0;
    for (const TunnelLamp& lamp : m_tunnel_lamps) {
      ++idx;
      const position_t p = terrain::nearest_image (lamp.at, camera, period);
      const meters_t dist = (camera - p).magnitude ();
      if (dist > 320.0f * m || dist < 0.25f * m)
        continue;
      const scale_factor_t fl =
        (1.0f + 0.02f * cr::sin (seconds_value (time) * 5.0f +
                                 static_cast<float> (idx) * 1.13f)) *
        scale_factor[one];
      const proportion_t gain =
        ((lamp.portal ? 0.55f * dusk.numerical_value_in (one) : 0.72f) *
         std::clamp (1.0f - meters_value (dist) / 320.0f, 0.0f, 1.0f) *
         fl.numerical_value_in (one)) *
        proportion[one];
      if (gain < 0.02f * proportion[one])
        continue;
      mesh_primitives::emit_halo (
        dl,
        camera,
        p,
        (lamp.portal ? 0.24f : 0.28f) * m,
        DisplayColor (1.0f, 0.90f, 0.62f),
        std::clamp (0.76f * gain.numerical_value_in (one), 0.0f, 1.0f) *
          proportion[one]);
      mesh_primitives::emit_halo (
        dl,
        camera,
        p,
        (lamp.portal ? 0.65f : 0.80f) * m,
        DisplayColor (1.0f, 0.68f, 0.28f),
        std::clamp (0.24f * gain.numerical_value_in (one), 0.0f, 1.0f) *
          proportion[one]);
      any = true;
    }
    if (any)
      batch.draw ();
  }

  void Railway::illuminate (SceneLights& lights,
                            const position_t& camera,
                            plan_extent_t period) const {
    using u::m;
    if (m_tunnel_lamps.empty ())
      return;
    const plan_position_t cam_p = moppe::plan (camera);
    const direction_t down = unit_direction (Vec3 (0.0f, -1.0f, 0.0f));
    for (const TunnelLamp& lamp : m_tunnel_lamps) {
      const position_t p = terrain::nearest_image (lamp.at, camera, period);
      if (hypot (moppe::plan (p) - cam_p) > 140.0f * m)
        continue;
      lights.add (render::LocalLight {
        .source = p,
        .axis = down,
        .reach = (lamp.portal ? 18.0f : 26.0f) * m,
        .color = { 1.0f, 0.70f, 0.28f },
        .shape = render::LocalLight::Shape::pendant,
        .intensity = (lamp.portal ? 2.2f : 5.5f) * scale_factor[one],
        .lens = false,
      });
    }
  }

  void Railway::draw (render::Renderer& r,
                      const BusLine& line,
                      const LiftBridge& lift,
                      play_time_t now,
                      hours_t clock,
                      const position_t& camera) const {
    using u::m;
    if (m_track.empty ())
      return;
    const auto detail =
      std::clamp (r.scene_focal_pixels () * .28f * m, 110.f * m, 320.f * m);
    for (const auto& section : m_track) {
      const auto at =
        terrain::nearest_image (section.origin, camera, line.period ());
      const auto distance =
        length (position_value (at) - position_value (camera)) * m;
      if (distance > 2300.f * m)
        continue;
      const auto model = Mat4::translation (position_value (at));
      r.draw_mesh (*section.mesh, model);
      if (distance < detail + 200.f * m) {
        const auto eye = position_value (camera) - position_value (at);
        for (const auto& panel : section.panels)
          if (length (panel.transform_point (Vec3 ()) - eye) * m < detail)
            r.draw_mesh (*m_panel, model * panel);
      }
    }
    if (m_names)
      r.draw_world_text (*m_names);
    using namespace mesh_primitives;
    for (const auto& stop : line.stops ()) {
      const auto door =
        stop.sign.point_for (terrain::world_origin, camera, line.period ());
      if (length (position_value (door) - position_value (camera)) * m > detail)
        continue;
      const auto platform =
        model_mesh::body_frame (door, stop.forward, world_up);
      for (int end : { -1, 1 }) {
        const auto dial =
          platform * Mat4::translation (Vec3 (-2.5f, 2.92f, end * 9.f));
        r.draw_mesh (*m_clock, dial);
        const auto face =
          dial * Mat4::rotation (tau / 2, direction_value (world_up));
        const auto hours = clock.numerical_value_in (u::h);
        for (const auto& side : { dial, face }) {
          r.draw_mesh (*m_hour,
                       side * Mat4::rotation (-tau * (hours / 12),
                                              direction_value (axis_z)));
          r.draw_mesh (
            *m_minute,
            side * Mat4::rotation (-tau * hours, direction_value (axis_z)));
        }
      }
    }
    lift.draw (r, line, now, camera);
    for (std::size_t k = 0; k < line.buses (); ++k) {
      const auto train = *line.bus_at (k, now);
      const auto centre =
        terrain::nearest_image (train.position, camera, line.period ());
      const auto distance =
        length (position_value (centre) - position_value (camera)) * m;
      if (distance > 1800.0f * m)
        continue;
      const auto& cars = distance < detail ? m_express : m_distant;
      for (int i = 0; i < 4; ++i) {
        const auto s = train.along + (1 - i) * 14.0f * m;
        const auto at =
          terrain::nearest_image (line.point (s), camera, line.period ());
        const auto ahead = line.carriage_heading (s);
        // Keep temporal history per car, even as other trains leave view.
        r.draw_mesh (i == 0   ? *cars.engine
                     : i == 3 ? *cars.tail
                              : *cars.coach,
                     model_mesh::body_frame (
                       at, i == 3 ? -ahead : ahead, mesh_primitives::world_up),
                     0x310000000ULL + 4 * k + i);
      }
    }
  }
}
