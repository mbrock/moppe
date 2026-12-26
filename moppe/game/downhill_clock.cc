#include <moppe/environment.hh>
#include <moppe/game/downhill_clock.hh>
#include <moppe/platform/input.hh>
#include <moppe/spatial/geometry.hh>
#include <moppe/terrain/downhill.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>

namespace moppe::game {
  void DownhillClock::step (std::span<const terrain::DownhillRun> runs,
                            plan_extent_t period,
                            std::optional<plan_position_t> rider,
                            seconds_t dt,
                            bool landed_clean) {
    if (!rider || runs.empty ()) {
      phase = Phase::Idle;
      return;
    }
    if (course >= runs.size ())
      phase = Phase::Idle;
    if (phase == Phase::Idle) {
      // Only a rider behind a start can arm the clock.
      for (std::size_t i = 0; i < runs.size (); ++i) {
        const auto& run = runs[i];
        const auto offset =
          terrain::torus_offset (run.points[run.start], *rider, period);
        if (hypot (offset) > 9.f * u::m)
          continue;
        if (std::abs (dot (plan_value (offset),
                           plan_value (spatial::right_of (run.heading ())))) >
            meters_value (run.half_width))
          continue;
        phase = Phase::Ready;
        course = i;
        elapsed = {};
        laps = 0;
        last = {};
        clean = m_next_jump = 0;
        m_previous = run.points[run.start] + offset;
        return;
      }
      return;
    }
    const auto& run = runs[course];
    const auto& line = run.points;
    const auto p = terrain::nearest_image (*rider, m_previous, period);
    // A respawn, a teleport or cutting a corner voids the attempt.
    const auto closest = std::ranges::min_element (
      line, {}, [p] (plan_position_t q) { return dot (p - q, p - q); });
    if (hypot (p - m_previous) > 8.f * u::m ||
        hypot (p - *closest) > run.half_width + 1.6f * u::m) {
      phase = Phase::Idle;
      return;
    }
    // Interpolate between simulation steps at the plane of the gate.
    const auto crossing = [&] (std::size_t i) -> std::optional<seconds_t> {
      const auto axis = line[i + 1] - line[i - 1];
      const auto before = dot (m_previous - line[i], axis);
      const auto after = dot (p - line[i], axis);
      if (before >= square_meters_t {} || after < square_meters_t {})
        return {};
      const auto t = -before / (after - before);
      const auto at = m_previous + (p - m_previous) * t;
      if (hypot (at - line[i]) > run.half_width)
        return {};
      return dt * t;
    };
    const auto station = closest - line.begin ();
    if (phase == Phase::Ready) {
      if (const auto start = crossing (terrain::downhill_start_gate)) {
        phase = Phase::Riding;
        elapsed = dt - *start;
        m_station = station;
        m_progress = 0;
      } else if (station > std::ptrdiff_t (terrain::downhill_start_gate + 1)) {
        phase = Phase::Idle;
      }
    } else {
      // Count signed travel through the seam. Backing up across the
      // gantry and riding forward again earns no lap.
      const auto count = std::ptrdiff_t (line.size () - 1);
      const auto delta = station - m_station;
      m_progress += delta > count / 2    ? delta - count
                    : delta < -count / 2 ? delta + count
                                         : delta;
      m_station = station;
      if (landed_clean) {
        for (auto k = m_next_jump; k < run.jumps.size (); ++k) {
          if (hypot (line[run.jumps[k].landing] - p) < 17.f * u::m) {
            ++clean;
            m_next_jump = k + 1;
            break;
          }
        }
      }
      if (const auto finish = crossing (terrain::downhill_start_gate);
          finish && m_progress >= count - 5) {
        elapsed += *finish;
        ++laps;
        last = elapsed;
        best.resize (runs.size ());
        auto& record = best[course];
        m_record = record == seconds_t {} || elapsed < record;
        if (m_record)
          record = elapsed;
        elapsed = dt - *finish;
        m_progress = 0;
        clean = m_next_jump = 0;
        if (environment ("MOPPE_DOWNHILL_TRACE"))
          std::cerr << "moppe: " << reading (run) << '\n';
      } else {
        elapsed += dt;
      }
    }
    m_previous = p;
  }

  std::string DownhillClock::reading (const terrain::DownhillRun& run) const {
    char text[120];
    if (run.rally && phase == Phase::Ready) {
      std::snprintf (text,
                     sizeof text,
                     platform::touch_controls ()
                       ? "%s   ·   %.0f m"
                       : "%s   ·   %.0f m   ·   Hold W",
                     run.name.c_str (),
                     meters_value (run.length));
    } else if (phase == Phase::Ready) {
      std::snprintf (text,
                     sizeof text,
                     "%s   ·   %.0f m   ·   %zu %s",
                     run.name.c_str (),
                     meters_value (run.length),
                     run.jumps.size (),
                     run.jumps.size () == 1 ? "jump" : "jumps");
    } else if (laps && elapsed < 6.f * u::s) {
      std::snprintf (text,
                     sizeof text,
                     "%s   ·   Lap %zu   ·   %.2f s%s",
                     run.name.c_str (),
                     laps,
                     seconds_value (last),
                     m_record ? "   ·   Best" : "");
    } else if (run.rally) {
      std::snprintf (text,
                     sizeof text,
                     "%s   ·   Lap %zu   ·   %.2f s",
                     run.name.c_str (),
                     laps + 1,
                     seconds_value (elapsed));
    } else {
      std::snprintf (text,
                     sizeof text,
                     "%s   ·   Lap %zu   ·   %.2f s   ·   %zu/%zu clean",
                     run.name.c_str (),
                     laps + 1,
                     seconds_value (elapsed),
                     clean,
                     run.jumps.size ());
    }
    return text;
  }
}
