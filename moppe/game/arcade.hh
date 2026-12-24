#ifndef MOPPE_GAME_ARCADE_HH
#define MOPPE_GAME_ARCADE_HH

#include <moppe/platform/platform.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/screen.hh>
#include <moppe/render/text.hh>

#include <array>
#include <random>
#include <string>
#include <vector>

namespace moppe::game {
  class Arcade {
  public:
    enum class Game {
      lights,
      pairs,
      three,
      grove,
      dig,
      span,
      ice,
      push,
      flow,
      glow,
      count
    };
    using Area = render::ScreenRect;

    Arcade ();
    void tick (seconds_t dt);
    void key (platform::Key key);
    void click (Area area, points_t x, points_t y);
    void draw (render::DrawList& dl,
               render::TextList& text,
               const render::Font* font,
               Area area,
               opacity_t alpha,
               points_t mx,
               points_t my) const;

    Game game () const {
      return m_game;
    }
    int moves () const {
      return round ().moves;
    }
    bool finished () const {
      return !round ().result.empty ();
    }
    int elevation (int i) const {
      return m_heights[i];
    }
    int player () const {
      return round ().player;
    }
    int visible_tile (int i) const;

  private:
    struct Round {
      std::array<int, 25> tiles {};
      std::array<bool, 25> marked {};
      int player = 0;
      int cursor = 0;
      int moves = 0;
      std::string result;
    };
    const Round& round () const {
      return m_rounds[int (m_game)];
    }
    Round& round () {
      return m_rounds[int (m_game)];
    }
    bool world () const {
      return m_game >= Game::grove && m_game <= Game::flow;
    }
    int side () const {
      if (m_game == Game::glow)
        return 9;
      return world () ? 5 : m_game == Game::three ? 3 : 4;
    }
    bool walking () const {
      return m_game == Game::ice || m_game == Game::push;
    }
    int island_pick (Area a, points_t x, points_t y) const;
    void start_world ();
    void play_world (int i);
    void connect ();
    void draw_world (render::DrawList&,
                     render::TextList&,
                     const render::Font*,
                     Area,
                     opacity_t,
                     int hover) const;
    void restart ();
    void play ();
    void play_three ();

    struct Glow {
      std::array<bool, 81> sparks {};
      std::array<int, 2> spiders { 10, 70 };
      int remaining = 0;
      int heading = -1;
      int turn = -1;
      int shield = 0;
      int step = 0;
      seconds_t elapsed {};
    } m_glow;
    void advance_glow ();

    enum class Tool { raise, lower, clear, build };
    Tool m_tool = Tool::build;
    std::array<int, 25> m_heights {};
    Game m_game = Game::grove;
    std::array<Round, int (Game::count)> m_rounds;
    std::array<std::vector<Round>, 2> m_history;
    std::minstd_rand m_random { 17531 };
    int m_first = -1;
    int m_second = -1;
    std::array<bool, 16> m_matched {};
  };
}

#endif
