#include <moppe/shared/customization.hh>

#include <algorithm>
#include <array>
#include <cmath>

namespace moppe::game {
  namespace {
    constexpr std::array<SwatchOption, 6> skin_swatches { {
      { "Porcelain", { 0.94f, 0.78f, 0.67f } },
      { "Warm Fair", { 0.88f, 0.68f, 0.55f } },
      { "Sunlit", { 0.80f, 0.58f, 0.43f } },
      { "Olive", { 0.69f, 0.49f, 0.35f } },
      { "Chestnut", { 0.52f, 0.34f, 0.23f } },
      { "Deep Umber", { 0.34f, 0.21f, 0.14f } },
    } };

    constexpr std::array<SwatchOption, 6> eye_swatches { {
      { "Hazel", { .47f, .35f, .165f } },
      { "Walnut", { .29f, .14f, .08f } },
      { "Pine", { .08f, .54f, .30f } },
      { "Lake", { .08f, .48f, .89f } },
      { "Silver", { .57f, .71f, .76f } },
      { "Violet", { .62f, .29f, .87f } },
    } };
    constexpr std::array<SwatchOption, 6> leather_swatches { {
      { "Chestnut", { .39f, .265f, .17f } },
      { "Charcoal", { .15f, .15f, .18f } },
      { "Cherry", { .76f, .14f, .11f } },
      { "Mustard", { .94f, .63f, .13f } },
      { "Spruce", { .11f, .41f, .34f } },
      { "Ocean", { .13f, .31f, .62f } },
    } };

    constexpr std::array<SwatchOption, 8> hair_swatches { {
      { "Nordic Blonde", { 0.86f, 0.72f, 0.44f } },
      { "Honey Brown", { 0.62f, 0.47f, 0.31f } },
      { "Copper Red", { 0.68f, 0.30f, 0.16f } },
      { "Chestnut", { 0.40f, 0.26f, 0.15f } },
      { "Espresso", { 0.20f, 0.14f, 0.10f } },
      { "Raven Black", { 0.09f, 0.09f, 0.11f } },
      { "Silver Frost", { 0.74f, 0.76f, 0.79f } },
      { "Fjord Blue", { 0.18f, 0.38f, 0.68f } },
    } };

    constexpr std::array<SwatchOption, 10> cap_swatches { {
      { "Navy", { 0.17f, 0.21f, 0.32f } },
      { "Trail Red", { 0.78f, 0.28f, 0.22f } },
      { "Ochre", { 0.88f, 0.68f, 0.20f } },
      { "Forest", { 0.22f, 0.38f, 0.25f } },
      { "Terracotta", { 0.76f, 0.34f, 0.20f } },
      { "Slate", { 0.34f, 0.42f, 0.48f } },
      { "Birch Cream", { 0.84f, 0.80f, 0.70f } },
      { "Heather", { 0.50f, 0.30f, 0.46f } },
      { "Glacier Teal", { 0.16f, 0.50f, 0.54f } },
      { "Charcoal", { 0.18f, 0.19f, 0.21f } },
    } };

    constexpr std::array<SwatchOption, 10> jacket_swatches { {
      { "Fjord Blue", { 0.50f, 0.62f, 0.78f } },
      { "Moss Green", { 0.32f, 0.50f, 0.30f } },
      { "Rust Trail", { 0.74f, 0.38f, 0.22f } },
      { "Sun Ochre", { 0.82f, 0.62f, 0.22f } },
      { "Heather Plum", { 0.46f, 0.28f, 0.44f } },
      { "Glacier Teal", { 0.16f, 0.48f, 0.50f } },
      { "Nordic Pine", { 0.18f, 0.34f, 0.28f } },
      { "Lingonberry", { 0.68f, 0.22f, 0.34f } },
      { "Arctic White", { 0.84f, 0.85f, 0.83f } },
      { "Storm Slate", { 0.24f, 0.26f, 0.30f } },
    } };

    constexpr std::array<SwatchOption, 8> trouser_swatches { {
      { "Trail Navy", { 0.21f, 0.27f, 0.37f } },
      { "Indigo", { 0.30f, 0.34f, 0.49f } },
      { "Moss Cargo", { 0.38f, 0.42f, 0.30f } },
      { "Sand Khaki", { 0.62f, 0.56f, 0.44f } },
      { "Warm Bark", { 0.44f, 0.33f, 0.24f } },
      { "Slate", { 0.30f, 0.34f, 0.38f } },
      { "Charcoal", { 0.18f, 0.19f, 0.21f } },
      { "Deep Pine", { 0.20f, 0.30f, 0.24f } },
    } };

