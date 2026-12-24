#include <moppe/game/game_session.hh>
#include <moppe/game/trail_goals.hh>

#include <fstream>
#include <iostream>
#include <utility>

namespace moppe::game {
  void TrailGoals::start (std::string path) {
    m_path = std::move (path);
    m_started = true;
    if (m_path.empty ())
      return;
    std::ifstream in (m_path);
    for (std::string id; in >> id;)
      for (int i = 0; i < count; ++i)
        if (badges[i].id == id)
          m_earned.set (i);
  }

  void TrailGoals::reset_visit () {
    m_waiting = {};
    m_age = m_flight = {};
  }

  void TrailGoals::award (Goal goal) {
    if (earned (goal))
      return;
    m_earned.set (goal);
    m_waiting.push (goal);
    if (!m_path.empty ()) {
      std::ofstream out (m_path, std::ios::app);
      if (!(out << badges[goal].id << std::endl))
        std::cerr << "moppe: could not save goal to " << m_path << '\n';
    }
  }

  std::optional<TrailGoals::Goal> TrailGoals::celebration () const {
    if (!m_waiting.empty ())
      return m_waiting.front ();
    return {};
  }

  void TrailGoals::step (const GameSession& session, seconds_t dt) {
    if (!m_waiting.empty ()) {
      m_age += dt;
      if (m_age >= duration) {
        m_waiting.pop ();
        m_age = {};
      }
    }
    const auto& logic = session.logic ();
    const auto& camp = logic.m_camp;
    if (camp.fire)
      award (spark);
    if (logic.m_doing == Doing::on_foot ()) {
      if (camp.asleep (logic.m_total_time))
        award (dreams);
      const auto& walker = session.walker ();
      if (walker.grounded () &&
          walker.velocity ().magnitude () > .4f * u::m / u::s) {
        if (walker.skating ())
          award (ice);
        if (logic.m_on_moon)
          award (moon);
      }
    }
    if (!earned (fish) && logic.m_fishing.creel.kept () > 0)
      award (fish);
    const auto& bike = session.bike ();
    if (!earned (sky) && logic.m_doing == Doing::driving (Machine::bike) &&
        !bike.grounded () && bike.boost_level () > .1f * proportion[one]) {
      m_flight += dt;
      if (m_flight >= 5.f * u::s)
        award (sky);
    } else {
      m_flight = {};
    }
  }
}
