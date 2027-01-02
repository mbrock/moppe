#include <moppe/game/toboggan.hh>

#include <moppe/game/frame_view.hh>
#include <moppe/game/run_berries_model.hh>
#include <moppe/game/run_bus_model.hh>
#include <moppe/game/run_guests_model.hh>
#include <moppe/game/run_kiosk_model.hh>
#include <moppe/game/run_lake_model.hh>
#include <moppe/game/run_sled_model.hh>
#include <moppe/game/run_station_model.hh>
#include <moppe/game/run_tow_model.hh>
#include <moppe/game/run_track_model.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/render/draw.hh>

#include <cmath>

namespace moppe::game {
  void Toboggan::frame (FrameViewInput& input) const {
    auto& camera = input.selected_camera;
    const auto top = bed (start);
    auto eye = displacement (-19.f * u::m, top + 4.f * u::m, -56.f * u::m);
    auto look = displacement (-10.f * u::m, top + 1.f * u::m, -66.f * u::m);
    switch (view) {
    case View::ride: {
      const auto span = 6.f * u::m;
      const auto turn = phase == Phase::running
                          ? line (z + span / 2) - line (z - span / 2)
                          : meters_t {};
      const auto heading = direction_of (displacement (turn, {}, span));
      eye = sled () + displacement ({}, 2.35f * u::m, {}) -
            along (heading, 4.2f * u::m);
      look = sled () + displacement ({}, .42f * u::m, {}) +
             along (heading, 3.f * u::m);
      break;
    }
    case View::bend:
      eye = displacement (
        3.f * u::m, bed (-32.f * u::m) + 4.f * u::m, -38.f * u::m);
      look = displacement (-8.f * u::m, bed (-32.f * u::m), -32.f * u::m);
      break;
    case View::shore:
      eye = displacement ({ -16, 7, -7 });
      look = displacement ({ 0, 1, 6 });
      break;
    case View::boat:
      eye = displacement (-8.f * u::m, 3.f * u::m, boat - 5.f * u::m);
      look = displacement ({}, 1.f * u::m, boat + 1.f * u::m);
      break;
    case View::bus:
      eye = displacement (bus - 17.f * u::m, top + 4.f * u::m, -65.f * u::m);
      look = displacement (bus - 6.f * u::m, top + 1.f * u::m, -70.f * u::m);
      break;
    default:
      break;
    }
    // Follow the friend's run from the side. Keep the chosen station for
    // the next dispatch and leave the lake, bus and rescue views alone.
    if (me && seat && seat != me && phase != Phase::ready &&
        phase != Phase::hauling && (view == View::gate || view == View::bend)) {
      eye = sled () + displacement ({ view == View::gate ? -5.f : 5.f, 3, -5 });
      look = sled () + displacement ({ 0, .65f, 1.5f });
    }
    auto lens = 62.f * u::deg;
    if (trailer) {
      const auto t = seconds_value (*trailer);
      const auto subject = sled () + displacement ({ 0, .84f, 0 });
      look = subject;
      lens = 48.f * u::deg;
      if (t < 1.75f) {
        eye = sled () + displacement ({ -2.4f + t, .58f, 2.9f });
      } else if (t < 4.7f) {
        eye = sled () + displacement ({ .5f, 1.82f, -3.4f });
        look += displacement ({ 0, -.16f, 2 });
        lens = 66.f * u::deg;
      } else if (t < 6.5f) {
        eye = displacement (
          -7.f * u::m, bed (-32.f * u::m) + 2.7f * u::m, -29.f * u::m);
      } else if (t < 9.5f) {
        eye = displacement ((3.f - (t - 6.5f)) * u::m,
                            bed (-32.f * u::m) + 4.f * u::m,
                            -38.f * u::m);
        look = displacement (
          -7.f * u::m, bed (-32.f * u::m) + .6f * u::m, -33.f * u::m);
      } else if (t < 12.75f) {
        eye = displacement ({ 5.7f, 1.6f, 6.f - (t - 9.5f) });
        lens = 42.f * u::deg;
      } else if (t < 15.25f) {
        eye = displacement (-19.f * u::m, top + 5.5f * u::m, -58.f * u::m);
        look = displacement (-11.f * u::m, top + 1.f * u::m, -67.f * u::m);
        lens = 56.f * u::deg;
      } else if (t < 18.25f) {
        eye = displacement (
          (-7.f - (t - 15.25f)) * u::m, top + 1.65f * u::m, -61.8f * u::m);
        look = displacement (-9.f * u::m, top + 1.1f * u::m, -65.8f * u::m);
        lens = 65.f * u::deg;
      } else if (t < 20.6f) {
        eye = sled () + displacement ({ -.9f, 1.95f, -3.65f });
        look += displacement ({ 0, -.45f, 2.5f });
        lens = 70.f * u::deg;
      } else if (t < 24.1f) {
        eye = displacement ({ 8.5f, 1.23f, 7.f + (t - 20.6f) * 1.2f });
        lens = 38.f * u::deg;
      } else {
        const auto pull = t - 24.1f;
        eye = displacement (
          { -6.f - 3 * pull, 3.f + 3.5f * pull, 18.f + 3 * pull });
        look = displacement ({ 0, 1.6f, 9.f - 2 * pull });
      }
    }
    camera.position = site.world (eye);
    const auto floor =
      mov::ground_under (input.surface, camera.position) + .65f * u::m;
    if (y_of (camera.position) < floor)
      camera.position = at_height (plan (camera.position), floor);
    camera.forward = direction_of (site.world (look) - camera.position);
    camera.eye_residual = {};
    camera.view = Mat4::look_at (
                    Vec3 (), direction_value (camera.forward), Vec3 (0, 1, 0)) *
                  Mat4::translation (-position_value (camera.position));
    camera.field_of_view = lens;
    input.capture_field_of_view = camera.field_of_view;
    input.hide_player = true;
    input.reveal_player = false;
    input.override_depth_of_field = FrameDepthOfField {};
  }

