#ifndef MOPPE_GAME_DOWNHILL_CLOCK_HH
#define MOPPE_GAME_DOWNHILL_CLOCK_HH

#include <moppe/terrain/trail.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  struct EchoLap {
    std::uint32_t course;
    std::array<seconds_t, 3> marks;

    bool valid () const {
      const auto& [a, b, finish] = marks;
      return a > seconds_t {} && a < b && b < finish && finish <= 3600.f * u::s;
    }
  };

  // A local stopwatch. No course ownership or effect on the simulation.
  // Remember each personal best until the world is put away.
  struct DownhillClock {
    enum class Phase { Idle, Ready, Riding };
    Phase phase = Phase::Idle;
    std::size_t course = 0;
    seconds_t elapsed {};
    std::size_t laps = 0;
    seconds_t last {};
    std::size_t clean = 0;
    std::vector<seconds_t> best;

    enum class Echo { Off, Listening, Answering, Missed, Matched, Quiet };
    Echo echo = Echo::Off;
    std::size_t passed = 0;
    std::array<bool, 3> paired {};
    seconds_t quiet_age {};
    std::optional<EchoLap> first_lap () const;
    void answer (const EchoLap& lap);

    void step (std::span<const terrain::DownhillRun> runs,
               plan_extent_t period,
               std::optional<plan_position_t> rider,
               seconds_t dt,
               bool landed_clean,
               bool autumn_ride = false,
               bool coasting = false,
               bool outing = false);
    std::string reading (const terrain::DownhillRun& run) const;

  private:
    plan_position_t m_previous {};
    std::ptrdiff_t m_station = 0;
    std::ptrdiff_t m_progress = 0;
    std::size_t m_next_jump = 0;
    bool m_record = false;
    std::array<seconds_t, 3> m_marks {};
    std::optional<EchoLap> m_friend;
    seconds_t m_split {}, m_gap {}, m_widest {};
  };
}

#endif
