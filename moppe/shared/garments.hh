#ifndef MOPPE_GAME_GARMENTS_HH
#define MOPPE_GAME_GARMENTS_HH

#include <moppe/shared/cloth.hh>
#include <moppe/shared/fabric.hh>

#include <cstdint>
#include <map>
#include <optional>

namespace moppe::game {
  struct AvatarCustomization;
}

namespace moppe::game::figure {
  struct GarmentMotion {
    Cloth cloth;
    std::uint64_t frame = 0;
    seconds_t time {};
  };

  // Presentation history belongs to this game, not a process-wide cache.
  // Keep the dressing mirror separate from the live player.
  struct OutfitState {
    Fabric fabric;
    seconds_t time {};
    bool started = false;
    std::optional<position_t> previous;
    std::map<std::uint64_t, GarmentMotion> bodies;
  };

  struct Wardrobe {
    std::map<std::uint32_t, OutfitState> actors;
    OutfitState mirror;
    std::uint64_t frame = 0;
  };

  struct ScopedWeather {
    ScopedWeather (Wardrobe& wardrobe,
                   Exposure sky,
                   bool preview,
                   const Fabric* local = nullptr);
    ~ScopedWeather ();
    ScopedWeather (const ScopedWeather&) = delete;
    ScopedWeather& operator= (const ScopedWeather&) = delete;

    Wardrobe& wardrobe;
    Exposure sky;
    bool preview;
    const Fabric* local;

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

    static std::uint32_t owner ();
    std::uint32_t slot;
    OutfitState* state = nullptr;
    velocity_t wind {};
    bool swimming, indoors, seated;

  private:
    const ScopedGarments* m_previous;
  };

  // Both the sun and the camera can be the first to see the wearer.
  // Read motion into the skeleton and return the cloak if deployed.
  const Cloth* fit_garments (AvatarSkeleton& k,
                             const AvatarCustomization& style,
                             position_t origin,
                             std::uint64_t id);
}

#endif
