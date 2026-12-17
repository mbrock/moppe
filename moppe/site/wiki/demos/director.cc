#include <moppe/game/play_director.hh>
#include <moppe/site/wiki/simulation.hh>

namespace moppe::site {
  void director (const Lanes& controls, Trace& samples) {
    game::PlayDirector director;
    int ticks = 0;
    for (int step = 0; step <= 12; ++step) {
      const auto plan =
        director.read ({ .menu = controls[1] != 0 && step >= 4 && step <= 9,
                         .connected = controls[2] != 0 });
      if (step && plan.pilot != game::Pilot::paused)
        ++ticks;
      samples.push_back ({ float (ticks),
                           float (plan.pilot == game::Pilot::coast),
                           float (plan.pilot == game::Pilot::paused),
                           float (plan.hands == game::Hands::dialog) });
    }
  }
}
