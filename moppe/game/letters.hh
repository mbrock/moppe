#ifndef MOPPE_GAME_LETTERS_HH
#define MOPPE_GAME_LETTERS_HH

#include <moppe/game/game_clock.hh>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace moppe::game {
  struct GameLogicState;
  struct InputFrame;

  enum class Letter { cork, pan, dawn };

  // A page is a snapshot for the lifetime of a backpack presentation.
  // The actual correspondence stays with this visit to the world.
  struct LetterPage {
    const char* title;
    const char* text;
    std::string next;
    std::string reply;
    bool carried = false;
  };
  using LetterBox = std::array<LetterPage, 3>;
  enum class Reading { quiet, close_ups, reel, alternate };

  class Letters {
  public:
    enum class Shot {
      bank,
      cast,
      wait,
      bobber,
      missed,
      hooked,
      landed,
      shore,
      clearing,
      gathering,
      flame,
      skillet,
      toss,
      serve,
      supper,
      birches,
      hung,
      sparks,
      rest,
      sky,
      sunrise,
      awake,
    };

    Letters ();
    ~Letters ();
    void reset ();
    void put_back ();
    void carry (Letter letter, Reading reading, const GameLogicState& state);
    LetterBox read () const;

    // The automatic actor can only press buttons during a staged take.
    // In live play we only witness the consequences of the player's choices.
    void direct (const GameLogicState& state, InputFrame& input);
    void observe (const GameLogicState& state);
    void dismiss ();
    bool cut ();
    bool filming () const;
    bool reel () const;
    bool finished () const;
    std::optional<Letter> carried () const;
    Shot shot () const;
    seconds_t age () const;
    seconds_t elapsed () const;
    seconds_t note_age () const;
    std::string_view note () const;
    std::string_view title () const;
    std::string_view caption () const;
    seconds_t caption_age () const;

  private:
    struct Play;
    std::array<std::string, 3> m_replies;
    std::unique_ptr<Play> m_play;
  };
}

#endif
