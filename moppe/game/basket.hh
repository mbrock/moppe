#ifndef MOPPE_GAME_BASKET_HH
#define MOPPE_GAME_BASKET_HH

#include <moppe/shared/game_clock.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace moppe::game {
  // The autumn woods' mushrooms. Each lives with a tree -- they are the
  // fruit of the fungus wrapped around its roots -- so the kind follows
  // the tree: chanterelles and funnel chanterelles in the moss under
  // spruce, porcini under spruce and birch alike, and fly agaric, red and
  // white-spotted, under birch.
  enum class MushroomKind : std::uint8_t {
    chanterelle,
    funnel_chanterelle,
    porcini,
    fly_agaric,
  };
  inline constexpr int mushroom_kind_count = 4;

  // What was gathered: the plan's indices of the picked mushrooms, in the
  // order they were picked, and how many of each kind lie in the basket.
  struct Basket {
    std::vector<std::uint32_t> picked;
    // How many of them, from the first, have left the basket for the
    // pan or a buyer. They stay picked: the ground does not grow them back.
    std::size_t used = 0;
    std::array<int, mushroom_kind_count> count {};
    // Simulation time of the last reach for a mushroom, for its little
    // celebration, and what it was; a refused one was poisonous and was
    // left growing.
    play_time_t last_reach_time = play_time (-100.0);
    MushroomKind last_kind = MushroomKind::chanterelle;
    bool last_refused = false;
    // The last reach was into a nest box.
    bool last_egg = false;

    // Eggs from the barns' nest boxes (game/hens.hh), lying among them.
    int eggs = 0;
    int blueberries = 0, apples = 0;
    std::vector<std::uint32_t> harvested_trees;

    int total () const {
      int sum = 0;
      for (const int n : count)
        sum += n;
      return sum;
    }
  };

  // What lies in a barn's nest box, and the clock's hour (counted from
  // the first midnight) its next egg will be laid.
  struct NestState {
    std::uint8_t eggs = 0;
    clock_time_t next_lay = clock_time (0.0);
  };

  inline constexpr int nest_holds = 3;
  // The most eggs the basket takes, among the mushrooms.
  inline constexpr int basket_holds_eggs = 6;
}

#endif
