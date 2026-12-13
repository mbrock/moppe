#include <moppe/game/railway.hh>

#include <moppe/game/hud.hh>
#include <moppe/game/mesh_primitives.hh>

#include <cmath>
#include <string>

namespace moppe::game {
  void build_alpine_city (render::DrawList& dl);
  void build_train_car (render::DrawList& dl, bool locomotive);

  namespace rail {
    using namespace mesh_primitives;
    constexpr meters_t radius = 300.0f * u::m;
    constexpr meters_t height = 24.0f * u::m;
    constexpr radians_t quarter = tau / 4.0f;
    constexpr const char* stops[] = {
      "Central", "South Park", "West End", "North Peak"
    };

    direction_t outward (radians_t a) {
      return unit_direction (
        Vec3 (std::cos (radians_value (a)), 0, std::sin (radians_value (a))));
    }

    position_t point (radians_t a, meters_t side, meters_t up, meters_t z) {
      return position ((along (outward (a), radius + side) +
                        along (world_up, height + up) +
                        along (outward (a + quarter), z))
                         .numerical_value_in (u::m));
    }

    Mat4 frame (radians_t a) {
      return model_mesh::body_frame (
        point (a, m0, m0, m0), outward (a + quarter), world_up);
    }

    void viaduct (render::DrawList& dl) {
      const DisplayColor concrete (0.56f, 0.54f, 0.49f);
      const DisplayColor steel (0.24f, 0.29f, 0.32f);
      const DisplayColor yellow (1.0f, 0.73f, 0.12f);
      const DisplayColor teal (0.05f, 0.29f, 0.32f);
      constexpr int count = 480;
      const meters_t half =
        radius * std::tan (radians_value (tau) / (2 * count));
      for (int i = 0; i < count; ++i) {
        dl.push ();
        dl.mult (frame (tau * (float (i) / count)));
        const auto box = [&] (meters_t x0,
                              meters_t y0,
                              meters_t x1,
                              meters_t y1,
                              DisplayColor color) {
          const meters_t end = half * ((radius + x1) / radius) + 0.002f * u::m;
          emit_box (dl, x0, y0, -end, x1, y1, end, color);
        };
        box (-2.1f * u::m, -1.5f * u::m, 2.1f * u::m, -0.3f * u::m, concrete);
        if (i % 5 == 0)
          emit_box (dl,
                    -1.2f * u::m,
                    -height,
                    -0.9f * u::m,
                    1.2f * u::m,
                    -1.5f * u::m,
                    0.9f * u::m,
                    concrete);
        for (int j = -2; j <= 2; ++j) {
          const meters_t z = j * half * 0.4f;
          emit_box (dl,
                    -1.3f * u::m,
                    -0.3f * u::m,
                    z - 0.12f * u::m,
                    1.3f * u::m,
                    -0.16f * u::m,
                    z + 0.12f * u::m,
                    steel);
        }
        for (int sign : { -1, 1 }) {
          const meters_t x = sign * 0.75f * u::m;
          box (x - 0.07f * u::m,
               -0.16f * u::m,
               x + 0.07f * u::m,
               m0,
               DisplayColor (0.68f, 0.72f, 0.75f));
        }
        const int bay = (i + 6) % (count / 4) - 6;
        if (bay >= -6 && bay <= 5) {
          box (1.8f * u::m, -1.5f * u::m, 9.0f * u::m, 1.0f * u::m, concrete);
          box (2.2f * u::m, 1.0f * u::m, 2.5f * u::m, 1.02f * u::m, yellow);
          box (8.8f * u::m, 1.0f * u::m, 9.0f * u::m, 2.1f * u::m, teal);
          if (bay % 3 == 0)
            emit_box (dl,
                      6.5f * u::m,
                      -height,
                      -0.25f * u::m,
                      7.0f * u::m,
                      5.0f * u::m,
                      0.25f * u::m,
                      teal);
          box (3.8f * u::m, 5.0f * u::m, 9.2f * u::m, 5.3f * u::m, teal);
          box (4.0f * u::m, 4.93f * u::m, 4.2f * u::m, 5.0f * u::m, yellow);
        }
        dl.pop ();
      }
    }
  }