    constexpr std::array<SwatchOption, 8> pack_swatches { {
      { "Olive Canvas", { 0.40f, 0.42f, 0.25f } },
      { "Saddle Tan", { 0.58f, 0.36f, 0.22f } },
      { "Terracotta", { 0.68f, 0.32f, 0.20f } },
      { "Fjord Navy", { 0.22f, 0.30f, 0.46f } },
      { "Ochre", { 0.74f, 0.56f, 0.22f } },
      { "Slate", { 0.36f, 0.38f, 0.44f } },
      { "Lingonberry", { 0.56f, 0.22f, 0.28f } },
      { "Birch Sage", { 0.48f, 0.54f, 0.42f } },
    } };

    // Skin, hair, trousers and pack have three bits each. See
    // visit_customization for the character bits.
    static_assert (skin_swatches.size () <= 8 && hair_swatches.size () <= 8);
    static_assert (cap_swatches.size () <= 16 &&
                   jacket_swatches.size () <= 16 &&
                   trouser_swatches.size () <= 8 && pack_swatches.size () <= 8);

    constexpr std::array<DisplayColor, 8> bedroll_accents { {
      { 0.72f, 0.34f, 0.15f },
      { 0.22f, 0.46f, 0.56f },
      { 0.80f, 0.68f, 0.26f },
      { 0.78f, 0.38f, 0.22f },
      { 0.34f, 0.48f, 0.34f },
      { 0.78f, 0.54f, 0.24f },
      { 0.78f, 0.74f, 0.60f },
      { 0.68f, 0.32f, 0.20f },
    } };

    constexpr std::array<Machine, 11> starters {
      Machine::pickup,        Machine::rally_car,  Machine::bike,
      Machine::jeep,          Machine::caddy,      Machine::fire_truck,
      Machine::mountain_bike, Machine::long_john,  Machine::snowmobile,
      Machine::tractor,       Machine::helicopter,
    };

    constexpr std::array<SwatchOption, 11> vehicle_paint_swatches { {
      { "Factory", { 0.54f, 0.58f, 0.64f } },
      { "Royal Blue", { 0.10f, 0.36f, 0.78f } },
      { "Racing Red", { 0.76f, 0.14f, 0.12f } },
      { "Forest Green", { 0.15f, 0.38f, 0.22f } },
      { "Sunset Orange", { 0.88f, 0.36f, 0.10f } },
      { "Sunburst Gold", { 0.90f, 0.68f, 0.12f } },
      { "Midnight Black", { 0.12f, 0.13f, 0.16f } },
      { "Pearl White", { 0.90f, 0.91f, 0.89f } },
      { "Glacier Teal", { 0.12f, 0.56f, 0.60f } },
      { "Heather Plum", { 0.46f, 0.18f, 0.48f } },
      { "Silver Mist", { 0.68f, 0.72f, 0.76f } },
    } };

    constexpr std::array<const char*, outfit_count> outfit_names { {
      "Fjord Blue",
      "Moss Green",
      "Rust Trail",
      "Ochre Gold",
      "Heather Plum",
      "Glacier Teal",
      "Nordic Pine",
      "Lingonberry",
    } };

    DisplayColor shade (DisplayColor c, scale_factor_t factor) noexcept {
      const DisplayColor scaled = scale_display (c, factor);
      return {
        std::clamp (scaled.red, 0.0f, 1.0f),
        std::clamp (scaled.green, 0.0f, 1.0f),
        std::clamp (scaled.blue, 0.0f, 1.0f),
      };
    }

    DisplayColor warm_nose (DisplayColor skin) noexcept {
      return {
        std::clamp (skin.red, 0.0f, 1.0f),
        std::clamp (skin.green * 0.95f, 0.0f, 1.0f),
        std::clamp (skin.blue * 0.97f, 0.0f, 1.0f),
      };
    }

    std::uint32_t next_hash (std::uint32_t& state) noexcept {
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      return state;
    }

    struct PresetIndices {
      std::size_t hair;
      std::size_t cap;
      std::size_t jacket;
      std::size_t trousers;
      std::size_t pack;
    };

