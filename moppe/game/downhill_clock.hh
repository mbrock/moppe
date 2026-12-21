#ifndef MOPPE_GAME_DOWNHILL_CLOCK_HH
#define MOPPE_GAME_DOWNHILL_CLOCK_HH

#include <moppe/terrain/trail.hh>

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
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

    void step (std::span<const terrain::DownhillRun> runs,
               plan_extent_t period,
               std::optional<plan_position_t> rider,
               seconds_t dt,
               bool landed_clean);
    std::string reading (const terrain::DownhillRun& run) const;

  private:
    plan_position_t m_previous {};
    std::ptrdiff_t m_station = 0;
    std::ptrdiff_t m_progress = 0;
    std::size_t m_next_jump = 0;
    bool m_record = false;
  };
}

#endif
