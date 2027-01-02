#ifndef MOPPE_GAME_WORLD_LOADING_HH
#define MOPPE_GAME_WORLD_LOADING_HH

#include <moppe/game/generated_world.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/game/world_survey.hh>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace moppe::game {
  // One line of the loading log: what the loader started doing, and when.
  struct LoadingEvent {
    std::string title;
    quantity<si::second, double> elapsed;
  };

  // A main-thread reading of the loader for one frame of the loading
  // screen.  The text is whatever the worker last reported; progress is a
  // real measurement of the share of the current stage done when it has
  // one, and empty when it does not.  There is no schedule of expected
  // durations.
  struct LoadingStatus {
    std::string title;
    std::string detail;
    std::optional<proportion_t> progress;
    seconds_t elapsed = 0.0f * u::s;
    std::uint32_t seed = 0;
    std::vector<LoadingEvent> events;
    // These are the two plates the view actually uses. An unread
    // publication stays with the worker until playback can take it.
    SurveyImage previous, image;
    render::Survey view;
    SurveyChart roads;
    opacity_t ink {};
  };

  // The finished-world cache selected at launch, or empty for none.
  std::string bundled_world_cache ();

  class WorldLoadingState;

  // Owns one build at a time. A worker can run the entire build or a
  // single-threaded host can advance it between frames. Neither borrows
  // the application object that requested the build.
  class WorldLoading {
  public:
    WorldLoading (const terrain::WorldRecipe& recipe,
                  WorldCacheConfig cache_config);
    ~WorldLoading ();

    WorldLoading (const WorldLoading&) = delete;
    WorldLoading& operator= (const WorldLoading&) = delete;

    void start (const WorldParams& world,
                terrain::WorldRecipe recipe,
                bool show_survey = false);
    // Run the same build synchronously without a window for packaging.
    static void bake (const WorldParams& world,
                      const terrain::WorldRecipe& recipe,
                      const std::string& directory);
    bool surveying () const {
      return m_surveying;
    }
    void release_survey ();

    // Describe the current work.  Ordinarily called from the generation
    // thread; the application may also report its own finishing steps.
    void report (std::string title,
                 std::string detail,
                 std::optional<proportion_t> progress = std::nullopt);

    // Call once per frame. On a threadless host this also advances the
    // build. Non-null exactly once per build, after its final stage.
    std::unique_ptr<GeneratedWorld> take_completed_world ();

    LoadingStatus status ();

  private:
    struct Build;
    std::shared_ptr<WorldLoadingState> m_state;
    std::unique_ptr<Build> m_build;
    SurveyPlayback m_playback;
    bool m_surveying = false;
  };
}

#endif
