#ifndef MOPPE_GAME_CUSTOMIZATION_HH
#define MOPPE_GAME_CUSTOMIZATION_HH

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>
#include <moppe/shared/machine_id.hh>
#include <moppe/shared/outfit.hh>
#include <moppe/shared/season.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace moppe::game {
  struct SwatchOption {
    const char* name;
    DisplayColor colour;
  };

  // Vehicle clearcoat / surface finish choices.
  enum class PaintFinish : std::uint8_t {
    Gloss = 0,
    Metallic = 1,
    Matte = 2,
  };
  inline constexpr std::size_t paint_finish_count = 3;

  // Wheel rim finish & colour choices (index 0 keeps the factory rim).
  enum class RimStyle : std::uint8_t {
    Stock = 0,
    Chrome = 1,
    MatteBlack = 2,
    RallyGold = 3,
    ArcticWhite = 4,
  };
  inline constexpr std::size_t rim_style_count = 5;

  // The rig and its contact points stay the same for every build.
  enum class Physique : std::uint8_t { Trail, Lean, Broad, Stocky, Count };
  enum class HairStyle : std::uint8_t {
    Cap,
    Swept,
    Cropped,
    Tied,
    Long,
    Yule,
    Count
  };
  enum class Cloak : std::uint8_t { None, Pine, Rust, Saffron, Count };
  enum class FacialHair : std::uint8_t {
    Beard,
    Moustache,
    Shaven,
    Goatee,
    Count
  };
  enum class Neckerchief : std::uint8_t { Ember, Spruce, Honey, None, Count };
  enum class Eyewear : std::uint8_t { None, Glasses, Shades, Count };
  // Scene actors on the gardener rig. The player and wire format keep Ieva.
  enum class Portrait : std::uint8_t { Ieva, Cecilia, Marcel, MBrock };

  enum class AvatarSize : std::uint8_t {
    Tiny,
    Small,
    Normal,
    Big,
    Giant,
    Colossal,
    Count
  };

  enum class AvatarKind : std::uint8_t { Hiker, Gardener, Santa, Elf, Count };

  // Custom look for the player's hiker avatar. Each slot indexes into a
  // curated Nordic swatch list; `apply_preset` loads one of the 8 named
  // Moppe outfits while individual slots can be mixed freely afterwards.
  struct AvatarCustomization {
    std::size_t preset = 0;
    std::size_t skin = 1;
    std::size_t hair = 1;
    std::size_t eyes = 0;
    std::size_t leather = 0;
    std::size_t cap = 0;
    std::size_t jacket = 0;
    std::size_t trousers = 0;
    std::size_t pack = 0;
    Neckerchief neckerchief = Neckerchief::None;
    Physique physique = Physique::Trail;
    HairStyle hairstyle = HairStyle::Cap;
    FacialHair facial_hair = FacialHair::Beard;
    Eyewear eyewear = Eyewear::None;
    Cloak cloak = Cloak::None;
    // Tailored looks are overlays. Remember the hiker's entire
    // wardrobe underneath, so switching back does not discard edits.
    AvatarKind kind = AvatarKind::Hiker;

    bool gardener () const noexcept {
      return kind == AvatarKind::Gardener;
    }
    bool tailored () const noexcept {
      return kind != AvatarKind::Hiker;
    }
    AvatarCustomization dressed () const noexcept;
    AvatarSize size = AvatarSize::Normal;
    Portrait portrait = Portrait::Ieva;
    bool day_off = false;

    scale_factor_t scale () const noexcept {
      if (gardener () && portrait != Portrait::Ieva) {
        const auto height = portrait == Portrait::Marcel    ? 2.f * u::m
                            : portrait == Portrait::Cecilia ? 1.75f * u::m
                                                            : 1.82f * u::m;
        return scalar_value (height / (1.792f * u::m)) * scale_factor[one];
      }
      switch (size) {
      case AvatarSize::Tiny:
        return .125f * scale_factor[one];
      case AvatarSize::Small:
        return .5f * scale_factor[one];
      case AvatarSize::Big:
        return 2.f * scale_factor[one];
      case AvatarSize::Giant:
        return 5.f * scale_factor[one];
      case AvatarSize::Colossal:
        return 10.f * scale_factor[one];
      default:
        return 1.f * scale_factor[one];
      }
    }

    scale_factor_t vehicle_scale (Machine machine) const noexcept {
      return machine == Machine::school_bus || machine == Machine::crane_truck
               ? 1.f * scale_factor[one]
               : scale ();
    }

    static AvatarCustomization for_season (Season season) noexcept;
    static AvatarCustomization from_outfit (Outfit outfit) noexcept;

    void apply_preset (Outfit outfit) noexcept;
    void randomize (std::uint32_t seed) noexcept;

    // Colour for one named figure material (`figure::colour_names`), or
    // `fallback` for materials that stay fixed (buckles, straps, soles).
    DisplayColor paint_for (std::string_view slot,
                            DisplayColor fallback) const noexcept;

    // Closest named Outfit for multiplayer wire compatibility and waymark tint.
    Outfit nearest_outfit () const noexcept;

    friend bool operator== (const AvatarCustomization&,
                            const AvatarCustomization&) = default;
  };

  // Paint, finish, and rim overrides for a single vehicle type.
  struct VehiclePaint {
    // 0 = Factory default paint; 1..N = custom body colours.
    std::size_t paint = 0;
    PaintFinish finish = PaintFinish::Gloss;
    RimStyle rims = RimStyle::Stock;
    std::uint32_t revision = 0;

    void touch () noexcept {
      ++revision;
    }

    bool has_visual_override () const noexcept {
      return paint != 0 || finish != PaintFinish::Gloss ||
             rims != RimStyle::Stock;
    }
  };

  // Custom starting vehicle and per-vehicle live paint/finish/rim styling for
  // the local player's fleet.
  struct VehicleCustomization {
    Machine starting_vehicle = Machine::pickup;
    std::array<VehiclePaint, machine_count> paints {};

    VehiclePaint& active () noexcept {
      return paints[static_cast<std::size_t> (starting_vehicle)];
    }

    const VehiclePaint& active () const noexcept {
      return paints[static_cast<std::size_t> (starting_vehicle)];
    }

    const VehiclePaint& of (Machine machine) const noexcept {
      return paints[static_cast<std::size_t> (machine)];
    }

    void randomize (std::uint32_t seed) noexcept;
  };

  struct PlayerCustomization {
    AvatarCustomization avatar =
      AvatarCustomization::from_outfit (Outfit::blue_jacket);
    VehicleCustomization vehicle {};
  };

  namespace customization_palettes {
    std::span<const SwatchOption> skins () noexcept;
    std::span<const SwatchOption> eyes () noexcept;
    std::span<const SwatchOption> leathers () noexcept;
    std::span<const SwatchOption> hairs () noexcept;
    std::span<const SwatchOption> caps () noexcept;
    std::span<const SwatchOption> jackets () noexcept;
    std::span<const SwatchOption> trousers () noexcept;
    std::span<const SwatchOption> packs () noexcept;

    // Vehicles selectable as the player's starting ride in the customizer.
    std::span<const Machine> starter_vehicles () noexcept;
    const char* vehicle_label (Machine machine) noexcept;

    // Index 0 is "Factory" (keeps each vehicle's signature paint).
    std::span<const SwatchOption> vehicle_paints () noexcept;
    const char* finish_label (PaintFinish finish) noexcept;
    const char* rim_label (RimStyle rims) noexcept;
    DisplayColor rim_swatch (RimStyle rims) noexcept;
    const char* outfit_label (Outfit outfit) noexcept;
  }
}

#endif
