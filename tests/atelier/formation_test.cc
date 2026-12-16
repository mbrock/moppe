#include <atelier/flight/formation.hh>

#include <moppe/terrain/elevation_hash.hh>

#include <tests/test.hh>

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <thread>

namespace moppe::flight::test {
  namespace {
    Recipe small () {
      Recipe r;
      r.backend = terrain::EvolutionBackend::Cpu;
      r.resolution = 128;
      return r;
    }

    World finish (Formation& run) {
      using namespace std::chrono;
      const auto limit = steady_clock::now () + std::chrono::seconds (60);
      while (!run.result ()) {
        run.poll ();
        if (steady_clock::now () > limit)
          throw std::runtime_error ("Terrain generation did not settle");
        std::this_thread::sleep_for (milliseconds (1));
      }
      run.poll ();
      return run.result ();
    }
  }

  MOPPE_TEST (flight_elects_all_plates_before_publishing_the_world) {
    World kept;
    {
      Formation run (small (), true, 17);
      kept = finish (run);
      const auto views = run.history ();
      MOPPE_CHECK (views.size () == 16);
      MOPPE_CHECK (views.front ().step == 0);
      MOPPE_CHECK (views.back ().step == 40);
      MOPPE_CHECK (std::ranges::count (views, 17, &Relief::step) == 1);
      int prior = -1;
      for (const auto& view : views) {
        MOPPE_CHECK (view.step > prior && view.total == 40);
        MOPPE_CHECK (view.heights.size () == 128 * 128);
        prior = view.step;
      }
      MOPPE_CHECK (terrain::elevation_hash (views.back ().heights) ==
                   kept->fingerprint);
      MOPPE_CHECK (terrain::elevation_hash (views.front ().heights) !=
                   kept->fingerprint);
    }
    Formation quiet (small (), false);
    const auto other = finish (quiet);
    MOPPE_CHECK (quiet.history ().empty ());
    MOPPE_CHECK (kept->fingerprint == other->fingerprint);
    MOPPE_CHECK (kept->field (plan_position (123, -44)) ==
                 other->field (plan_position (123, -44)));
  }

  MOPPE_TEST (flight_stops_during_survey_and_during_erosion) {
    using namespace std::chrono;
    for (int i = 0; i < 4; ++i) {
      Formation early (small ());
    }
    Formation running (small ());
    const auto limit = steady_clock::now () + std::chrono::seconds (30);
    while (running.history ().size () < 2) {
      running.poll ();
      MOPPE_CHECK (steady_clock::now () < limit);
      std::this_thread::sleep_for (milliseconds (1));
    }
  }

  MOPPE_TEST (flight_refuses_invalid_preview_lattices) {
    for (int n : { 0, 64, 129, 513, 8192 }) {
      auto r = small ();
      r.resolution = n;
      try {
        Formation bad (r);
        MOPPE_CHECK (false);
      } catch (const std::invalid_argument&) {}
    }
  }
}
