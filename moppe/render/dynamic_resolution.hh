#ifndef MOPPE_RENDER_DYNAMIC_RESOLUTION_HH
#define MOPPE_RENDER_DYNAMIC_RESOLUTION_HH

#include <moppe/gfx/math.hh>

#include <algorithm>
#include <cmath>

namespace moppe::render {
  // Holds a frame rate by shedding the 3D scene's resolution: told each
  // frame's GPU time and how often frames are due, it yields the share of
  // its ordinary width and height the scene should be drawn at, from three
  // eighths to the whole in thirty-seconds.
  //
  // A frame's cost follows the scene's pixels only in part: the passes at
  // the drawable's size, the shadows, and the vertex work stay. So nothing
  // is fitted. Every few frames the mean GPU time is compared with the
  // budget, a little under the frame's period; over it, or under a quiet
  // band below it, the pixel count is scaled by the ratio of where the
  // time should rest to where it is -- sharply down, gently up -- and so
  // on until the time comes to rest in the band. The band is wider than
  // what one step of share changes, so a steady view settles on a step
  // rather than hunting between two. A changed share takes a few frames
  // to show in the timings, which are passed over.
  class DynamicResolution {
  public:
    // Thirty-seconds of the scene's ordinary size, and the fewest drawn.
    static constexpr int steps = 32, fewest = 12;
    // Frames whose GPU time is averaged before the share may change, and
    // frames already in flight at the old share when it does.
    static constexpr int window = 8, in_flight = 4;
    // The GPU's part of a frame's period; the bottom of the quiet band
    // and where the time is steered to, as parts of that budget.
    static constexpr proportion_t headroom = 0.90f * proportion[one],
                                  quiet = 0.85f * proportion[one],
                                  rest = 0.925f * proportion[one];
    // The most the pixel count changes at once, down and up.
    static constexpr scale_factor_t fall = 0.70f * scale_factor[one],
                                    rise = 1.10f * scale_factor[one];

    // The share of its ordinary width and height the scene is drawn at.
    proportion_t share () const {
      return float (m_step) / float (steps) * proportion[one];
    }

    // Let expensive reconstruction yield under sustained load. Keep the
    // cheaper method until full resolution has had headroom for a while.
    bool under_pressure () const {
      return m_under_pressure;
    }

    // Discards the in-flight window after a cold start or camera cut so a
    // one-off spike does not trigger an unnecessary resolution step.
    void pause () {
      m_passing = std::max (m_passing, in_flight);
      m_sum = seconds (0.0f);
      m_scaler_sum = seconds (0.0f);
      m_count = 0;
      m_pressure_windows = 0;
      m_steady_windows = 0;
      m_tried_step = 0;
    }

    // One frame's GPU time, where frames are due every `period`.
    // `minimum_share` may raise the floor above `fewest / steps` (for
    // example to stay within a hardware temporal scaler's max scale factor).
    // Include the device scaler in gpu_time. Also report its own time
    // when it can be replaced by the portable resolve.
    void observe (seconds_t gpu_time,
                  seconds_t period,
                  proportion_t minimum_share = float (fewest) / float (steps) *
                                               proportion[one],
                  seconds_t scaler_time = seconds (0.0f)) {
      const int floor_step =
        std::clamp (int (std::ceil (minimum_share.numerical_value_in (one) *
                                    float (steps))),
                    fewest,
                    steps);
      const proportion_t least = float (floor_step * floor_step) /
                                 float (steps * steps) * proportion[one];
      if (m_step < floor_step) {
        m_step = floor_step;
        m_pixels = std::max (m_pixels, least);
        m_steady_windows = 0;
        m_tried_step = 0;
      }
      if (!(gpu_time > seconds (0.0f)) || !(period > seconds (0.0f)))
        return;
      if (m_passing > 0) {
        --m_passing;
        return;
      }
      m_sum += gpu_time;
      m_scaler_sum += scaler_time;
      if (++m_count < window)
        return;
      const seconds_t mean = m_sum / float (m_count);
      const seconds_t scaler = m_scaler_sum / float (m_count);
      m_sum = seconds (0.0f);
      m_scaler_sum = seconds (0.0f);
      m_count = 0;

      const seconds_t budget = seconds_t (period * headroom);
      // At full size one resolution step costs about 6% of the pixels.
      // If the device scaler alone takes twice that share of the budget,
      // try the portable resolve before shedding still more detail.
      // Otherwise wait for the floor. A single spike cannot switch paths.
      const bool costly = scaler >= budget * 0.125f;
      const bool change = m_under_pressure
                            ? m_step == steps && mean < budget * 0.80f
                            : (costly || m_step == floor_step) && mean > budget;
      m_pressure_windows = change ? m_pressure_windows + 1 : 0;
      if (m_pressure_windows >= (m_under_pressure ? 8 : 2)) {
        m_under_pressure = !m_under_pressure;
        pause ();
        // Measure the change at the same size before moving another step.
        return;
      }

      const scale_factor_t toward = seconds_value (seconds_t (budget * rest)) /
                                    seconds_value (mean) * scale_factor[one];
      if (mean > budget) {
        m_pixels *= std::max (toward, fall).numerical_value_in (one);
      } else if (mean < budget * quiet) {
        m_pixels *= std::min (toward, rise).numerical_value_in (one);
        m_tried_step = 0;
      } else {
        // At larger shares a whole step can fit inside the quiet band.
        // Try it only when four windows could each pay for every extra
        // pixel even if the entire frame cost scaled with pixel count.
        // Geometry can also change tier. If the step fails, do not
        // repeat it on the same steady view.
        const int next = m_step + 1;
        if (next > steps || next == m_tried_step ||
            mean * (next * next) > budget * (m_step * m_step)) {
          m_steady_windows = 0;
          return;
        }
        if (++m_steady_windows < 4)
          return;
        m_tried_step = next;
        m_pixels =
          float (next * next) / float (steps * steps) * proportion[one];
      }
      m_steady_windows = 0;
      m_pixels = std::clamp (m_pixels, least, 1.0f * proportion[one]);
      const int step = std::clamp (
        int (std::lround (std::sqrt (m_pixels.numerical_value_in (one)) *
                          float (steps))),
        floor_step,
        steps);
      if (step != m_step) {
        m_step = step;
        m_passing = in_flight;
      }
    }

  private:
    int m_step = steps;
    // The share of the scene's pixels the steps follow.
    proportion_t m_pixels = 1.0f * proportion[one];
    seconds_t m_sum = seconds (0.0f);
    seconds_t m_scaler_sum = seconds (0.0f);
    int m_count = 0, m_passing = 0;
    int m_pressure_windows = 0;
    int m_steady_windows = 0, m_tried_step = 0;
    bool m_under_pressure = false;
  };
}

#endif
