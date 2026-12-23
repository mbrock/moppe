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

    // Even the cheapest scene is still missing frames. Let the host
    // reduce the cost of the full-size passes first.
    bool overloaded () const {
      return m_slow_windows >= 3;
    }

    // Pace at half the requested rate only as a last resort.
    bool half_rate () const {
      return m_half_rate;
    }

    // SceneLod smooths these changes for the trees and undergrowth.
    scale_factor_t vegetation_limit () const {
      return (.60f - .05f * m_lod_steps) * scale_factor[one];
    }

    // Discards the in-flight window after a cold start or camera cut so a
    // one-off spike does not trigger an unnecessary resolution step.
    void pause () {
      m_passing = std::max (m_passing, in_flight);
      m_sum = seconds (0.0f);
      m_scaler_sum = seconds (0.0f);
      m_count = 0;
      m_severe = false;
      m_pressure_windows = 0;
      m_slow_windows = 0;
      m_lod_steps = 0;
      m_cadence_windows = 0;
      reset_probe ();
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
                  seconds_t scaler_time = seconds (0.0f),
                  bool adaptive = false) {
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
        reset_probe ();
      }
      if (!(gpu_time > seconds (0.0f)) || !(period > seconds (0.0f)))
        return;
      if (m_passing > 0) {
        --m_passing;
        return;
      }
      m_sum += gpu_time;
      m_scaler_sum += scaler_time;
      // The first frames on a large display can take 50 ms apiece.
      // Shorten the measurement only when every sample misses by
      // more than 60%. At the floor always measure full windows for
      // pacing, even if the host cannot lower its display resolution.
      const bool at_floor = m_under_pressure && m_step == floor_step;
      m_severe = adaptive && !m_half_rate && gpu_time > period * 1.6f &&
                 (!m_count || m_severe);
      if (++m_count < (m_severe && !at_floor ? window / 2 : window))
        return;
      const seconds_t mean = m_sum / float (m_count);
      const seconds_t scaler = m_scaler_sum / float (m_count);
      m_sum = seconds (0.0f);
      m_scaler_sum = seconds (0.0f);
      m_count = 0;

      update_display_load (mean, period, at_floor, adaptive);
      const auto ceiling =
        m_half_rate ? std::min (steps, floor_step + floor_step / 8) : steps;
      const seconds_t budget =
        seconds_t (period * headroom) * (m_half_rate ? 2.f : 1.f);
      // At full size one resolution step costs about 6% of the pixels.
      // If the device scaler alone takes twice that share of the budget,
      // try the portable resolve before shedding still more detail.
      // Otherwise wait for the floor. A single spike cannot switch paths.
      const bool costly = scaler >= budget * 0.125f;
      const bool change =
        m_under_pressure
          ? !m_half_rate && m_step == steps && mean < budget * 0.80f
          : (costly || m_step == floor_step) && mean > budget;
      m_pressure_windows = change ? m_pressure_windows + 1 : 0;
      if (m_pressure_windows >= (m_under_pressure ? 8 : 2)) {
        m_under_pressure = !m_under_pressure;
        pause ();
        // Measure the change at the same size before moving another step.
        return;
      }

      if (!adjust_pixels (mean, period, budget, ceiling, adaptive))
        return;
      const proportion_t most =
        float (ceiling * ceiling) / float (steps * steps) * proportion[one];
      m_pixels = std::clamp (m_pixels, least, most);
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
    static constexpr int max_lod_steps = 3;

    void reset_probe () {
      m_steady_windows = 0;
      m_probe_ceiling = steps;
      m_probed = false;
    }

    void update_display_load (seconds_t mean,
                              seconds_t period,
                              bool at_floor,
                              bool adaptive) {
      // A 17 ms frame on a 60 Hz panel can still cost a refresh.
      // Give a small miss time to recover on simpler crowns before
      // asking for a smaller output for the rest of play.
      const auto threshold = m_lod_steps == max_lod_steps ? 1.f : 1.06f;
      if (at_floor && mean > period * threshold)
        m_slow_windows = m_severe ? 3 : std::min (3, m_slow_windows + 1);
      else
        m_slow_windows = 0;

      // Through dense treetops the vertex cost can rise even with
      // the fewest pixels. Hand off the crowns a little sooner while
      // missing 60. Restore them before spending spare time on pixels.
      if (!adaptive || !at_floor || m_half_rate || mean < period * .88f)
        m_lod_steps = std::max (0, m_lod_steps - 1);
      else if (mean > period)
        m_lod_steps = std::min (max_lod_steps, m_lod_steps + 1);

      // A sustained drop below 48 fps at minimum detail merits pacing
      // at 30. Give the larger drawable time to yield first. At 30
      // spend at most another eighth on each axis. This bounds the cost
      // of returning to 60 and avoids getting stuck on a beautiful but
      // slow frame. Even if all work scaled with area, a frame that
      // fits the usual GPU budget at the floor can pass the return test.
      if (adaptive) {
        const bool change = m_half_rate ? mean < period * 1.15f
                                        : at_floor && mean > period * 1.25f;
        m_cadence_windows = change ? m_cadence_windows + 1 : 0;
        if (m_cadence_windows >= (m_half_rate ? 4 : 8)) {
          m_half_rate = !m_half_rate;
          pause ();
        }
      } else {
        m_half_rate = false;
        m_cadence_windows = 0;
      }
    }

    bool adjust_pixels (seconds_t mean,
                        seconds_t period,
                        seconds_t budget,
                        int ceiling,
                        bool adaptive) {
      const scale_factor_t toward = seconds_value (seconds_t (budget * rest)) /
                                    seconds_value (mean) * scale_factor[one];
      // Only a successful probe on a stable, reduced scene may spend
      // the reserve down to 16 ms. A miss goes straight back to the
      // usual 15 ms budget, with no second probe on the same view.
      const bool reduced = adaptive && m_under_pressure && !m_half_rate;
      const auto stretch = period * .96f;
      const auto limit = reduced && m_probed ? stretch : budget;
      if (mean > limit) {
        // A drop can skip a step. Keep the failed ceiling even
        // while recovering the intermediate sizes.
        if (m_probed)
          m_probe_ceiling = m_step - 1;
        m_probed = false;
        // At boot a large desktop can be paying for two or three
        // refreshes per frame. Reach a usable size within a few
        // windows, retaining the usual gentle changes near budget.
        const auto drop =
          adaptive && mean > 1.65f * budget ? .40f * scale_factor[one] : fall;
        m_pixels *= std::max (toward, drop).numerical_value_in (one);
      } else if (mean < budget * quiet) {
        m_pixels *= std::min (toward, rise).numerical_value_in (one);
        m_probe_ceiling = steps;
        m_probed = false;
      } else {
        // Try one step after four steady windows. In a reduced
        // scene about a third of the frame is spent on shadows,
        // culling and full-size passes, so charge only the remaining
        // two thirds for the extra pixels. Don't repeat a failed
        // probe on a stable view.
        const auto probe = reduced ? stretch : budget;
        const int next = m_step + 1;
        const int area = m_step * m_step;
        const int added = next * next - area;
        const auto cost = mean * (area + (reduced ? 2.f / 3.f : 1.f) * added);
        if (next > std::min (ceiling, m_probe_ceiling) || cost > probe * area) {
          m_steady_windows = 0;
          return false;
        }
        if (++m_steady_windows < 4)
          return false;
        m_probed = true;
        m_pixels =
          float (next * next) / float (steps * steps) * proportion[one];
      }
      m_steady_windows = 0;
      return true;
    }

    int m_step = steps;
    // The share of the scene's pixels the steps follow.
    proportion_t m_pixels = 1.0f * proportion[one];
    seconds_t m_sum = seconds (0.0f);
    seconds_t m_scaler_sum = seconds (0.0f);
    int m_count = 0, m_passing = 0;
    int m_pressure_windows = 0, m_slow_windows = 0;
    int m_cadence_windows = 0, m_lod_steps = 0;
    bool m_half_rate = false, m_severe = false;
    int m_steady_windows = 0, m_probe_ceiling = steps;
    bool m_probed = false;
    bool m_under_pressure = false;
  };
}

#endif