    constexpr std::array<PresetIndices, outfit_count> outfit_presets { {
      // blue_jacket
      { 1, 0, 0, 0, 0 },
      // green_jacket
      { 3, 1, 1, 3, 1 },
      // rust_jacket
      { 4, 3, 2, 1, 5 },
      // ochre_jacket
      { 0, 0, 3, 0, 2 },
      // plum_jacket
      { 2, 6, 4, 5, 4 },
      // teal_jacket
      { 0, 2, 5, 2, 1 },
      // pine_jacket
      { 3, 4, 6, 3, 5 },
      // berry_jacket
      { 0, 5, 7, 1, 1 },
    } };
  }

  AvatarCustomization
  AvatarCustomization::from_outfit (Outfit outfit) noexcept {
    AvatarCustomization custom;
    custom.apply_preset (outfit);
    return custom;
  }

  AvatarCustomization AvatarCustomization::for_season (Season season) noexcept {
    AvatarCustomization look;
    switch (season) {
    case Season::Spring:
      look.apply_preset (Outfit::green_jacket);
      look.cap = 6; // Birch cream with a blossom pin.
      look.pack = 7;
      look.neckerchief = Neckerchief::Honey;
      break;
    case Season::Summer:
      look.apply_preset (Outfit::ochre_jacket);
      look.cap = 8;  // Glacier teal
      look.pack = 3; // Fjord navy
      look.eyewear = Eyewear::Shades;
      break;
    case Season::Autumn:
      look.apply_preset (Outfit::rust_jacket);
      look.cap = 2;
      look.neckerchief = Neckerchief::Honey;
      look.cloak = Cloak::Pine;
      break;
    case Season::Winter:
      look.apply_preset (Outfit::blue_jacket);
      look.kind = AvatarKind::Santa;
      look.hairstyle = HairStyle::Yule;
      look.cloak = Cloak::Saffron;
      look.neckerchief = Neckerchief::Ember;
      break;
    }
    look.preset = outfit_count + static_cast<std::size_t> (season);
    return look;
  }

  AvatarCustomization AvatarCustomization::dressed () const noexcept {
    if (kind != AvatarKind::Santa && kind != AvatarKind::Elf)
      return *this;
    AvatarCustomization look;
    look.kind = kind;
    look.skin = skin;
    look.size = size;
    look.hairstyle = HairStyle::Yule;
    if (kind == AvatarKind::Santa) {
      look.physique = Physique::Stocky;
      look.eyewear = Eyewear::Glasses;
      look.neckerchief = Neckerchief::Ember;
    } else {
      look.physique = Physique::Lean;
      look.facial_hair = FacialHair::Shaven;
      look.hair = 2;
      look.neckerchief = Neckerchief::Honey;
    }
    return look;
  }

  void AvatarCustomization::apply_preset (Outfit outfit) noexcept {
    kind = AvatarKind::Hiker;
    const std::size_t idx =
      static_cast<std::size_t> (outfit) % outfit_presets.size ();
    preset = idx;
    const PresetIndices& p = outfit_presets[idx];
    hair = p.hair;
    cap = p.cap;
    jacket = p.jacket;
    trousers = p.trousers;
    pack = p.pack;
  }

  void AvatarCustomization::randomize (std::uint32_t seed) noexcept {
    kind = AvatarKind::Hiker;
    std::uint32_t s = seed ? seed : 0x9e3779b9u;
    skin = next_hash (s) % skin_swatches.size ();
    hair = next_hash (s) % hair_swatches.size ();
    cap = next_hash (s) % cap_swatches.size ();
    jacket = next_hash (s) % jacket_swatches.size ();
    trousers = next_hash (s) % trouser_swatches.size ();
    pack = next_hash (s) % pack_swatches.size ();
    const auto pick = [&]<class E> (E& slot) {
      slot = static_cast<E> (next_hash (s) % static_cast<unsigned> (E::Count));
    };
    pick (physique);
    pick (hairstyle);
    pick (facial_hair);
    pick (eyewear);
    pick (neckerchief);
    pick (cloak);
    eyes = next_hash (s) % eye_swatches.size ();
    leather = next_hash (s) % leather_swatches.size ();
    preset = static_cast<std::size_t> (nearest_outfit ());
  }

