#ifndef MOPPE_GAME_GARMENTS_HH
#define MOPPE_GAME_GARMENTS_HH

#include <moppe/game/cloth.hh>

#include <cstdint>
#include <map>
#include <optional>

namespace moppe::game::figure {
  struct Exposure {
    scale_factor_t rain {};
    proportion_t sun {};
    velocity_t wind {};
  };

  struct Fabric {
    blend_weight_t saturation {};
    blend_weight_t warmth {};

    void step (seconds_t dt, Exposure sky, velocity_t motion, bool swimming);
  };

  // Presentation history belongs to this game, not a process-wide cache.
  // Keep the dressing mirror separate from the live player.
  struct OutfitState {
    Fabric fabric;
    seconds_t time {};
    bool started = false;
    std::optional<position_t> previous;
    std::map<std::uint64_t, Cloth> bodies;
  };

  struct Wardrobe {
    std::map<std::uint32_t, OutfitState> actors;
    OutfitState mirror;
  };

  struct ScopedWeather {
    ScopedWeather (Wardrobe& wardrobe, Exposure sky, bool preview);
    ~ScopedWeather ();
    ScopedWeather (const ScopedWeather&) = delete;
    ScopedWeather& operator= (const ScopedWeather&) = delete;

    Wardrobe& wardrobe;
    Exposure sky;
    bool preview;

  private:
    const ScopedWeather* m_previous;
  };

  // Advance exposure once, even in first person or out of shot. Only
  // figures actually submitted to the renderer need the cloth solver.
  struct ScopedGarments {
    ScopedGarments (std::uint32_t slot,
                    seconds_t time,
                    std::optional<position_t> at,
                    bool swimming,
                    bool indoors,
                    bool seated);
    ~ScopedGarments ();
    ScopedGarments (const ScopedGarments&) = delete;
    ScopedGarments& operator= (const ScopedGarments&) = delete;

    OutfitState* state = nullptr;
    velocity_t wind {};
    bool swimming, indoors, seated;

  private:
    const ScopedGarments* m_previous;
  };
}

#endif
