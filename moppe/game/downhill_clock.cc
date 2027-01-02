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
  namespace {
    constexpr auto echo_window = 2.f * u::s;
    constexpr auto coast_window = 6.f * u::s;
  }

  std::optional<EchoLap> DownhillClock::first_lap () const {
    if (!laps || echo == Echo::Off)
      return {};
    const EchoLap lap { static_cast<std::uint32_t> (course), m_marks };
    return lap.valid () ? std::optional (lap) : std::nullopt;
  }

  void DownhillClock::answer (const EchoLap& lap) {
    // Keep the first offer even if the leader leaves during our first lap.
    // Lock the target at the first blue posts of lap two.
    if (echo != Echo::Listening && !(echo == Echo::Answering && !passed))
      return;
    if (m_friend || lap.course != course)
      return;
    m_friend = lap;
    if (environment ("MOPPE_DOWNHILL_TRACE"))
      std::cerr << "moppe: answering friend at " << seconds_value (lap.marks[2])
                << " s\n";
  }

  void DownhillClock::step (std::span<const terrain::DownhillRun> runs,
                            plan_extent_t period,
                            std::optional<plan_position_t> rider,
                            seconds_t dt,
                            bool landed_clean,
                            bool autumn_ride,
                            bool coasting,
                            bool outing) {
    if (!rider || runs.empty ()) {
      phase = Phase::Idle;
      echo = Echo::Off;
      return;
    }
    if (course >= runs.size ())
      phase = Phase::Idle;
    if (phase == Phase::Idle) {
      echo = Echo::Off;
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
        if (((autumn_ride || outing) && !run.rally && run.jumps.size () >= 2) ||
            (outing && run.rally && run.points.size () > 63)) {
          echo = Echo::Listening;
          m_friend.reset ();
          passed = 0;
          paired = {};
          quiet_age = {};
          m_widest = {};
        }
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
      echo = Echo::Off;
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
        echo = Echo::Off;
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
      // First and last blue posts, then the chequered gate. Keep the
      // largest error: a sprint and a wait cannot cancel each other.
      const auto mark = [&] (seconds_t at) {
        m_split = at;
        if (echo == Echo::Listening)
          m_marks[passed] = at;
        else {
          m_gap = at - (m_friend ? m_friend->marks : m_marks)[passed];
          paired[passed] = abs (m_gap) <= echo_window;
          if (abs (m_gap) > abs (m_widest))
            m_widest = m_gap;
        }
        ++passed;
      };
      if ((echo == Echo::Listening || echo == Echo::Answering) && passed < 2) {
        // Some worlds only have a rally loop. Time two of its roadside
        // gates (station 21, then every ten samples) near the thirds.
        const auto gate =
          run.rally ? 21 + ((passed + 1) * line.size () / 3 - 21) / 10 * 10
          : passed  ? run.jumps.back ().landing
                    : run.jumps.front ().landing;
        if (const auto split = crossing (gate))
          mark (elapsed + *split);
      }
      if ((echo == Echo::Matched || echo == Echo::Missed) &&
          elapsed >= coast_window)
        echo = Echo::Off;
      if (echo == Echo::Matched && coasting)
        echo = Echo::Quiet;
      if (echo == Echo::Quiet && !coasting)
        echo = Echo::Off;
      if (echo == Echo::Quiet)
        quiet_age += dt;
      if (const auto finish = crossing (terrain::downhill_start_gate);
          finish && m_progress >= count - 5) {
        elapsed += *finish;
        if (echo == Echo::Listening || echo == Echo::Answering) {
          if (passed == 2) {
            mark (elapsed);
            echo = echo == Echo::Listening         ? Echo::Answering
                   : abs (m_widest) <= echo_window ? Echo::Matched
                                                   : Echo::Missed;
          } else {
            echo = Echo::Off;
          }
          passed = 0;
        } else {
          echo = Echo::Off;
        }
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
    if (echo == Echo::Quiet)
      return {};
    if (echo == Echo::Listening && !passed && elapsed < 5.f * u::s)
      return "Two echoes   ·   Lap 1";
    if (echo == Echo::Matched)
      return "3 / 3   ·   Coast";
    if (echo == Echo::Missed) {
      std::snprintf (text,
                     sizeof text,
                     "Lap 2   ·   %.1f s %s",
                     seconds_value (abs (m_widest)),
                     m_widest < seconds_t {} ? "early" : "late");
    } else if (echo == Echo::Answering && !passed && elapsed < 6.f * u::s) {
      std::snprintf (text,
                     sizeof text,
                     "%s   ·   Within %.0f s",
                     m_friend ? "Friend" : "Lap 2",
                     seconds_value (echo_window));
    } else if (echo == Echo::Answering && passed &&
               elapsed - m_split < 4.f * u::s) {
      std::snprintf (text,
                     sizeof text,
                     "%s   ·   %.1f s %s",
                     paired[passed - 1] ? "In time" : "Off beat",
                     seconds_value (abs (m_gap)),
                     m_gap < seconds_t {} ? "early" : "late");
    } else if (echo == Echo::Answering) {
      const char* posts[] = { run.rally ? "Gate 1" : "First blue",
                              run.rally ? "Gate 2" : "Last blue",
                              "Finish" };
      std::snprintf (
        text,
        sizeof text,
        "%s%s   ·   %.1f / %.1f s",
        m_friend ? "Friend   ·   " : "",
        posts[passed],
        seconds_value (elapsed),
        seconds_value ((m_friend ? m_friend->marks : m_marks)[passed]));
    } else if (echo == Echo::Listening && passed &&
               elapsed - m_split < 4.f * u::s) {
      std::snprintf (text,
                     sizeof text,
                     "%s   ·   %.1f s",
                     run.rally ? (passed == 1 ? "Gate 1" : "Gate 2")
                               : (passed == 1 ? "First blue" : "Last blue"),
                     seconds_value (m_split));
    } else if (run.rally && phase == Phase::Ready) {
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