  // Both ends of every metre use the same section, even where the bank
  // meets the road. The sled rides that same frame, including the pitch
  // along the curve rather than the steeper slope projected onto Z.
  static Mat4 section (const Toboggan& run, meters_t s) {
    const auto tangent = direction_value (run.tangent (s));
    const auto right = normalized (cross (Vec3 (0, 1, 0), tangent));
    return Mat4::basis (right,
                        cross (tangent, right),
                        tangent,
                        displacement_value (
                          displacement (run.line (s), run.deck (s), s))) *
           Mat4::rotation (run.tilt (s), Vec3 (0, 0, 1));
  }

  Mat4 Toboggan::sled_frame () const {
    if (phase == Phase::running || phase == Phase::ready)
      return section (*this, z);
    auto pose = Mat4::translation (displacement_value (sled ()));
    if (phase == Phase::hauling) {
      const auto yaw = std::atan (meters_value (line (z + .5f * u::m) -
                                                line (z - .5f * u::m))) *
                       u::rad;
      return pose * Mat4::rotation (yaw, { 0, 1, 0 });
    }
    if (phase == Phase::flying || phase == Phase::missed) {
      const auto clearance = phase == Phase::missed ? height - ground_at (z)
                             : works.raft ? height - freeboard - heave ()
                                          : height;
      // Level the runners before touchdown, not after the nose has cut
      // through the boards. Leave the ramp at its full pitch.
      const auto pitch =
        libm::atan2 (-vertical, std::max (speed, 2.f * u::m / u::s));
      return pose * Mat4::rotation (
                      pitch * smoothstep (0.f, .7f, meters_value (clearance)),
                      { 1, 0, 0 });
    }
    if (phase == Phase::berries) {
      // Tip about the downhill wheel rather than burying it in the soil.
      const auto since = seconds_value (age);
      const auto roll =
        1.05f * (1.f - std::exp (-5.f * since) * std::cos (10.f * since)) *
        u::rad;
      return pose *
             Mat4::translation (Vec3 (
               0, .42f * libm::sin (roll) + .18f * (1 - libm::cos (roll)), 0)) *
             Mat4::rotation (roll, { 0, 0, 1 });
    }
    return pose;
  }

  static render::MeshPtr bend_panel (render::Renderer& r,
                                     const Toboggan& run,
                                     const model_mesh::Mesh& source,
                                     meters_t at) {
    auto panel =
      model_mesh::prepare (source, nullptr, render::surface_detail (r));
    for (auto& v : panel.vertices) {
      const auto s = at + v.pz * u::m;
      const auto frame = section (run, s);
      const auto offset = displacement (v.px * u::m, v.py * u::m, 0.f * u::m);
      const auto point = [&] (const Mat4& m) {
        return m.transform_point (displacement_value (offset));
      };
      const auto p = point (frame);
      // The outside rail stretches while the inside compresses. Include
      // twist and stretch in the inverse transpose, preserving baked AO.
      const auto along = (point (section (run, s + .01f * u::m)) -
                          point (section (run, s - .01f * u::m))) *
                         50.f;
      const auto jacobian = Mat4::basis (frame.transform_vector ({ 1, 0, 0 }),
                                         frame.transform_vector ({ 0, 1, 0 }),
                                         along);
      const auto n = NormalMat::from (jacobian).apply ({ v.nx, v.ny, v.nz });
      v.px = p[0];
      v.py = p[1];
      v.pz = p[2];
      v.nx = n[0];
      v.ny = n[1];
      v.nz = n[2];
    }
    return r.create_indexed_mesh (panel);
  }

