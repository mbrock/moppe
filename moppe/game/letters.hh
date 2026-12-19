#ifndef MOPPE_GAME_LETTERS_HH
#define MOPPE_GAME_LETTERS_HH

#include <moppe/shared/game_clock.hh>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace moppe::game {
  struct GameLogicState;
  struct InputFrame;
  struct PostedRoute;

  enum class Letter { cork, pan, dawn, postcard };
  constexpr std::size_t letter_count = std::size_t (Letter::postcard) + 1;

  // What the traveller can witness regardless of who took the wheel.
  struct Passage {
    plan_position_t here;
    plan_extent_t period;
    speed_t speed;
    bool bridge = false;
    bool waiting = false;
    bool near_ground = true;
  };

  // A page is a snapshot for the lifetime of a backpack presentation.
  // The actual correspondence stays with this visit to the world.
  struct LetterPage {
    const char* title;
    const char* text;
    std::string next;
    std::string reply;
    bool carried = false;
    std::shared_ptr<const PostedRoute> route {};
  };
  using LetterBox = std::array<LetterPage, letter_count>;
  enum class Reading { quiet, close_ups, reel, alternate };

  class Letters {
  public:
    // A passive account of one postcard. The route identifies the
    // original request even when a new address withdraws it. Time is
    // the most recent simulation observation.
    struct PostcardStep {
      enum Kind {
        addressed,
        entered,
        left,
        settled,
        requested,
        waiting_for_rest,
        blocked,
        skipped,
        withdrawn,
        selected,
        written
      } kind;
      play_time_t when;
      std::shared_ptr<const PostedRoute> route;
    };
    using PostcardObserver = std::function<void (const PostcardStep&)>;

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
      departure,
      yielding,
      waiting,
      rolling,
      country,
      wheels,
      hills,
      crossing,
      approach,
      arrival,
    };

    Letters ();
    explicit Letters (PostcardObserver observe);
    ~Letters ();
    void reset ();
    void put_back ();
    void carry (Letter letter,
                Reading reading,
                const GameLogicState& state,
                std::shared_ptr<const PostedRoute> pin = {});
    LetterBox read () const;

    // The automatic actor can only press buttons during a staged take.
    // In live play we only witness the consequences of the player's choices.
    void direct (const GameLogicState& state, InputFrame& input);
    void address (std::shared_ptr<const PostedRoute> route);
    void observe (const GameLogicState& state,
                  const Passage* passage = nullptr);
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
    std::string_view destination () const;
    seconds_t caption_age () const;

  private:
    struct Play;
    std::array<std::string, letter_count> m_replies;
    std::shared_ptr<const PostedRoute> m_postmark;
    PostcardObserver m_observe;
    std::unique_ptr<Play> m_play;
  };
}

#endif
