#ifndef MOPPE_FLIGHT_FORMATION_HH
#define MOPPE_FLIGHT_FORMATION_HH

#include <moppe/terrain/local_evolution.hh>

#include <cstdint>
#include <memory>
#include <span>

namespace moppe::flight {
  inline constexpr meters_t datum = 50.0f * u::m;

  struct Recipe {
    terrain::Seed seed { 123 };
    int resolution = 2048;
    meters_t period = 10000.0f * u::m;
    terrain::EvolutionBackend backend = terrain::EvolutionBackend::Gpu;

    int preview_side () const;
  };

  struct Relief {
    int step, total;
    std::span<const terrain::SurfaceElevation> heights;
  };

  struct Country {
    Recipe recipe;
    terrain::ElevationField field;
    std::uint64_t fingerprint;
    seconds_t geology, evolution;
    terrain::LocalEvolutionBudget budget;
  };
  using World = std::shared_ptr<const Country>;

  // One generation, with its own workers and decision points. Only the
  // host thread drives the game. A stop joins all its borrowed work.
  class Formation {
  public:
    explicit Formation (Recipe recipe, bool preview = true, int extra = -1);
    ~Formation ();
    Formation (const Formation&) = delete;
    Formation& operator= (const Formation&) = delete;

    void poll ();
    // The span is valid until the next poll. The heights backing each
    // entry live until destruction. A finished world is independent.
    std::span<const Relief> history () const;
    World result () const;

  private:
    struct Run;
    std::unique_ptr<Run> m_run;
  };
}

#endif
