#include <moppe/game/world_survey.hh>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include <nxtrt/buffer-group.hpp>

namespace moppe::game {
  using terrain::SurfaceElevation;

  struct WorldSurvey::Bank {
    static constexpr int slots = 4;
    using Pool = nxtrt::buffer_group<SurfaceElevation, slots>;
    explicit Bank (const terrain::WorldRecipe& recipe)
        : recipe (recipe), side (std::min (256, recipe.resolution ())),
          cells (std::size_t (side) * side * slots), pool (cells) {}

    terrain::WorldRecipe recipe;
    std::uint32_t side;
    std::vector<SurfaceElevation> cells;
    Pool pool;
  };

  WorldSurvey::WorldSurvey (const terrain::WorldRecipe& recipe)
      : m_bank (std::make_shared<Bank> (recipe)) {}

  std::uint32_t WorldSurvey::side () const {
    return m_bank->side;
  }

  SurveyImage
  WorldSurvey::record (SurveyMap::Source source,
                       const terrain::EvolutionPreview::Copy& read) const {
    if (!read)
      return {};
    auto writer = m_bank->pool.try_borrow ();
    if (!writer)
      return {};
    read (writer->writable ());
    // The aliasing shared_ptr keeps both the loan and its region. The
    // last reader releases the loan before dropping the backing store.
    struct Held {
      std::shared_ptr<Bank> bank;
      Bank::Pool::loan loan;
      SurveyMap map;
    };
    auto held = std::make_shared<Held> ();
    held->bank = m_bank;
    held->loan = std::move (*writer).seal (m_bank->pool.slot_size ());
    const auto heights = held->loan.view ();
    const auto [low, high] = std::ranges::minmax_element (heights);
    const auto& recipe = m_bank->recipe;
    const auto period =
      terrain::TerrainDomain (side (), side (), recipe.extent ()).period_x ();
    held->map = { source, side (), period, recipe.water_datum (),
                  *low,   *high,   heights };
    return SurveyImage (held, &held->map);
  }

  SurveyImage WorldSurvey::sketch () const {
    // Even a cached world takes a moment to read. An independent coarse
    // sampling of the same seed already shows the coast while it loads.
    const auto& recipe = m_bank->recipe;
    return record (SurveyMap::Source::sketch, [&] (auto out) {
      map::SurfaceGeometry coarse (
        terrain::TerrainDomain (side (), side (), recipe.extent ()));
      map::initialize_terrain (coarse, recipe.seed (), recipe.water_datum ());
      std::ranges::copy (spatial::get<terrain::surface_elevation> (coarse),
                         out.begin ());
    });
  }

  SurveyImage WorldSurvey::surface (const map::SurfaceGeometry& s) const {
    return record (SurveyMap::Source::surface, [&] (auto out) {
      terrain::reduce_elevations (spatial::get<terrain::surface_elevation> (s),
                                  s.domain (),
                                  out,
                                  side ());
    });
  }

  blend_weight_t SurveyPlayback::follow (const SurveyImage& image,
                                         seconds_t now) {
    constexpr auto done = 1.f * blend_weight[one];
    if (!to || (image && image->side != to->side)) {
      ++revision;
      from = to = image;
      since = now;
      return done;
    }
    const auto duration =
      to->source == SurveyMap::Source::surface ? .70f * u::s : .26f * u::s;
    const auto t =
      std::clamp (scalar_value ((now - since) / duration), 0.f, 1.f);
    if (t >= 1.f || from == to) {
      from = to;
      if (!image || image == to)
        return done;
      ++revision;
      to = image;
      since = now;
      return {};
    }
    return (t * t * (3.f - 2.f * t)) * done;
  }

  render::Survey SurveyPlayback::frame (const SurveyImage& image,
                                        seconds_t now) {
    const auto weight = follow (image, now);
    if (!to)
      return {};
    // The sea stays put while the mountains rise. Fit the relief to
    // the model, with a floor so the first few metres of coastline
    // still look like the start of the uplift.
    const auto sea = terrain::surface_elevation_point (to->sea_level);
    const auto gain = [sea] (const SurveyImage& image) {
      const auto peak = std::max<meters_t> (
        quantity_cast<isq::length> (image->high - sea), 47.f * u::m);
      return scalar_value (350.f * u::m / peak) * scale_factor[one];
    };
    // Keep orbiting through long builds, but never jump the camera
    // forward to catch up with time spent staging a texture or resizing.
    // The map and progress always use the real build clock.
    drift += std::clamp (now - last_frame, seconds_t {}, .064f * u::s);
    last_frame = now;
    const auto t = seconds_value (drift);
    return { .before = from->heights,
             .after = to->heights,
             .side = to->side,
             .revision = revision,
             .sea_level = sea,
             .before_gain = gain (from),
             .after_gain = gain (to),
             .contour = 20.f * u::m,
             .bearing = (.14f + .036f * t) * heading[si::radian],
             .tilt = (1.24f - .5f * (1.f - std::exp (-.26f * t))) *
                     inclination[si::radian],
             .weight = weight,
             .elapsed = now };
  }
}
