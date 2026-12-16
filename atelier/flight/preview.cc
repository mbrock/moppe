#include <atelier/flight/preview.hh>
#include <atelier/flight/shaders.hh>

#include <algorithm>
#include <cmath>

namespace moppe::flight {
  Preview::Preview (nhal::Device& device, const Recipe& recipe)
      : m_device (device), m_relief (device,
                                     shaders ().genesis,
                                     recipe.preview_side (),
                                     recipe.period,
                                     terrain::surface_elevation_point (datum)),
        m_period (recipe.period) {}

  Preview::~Preview () {
    release ();
  }

  void Preview::release () {
    m_relief.release_targets ();
    if (m_snapshot) {
      m_device.destroy (m_snapshot);
      m_snapshot = {};
    }
    m_from = m_to = -1;
  }

  nhal::Texture Preview::snapshot (std::span<const Relief> history,
                                   const View& destination,
                                   seconds_t time) {
    if (!m_snapshot || m_width != m_device.surface_width () ||
        m_height != m_device.surface_height ()) {
      release ();
      m_width = m_device.surface_width ();
      m_height = m_device.surface_height ();
      m_snapshot = m_device.create_texture (
        { m_width,
          m_height,
          m_device.surface_format (),
          nhal::usage_render_target | nhal::usage_sampled,
          1,
          "Last relief" });
      draw (history, 1.0f * proportion[one], destination, time, m_snapshot);
    }
    return m_snapshot;
  }

  void Preview::draw (std::span<const Relief> history,
                      proportion_t progress,
                      const View& destination,
                      seconds_t time,
                      nhal::Texture image) {
    const auto t = progress.numerical_value_in (one);
    const auto step = t * history.back ().total;
    auto b = std::ranges::lower_bound (history, step, {}, &Relief::step);
    if (b == history.end ())
      --b;
    const auto a = b == history.begin () ? b : b - 1;
    if (a->step != m_from || b->step != m_to) {
      m_relief.set_heights (terrain::surface_elevation_values (a->heights),
                            terrain::surface_elevation_values (b->heights));
      m_from = a->step;
      m_to = b->step;
    }
    const auto weight =
      (step - a->step) / std::max (1, b->step - a->step) * blend_weight[one];
    const auto aspect = static_cast<float> (m_device.surface_width ()) /
                        m_device.surface_height () * aspect_ratio[one];
    auto view = site::genesis_choreography (progress, time, aspect);
    // Keep the landing site under the centre of the map. Finish at
    // exactly the flight camera's bearing, elevation, pitch and lens.
    const auto glide = std::clamp ((t - 0.58f) / 0.42f, 0.0f, 1.0f);
    const auto k = glide * glide * (3.0f - 2.0f * glide);
    const auto yaw = destination.yaw.numerical_value_in (u::rad);
    const auto pitch = destination.pitch.numerical_value_in (u::rad);
    const auto aim = unit_direction (Vec3 (std::sin (yaw) * std::cos (pitch),
                                           std::sin (pitch),
                                           std::cos (yaw) * std::cos (pitch)));
    constexpr auto reach = 840.0f * u::m;
    const auto target = destination.eye + quantity_cast<isq::position_vector> (
                                            along (aim, reach));
    // Genesis draws a three by three patch of the torus. The tour can
    // start many laps from its origin.
    const auto wrap = [this] (meters_t x) {
      return x -
             std::floor ((x / m_period).numerical_value_in (one)) * m_period;
    };
    view.target = at_height (
      plan_position (wrap (x_of (plan (target))), wrap (z_of (plan (target)))),
      (1.0f - k) * y_of (view.target) + k * y_of (target));
    view.positive_z = true;
    // The survey has only a few metres of relief before uplift starts.
    view.contour = (1.0f + 19.0f * std::min (1.0f, t * 5.0f)) * u::m;
    view.distance *= 1.0f + 0.9f * view.map.numerical_value_in (one);
    view.heading =
      destination.yaw + (view.heading - 1.15f * heading[u::rad]) * (1.0f - k);
    view.pitch = (1.0f - k) * view.pitch - k * destination.pitch;
    view.fov_y =
      (1.0f - k) * view.fov_y + (k * 2.0f * std::atan (0.553f)) * u::rad;
    view.distance = (1.0f - k) * view.distance + k * reach;
    view.exaggeration = (1.0f - k) * view.exaggeration + k * scale_factor[one];
    m_relief.record (view, weight, image);
  }
}
