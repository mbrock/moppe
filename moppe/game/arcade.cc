#include <moppe/game/arcade.hh>

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game {
  namespace {
    using Area = Arcade::Area;

    void flip_lights (std::array<int, 16>& tiles, int at) {
      for (int i = 0; i < 16; ++i)
        if (std::abs (i / 4 - at / 4) + std::abs (i % 4 - at % 4) <= 1)
          tiles[i] ^= 1;
    }

    bool has_line (const std::array<int, 16>& tiles, int mark) {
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
                  w, size + 102.f * u::pt };
      }

      Area tab (int i) const {
        return { panel.x + panel.w * float (i) / 3.f, panel.y,
                 panel.w / 3.f, 30.f * u::pt };
      }

      Area tile (int i) const {
        return { panel.x + (panel.w - cell * float (side)) / 2.f +
                   cell * float (i % side),
                 panel.y + 60.f * u::pt + cell * float (i / side),
                 cell, cell };
      }

      Area reset () const {
        return { panel.x + panel.w - 88.f * u::pt,
                 panel.y + panel.h - 34.f * u::pt, 88.f * u::pt, 32.f * u::pt };
      }
    };

    bool inside_arcade (Area a, points_t x, points_t y) {
      return x >= a.x && x < a.x + a.w && y >= a.y && y < a.y + a.h;
    }
  }

  Arcade::Arcade () {
    m_game = Game::pairs;
    restart ();
    m_game = Game::lights;
    restart ();
  }

  void Arcade::restart () {
    auto& r = round ();
    r = {};
    if (m_game == Game::lights) {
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
      std::shuffle (r.tiles.begin (), r.tiles.end (), m_random);
    }
  }

  int Arcade::visible_tile (int i) const {
    if (m_game == Game::pairs && !m_matched[i] &&
        i != m_first && i != m_second)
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
    if (m_game == Game::three) {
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

  void Arcade::key (platform::Key k) {
    using Key = platform::Key;
    int& i = round ().cursor;
    const int n = side ();
    if (k == Key::Q || k == Key::E)
      m_game = Game ((int (m_game) + (k == Key::Q ? 2 : 1)) % 3);
    else if (k == Key::R)
      restart ();
    else if (k == Key::Enter || k == Key::Space)
      play ();
    else if (k == Key::Left || k == Key::Right)
      i = i / n * n + (i + (k == Key::Left ? n - 1 : 1)) % n;
    else if (k == Key::Up || k == Key::Down)
      i = (i + (k == Key::Up ? n * n - n : n)) % (n * n);
  }

  void Arcade::click (Area a, points_t x, points_t y) {
    const ArcadeLayout l (a, side ());
    for (int i = 0; i < 3; ++i)
      if (inside_arcade (l.tab (i), x, y)) {
        m_game = Game (i);
        return;
      }
    if (inside_arcade (l.reset (), x, y))
      restart ();
    for (int i = 0; i < side () * side (); ++i)
      if (inside_arcade (l.tile (i), x, y)) {
        round ().cursor = i;
        play ();
        return;
      }
  }

  void Arcade::draw (render::DrawList& dl, render::TextList& text,
                     const render::Font* font, Area area, opacity_t alpha,
                     points_t mx, points_t my) const {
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
    auto label = [&] (Area a, std::string_view s, DisplayColor c,
                      points_t size = 13.f * u::pt) {
      if (!font)
        return;
      render::TextStyle st;
      st.size = points_value (size);
      st.red = c.red;
      st.green = c.green;
      st.blue = c.blue;
      st.alpha = alpha.numerical_value_in (one);
      font->draw (text, points_value (a.x + a.w * .5f),
                  points_value (a.y + a.h * .5f + size * .34f),
                  s, st, render::TextAlign::Center);
    };
    auto button = [&] (Area a, std::string_view name, bool active) {
      const bool lit = active || inside_arcade (a, mx, my);
      box (a, lit ? mint : slate, 2.f * u::pt);
      label (a, name, lit ? ink : white);
    };
    constexpr const char* names[] = { "Lights", "Pairs", "Three" };
    constexpr const char* hints[] = {
      "Turn all lights off. Each tap flips a +",
      "Find all eight matching pairs",
      "You are X. Make a line of three"
    };
    for (int i = 0; i < 3; ++i)
      button (l.tab (i), names[i], i == int (m_game));
    const auto& p = l.panel;
    label ({ p.x, p.y + 30.f * u::pt, p.w, 30.f * u::pt },
           hints[int (m_game)], white);
    for (int i = 0; i < side () * side (); ++i) {
      const Area a = l.tile (i);
      const int v = visible_tile (i);
      if (inside_arcade (a, mx, my) || round ().cursor == i)
        box (a, white, 1.f * u::pt);
      const bool warm = m_game == Game::lights ||
                        (m_game == Game::pairs ? !m_matched[i] : v == 2);
      box (a, v ? (warm ? gold : mint) : slate, 4.f * u::pt);
      if (m_game == Game::lights) {
        const auto d = a.w * .18f;
        box ({ a.x + (a.w - d) / 2.f, a.y + (a.h - d) / 2.f, d, d },
             v ? white : ink, 0.f * u::pt);
      } else {
        const std::string_view symbols =
          m_game == Game::pairs ? "?ABCDEFGH" : " XO";
        label (a, symbols.substr (v, 1), v ? ink : white, a.w * .45f);
      }
    }
    const auto reset = l.reset ();
    button (reset, "New [R]", false);
    label ({ p.x, reset.y, p.w - reset.w, reset.h },
           (finished () ? round ().result + "   " : "") +
             std::to_string (moves ()) + (moves () == 1 ? " move" : " moves"),
           finished () ? mint : white);
  }
}
