#include <moppe/game/place_names.hh>
#include <moppe/terrain/torus.hh>
#include <moppe/terrain/trail.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace moppe::game {
  namespace {
    using Kind = terrain::RoadPlace::Kind;

    std::uint64_t name_mix (std::uint64_t x) {
      x += 0x9e3779b97f4a7c15ull;
      x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
      x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
      return x ^ (x >> 31);
    }

    // What the name_country round any place is like.
    constexpr std::array<std::string_view, 44> name_country {
      "Björk",  "Gran", "Tall", "Ek",   "Al",     "Asp",   "Rönn", "Sälg",
      "Hassel", "Sten", "Häll", "Grus", "Sand",   "Myr",   "Mos",  "Kärr",
      "Lill",   "Stor", "Norr", "Sör",  "Väster", "Öster", "Ulv",  "Björn",
      "Örn",    "Kråk", "Rav",  "Älg",  "Hjort",  "Svart", "Vit",  "Röd",
      "Grå",    "Kall", "Djup", "Lång", "Bred",   "Hög",   "Ljus", "Fager",
      "Ren",    "Lugn", "Sval", "Mörk",
    };
    // What swims in the water at a landing or an outlet.
    constexpr std::array<std::string_view, 6> name_fish {
      "Lax", "Gädd", "Sik", "Harr", "Abbor", "Ål",
    };
    // The old gods and the fires that were lit to them.
    constexpr std::array<std::string_view, 14> name_holy {
      "Tors", "Odens", "Frös", "Helga", "Vi",    "Ulls",  "Vård",
      "Bål",  "Rös",   "Kas",  "Sol",   "Offer", "Klock", "Hälle",
    };

    constexpr std::array<std::string_view, 5> name_trailhead_endings {
      "säter", "bodarna", "stugan", "torp", "gärdet",
    };
    constexpr std::array<std::string_view, 6> name_landing_endings {
      "vik", "viken", "hamn", "näs", "sund", "udden",
    };
    constexpr std::array<std::string_view, 5> name_outlet_endings {
      "kvarn", "fors", "forsen", "os", "ström",
    };
    constexpr std::array<std::string_view, 6> name_sanctuary_endings {
      "berget", "varden", "kullen", "toppen", "fjället", "höjden",
    };
    // A bus stop's: a hamlet, a hill, a meadow, a bend in the road.
    constexpr std::array<std::string_view, 12> name_stop_endings {
      "by",    "backen", "hagen", "lid", "mon",    "dalen",
      "ängen", "åsen",   "tjärn", "ön",  "kurvan", "torpet",
    };

    // RouteGraph convivial place endings by PlaceKind.
    constexpr std::array<std::string_view, 6> name_village_endings {
      "by", "byn", "torp", "böle", "hem", "stad",
    };
    constexpr std::array<std::string_view, 5> name_crossroads_endings {
      "skäl", "korset", "krog", "backen", "vägen",
    };
    constexpr std::array<std::string_view, 5> name_beach_endings {
      "strand", "stranden", "sand", "baden", "viken",
    };
    constexpr std::array<std::string_view, 4> name_waterfall_endings {
      "fallet",
      "forsen",
      "stupet",
      "fallets",
    };
    constexpr std::array<std::string_view, 4> name_pass_endings {
      "passet",
      "skaret",
      "porten",
      "klyftan",
    };
    constexpr std::array<std::string_view, 5> name_summit_endings {
      "toppen", "fjället", "berget", "kammen", "kullen",
    };
    constexpr std::array<std::string_view, 4> name_campsite_endings {
      "lägret",
      "kojan",
      "stugan",
      "gläntan",
    };
    constexpr std::array<std::string_view, 4> name_meadow_endings {
      "ängen",
      "vallen",
      "gläntan",
      "gärdet",
    };
    constexpr std::array<std::string_view, 4> name_garden_endings {
      "lunden",
      "täppan",
      "hagen",
      "trädgården",
    };
    constexpr std::array<std::string_view, 3> name_fountain_endings {
      "källan",
      "brunnen",
      "torget",
    };
    constexpr std::array<std::string_view, 3> name_bench_endings {
      "utsikten",
      "krönet",
      "bänken",
    };
    constexpr std::array<std::string_view, 4> name_route_trailhead_endings {
      "leden",
      "spåret",
      "säter",
      "stigen",
    };
    constexpr std::array<std::string_view, 3> name_waypoint_endings {
      "röset",
      "stenen",
      "mötet",
    };

    template <std::size_t N>
    std::string_view name_pick (const std::array<std::string_view, N>& words,
                                std::uint64_t roll) {
      return words[roll % N];
    }

    std::string route_roll_name (terrain::PlaceKind kind, std::uint64_t roll) {
      const std::uint64_t first = name_mix (roll);
      const std::uint64_t second = name_mix (first);
      const std::uint64_t third = name_mix (second);
      std::string_view stem = name_pick (name_country, first);
      std::string_view ending;
      using PK = terrain::PlaceKind;
      switch (kind) {
      case PK::Village:
        ending = name_pick (name_village_endings, second);
        break;
      case PK::Crossroads:
        ending = name_pick (name_crossroads_endings, second);
        break;
      case PK::Harbor:
        if (third % 3 == 0)
          stem = name_pick (name_fish, first);
        ending = name_pick (name_landing_endings, second);
        break;
      case PK::LakeOutlet:
        if (third % 4 == 0)
          stem = name_pick (name_fish, first);
        ending = name_pick (name_outlet_endings, second);
        break;
      case PK::Sanctuary:
        if (third % 10 < 7)
          stem = name_pick (name_holy, first);
        ending = name_pick (name_sanctuary_endings, second);
        break;
      case PK::Beach:
        ending = name_pick (name_beach_endings, second);
        break;
      case PK::Waterfall:
        ending = name_pick (name_waterfall_endings, second);
        break;
      case PK::Pass:
        ending = name_pick (name_pass_endings, second);
        break;
      case PK::Summit:
        ending = name_pick (name_summit_endings, second);
        break;
      case PK::Campsite:
        ending = name_pick (name_campsite_endings, second);
        break;
      case PK::Meadow:
        ending = name_pick (name_meadow_endings, second);
        break;
      case PK::Garden:
        ending = name_pick (name_garden_endings, second);
        break;
      case PK::Fountain:
        ending = name_pick (name_fountain_endings, second);
        break;
      case PK::ViewBench:
        ending = name_pick (name_bench_endings, second);
        break;
      case PK::Trailhead:
        ending = name_pick (name_route_trailhead_endings, second);
        break;
      case PK::Waypoint:
      case PK::Count:
        ending = name_pick (name_waypoint_endings, second);
        break;
      }
      return std::string (stem) + std::string (ending);
    }

    std::string name_roll_name (Kind kind, std::uint64_t roll) {
      const std::uint64_t first = name_mix (roll);
      const std::uint64_t second = name_mix (first);
      const std::uint64_t third = name_mix (second);
      std::string_view stem = name_pick (name_country, first);
      std::string_view ending;
      switch (kind) {
      case Kind::Trailhead:
        ending = name_pick (name_trailhead_endings, second);
        break;
      case Kind::Landing:
        if (third % 4 == 0)
          stem = name_pick (name_fish, first);
        ending = name_pick (name_landing_endings, second);
        break;
      case Kind::LakeOutlet:
        if (third % 4 == 0)
          stem = name_pick (name_fish, first);
        ending = name_pick (name_outlet_endings, second);
        break;
      case Kind::Sanctuary:
        if (third % 10 < 7)
          stem = name_pick (name_holy, first);
        ending = name_pick (name_sanctuary_endings, second);
        break;
      }
      return std::string (stem) + std::string (ending);
    }
    constexpr std::array<std::string_view, 8> name_qualifiers {
      " Norra", " Södra", " Östra", " Västra",
      " Övre",  " Nedre", " Nya",   " Gamla",
    };

    std::string disambiguate_name (std::string base,
                                   std::span<const std::string> taken) {
      if (std::ranges::find (taken, base) == taken.end ())
        return base;
      for (const std::string_view suffix : name_qualifiers) {
        std::string candidate = base + std::string (suffix);
        if (std::ranges::find (taken, candidate) == taken.end ())
          return candidate;
      }
      for (std::size_t n = 2;; ++n) {
        std::string candidate = base + " " + std::to_string (n);
        if (std::ranges::find (taken, candidate) == taken.end ())
          return candidate;
      }
    }
  }

  std::vector<std::string> name_places (const terrain::RoadNetwork& network,
                                        std::uint32_t seed) {
    std::vector<std::string> names;
    names.reserve (network.places.size ());
    std::array<std::uint64_t, 4> counted {};
    for (const terrain::RoadPlace& place : network.places) {
      const auto kind = static_cast<std::uint64_t> (place.kind);
      const std::uint64_t index = counted[kind]++;
      // Rolled again, further along the same stream, until it is the only
      // place so called (falling back to regional qualifiers if the base pool
      // is exhausted on huge worlds).
      std::uint64_t roll = name_mix (
        name_mix (static_cast<std::uint64_t> (seed) * 4 + kind) + index);
      std::string name = name_roll_name (place.kind, roll);
      for (int tries = 0;
           tries < 64 && std::ranges::find (names, name) != names.end ();
           ++tries) {
        roll = name_mix (roll);
        name = name_roll_name (place.kind, roll);
      }
      names.push_back (disambiguate_name (std::move (name), names));
    }
    return names;
  }

  std::string lake_name (std::uint32_t seed, std::size_t body) {
    constexpr std::array<std::string_view, 4> endings {
      "sjön", "tjärnen", "vattnet", "träsket"
    };
    const auto roll = name_mix (name_mix (seed) + body);
    return std::string (name_pick (name_country, roll)) +
           std::string (name_pick (endings, name_mix (roll)));
  }

  void name_downhills (std::span<terrain::DownhillRun> runs,
                       std::uint32_t seed) {
    constexpr std::array<std::string_view, 4> slopes {
      "branten", "slänten", "störten", "branterna"
    };
    std::vector<std::string> taken;
    for (auto& run : runs) {
      const auto roll = name_mix (name_mix (seed) + taken.size ());
      auto name = std::string (name_pick (name_country, roll)) +
                  std::string (name_pick (slopes, name_mix (roll)));
      if (run.rally)
        name = "Rally " + name;
      run.name = disambiguate_name (std::move (name), taken);
      taken.push_back (run.name);
    }
  }

  std::string name_bus_stop (std::uint32_t seed,
                             std::size_t index,
                             bool farm,
                             std::span<const std::string> taken) {
    std::uint64_t roll =
      name_mix (name_mix (static_cast<std::uint64_t> (seed) * 4 + 0xb05) +
                static_cast<std::uint64_t> (index));
    const auto roll_name = [farm] (std::uint64_t r) {
      const std::uint64_t second = name_mix (r);
      return std::string (name_pick (name_country, r)) +
             std::string (farm ? std::string_view ("gården")
                               : name_pick (name_stop_endings, second));
    };
    std::string name = roll_name (roll);
    for (int tries = 0;
         tries < 64 && std::ranges::find (taken, name) != taken.end ();
         ++tries) {
      roll = name_mix (roll);
      name = roll_name (roll);
    }
    return disambiguate_name (std::move (name), taken);
  }

  std::vector<std::string>
  name_route_places (const terrain::RouteGraph& graph,
                     const terrain::RoadNetwork& network,
                     std::span<const std::string> road_names,
                     std::uint32_t seed) {
    std::vector<std::string> names;
    names.reserve (graph.places.size ());
    std::vector<std::string> used (road_names.begin (), road_names.end ());
    std::array<std::uint64_t, terrain::place_kind_count> counted {};

    for (const terrain::RoutePlace& place : graph.places) {
      // If this RoutePlace coincides with an already-named RoadPlace, inherit
      // its exact name so fingerposts, kiosks, and the survey map stay united.
      std::string matched;
      for (std::size_t r = 0;
           r < network.places.size () && r < road_names.size ();
           ++r) {
        const plan_displacement_t d = terrain::minimum_image (
          place.at - network.places[r].at, graph.period);
        const meters_t dist =
          std::hypot (meters_value (x_of (d)), meters_value (z_of (d))) * u::m;
        if (dist <= 45.0f * u::m) {
          matched = road_names[r];
          break;
        }
      }
      if (!matched.empty ()) {
        names.push_back (std::move (matched));
        continue;
      }

      const auto kind = static_cast<std::uint64_t> (place.kind);
      const std::uint64_t index =
        kind < counted.size () ? counted[kind]++ : 0ull;
      std::uint64_t roll = name_mix (
        name_mix (static_cast<std::uint64_t> (seed) * 23 + kind + 0x7007ull) +
        index);
      std::string name = route_roll_name (place.kind, roll);
      for (int tries = 0;
           tries < 64 && std::ranges::find (used, name) != used.end ();
           ++tries) {
        roll = name_mix (roll);
        name = route_roll_name (place.kind, roll);
      }
      name = disambiguate_name (std::move (name), used);
      used.push_back (name);
      names.push_back (std::move (name));
    }
    return names;
  }
}