  DisplayColor
  AvatarCustomization::paint_for (std::string_view slot,
                                  DisplayColor fallback) const noexcept {
    const DisplayColor skin_c =
      skin_swatches[skin % skin_swatches.size ()].colour;
    const DisplayColor hair_c =
      hair_swatches[hair % hair_swatches.size ()].colour;
    const DisplayColor cap_c = cap_swatches[cap % cap_swatches.size ()].colour;
    const DisplayColor jacket_c =
      jacket_swatches[jacket % jacket_swatches.size ()].colour;
    const DisplayColor denim_c =
      trouser_swatches[trousers % trouser_swatches.size ()].colour;
    const DisplayColor pack_c =
      pack_swatches[pack % pack_swatches.size ()].colour;
    const DisplayColor bedroll_c =
      bedroll_accents[pack % bedroll_accents.size ()];

    if (kind == AvatarKind::Santa || kind == AvatarKind::Elf) {
      const bool santa = kind == AvatarKind::Santa;
      const DisplayColor red (.87f, .045f, .084f);
      const DisplayColor green (.045f, .54f, .28f);
      const DisplayColor gold (1.f, .69f, .12f);
      const DisplayColor snow (1.f, .968f, .89f);
      if (slot == "jacket")
        return santa ? red : green;
      if (slot == "jacket_dark")
        return santa ? snow : red;
      if (slot == "denim" || slot == "denim_dark")
        return shade (red, (slot == "denim" ? .88f : .62f) * scale_factor[one]);
      if (slot == "pack" || slot == "pack_dark")
        return shade (santa ? green : red,
                      (slot == "pack" ? .8f : .55f) * scale_factor[one]);
      if (slot == "buckle" || slot == "button" || slot == "bedroll")
        return gold;
      if (slot == "bedroll_dark")
        return shade (gold, .65f * scale_factor[one]);
      if (santa) {
        if (slot == "hair" || slot == "hair_light" ||
            slot == "beard_highlight" || slot == "kerchief")
          return snow;
        if (slot == "hair_dark" || slot == "kerchief_dark")
          return shade (snow, .81f * scale_factor[one]);
      }
    }
    if (slot == "kerchief" || slot == "kerchief_dark") {
      const auto cloth =
        neckerchief == Neckerchief::Honey    ? DisplayColor (.92f, .66f, .17f)
        : neckerchief == Neckerchief::Spruce ? DisplayColor (.12f, .48f, .44f)
                                             : DisplayColor (.87f, .28f, .12f);
      return slot == "kerchief" ? cloth
                                : shade (cloth, .71f * scale_factor[one]);
    }
    if (slot == "iris" && eyes != 0)
      return eye_swatches[eyes % eye_swatches.size ()].colour;
    if (slot == "leather" && leather != 0)
      return leather_swatches[leather % leather_swatches.size ()].colour;
    if (slot == "skin")
      return skin_c;
    if (slot == "nose")
      return warm_nose (skin_c);
    if (slot == "freckle")
      return shade (warm_nose (skin_c), .76f * scale_factor[one]);
    if (slot == "skin_shadow")
      return shade (warm_nose (skin_c), 0.72f * scale_factor[one]);
    if (slot == "hair_dark")
      return shade (hair_c, 0.56f * scale_factor[one]);
    if (slot == "hair_light")
      return shade (hair_c, 1.14f * scale_factor[one]);
    if (slot == "stubble")
      return shade (hair_c, .86f * scale_factor[one]);
    if (slot == "beard_highlight")
      return shade (hair_c, 1.09f * scale_factor[one]);
    if (slot == "bedroll_dark")
      return shade (bedroll_c, 0.64f * scale_factor[one]);
    if (slot == "hair")
      return hair_c;
    if (slot == "cap")
      return cap_c;
    if (slot == "cap_dark")
      return shade (cap_c, 0.74f * scale_factor[one]);
    if (slot == "jacket")
      return jacket_c;
    if (slot == "jacket_dark")
      return shade (jacket_c, 0.78f * scale_factor[one]);
    if (slot == "denim")
      return denim_c;
    if (slot == "denim_dark")
      return shade (denim_c, 0.75f * scale_factor[one]);
    if (slot == "pack")
      return pack_c;
    if (slot == "pack_dark")
      return shade (pack_c, 0.74f * scale_factor[one]);
    if (slot == "bedroll")
      return bedroll_c;
    return fallback;
  }

