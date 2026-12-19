#pragma once

#include <moppe/gfx/math.hh>
#include <moppe/shared/waterworks.hh>

#include <array>
#include <iterator>
#include <span>
#include <stdexcept>
#include <string_view>

namespace moppe::garden {
  // IDs live in .garden files. The order of the tools on screen is
  // independent of their IDs.
  enum class Kind {
    bed = 0,
    shrub = 1,
    fruit = 2,
    path = 3,
    compost = 4,
    barrel = 5,
    hedge = 6,
    clover = 7,
    meadow = 8,
    house = 9,
    shed = 10,
    fence = 11,
    patio = 12,
    bench = 13,
    broadleaf = 14,
    spruce = 15,
    post = 16
  };

  enum class Form { rectangle, run, round, fixture };
  enum class Use { solid, tree, path, cover, building };

  struct Tool {
    Kind kind;
    std::string_view name, verb;
    Form form;
    Use use;
    meters_t width, depth, height;
    meters_t rise {};
    std::string_view species;
  };

  inline constexpr auto catalog = [] {
    using u::m;
    using enum Form;
    using enum Use;
    // Keep the measurements in metres visible next to each other.
    // clang-format off
    return std::to_array<Tool> ({
      { Kind::bed, "Raised bed", "Build a bed", rectangle, solid,
        2.4f*m, 1.2f*m, .32f*m },
      { Kind::shrub, "Berry bush", "Plant berries", round, tree,
        1.4f*m, 1.4f*m, 1.4f*m, {}, "berry" },
      { Kind::fruit, "Fruit tree", "Plant a tree", round, tree,
        4.f*m, 4.f*m, 4.5f*m, {}, "fruit" },
      { Kind::path, "Path", "Lay a path", run, path,
        3.f*m, .78f*m, .03f*m },
      { Kind::compost, "Compost", "Compost bin", rectangle, solid,
        1.2f*m, 1.2f*m, .95f*m },
      { Kind::barrel, "Water butt", "Water butt", round, solid,
        .64f*m, .64f*m, 1.f*m },
      { Kind::hedge, "Hedge", "Plant a hedge", run, solid,
        4.f*m, .9f*m, 1.8f*m },
      { Kind::clover, "Clover", "Sow clover", rectangle, cover,
        2.4f*m, 1.8f*m, .16f*m },
      { Kind::meadow, "Wildflowers", "Wildflowers", rectangle, cover,
        3.2f*m, 1.6f*m, .46f*m },
      { Kind::house, "House", "Add a house", rectangle, building,
        9.f*m, 6.f*m, 3.1f*m, 2.f*m },
      { Kind::shed, "Shed", "Add a shed", rectangle, building,
        3.f*m, 2.4f*m, 2.3f*m, .6f*m },
      { Kind::fence, "Fence", "Build a fence", run, solid,
        4.f*m, .2f*m, 1.2f*m },
      { Kind::patio, "Patio", "Pave a patio", rectangle, path,
        4.f*m, 3.f*m, .04f*m },
      { Kind::bench, "Bench", "Set a bench", rectangle, solid,
        1.6f*m, .58f*m, .88f*m },
      { Kind::broadleaf, "Shade tree", "Shade tree", round, tree,
        6.f*m, 6.f*m, 9.f*m, {}, "maple" },
      { Kind::spruce, "Spruce", "Plant spruce", round, tree,
        3.4f*m, 3.4f*m, 8.f*m, {}, "spruce" },
      { Kind::post, "Hose post", "Add a tap", fixture, solid,
        game::HosePost::width, game::HosePost::depth, game::HosePost::height }
    });
    // clang-format on
  }();

  // Durable features that can be surveyed once for every layout.
  inline constexpr std::array property_tools {
    Kind::house, Kind::shed,  Kind::path,      Kind::patio,
    Kind::fence, Kind::bench, Kind::broadleaf, Kind::spruce,
    Kind::fruit, Kind::shrub, Kind::post,      Kind::bed
  };
  constexpr bool site_feature (Kind k) {
    for (auto item : property_tools)
      if (item == k)
        return true;
    return false;
  }

  enum class Collection { grow, build };
  inline constexpr std::array grow_tools { Kind::bed,       Kind::shrub,
                                           Kind::fruit,     Kind::hedge,
                                           Kind::clover,    Kind::meadow,
                                           Kind::broadleaf, Kind::spruce };
  inline constexpr std::array build_tools {
    Kind::path,  Kind::compost, Kind::barrel, Kind::house, Kind::shed,
    Kind::fence, Kind::patio,   Kind::bench,  Kind::post
  };
  constexpr std::span<const Kind> tools (Collection group) {
    if (group == Collection::grow)
      return grow_tools;
    return build_tools;
  }

  static_assert ([] {
    std::array<int, catalog.size ()> slots {};
    for (auto group : { Collection::grow, Collection::build })
      for (auto kind : tools (group))
        ++slots[int (kind)];
    for (int i = 0; i < int (catalog.size ()); ++i)
      if (int (catalog[i].kind) != i || slots[i] != 1)
        return false;
    return true;
  }());

  constexpr const Tool& tool (Kind kind) {
    if (std::size_t (kind) >= std::size (catalog))
      throw std::invalid_argument ("Unknown plan item");
    return catalog[int (kind)];
  }

  constexpr std::string_view name (Kind kind) {
    return tool (kind).name;
  }
}
