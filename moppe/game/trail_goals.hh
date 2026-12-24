#pragma once

#include <moppe/gfx/math.hh>

#include <array>
#include <bitset>
#include <optional>
#include <queue>
#include <string>
#include <string_view>

namespace moppe::game {
  class GameSession;

  class TrailGoals {
  public:
    enum Goal { spark, dreams, sky, ice, fish, moon, count };
    struct Badge {
      std::string_view id, name, task;
    };
    static constexpr std::array<Badge, count> badges { {
      { "spark", "First Spark", "Light a campfire" },
      { "dreams", "Sweet Dreams", "Fall asleep" },
      { "sky", "Sky Rider", "Boost in the air for 5 seconds" },
      { "ice", "Ice Dancer", "Skate across the ice" },
      { "fish", "Reel Deal", "Keep a fish you caught" },
      { "moon", "Moon Boots", "Walk on the Moon" },
    } };
    static constexpr auto duration = 3.6f * u::s;

    // Empty path for scripted walks and captures. The player keeps
    // earned badges across worlds, separate from a session checkpoint.
    void start (std::string path);
    bool started () const {
      return m_started;
    }
    void step (const GameSession&, seconds_t dt);
    void reset_visit ();
    bool earned (Goal goal) const {
      return m_earned[goal];
    }
    auto total () const {
      return m_earned.count ();
    }
    std::optional<Goal> celebration () const;
    seconds_t age () const {
      return m_age;
    }

  private:
    void award (Goal goal);
    std::bitset<count> m_earned;
    std::queue<Goal> m_waiting;
    std::string m_path;
    bool m_started = false;
    seconds_t m_age {}, m_flight {};
  };
}