  Outfit AvatarCustomization::nearest_outfit () const noexcept {
    if (kind == AvatarKind::Santa)
      return Outfit::berry_jacket;
    if (kind == AvatarKind::Elf)
      return Outfit::green_jacket;
    const DisplayColor j =
      jacket_swatches[jacket % jacket_swatches.size ()].colour;
    std::size_t best = 0;
    proportion_t best_dist = 1e9f * proportion[one];
    for (std::size_t i = 0; i < outfit_count; ++i) {
      const DisplayColor ref = jacket_swatches[i].colour;
      const proportion_t dr = (j.red - ref.red) * proportion[one];
      const proportion_t dg = (j.green - ref.green) * proportion[one];
      const proportion_t db = (j.blue - ref.blue) * proportion[one];
      const proportion_t d =
        (dr.numerical_value_in (one) * dr.numerical_value_in (one) +
         dg.numerical_value_in (one) * dg.numerical_value_in (one) +
         db.numerical_value_in (one) * db.numerical_value_in (one)) *
        proportion[one];
      if (d < best_dist) {
        best_dist = d;
        best = i;
      }
    }
    return static_cast<Outfit> (best);
  }

  void VehicleCustomization::randomize (std::uint32_t seed) noexcept {
    std::uint32_t s = seed ? seed : 0x85ebca6bu;
    starting_vehicle = starters[next_hash (s) % starters.size ()];
    VehiclePaint& p = active ();
    p.paint = 1 + (next_hash (s) % (vehicle_paint_swatches.size () - 1));
    p.finish = static_cast<PaintFinish> (next_hash (s) % paint_finish_count);
    p.rims = static_cast<RimStyle> (next_hash (s) % rim_style_count);
    p.touch ();
  }

  namespace customization_palettes {
    std::span<const SwatchOption> eyes () noexcept {
      return eye_swatches;
    }
    std::span<const SwatchOption> leathers () noexcept {
      return leather_swatches;
    }
    std::span<const SwatchOption> skins () noexcept {
      return skin_swatches;
    }

    std::span<const SwatchOption> hairs () noexcept {
      return hair_swatches;
    }

    std::span<const SwatchOption> caps () noexcept {
      return cap_swatches;
    }

    std::span<const SwatchOption> jackets () noexcept {
      return jacket_swatches;
    }

    std::span<const SwatchOption> trousers () noexcept {
      return trouser_swatches;
    }

    std::span<const SwatchOption> packs () noexcept {
      return pack_swatches;
    }

    std::span<const Machine> starter_vehicles () noexcept {
      return starters;
    }

    const char* vehicle_label (Machine machine) noexcept {
      const auto index = static_cast<unsigned> (machine);
      return index < machine_count ? machine_labels[index] : "Vehicle";
    }

    std::span<const SwatchOption> vehicle_paints () noexcept {
      return vehicle_paint_swatches;
    }

    const char* finish_label (PaintFinish finish) noexcept {
      switch (finish) {
      case PaintFinish::Gloss:
        return "Gloss";
      case PaintFinish::Metallic:
        return "Metallic";
      case PaintFinish::Matte:
        return "Matte";
      }
      return "Gloss";
    }

    const char* rim_label (RimStyle rims) noexcept {
      switch (rims) {
      case RimStyle::Stock:
        return "Stock";
      case RimStyle::Chrome:
        return "Chrome";
      case RimStyle::MatteBlack:
        return "Matte Black";
      case RimStyle::RallyGold:
        return "Rally Gold";
      case RimStyle::ArcticWhite:
        return "Arctic White";
      }
      return "Stock";
    }

    DisplayColor rim_swatch (RimStyle rims) noexcept {
      switch (rims) {
      case RimStyle::Stock:
        return { 0.56f, 0.58f, 0.62f };
      case RimStyle::Chrome:
        return { 0.88f, 0.90f, 0.94f };
      case RimStyle::MatteBlack:
        return { 0.16f, 0.17f, 0.19f };
      case RimStyle::RallyGold:
        return { 0.84f, 0.64f, 0.20f };
      case RimStyle::ArcticWhite:
        return { 0.92f, 0.92f, 0.90f };
      }
      return { 0.56f, 0.58f, 0.62f };
    }

    const char* outfit_label (Outfit outfit) noexcept {
      return outfit_names[static_cast<std::size_t> (outfit) %
                          outfit_names.size ()];
    }
  }
}
