#include <moppe/environment.hh>
#include <moppe/game/downhill_clock.hh>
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
    if (phase == Phase::Finished) {
      m_hold -= dt;
      if (m_hold > seconds_t {} &&
          hypot (terrain::torus_offset (m_previous, *rider, period)) <
            150.f * u::m)
        return;
      phase = Phase::Idle;
    }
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
    if (phase == Phase::Ready) {
      if (const auto start = crossing (terrain::downhill_start_gate)) {
        phase = Phase::Riding;
        elapsed = dt - *start;
      } else if (closest - line.begin () >
                 std::ptrdiff_t (terrain::downhill_start_gate + 1)) {
        phase = Phase::Idle;
      }
    } else {
      if (landed_clean) {
        for (auto k = m_next_jump; k < run.jumps.size (); ++k) {
          if (hypot (line[run.jumps[k].landing] - p) < 17.f * u::m) {
            ++clean;
            m_next_jump = k + 1;
            break;
          }
        }
      }
      if (const auto finish = crossing (terrain::downhill_finish_gate (run))) {
        elapsed += *finish;
        phase = Phase::Finished;
        m_hold = 6.f * u::s;
        best.resize (runs.size ());
        auto& record = best[course];
        m_record = record == seconds_t {} || elapsed < record;
        if (m_record)
          record = elapsed;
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
    if (phase == Phase::Ready) {
      std::snprintf (text,
                     sizeof text,
                     "Downhill %zu   ·   %.0f m   ·   %zu %s",
                     course + 1,
                     meters_value (run.length),
                     run.jumps.size (),
                     run.jumps.size () == 1 ? "jump" : "jumps");
    } else {
      const bool done = phase == Phase::Finished;
      std::snprintf (text,
                     sizeof text,
                     "%s %zu   ·   %.2f s   ·   %zu/%zu clean%s",
                     done ? "Finish" : "Downhill",
                     course + 1,
                     seconds_value (elapsed),
                     clean,
                     run.jumps.size (),
                     done && m_record ? "   ·   Best" : "");
    }
    return text;
  }
}