  bool Railway::at_platform () const {
    return m_elapsed >= run && (m_riding || m_destination == m_station);
  }

  bool Railway::step (seconds_t dt, const InputFrame& input) {
    m_elapsed += dt;
    while (m_elapsed >= interval) {
      m_elapsed -= interval;
      m_destination = (m_destination + 1) % 4;
    }
    if (input.toggle_mount && at_platform ()) {
      m_riding = !m_riding;
      m_station = m_destination;
      m_view = 0;
      return true;
    }
    if (input.cycle_camera) {
      m_view = (m_view + 1) % (m_riding ? 3 : 2);
      return true;
    }
    return false;
  }

  radians_t Railway::angle () const {
    // A half cosine brings every carriage smoothly to rest at the stop.
    const auto phase = std::min (m_elapsed, run) / run;
    return rail::quarter *
           (m_destination -
            0.5f *
              (1.0f + std::cos (phase.numerical_value_in (one) * 3.14159265f)));
  }

  FrameCameraReading Railway::camera () const {
    using namespace rail;
    const radians_t a = m_riding ? angle () : m_station * quarter;
    position_t eye, aim;
    if (m_view == 1) {
      eye = point (a, 290.0f * u::m, 285.0f * u::m, m0);
      aim = point (a, -radius, m0, m0);
    } else if (m_view == 2) {
      eye = point (a, m0, 3.2f * u::m, 21.5f * u::m);
      aim = point (a + 0.23f * u::rad, m0, 2.0f * u::m, m0);
    } else if (m_riding) {
      eye = point (a, 22.0f * u::m, 11.0f * u::m, 24.0f * u::m);
      aim = point (a, m0, 3.5f * u::m, 4.0f * u::m);
    } else {
      eye = point (a, 3.6f * u::m, 2.7f * u::m, 9.0f * u::m);
      aim = point (a, m0, 2.9f * u::m, 2.0f * u::m);
    }
    return { .position = eye,
             .forward =
               direction_of (quantity_cast<isq::displacement> (aim - eye)),
             .view = Mat4::look_at (position_value (eye),
                                    position_value (aim),
                                    direction_value (world_up)) };
  }

  void Railway::prepare (render::Renderer& r) {
    if (m_city)
      return;
    render::DrawList dl;
    build_alpine_city (dl);
    rail::viaduct (dl);
    m_city = r.create_mesh (dl);
    dl.clear ();
    build_train_car (dl, true);
    m_engine = r.create_mesh (dl);
    dl.clear ();
    build_train_car (dl, false);
    m_coach = r.create_mesh (dl);
  }

  void Railway::draw (render::Renderer& r) const {
    r.draw_mesh (*m_city, Mat4::identity ());
    for (int i = 0; i < 4; ++i) {
      const auto offset = ((1 - i) * 14.0f * u::m / rail::radius);
      r.draw_mesh (
        i ? *m_coach : *m_engine,
        rail::frame (angle () + offset.numerical_value_in (one) * u::rad));
    }
  }

  void Railway::prompt (render::Renderer& r, const Hud& hud) const {
    render::TextList text;
    std::string label;
    if (at_platform ())
      label = m_riding ? "Step off at " : "Board at ";
    else
      label = m_riding ? "Next: " : "Waiting at ";
    label += rail::stops[m_riding ? m_destination : m_station];
    label += "     Tab  View     Esc  Return";
    hud.draw_prompt (text,
                     at_platform () ? "F" : "Train",
                     label,
                     1.0f * opacity[one],
                     r.width_pts () * u::pt,
                     r.height_pts () * u::pt);
    r.draw_hud_text (text);
    r.draw_hud ({});
  }
}
