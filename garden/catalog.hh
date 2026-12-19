#pragma once

#include <moppe/gfx/math.hh>

#include <iterator>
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
    meadow = 8
  };

  enum class Form { rectangle, run, round };
  enum class Use { solid, tree, path, cover };

  struct Tool {
    Kind kind;
    std::string_view name, verb;
    Form form;
    Use use;
    meters_t width, depth, height;
  };

  constexpr Tool catalog[] { { Kind::bed,
                               "Raised bed",
                               "Build a bed",
                               Form::rectangle,
                               Use::solid,
                               2.4f * u::m,
                               1.2f * u::m,
                               .32f * u::m },
                             { Kind::shrub,
                               "Berry bush",
                               "Plant berries",
                               Form::round,
                               Use::tree,
                               1.4f * u::m,
                               1.4f * u::m,
                               1.4f * u::m },
                             { Kind::fruit,
                               "Fruit tree",
                               "Plant a tree",
                               Form::round,
                               Use::tree,
                               4.f * u::m,
                               4.f * u::m,
                               4.5f * u::m },
                             { Kind::path,
                               "Path",
                               "Lay a path",
                               Form::run,
                               Use::path,
                               3.f * u::m,
                               .78f * u::m,
                               .03f * u::m },
                             { Kind::compost,
                               "Compost",
                               "Compost bin",
                               Form::rectangle,
                               Use::solid,
                               1.2f * u::m,
                               1.2f * u::m,
                               .95f * u::m },
                             { Kind::barrel,
                               "Water butt",
                               "Water butt",
                               Form::round,
                               Use::solid,
                               .64f * u::m,
                               .64f * u::m,
                               1.f * u::m },
                             { Kind::hedge,
                               "Hedge",
                               "Plant a hedge",
                               Form::run,
                               Use::solid,
                               4.f * u::m,
                               .9f * u::m,
                               1.8f * u::m },
                             { Kind::clover,
                               "Clover",
                               "Sow clover",
                               Form::rectangle,
                               Use::cover,
                               2.4f * u::m,
                               1.8f * u::m,
                               .16f * u::m },
                             { Kind::meadow,
                               "Wildflowers",
                               "Wildflowers",
                               Form::rectangle,
                               Use::cover,
                               3.2f * u::m,
                               1.6f * u::m,
                               .46f * u::m } };

  static_assert ([] {
    for (int i = 0; i < int (std::size (catalog)); ++i)
      if (int (catalog[i].kind) != i)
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
