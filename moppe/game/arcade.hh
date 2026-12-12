#ifndef MOPPE_GAME_ARCADE_HH
#define MOPPE_GAME_ARCADE_HH

#include <moppe/platform/platform.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>

#include <array>
#include <random>
#include <string>

namespace moppe::game {
  class Arcade {
  public:
    enum class Game { lights, pairs, three };
    struct Area {
      points_t x, y, w, h;
    };

    Arcade ();
    void key (platform::Key key);
    void click (Area area, points_t x, points_t y);
    void draw (render::DrawList& dl, render::TextList& text,
               const render::Font* font, Area area, opacity_t alpha,
               points_t mx, points_t my) const;

    Game game () const { return m_game; }
    int moves () const { return round ().moves; }
    bool finished () const { return !round ().result.empty (); }
    int visible_tile (int i) const;

  private:
    struct Round {
      std::array<int, 16> tiles {};
      int cursor = 0;
      int moves = 0;
      std::string result;
    };
    const Round& round () const { return m_rounds[int (m_game)]; }
    Round& round () { return m_rounds[int (m_game)]; }
    int side () const { return m_game == Game::three ? 3 : 4; }
    void restart ();
    void play ();
    void play_three ();

    Game m_game = Game::lights;
    std::array<Round, 3> m_rounds;
    std::minstd_rand m_random { 17531 };
    int m_first = -1;
    int m_second = -1;
    std::array<bool, 16> m_matched {};
  };
}

#endif
