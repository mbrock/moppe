#include <moppe/game/arcade.hh>

#include <moppe/color.hh>
#include <moppe/environment.hh>
#include <moppe/gfx/math.hh>
#include <moppe/platform/input.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    using Area = Arcade::Area;
    constexpr std::string_view arcade_names[] = { "Lights", "Pairs", "Three",
                                                  "Grove",  "Dig",   "Span",
                                                  "Ice",    "Push",  "Flow",
                                                  "Glow" };
    static_assert (std::size (arcade_names) == int (Arcade::Game::count));

    constexpr std::string_view lantern_maze = "#########"
                                              "#..#...*#"
                                              "#.#..##.#"
                                              "#...#...#"
                                              "##.....##"
                                              "#...#...#"
                                              "#.##..#.#"
                                              "#*...#..#"
                                              "#########";
    constexpr int glow_steps[] = { -9, 1, 9, -1 };

    constexpr platform::Key directions[] = { platform::Key::Up,
                                             platform::Key::Right,
                                             platform::Key::Down,
                                             platform::Key::Left };

    void flip_lights (std::array<int, 25>& tiles, int at) {
      for (int i = 0; i < 16; ++i)
        if (std::abs (i / 4 - at / 4) + std::abs (i % 4 - at % 4) <= 1)
          tiles[i] ^= 1;
    }

    bool has_line (const std::array<int, 25>& tiles, int mark) {
      auto line = [&] (int start, int step) {
        return tiles[start] == mark && tiles[start + step] == mark &&
               tiles[start + 2 * step] == mark;
      };
      for (int i = 0; i < 3; ++i)
        if (line (3 * i, 1) || line (i, 3))
          return true;
      return line (0, 4) || line (2, 2);
    }

    struct ArcadeLayout {
      Area panel;
      int side;
      points_t cell;

      ArcadeLayout (Area a, int n) : side (n) {
        const auto size = std::min (a.w, a.h - 102.f * u::pt);
        cell = size / float (n);
        const auto w = std::min (a.w, size + 48.f * u::pt);
        panel = { a.x + (a.w - w) / 2.f,
                  a.y + (a.h - size - 102.f * u::pt) / 2.f,
                  w,
                  size + 102.f * u::pt };
      }

      Area page (int direction) const {
        return { direction < 0 ? panel.x : panel.x + panel.w - 30.f * u::pt,
                 panel.y,
                 30.f * u::pt,
                 30.f * u::pt };
      }

      Area board () const {
        auto a = tile (0);
        a.w = a.h = cell * float (side);
        return a;
      }

      Area tab (int i) const {
        const auto w = (panel.w - 60.f * u::pt) / 3.f;
        return {
          panel.x + 30.f * u::pt + w * float (i), panel.y, w, 30.f * u::pt
        };
      }

      Area tile (int i) const {
        return { panel.x + (panel.w - cell * float (side)) / 2.f +
                   cell * float (i % side),
                 panel.y + 60.f * u::pt + cell * float (i / side),
                 cell,
                 cell };
      }

      Area corner (int d) const {
        const auto a = board ();
        const auto size = std::min (a.w * .19f, 50.f * u::pt);
        return { d < 2 ? a.x + a.w - size : a.x,
                 d == 1 || d == 2 ? a.y + a.h - size : a.y,
                 size,
                 size };
      }

      Area undo () const {
        return { panel.x, reset ().y, 60.f * u::pt, reset ().h };
      }

      Area reset () const {
        return { panel.x + panel.w - 88.f * u::pt,
                 panel.y + panel.h - 34.f * u::pt,
                 88.f * u::pt,
                 32.f * u::pt };
      }
    };

    // Screen diagonals in clockwise order, starting at upper right.
    constexpr int steps[] = { -5, 1, 5, -1 };

    int neighbour (int at, int d) {
      const int to = at + steps[d];
      if (to < 0 || to >= 25 || std::abs (to % 5 - at % 5) > 1)
        return -1;
      return to;
    }

    int rotated (int mask) {
      return (mask << 1 & 15) | (mask >> 3);
    }

    struct Island {
      points_t cx, cy, w, h;

      explicit Island (Area a)
          : cx (a.x + a.w * .5f), cy (a.y + a.h * .48f), w (a.w * .1f),
            h (a.h * .072f) {}

      points_t x (int i) const {
        return cx + w * float (i % 5 - i / 5);
      }
      points_t y (int i) const {
        return cy + h * float (i % 5 + i / 5 - 4);
      }
      points_t lift (int levels) const {
        return h * (.4f * float (levels));
      }
    };
  }

  int Arcade::island_pick (Area a, points_t x, points_t y) const {
    if (!a.contains_half_open (x, y))
      return -1;
    const Island board (a);
    // Hit the frontmost visible diamond, including a raised block's sides.
    for (int i = 24; i >= 0; --i) {
      const auto top =
        board.y (i) - board.lift (m_game == Game::grove ? elevation (i) : 0);
      const auto dx = (x - board.x (i)) / board.w;
      const auto dy = (y - std::clamp (y, top, board.y (i))) / board.h;
      if (std::abs (dx.numerical_value_in (one)) +
            std::abs (dy.numerical_value_in (one)) <=
          1.f)
        return i;
    }
    return -1;
  }

  void Arcade::start_world () {
    auto& r = round ();
    auto& t = r.tiles;
    r.cursor = 12;
    if (walking ())
      m_history[m_game == Game::push].clear ();
    if (m_game == Game::grove) {
      m_heights.fill (0);
      m_tool = Tool::build;
      t = { 1, 2, 0, 3, 1, 1, 0, 0, 3, 0, 0, 4, 0,
            0, 1, 3, 3, 0, 2, 0, 1, 0, 0, 4, 0 };
    } else if (m_game == Game::dig) {
      // A gem is 9. Other squares count all eight neighbours.
      std::fill_n (t.begin (), 4, 9);
      std::shuffle (t.begin (), t.end (), m_random);
      for (int i = 0; i < 25; ++i)
        if (t[i] != 9)
          for (int j = 0; j < 25; ++j)
            if (t[j] == 9 && std::abs (j / 5 - i / 5) <= 1 &&
                std::abs (j % 5 - i % 5) <= 1)
              ++t[i];
    } else if (m_game == Game::span || m_game == Game::flow) {
      // A shuffled route across the island guarantees a working crossing.
      std::array<int, 8> path { 1, 1, 1, 1, 2, 2, 2, 2 };
      std::shuffle (path.begin (), path.end (), m_random);
      int at = 0;
      for (int d : path) {
        const int to = neighbour (at, d);
        if (m_game == Game::span) {
          t[at] = at % 2 == 0;
        } else {
          t[at] |= 1 << d;
          t[to] |= 1 << ((d + 2) % 4);
        }
        at = to;
      }
      if (m_game == Game::span) {
        t[24] = 1;
        for (int i = 0; i < 25; i += 2)
          if (m_random () % 4 == 0)
            t[i] = 1;
      } else {
        for (int i = 1; i < 24; ++i) {
          if (!t[i])
            t[i] = m_random () % 2 ? 3 : 5;
          for (int n = m_random () % 4; n; --n)
            t[i] = rotated (t[i]);
        }
        t[0] = t[24] = 15;
      }
      connect ();
      if (finished ()) {
        // Disconnect both exits if a shortcut survived the shuffle.
        while (t[1] & 8)
          t[1] = rotated (t[1]);
        while (t[5] & 1)
          t[5] = rotated (t[5]);
        connect ();
      }
    } else if (m_game == Game::ice) {
      // Scatter crystals along an actual slide sequence.
      do {
        t.fill (0);
        for (int n = 0; n < 5; ++n)
          t[1 + m_random () % 24] = 1;
        int at = 0;
        for (int n = 0; n < 40 && std::ranges::count (t, 2) < 5; ++n) {
          const int d = m_random () % 4;
          while (true) {
            const int next = neighbour (at, d);
            if (next < 0 || t[next] == 1)
              break;
            at = next;
          }
          if (at)
            t[at] = 2;
        }
      } while (std::ranges::count (t, 2) < 5);
    } else if (m_game == Game::push) {
      // Reverse a series of pushes, keeping the player on the free side.
      r.player = 12;
      r.marked[1] = r.marked[23] = true;
      t[1] = t[23] = 2;
      t[4] = t[20] = 1;
      for (int n = 0; n < 160; ++n) {
        const int d = m_random () % 4;
        const int next = neighbour (r.player, d);
        if (next < 0 || t[next])
          continue;
        const int behind = neighbour (r.player, (d + 2) % 4);
        if (behind >= 0 && t[behind] == 2 && m_random () % 2)
          std::swap (t[behind], t[r.player]);
        r.player = next;
      }
      if (t[1] == 2 && t[23] == 2) {
        t[1] = t[23] = 0;
        t[6] = t[18] = 2;
        r.player = 12;
      }
    }
  }

  void Arcade::connect () {
    auto& r = round ();
    const bool span = m_game == Game::span;
    auto ports = [&] (int i) {
      return span ? (r.tiles[i] ? 15 : 0) : r.tiles[i];
    };
    r.marked.fill (false);
    r.marked[0] = true;
    std::array<int, 25> queue {};
    int end = 1;
    for (int k = 0; k < end; ++k) {
      const int i = queue[k];
      for (int d = 0; d < 4; ++d) {
        const int j = neighbour (i, d);
        if (j >= 0 && !r.marked[j] && (ports (i) & (1 << d)) &&
            (ports (j) & (1 << ((d + 2) % 4)))) {
          r.marked[j] = true;
          queue[end++] = j;
        }
      }
    }
    r.result = r.marked[24] ? (span ? "Connected!" : "Tree watered!") : "";
  }

  void Arcade::play_world (int i) {
    if (finished ())
      return;
    auto& r = round ();
    auto& t = r.tiles;
    if (m_game == Game::grove) {
      auto& height = m_heights[i];
      if (m_tool == Tool::build) {
        t[i] = (t[i] + 1) % 5;
      } else if (m_tool == Tool::clear) {
        if (!height && !t[i])
          return;
        height = t[i] = 0;
      } else {
        const int next = height + (m_tool == Tool::raise ? 1 : -1);
        if (next < 0 || next > 2)
          return;
        height = next;
      }
    } else if (m_game == Game::dig) {
      if (r.marked[i])
        return;
      r.marked[i] = true;
      int gems = 0;
      for (int j = 0; j < 25; ++j)
        gems += t[j] == 9 && r.marked[j];
      if (gems == 4)
        r.result = "All four found!";
      else if (r.moves == 15) {
        r.result = "Out of digs";
        r.marked.fill (true);
      }
    } else if (m_game == Game::span) {
      if (t[i] == 1 || (!t[i] && std::ranges::count (t, 2) == 4))
        return;
      t[i] = 2 - t[i];
      connect ();
    } else if (m_game == Game::flow) {
      if (i == 0 || i == 24)
        return;
      t[i] = rotated (t[i]);
      connect ();
    } else {
      int& at = r.player;
      if (at == i || (at % 5 != i % 5 && at / 5 != i / 5))
        return;
      const int d = at / 5 == i / 5 ? (i > at ? 1 : 3) : (i > at ? 2 : 0);
      int next = neighbour (at, d);
      if (next < 0 || t[next] == 1)
        return;
      auto& history = m_history[m_game == Game::push];
      if (m_game == Game::ice) {
        history.push_back (r);
        while (next >= 0 && t[next] != 1) {
          at = next;
          t[at] = 0;
          next = neighbour (at, d);
        }
        if (!std::ranges::count (t, 2))
          r.result = "All crystals!";
      } else {
        const int beyond = neighbour (next, d);
        if (t[next] == 2 && (beyond < 0 || t[beyond]))
          return;
        history.push_back (r);
        if (t[next] == 2)
          std::swap (t[next], t[beyond]);
        at = next;
        if (t[1] == 2 && t[23] == 2)
          r.result = "Delivered!";
      }
      if (history.size () > 100)
        history.erase (history.begin ());
    }
    ++r.moves;
  }

  Arcade::Arcade () {
    for (int i = 0; i < int (Game::count); ++i) {
      m_game = Game (i);
      restart ();
    }
    m_game = Game::grove;
    if (const char* name = moppe::environment ("MOPPE_ARCADE"))
      for (int i = 0; i < int (Game::count); ++i)
        if (arcade_names[i] == name)
          m_game = Game (i);
  }

  void Arcade::restart () {
    auto& r = round ();
    r = {};
    if (m_game == Game::glow) {
      m_glow = {};
      r.player = 40;
      for (int i = 0; i < 81; ++i)
        if (lantern_maze[i] != '#' && i != r.player) {
          m_glow.sparks[i] = true;
          ++m_glow.remaining;
        }
    } else if (m_game == Game::lights) {
      // Scramble by legal presses so every board has a solution.
      do {
        for (int i = 0; i < 16; ++i)
          if (m_random () % 2)
            flip_lights (r.tiles, i);
      } while (std::count (r.tiles.begin (), r.tiles.end (), 1) < 4);
    } else if (m_game == Game::pairs) {
      m_first = m_second = -1;
      m_matched.fill (false);
      for (int i = 0; i < 16; ++i)
        r.tiles[i] = i / 2 + 1;
      std::shuffle (r.tiles.begin (), r.tiles.begin () + 16, m_random);
    } else if (world ()) {
      start_world ();
    }
  }

  int Arcade::visible_tile (int i) const {
    if (m_game == Game::glow)
      return lantern_maze[i] == '#' ? -1 : int (m_glow.sparks[i]);
    if (m_game == Game::dig && !round ().marked[i])
      return -1;
    if (m_game == Game::pairs && !m_matched[i] && i != m_first && i != m_second)
      return 0;
    return round ().tiles[i];
  }

  void Arcade::play_three () {
    auto& r = round ();
    if (r.tiles[r.cursor])
      return;
    r.tiles[r.cursor] = 1;
    ++r.moves;
    if (has_line (r.tiles, 1)) {
      r.result = "You win!";
      return;
    }
    if (r.moves == 5) {
      r.result = "Draw";
      return;
    }
    // Win if possible, then block, then prefer centre and corners.
    for (int mark : { 2, 1, 0 })
      for (int i : { 4, 0, 2, 6, 8, 1, 3, 5, 7 }) {
        if (r.tiles[i])
          continue;
        r.tiles[i] = mark;
        if (!mark || has_line (r.tiles, mark)) {
          r.tiles[i] = 2;
          if (mark == 2)
            r.result = "O wins";
          return;
        }
        r.tiles[i] = 0;
      }
  }

  void Arcade::play () {
    if (finished ())
      return;
    auto& r = round ();
    const int i = r.cursor;
    if (world ()) {
      play_world (i);
    } else if (m_game == Game::three) {
      play_three ();
    } else if (m_game == Game::lights) {
      flip_lights (r.tiles, i);
      ++r.moves;
      if (std::ranges::count (r.tiles, 1) == 0)
        r.result = "All dark!";
    } else {
      if (m_matched[i])
        return;
      // Leave both misses visible until the next pick.
      if (m_second >= 0)
        m_first = m_second = -1;
      if (m_first < 0) {
        m_first = i;
      } else if (m_first != i) {
        ++r.moves;
        if (r.tiles[m_first] == r.tiles[i]) {
          m_matched[m_first] = m_matched[i] = true;
          m_first = -1;
          if (std::ranges::count (m_matched, true) == 16)
            r.result = "All pairs!";
        } else {
          m_second = i;
        }
      }
    }
  }

  void Arcade::tick (seconds_t dt) {
    if (m_game != Game::glow || finished () || m_glow.turn < 0 ||
        !std::isfinite (seconds_value (dt)) || dt <= seconds_t {})
      return;
    constexpr auto interval = .23f * u::s;
    m_glow.elapsed += std::min (dt, 2.f * interval);
    while (m_glow.elapsed >= interval && !finished ()) {
      m_glow.elapsed -= interval;
      advance_glow ();
    }
  }

  void Arcade::advance_glow () {
    auto& g = m_glow;
    auto& r = round ();
    const auto clear = [&] (int d) {
      return d >= 0 && lantern_maze[r.player + glow_steps[d]] != '#';
    };
    if (clear (g.turn))
      g.heading = g.turn;
    if (clear (g.heading)) {
      r.player += glow_steps[g.heading];
      ++r.moves;
      if (g.sparks[r.player]) {
        g.sparks[r.player] = false;
        --g.remaining;
        if (lantern_maze[r.player] == '*')
          g.shield = 14;
      }
    }
    const auto caught = [&] {
      return !g.shield &&
             std::ranges::find (g.spiders, r.player) != g.spiders.end ();
    };
    if (caught ()) {
      r.result = "Caught!";
      return;
    }
    if (!g.remaining) {
      r.result = "Grove lit!";
      return;
    }
    ++g.step;
    if (g.shield) {
      --g.shield;
      return;
    }
    // A flood from the firefly gives both spiders a route around walls.
    // They walk at different speeds and cannot share a square.
    if (g.step % 2 && g.step % 3)
      return;
    std::array<int, 81> dist;
    dist.fill (81);
    std::array<int, 81> queue {};
    queue[0] = r.player;
    dist[r.player] = 0;
    int tail = 1;
    for (int head = 0; head < tail; ++head) {
      const auto at = queue[head];
      for (int offset : glow_steps) {
        const int next = at + offset;
        if (lantern_maze[next] != '#' && dist[next] == 81) {
          dist[next] = dist[at] + 1;
          queue[tail++] = next;
        }
      }
    }
    for (int i = 0; i < 2; ++i) {
      if (g.step % (2 + i))
        continue;
      auto& at = g.spiders[i];
      int best = at;
      for (int offset : glow_steps) {
        const int next = at + offset;
        if (next != g.spiders[1 - i] && dist[next] < dist[best])
          best = next;
      }
      at = best;
    }
    if (caught ())
      r.result = "Caught!";
  }

  void Arcade::key (platform::Key k) {
    using Key = platform::Key;
    int& i = round ().cursor;
    const int n = side ();
    constexpr int count = int (Game::count);
    if (k == Key::Q || k == Key::E)
      m_game = Game ((int (m_game) + (k == Key::Q ? count - 1 : 1)) % count);
    else if (k == Key::R)
      restart ();
    else if (m_game == Game::glow) {
      for (int d = 0; d < 4; ++d)
        if (k == directions[d] && !finished ()) {
          if (m_glow.turn < 0 && lantern_maze[player () + glow_steps[d]] == '#')
            return;
          m_glow.turn = d;
        }
    } else if (m_game == Game::grove && k == Key::B)
      m_tool = Tool ((int (m_tool) + 1) % 4);
    else if (walking ()) {
      auto& history = m_history[m_game == Game::push];
      if (k == Key::Backspace && !history.empty ()) {
        round () = history.back ();
        history.pop_back ();
      }
      for (int d = 0; d < 4; ++d)
        if (k == directions[d]) {
          const int next = neighbour (player (), d);
          if (next >= 0)
            play_world (next);
        }
    } else if (k == Key::Enter || k == Key::Space) {
      play ();
    } else if (k == Key::Left || k == Key::Right)
      i = i / n * n + (i + (k == Key::Left ? n - 1 : 1)) % n;
    else if (k == Key::Up || k == Key::Down)
      i = (i + (k == Key::Up ? n * n - n : n)) % (n * n);
  }

  void Arcade::click (Area a, points_t x, points_t y) {
    const ArcadeLayout l (a, side ());
    for (int d : { -1, 1 })
      if (l.page (d).contains_half_open (x, y)) {
        const int count = int (Game::count);
        const int pages = (count + 2) / 3;
        const int page = (int (m_game) / 3 + pages + d) % pages;
        m_game = Game (std::min (count - 1, page * 3 + int (m_game) % 3));
        return;
      }
    for (int i = 0; i < 3; ++i)
      if (l.tab (i).contains_half_open (x, y)) {
        const int index = int (m_game) / 3 * 3 + i;
        if (index < int (Game::count))
          m_game = Game (index);
        return;
      }
    if (l.reset ().contains_half_open (x, y)) {
      restart ();
      return;
    }
    if (m_game == Game::glow) {
      if (l.board ().contains_half_open (x, y)) {
        const auto firefly = l.tile (player ());
        const auto dx = x - firefly.x - l.cell / 2.f;
        const auto dy = y - firefly.y - l.cell / 2.f;
        if (abs (dx) > abs (dy))
          key (dx > points_t {} ? platform::Key::Right : platform::Key::Left);
        else
          key (dy > points_t {} ? platform::Key::Down : platform::Key::Up);
      }
      return;
    }
    if (m_game == Game::grove)
      for (int d = 0; d < 4; ++d)
        if (l.corner (d).contains_half_open (x, y)) {
          m_tool = Tool (d);
          return;
        }
    if (walking ()) {
      if (l.undo ().contains_half_open (x, y)) {
        key (platform::Key::Backspace);
        return;
      }
      for (int d = 0; d < 4; ++d)
        if (l.corner (d).contains_half_open (x, y)) {
          key (directions[d]);
          return;
        }
    }
    if (world ()) {
      const int i = island_pick (l.board (), x, y);
      if (i >= 0 && !finished ()) {
        round ().cursor = i;
        play_world (i);
      }
      return;
    }
    for (int i = 0; i < side () * side (); ++i)
      if (l.tile (i).contains_half_open (x, y)) {
        round ().cursor = i;
        play ();
        return;
      }
  }

  void Arcade::draw_world (render::DrawList& dl,
                           render::TextList& text,
                           const render::Font* font,
                           Area a,
                           opacity_t alpha,
                           int hover) const {
    constexpr DisplayColor grass { .42f, .78f, .41f };
    constexpr DisplayColor pine { .08f, .52f, .36f };
    constexpr DisplayColor rock { .51f, .57f, .67f };
    constexpr DisplayColor sand { .97f, .76f, .47f };
    constexpr DisplayColor gold { 1.f, .69f, .12f };
    constexpr DisplayColor wood { .73f, .39f, .19f };
    constexpr DisplayColor lake { .15f, .51f, .78f };
    constexpr DisplayColor aqua { .26f, .92f, 1.f };
    constexpr DisplayColor snow { .92f, .99f, 1.f };
    constexpr DisplayColor dark { .12f, .17f, .26f };
    constexpr DisplayColor coral { 1.f, .31f, .32f };
    constexpr DisplayColor lilac { .83f, .46f, 1.f };
    const auto& r = round ();
    const Island board (a);
    const auto w = board.w;
    const auto h = board.h;
    auto color = [&] (DisplayColor c) {
      dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
    };
    auto vertex = [&] (points_t x, points_t y) {
      dl.vertex (points_value (x), points_value (y));
    };

    // The top face has the same projection as island_pick. Draw back to
    // front, with a bright cap and two shaded sides on each block.
    for (int i = 0; i < 25; ++i) {
      const int levels = m_game == Game::grove ? elevation (i) : 0;
      const auto x = board.x (i);
      const auto y = board.y (i) - board.lift (levels);
      auto block =
        [&] (points_t top, points_t radius, points_t depth, DisplayColor c) {
          const auto d = radius * .72f;
          dl.begin (render::Prim::Quads);
          color (scale_display (c, .68f * scale_factor[one]));
          vertex (x - radius, top);
          vertex (x, top + d);
          vertex (x, top + d + depth);
          vertex (x - radius, top + depth);
          color (scale_display (c, .46f * scale_factor[one]));
          vertex (x, top + d);
          vertex (x + radius, top);
          vertex (x + radius, top + depth);
          vertex (x, top + d + depth);
          color (c);
          vertex (x - radius, top);
          vertex (x, top - d);
          vertex (x + radius, top);
          vertex (x, top + d);
          dl.end ();
        };
      auto line =
        [&] (points_t dx, points_t dy, points_t width, DisplayColor c) {
          color (c);
          dl.line (points_value (x),
                   points_value (y),
                   points_value (x + dx),
                   points_value (y + dy),
                   points_value (width));
        };
      auto tree = [&] (DisplayColor c) {
        block (y - h * .65f, w * .17f, h * .65f, wood);
        block (y - h * .92f, w * .53f, h * .55f, c);
        block (y - h * 1.4f,
               w * .34f,
               h * .5f,
               mix_display (c, grass, .4f * blend_weight[one]));
      };
      const int v = visible_tile (i);
      DisplayColor ground = grass;
      if (m_game == Game::ice)
        ground = { .62f, .86f, .99f };
      if (m_game == Game::push || m_game == Game::flow)
        ground = { .37f, .47f, .56f };
      if (m_game == Game::dig)
        ground = v < 0 ? grass : sand;
      if ((m_game == Game::grove && v == 3) || (m_game == Game::span && v != 1))
        ground = lake;
      if (i % 2)
        ground = scale_display (ground, .91f * scale_factor[one]);
      block (board.y (i), w * .98f, h * 1.12f, levels ? wood : ground);
      for (int n = 1; n <= levels; ++n)
        block (board.y (i) - board.lift (n),
               w * .98f,
               board.lift (1),
               n == levels ? ground : sand);
      const bool focus = walking () ? i == r.player : i == r.cursor;
      if (focus || i == hover) {
        block (y, w * .98f, h * .08f, snow);
        block (y, w * .83f, h * .08f, ground);
      }
      if (m_game == Game::grove) {
        if (v == 1)
          tree (pine);
        if (v == 2) {
          block (y - h * .54f, w * .7f, h * .54f, rock);
          block (y - h, w * .44f, h * .48f, snow);
        }
        if (v == 3)
          line (w * .4f, -h * .28f, w * .07f, aqua);
        if (v == 4) {
          block (y - h * .32f, w * .52f, h * .32f, snow);
          block (y - h * .68f, w * .6f, h * .36f, coral);
          block (y - h * .98f, w * .33f, h * .3f, coral);
        }
      } else if (m_game == Game::span) {
        if (v == 2)
          block (y - h * .15f, w * .94f, h * .44f, r.marked[i] ? gold : sand);
        if (i == 0 || i == 24) {
          block (y - h * .85f, w * .44f, h * .85f, snow);
          block (y - h * 1.06f, w * .54f, h * .28f, r.marked[i] ? gold : coral);
        }
      } else if (m_game == Game::flow) {
        const auto water = r.marked[i] ? aqua : dark;
        for (int d = 0; d < 4; ++d)
          if (v & (1 << d))
            line ((d < 2 ? .52f : -.52f) * w,
                  (d == 1 || d == 2 ? .52f : -.52f) * h,
                  w * .25f,
                  water);
        block (y, w * .25f, h * .05f, water);
        if (i == 24)
          tree (r.marked[i] ? pine : gold);
      } else if (m_game == Game::dig && v >= 0 && v != 9 && font) {
        render::TextStyle st;
        st.size = points_value (h * .88f);
        st.red = dark.red;
        st.green = dark.green;
        st.blue = dark.blue;
        st.alpha = alpha.numerical_value_in (one);
        font->draw (text,
                    points_value (x),
                    points_value (y + h * .3f),
                    std::to_string (v),
                    st,
                    render::TextAlign::Center);
      }
      if ((m_game == Game::dig && v == 9) || (m_game == Game::ice && v == 2)) {
        block (y - h * .6f, w * .39f, h * .6f, lilac);
        block (y - h * .67f, w * .18f, h * .08f, snow);
      }
      if (walking () && v == 1)
        block (y - h * .52f, w * .77f, h * .52f, rock);
      if (m_game == Game::push) {
        if (r.marked[i])
          block (y, w * .8f, h * .14f, gold);
        if (v == 2) {
          block (y - h * .58f, w * .56f, h * .58f, r.marked[i] ? grass : wood);
          block (y - h * .6f, w * .37f, h * .03f, sand);
        }
      }
      if (walking () && i == r.player) {
        block (y - h * .46f, w * .36f, h * .46f, dark);
        block (y - h * .78f, w * .35f, h * .32f, sand);
        block (y - h, w * .44f, h * .28f, coral);
        block (y - h * 1.2f, w * .14f, h * .24f, snow);
      }
    }
  }

  void Arcade::draw (render::DrawList& dl,
                     render::TextList& text,
                     const render::Font* font,
                     Area area,
                     opacity_t alpha,
                     points_t mx,
                     points_t my) const {
    const ArcadeLayout l (area, side ());
    constexpr DisplayColor ink { .06f, .1f, .16f };
    constexpr DisplayColor slate { .15f, .21f, .30f };
    constexpr DisplayColor white { .94f, .97f, 1.f };
    constexpr DisplayColor mint { .32f, .92f, .76f };
    constexpr DisplayColor gold { 1.f, .76f, .32f };
    auto box = [&] (Area a, DisplayColor c, points_t pad) {
      dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
      dl.begin (render::Prim::Quads);
      dl.vertex (points_value (a.x + pad), points_value (a.y + pad));
      dl.vertex (points_value (a.x + a.w - pad), points_value (a.y + pad));
      dl.vertex (points_value (a.x + a.w - pad),
                 points_value (a.y + a.h - pad));
      dl.vertex (points_value (a.x + pad), points_value (a.y + a.h - pad));
      dl.end ();
    };
    auto label = [&] (Area a,
                      std::string_view s,
                      DisplayColor c,
                      points_t size = 13.f * u::pt) {
      if (!font)
        return;
      render::TextStyle st;
      st.size = points_value (size);
      st.red = c.red;
      st.green = c.green;
      st.blue = c.blue;
      st.alpha = alpha.numerical_value_in (one);
      font->draw (text,
                  points_value (a.x + a.w * .5f),
                  points_value (a.y + a.h * .5f + size * .34f),
                  s,
                  st,
                  render::TextAlign::Center);
    };
    auto button = [&] (Area a, std::string_view name, bool active) {
      const bool lit = active || a.contains_half_open (mx, my);
      box (a, lit ? mint : slate, 2.f * u::pt);
      label (a, name, lit ? ink : white, std::min (13.f * u::pt, a.w * .29f));
    };
    constexpr const char* hints[] = { "Turn all lights off. Each tap flips a +",
                                      "Find all eight matching pairs",
                                      "You are X. Make a line of three",
                                      "Choose a tool and tap a tile",
                                      "Find 4 gems. Numbers count nearby",
                                      "Link the towers with 4 planks",
                                      "Slide to collect every crystal",
                                      "Push both boxes onto gold pads",
                                      "Turn canals to water the tree",
                                      "Gather sparks. Mint freezes spiders" };
    button (l.page (-1), "<", false);
    button (l.page (1), ">", false);
    for (int i = 0; i < 3 && int (m_game) / 3 * 3 + i < int (Game::count); ++i)
      button (l.tab (i),
              arcade_names[int (m_game) / 3 * 3 + i],
              i == int (m_game) % 3);
    const auto& p = l.panel;
    label ({ p.x, p.y + 30.f * u::pt, p.w, 30.f * u::pt },
           hints[int (m_game)],
           white);
    if (m_game == Game::glow) {
      box (l.board (), ink, {});
      for (int i = 0; i < 81; ++i) {
        const auto a = l.tile (i);
        if (lantern_maze[i] == '#') {
          box (a, { .18f, .32f, .49f }, a.w * .035f);
          box (a, { .11f, .21f, .35f }, a.w * .13f);
        } else if (i == player ()) {
          box (a, gold, a.w * .19f);
          label (a, "+", ink, a.w * .64f);
        } else if (i == m_glow.spiders[0] || i == m_glow.spiders[1]) {
          const DisplayColor red { 1.f, .29f, .43f };
          label (a, "*", m_glow.shield ? mint : red, a.w * 1.14f);
          box (a, m_glow.shield ? mint : red, a.w * .32f);
        } else if (m_glow.sparks[i]) {
          if (lantern_maze[i] == '*')
            label (a, "+", mint, a.w * .85f);
          else
            box (a, gold, a.w * .41f);
        }
      }
    } else if (world ()) {
      draw_world (
        dl, text, font, l.board (), alpha, island_pick (l.board (), mx, my));
      if (m_game == Game::grove) {
        constexpr const char* tools[] = { "Raise", "Lower", "Clear", "Build" };
        for (int d = 0; d < 4; ++d)
          button (l.corner (d), tools[d], m_tool == Tool (d));
      }
      if (walking ()) {
        for (int d = 0; d < 4; ++d) {
          const auto a = l.corner (d);
          button (a, "", false);
          const auto cx = a.x + a.w * .5f;
          const auto cy = a.y + a.h * .5f;
          const auto dx = a.w * (d < 2 ? .18f : -.18f);
          const auto dy = a.h * (d == 1 || d == 2 ? .18f : -.18f);
          const auto c = a.contains_half_open (mx, my) ? ink : white;
          dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
          auto stroke = [&] (points_t x, points_t y) {
            dl.line (points_value (cx + dx),
                     points_value (cy + dy),
                     points_value (x),
                     points_value (y),
                     2.5f);
          };
          stroke (cx - dx, cy - dy);
          stroke (cx + dx, cy - dy * .4f);
          stroke (cx - dx * .4f, cy + dy);
        }
      }
    } else {
      for (int i = 0; i < side () * side (); ++i) {
        const Area a = l.tile (i);
        const int v = visible_tile (i);
        if (a.contains_half_open (mx, my) || round ().cursor == i)
          box (a, white, 1.f * u::pt);
        const bool warm = m_game == Game::lights ||
                          (m_game == Game::pairs ? !m_matched[i] : v == 2);
        box (a, v ? (warm ? gold : mint) : slate, 4.f * u::pt);
        if (m_game == Game::lights) {
          const auto d = a.w * .18f;
          box ({ a.x + (a.w - d) / 2.f, a.y + (a.h - d) / 2.f, d, d },
               v ? white : ink,
               0.f * u::pt);
        } else {
          const std::string_view symbols =
            m_game == Game::pairs ? "?ABCDEFGH" : " XO";
          label (a, symbols.substr (v, 1), v ? ink : white, a.w * .45f);
        }
      }
    }
    const auto reset = l.reset ();
    const bool touch = platform::touch_controls ();
    button (reset, touch ? "New" : "New [R]", false);
    std::string status =
      std::to_string (moves ()) + (moves () == 1 ? " move" : " moves");
    if (m_game == Game::glow)
      status = m_glow.turn < 0
                 ? (touch ? "Tap to move" : "Tap or use arrows")
                 : std::to_string (m_glow.remaining) + " sparks left";
    if (m_game == Game::dig)
      status = std::to_string (16 - moves ()) + " digs left";
    if (m_game == Game::span)
      status =
        std::to_string (std::ranges::count (round ().tiles, 2)) + " / 4 planks";
    Area footer { p.x, reset.y, p.w - reset.w, reset.h };
    if (walking () && !finished ()) {
      button (l.undo (), "Undo", false);
      footer.x += l.undo ().w;
      footer.w -= l.undo ().w;
    }
    label (footer,
           finished () ? round ().result : status,
           finished () ? mint : white);
  }
}
