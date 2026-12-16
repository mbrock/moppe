#ifndef MOPPE_GAME_WORLD_SURVEY_HH
#define MOPPE_GAME_WORLD_SURVEY_HH

#include <moppe/render/survey.hh>
#include <moppe/terrain/local_evolution.hh>
#include <moppe/terrain/world_recipe.hh>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace moppe::terrain {
  struct RoadNetwork;
}

namespace moppe::game {
  // A published map owns its small raster even if the player has
  // already started a different world. Nothing points into the solver.
  struct SurveyMap {
    enum class Source { sketch, evolution, surface };
    Source source;
    std::uint32_t side;
    meters_t period, sea_level;
    terrain::SurfaceElevation low, high;
    std::span<const terrain::SurfaceElevation> heights;
  };
  using SurveyImage = std::shared_ptr<const SurveyMap>;

  // A small chart of the built roads in relief model coordinates. A
  // segment can run beyond the sheet so it stays continuous over a seam.
  struct SurveyRoads {
    struct Line {
      std::vector<plan_position_t> points;
      bool main;
    };
    std::vector<Line> lines;
    std::optional<plan_position_t> home;
    std::string name;
  };
  using SurveyChart = std::shared_ptr<const SurveyRoads>;

  // One writer on the world builder. Two maps on screen, one waiting
  // and one being filled. If all four are held, skip this intermediate
  // sample rather than stalling the solver.
  class WorldSurvey {
  public:
    explicit WorldSurvey (const terrain::WorldRecipe& recipe);
    std::uint32_t side () const;
    SurveyImage sketch () const;
    SurveyChart trace (const terrain::RoadNetwork&) const;
    SurveyImage record (SurveyMap::Source source,
                        const terrain::EvolutionPreview::Copy& read) const;
    SurveyImage surface (const map::SurfaceGeometry&) const;

  private:
    struct Bank;
    std::shared_ptr<Bank> m_bank;
  };

  // Read only complete images. During a dissolve, retain the two in use
  // and let the publisher replace anything the viewer hasn't seen.
  struct SurveyPlayback {
    SurveyImage from, to;
    seconds_t since {}, last_frame {}, drift {};
    std::uint64_t revision = 0;
    std::optional<seconds_t> found;
    opacity_t ink {};
    render::Survey frame (const SurveyImage& image,
                          seconds_t now,
                          const SurveyRoads* chart = nullptr);

  private:
    blend_weight_t follow (const SurveyImage& image, seconds_t now);
  };
}

#endif