  void Toboggan::draw (render::Renderer& renderer,
                       render::DrawList& d,
                       position_t eye) const {
    render::DrawList::Object world (d);
    // Retained parts carry their own world origin. Cancel the stream's
    // camera-relative translation before using its stack for local poses.
    d.translate (d.origin ());
    const auto axes = Mat4::basis (direction_value (site.across ()),
                                   { 0, 1, 0 },
                                   direction_value (site.forward));
    d.mult (axes);
    const auto relative_eye = position_value (eye) - position_value (site.at);
    const auto near = [&] (const Mat4& pose, meters_t reach) {
      return length (relative_eye - pose.transform_point ({})) <
             meters_value (reach);
    };
    const auto part = [&] (const model_mesh::Mesh& close,
                           const model_mesh::Mesh& far,
                           meters_t reach = 32.f * u::m,
                           int outfit = -1) {
      const auto& source = near (d.matrix (), reach) ? close : far;
      constexpr DisplayColor coats[] {
        { .83f, .17f, .08f }, { .15f, .32f, .65f }, { .96f, .65f, .13f },
        { .13f, .51f, .43f }, { .73f, .32f, .47f }, { .95f, .86f, .63f }
      };
      using Wardrobe = std::array<render::MeshPtr, 1 + std::size (coats)>;
      auto& models = renderer.cached_resource<Wardrobe> (
        &source, [] (render::Renderer&) { return Wardrobe {}; });
      auto& mesh = models[outfit + 1];
      if (!mesh) {
        model_mesh::PaintStyle paint;
        if (outfit >= 0)
          paint.body_colour = coats[outfit];
        mesh =
          model_mesh::bake (renderer, source, outfit >= 0 ? &paint : nullptr);
      }
      if (mesh)
        renderer.draw_mesh_at (*mesh, { d.matrix (), site.at });
    };
    struct Course {
      meters_t rise {};
      int bank = 0, ramp = 0;
      std::array<std::array<render::MeshPtr, 2>, 64> panels;
    };
    static constexpr int course_key = 0;
    auto& course = renderer.cached_resource<Course> (
      &course_key, [] (render::Renderer&) { return Course {}; });
    for (int i = -64; i < 0; ++i) {
      namespace track = run_track_model;
      const auto s = i * 1.f * u::m;
      const bool turn = i >= -45 && i < -17;
      const bool lip = i >= -5;
      auto& levels = course.panels[i + 64];
      if (rise != course.rise || (turn && course.bank != works.bank) ||
          (lip && course.ramp != works.ramp))
        levels = {};
      const bool detail = near (axes * section (*this, s), 30.f * u::m);
      auto& panel = levels[detail];
      if (!panel) {
        const auto& source =
          turn && works.bank  ? (detail ? track::bank : track::bank_far)
          : lip && works.ramp ? (detail ? track::ramp : track::ramp_far)
                              : (detail ? track::road : track::road_far);
        panel = bend_panel (renderer, *this, source, s);
      }
      if (panel)
        renderer.draw_mesh_at (*panel, { axes, site.at });
      if (i % 2 != 0) {
        d.push ();
        // Seat the cap against both stringers, but keep the posts plumb.
        auto support = section (*this, s);
        support.set (1, 0, 0);
        support.set (1, 1, 1);
        support.set (1, 2, 0);
        d.mult (support);
        part (track::trestle, track::trestle_far);
        d.pop ();
      }
    }
    course.rise = rise;
    course.bank = works.bank;
    course.ramp = works.ramp;
    const auto seconds = seconds_value (clock);
    const auto since = seconds_value (age);
    if (works.lift) {
      namespace tow = run_tow_model;
      for (int i = -64; i <= 0; ++i) {
        const auto s = i * 1.f * u::m;
        const auto next = s + 1.f * u::m;
        const auto across = meters_value (line (next) - line (s));
        const auto up = meters_value (bed (next) - bed (s));
        d.push ();
        d.translate (
          displacement (line (s) + tow_offset, bed (s) + 1.54f * u::m, s));
        d.rotate (std::atan (across) * u::rad, 0, 1, 0);
        d.rotate (-std::atan2 (up, std::hypot (1.f, across)) * u::rad, 1, 0, 0);
        if (i == -64)
          part (tow::head, tow::head_far);
        else if (!i)
          part (tow::tail, tow::tail_far);
        else if (i % 8 == 0)
          part (tow::tower, tow::tower_far);
        if (i < 0) {
          d.scale (1, 1, std::hypot (across, up, 1.f));
          part (tow::cable, tow::cable_far);
        }
        d.pop ();
      }
    }
    namespace fruit = run_berries_model;
    for (int i = 0; i < 52; ++i) {
      const auto s = -35.f + float (i % 8) * .69f;
      const auto x = -14.f + (i / 8) * .66f + .28f * std::sin (float (i));
      d.push ();
      d.translate (x, meters_value (ground_at (s * u::m)), s);
      d.rotate (i * 2.4f * u::rad, 0, 1, 0);
      // Fold only the bushes the sled pushes through. Keep the rider
      // visible as the wheels drop below the trestle.
      const auto hit =
        phase == Phase::missed || phase == Phase::berries
          ? (1 - smoothstep (
                   .6f, 1.9f, std::abs (x - meters_value (line (bend))))) *
              smoothstep (-1.6f, -.2f, meters_value (z) - s)
          : 0.f;
      d.push ();
      d.scale (
        1.15f, (.96f + .14f * std::sin (i * 3.1f)) * (1 - .8f * hit), 1.15f);
      part (fruit::bush, fruit::bush_far, 15.f * u::m);
      d.pop ();
      if (phase == Phase::berries && hit > .2f && since < 1.f) {
        for (int j = 0; j < 3; ++j) {
          d.push ();
          d.rotate (j * 2.1f * u::rad, 0, 1, 0);
          const auto t = since * (1 + .15f * j);
          d.translate (
            t * 1.3f, 1.1f - .8f * hit + t * (3 + i % 7 - 10 * t), 0);
          part (fruit::berry, fruit::berry_far, 12.f * u::m);
          d.pop ();
        }
      }
      d.pop ();
    }
    const auto h = meters_value (bed (start));
    namespace station = run_station_model;
    d.push ();
    d.translate (-10, h, -68);
    part (station::deck, station::deck_far, 52.f * u::m);
    d.pop ();
    d.push ();
    d.translate (-13.8f, h, -64);
    if (open)
      part (station::flag_open, station::flag_open_far);
    else
      part (station::flag_closed, station::flag_closed_far);
    d.pop ();
    d.push ();
    d.translate (-10.6f, h, -64);
    part (station::lever_base, station::lever_base_far);
    d.translate (0, .7f, 0);
    d.rotate ((manual ? .66f : -.66f) * u::rad, 1, 0, 0);
    part (station::lever_handle, station::lever_handle_far);
    d.pop ();
    if (works.queue) {
      d.push ();
      d.translate (-12, h, -67);
      part (station::queue, station::queue_far);
      d.pop ();
    }
    if (works.kiosk) {
      d.push ();
      d.translate (-6, h, -67);
      part (run_kiosk_model::kiosk, run_kiosk_model::kiosk_far, 45.f * u::m);
      d.pop ();
    }
    const auto person = [&] (int id, displacement_t p, bool seated, bool ice) {
      namespace guest = run_guests_model;
      d.push ();
      d.translate (p);
      const auto jacket = id % 6;
      const auto reach = 24.f * u::m;
      if (!seated)
        d.rotate (.035f * std::sin (seconds * 3.7f + id) * u::rad, 0, 0, 1);
      if (seated)
        part (guest::seated, guest::seated_far, reach, jacket);
      else
        part (guest::standing, guest::standing_far, reach, jacket);
      const bool flying = phase == Phase::flying || phase == Phase::splash;
      const bool afraid = id >= 7 && id % 2 == 0;
      for (int side : { -1, 1 }) {
        d.push ();
        d.translate (side < 0 ? guest::shoulder_neg : guest::shoulder_pos);
        const auto angle = seated            ? (afraid   ? -2.6f
                                                : flying ? 2.42f
                                                         : -1.3f)
                           : ice && side > 0 ? -1.65f
                                             : .2f;
        d.rotate (angle * u::rad, 1, 0, 0);
        if (side < 0)
          part (guest::arm_neg, guest::arm_neg_far, reach, jacket);
        else
          part (guest::arm_pos, guest::arm_pos_far, reach, jacket);
        d.pop ();
      }
      if (ice) {
        d.translate (guest::grip);
        part (guest::cone, guest::cone_far);
      }
      d.pop ();
    };
    if (open || bus > -36.f * u::m || view == View::bus) {
      namespace coach = run_bus_model;
      d.push ();
      d.translate (meters_value (bus) - 11, h, -70.5f);
      const auto settle = seconds_value (stop);
      d.rotate (-.055f * std::exp (-3.f * settle) * std::sin (10.f * settle) *
                  u::rad,
                0,
                0,
                1);
      part (coach::body, coach::body_far, 52.f * u::m);
      for (const auto& hub : { coach::wheel_fl,
                               coach::wheel_fr,
                               coach::wheel_rl,
                               coach::wheel_rr }) {
        d.push ();
        d.translate (hub);
        d.rotate (-meters_value (bus) / hub[1] * u::rad, 0, 0, 1);
        if (hub[2] < 0)
          d.rotate (PI * u::rad, 0, 1, 0);
        part (coach::wheel, coach::wheel_far);
        d.pop ();
      }
      d.pop ();
      for (int i = 0; i < arriving; ++i) {
        auto t = seconds_value (stop) - i;
        if (t < 0 || t >= (buying ? 7 : 4))
          continue;
        // Walk around the awning before turning toward the counter.
        const auto a = std::min (1.f, t / 2);
        const auto counter = std::clamp (t - 2, 0.f, 1.f);
        const auto b = std::max (0.f, (t - 3) / 4);
        person (7 + (batch * 4 + i) % 6,
                displacement (
                  { buying ? -9 + 3 * counter - 6 * b : -9 - .75f * t,
                    h + .05f * std::abs (std::sin (t * 9)),
                    buying ? -69 + 4.4f * a - 1.5f * std::max (0.f, 2 * b - 1)
                           : -69 + t }),
                false,
                buying && t > 3);
      }
    }
    int n = 0;
    for (auto [id, ice] : visitors) {
      person (id,
              displacement ({ -12.f + (works.queue ? 0.f : float (n % 3) - 1),
                              h,
                              -65.15f - .68f * n }),
              false,
              ice);
      ++n;
    }
    if (works.raft) {
      d.push ();
      d.translate (0, meters_value (heave ()), meters_value (landing ()));
      part (run_lake_model::raft, run_lake_model::raft_far, 46.f * u::m);
      d.pop ();
    }
    if (open || view == View::boat || splash > meters_t {}) {
      d.push ();
      d.translate (-4, .06f * std::sin (seconds * 2), meters_value (boat));
      d.rotate (.041f * std::cos (seconds * 1.8f) * u::rad, 0, 0, 1);
      part (run_lake_model::boat, run_lake_model::boat_far);
      if (view == View::boat)
        person (player, displacement ({ 0, .17f, 0 }), true, false);
      d.pop ();
    }
    if (phase == Phase::splash && since < 1.f) {
      d.push ();
      d.load_identity ();
      d.translate (site.at);
      d.mult (axes);
      d.color (.93f, .97f, 1.f);
      const auto t = since;
      for (int i = 0; i < 32; ++i) {
        const auto a = i * PI / 16, r = .55f + (1.5f + i % 5 * .3f) * t;
        d.push ();
        d.translate (r * std::cos (a),
                     .08f + (2.5f + i % 7 * .35f) * t - 5 * t * t,
                     meters_value (splash) + r * std::sin (a));
        d.scale (.13f, .085f, .14f);
        d.sphere (1.f * u::m, 9, 6);
        d.pop ();
      }
      d.pop ();
    }
    d.push ();
    d.mult (sled_frame ());
    if (phase == Phase::hauling) {
      d.push ();
      d.translate (0, .54f, 0);
      part (run_tow_model::hanger, run_tow_model::hanger_far);
      d.pop ();
    }
    part (run_sled_model::body, run_sled_model::body_far);
    for (int axle : { -1, 1 })
      for (int side : { -1, 1 }) {
        d.push ();
        d.translate (side * .42f, .18f, axle * .53f);
        d.rotate (meters_value (z - start) / .18f * u::rad, 1, 0, 0);
        if (side < 0)
          d.rotate (PI * u::rad, 0, 1, 0);
        part (run_sled_model::wheel, run_sled_model::wheel_far);
        d.pop ();
      }
    if (phase == Phase::running) {
      d.rotate (-.38f * tilt (z), 0, 0, 1);
      d.rotate (.14f * u::rad, 1, 0, 0);
    } else if (phase == Phase::landed) {
      d.rotate (.33f * std::exp (-5.f * since) * std::sin (17.f * since) *
                  u::rad,
                1,
                0,
                0);
    }
    if (phase != Phase::hauling)
      person (phase == Phase::ready && !seat ? player : rider,
              displacement ({ 0, -.08f, -.29f }),
              true,
              false);
    d.pop ();
  }
}
