#include <moppe/game/letters.hh>

#include <moppe/game/fishing.hh>
#include <moppe/game/game_state.hh>
#include <moppe/game/input_frame.hh>

#include <cmath>
#include <stdexcept>
#include <utility>

#include <nxtui/presentation.hpp>

namespace moppe::game {
  namespace {
    struct LetterText {
      const char* title;
      const char* text;
      const char* next;
    };

    constexpr LetterText mail[] = {
      { "The red float",
        "I painted the cork red so you could see it from the pram. "
        "You always let the first fish go. I wonder if you still do.",
        "Face open water and cast a line." },
      { "The black pan",
        "That dent in the ceiling at the cabin was your first pancake. "
        "Try something smaller. A mushroom, perhaps.",
        "Pick a mushroom, take an egg or catch a fish." },
      { "Between two trees",
        "The first night you slept outside I stayed up by the window. "
        "At sunrise I saw two bare feet sticking out of the hammock.",
        "Hang the hammock between two trees." },
    };

    enum class Beat {
      cast,
      afloat,
      ripple,
      lost,
      hooked,
      landed,
      reeled_in,
      picked,
      light,
      frying,
      turned,
      cooked,
      ate,
      hung,
      packed,
      sleeping,
      midnight,
      sunrise,
      up,
      // Only a staged performance can ask for or withhold an input.
      first_light,
      hungry,
      nibble,
      strike,
      turn_time,
      turn,
      eat,
      wake,
    };
    using enum Beat;
    using Thread = nxtrt::bthread<Beat>;
    using Point = nxtrt::sync_spec<Beat>;

    constexpr auto is (Beat value) {
      return [value] (Beat e) { return e == value; };
    }

    // Nothing here borrows the session. In particular a historical
    // catch, a bench nap and last night's pan are not new events.
    struct Facts {
      Line::Phase phase;
      play_time_t catch_time, meal_time;
      int provisions;
      bool fire, pan, turned, hot, hung, asleep;
      clock_time_t clock;

      explicit Facts (const GameLogicState& s)
          : phase (s.m_fishing.line.phase),
            catch_time (s.m_fishing.creel.last_time),
            meal_time (s.m_camp.ate_time),
            provisions (s.m_basket.total () + s.m_basket.eggs +
                        s.m_fishing.creel.kept ()),
            fire (s.m_camp.fire), pan (s.m_camp.pan.on),
            turned (pan && s.m_camp.pan.turn_at < Pan::auto_turn),
            hot (pan && seconds_between (s.m_total_time, s.m_camp.pan.since) >=
                          Pan::frying),
            hung (s.m_camp.hung),
            asleep (hung && s.m_camp.resting &&
                    s.m_camp.place_rest.kind == PlaceRest::Kind::none),
            clock (s.m_day_hours) {}
    };

    bool crossed (clock_time_t a, clock_time_t b, hours_t hour) {
      const auto day = [hour] (clock_time_t t) {
        return std::floor (
          (hours_since_midnight (t) - hour.numerical_value_in (si::hour)) /
          24.);
      };
      return day (b) > day (a);
    }
  }

  struct Letters::Play {
    Letter letter;
    Reading reading;
    bool staged;
    std::string& reply;
    std::string hint;
    std::string_view words;
    Facts facts;
    play_time_t start, now, since, noted, spoken;
    Shot shot;
    bool changed = false;
    bool rolling = false;
    bool press = false;
    bool finished = false;
    bool missed = false;
    bool tried = false;
    bool rippled = false;
    bool served = false;
    bool burnt = false;
    bool fish_supper = false;
    Fish catch_of_day {};
    nxtui::presentation<Letter, Beat> world;
    nxtrt::deck deck;
    nxtrt::root_task<void> root;

    Play (Letter which,
          Reading mode,
          const GameLogicState& state,
          std::string& out)
        : letter (which), reading (mode),
          staged (mode == Reading::reel || mode == Reading::alternate),
          reply (out), hint (mail[int (letter)].next), facts (state),
          start (state.m_total_time), now (start), since (start), noted (start),
          spoken (start), shot (letter == Letter::cork  ? Shot::bank
                                : letter == Letter::pan ? Shot::clearing
                                                        : Shot::birches),
          rolling (staged), root (deck, [this] { return run (); }) {
      root.start ();
      pump ();
      // Pick up a story already underway, without replaying what ended.
      if (letter == Letter::cork) {
        if (facts.phase == Line::Phase::waiting ||
            facts.phase == Line::Phase::biting)
          send (afloat);
        if (facts.phase == Line::Phase::playing)
          send (hooked);
      } else if (letter == Letter::pan) {
        if (facts.provisions)
          send (picked);
        if (facts.fire)
          send (light);
        if (facts.pan)
          send (frying);
        if (facts.turned)
          send (turned);
        if (facts.hot)
          send (cooked);
      } else {
        if (facts.hung)
          send (hung);
        if (facts.asleep)
          send (sleeping);
      }
    }

    ~Play () {
      if (!root.inner ().done ()) {
        root.inner ().request_stop ();
        deck.run_until_idle ();
      }
    }

    void pump () {
      deck.run_until_idle ();
      if (root.inner ().done ())
        root.inner ().result ();
    }

    void send (Beat beat) {
      if (!world.answer (world.current (), beat))
        throw std::logic_error ("unanswered letter event");
      pump ();
    }

    void suggest (const char* text) {
      hint = text;
      noted = now;
    }

    void cut_to (Shot next, bool close = false) {
      shot = next;
      since = now;
      const bool film = staged || (close && reading == Reading::close_ups);
      changed |= rolling || film;
      rolling = film;
    }

    void say (std::string_view line) {
      words = line;
      spoken = now;
    }

    void sign (std::string result, const char* line) {
      reply = std::move (result);
      say (line);
      suggest (line);
      finished = true;
    }

    Thread witness () {
      for (;;) {
        auto hearing = world.present (letter);
        co_yield Point { .exec = hearing.accept () };
      }
    }

    // This guard knows only the bargain in the letter. It does not
    // write to the creel, slow the clock or change anyone's input.
    Thread leave_one () {
      co_yield Point { .wait = is (lost), .halt = is (strike) };
    }

    Thread actor () {
      for (;;) {
        const auto beat = co_yield Point { .wait = [] (Beat e) {
          return e == nibble || e == hungry || e == turn_time ||
                 e == first_light;
        } };
        if (beat == nibble) {
          // A lost fish withdraws the strike request at exactly the
          // point where leave_one releases its veto.
          Point choice;
          choice.post.push_back (strike);
          choice.wait = [] (Beat e) { return e == lost || e == reeled_in; };
          if ((co_yield std::move (choice)) != strike)
            continue;
        } else if (beat == turn_time) {
          co_yield turn;
        } else if (beat == hungry) {
          co_yield eat;
        } else {
          co_yield wake;
        }
        press = true;
      }
    }

    static Point any () {
      return Point { .wait = [] (Beat) { return true; } };
    }

    Thread water () {
      while (!finished) {
        const auto beat = co_yield any ();
        switch (beat) {
        case cast:
          cut_to (Shot::cast);
          break;
        case afloat:
          cut_to (Shot::wait);
          suggest ("Strike when the float goes under.");
          say ("I painted the cork red so you could see it.");
          break;
        case ripple:
          cut_to (Shot::bobber);
          if (!missed)
            say ("You always let the first fish go.");
          break;
        case lost:
          missed = true;
          cut_to (Shot::missed);
          say ("There goes the first.");
          suggest ("Leave the line out. Another will come.");
          break;
        case hooked:
          cut_to (Shot::hooked);
          break;
        case landed: {
          cut_to (Shot::landed, true);
          const auto& f = catch_of_day;
          const auto size =
            std::to_string (std::lround (meters_value (f.length) * 100.f));
          const auto what = size + " cm " + fish_name (f.kind);
          sign ((missed ? "I let one go. Then I brought in a "
                        : "I took the very first bite. A ") +
                  what + ".",
                missed ? "I still do, Signe."
                       : "This one was too good to let go.");
          break;
        }
        case reeled_in:
          cut_to (Shot::bank);
          suggest (mail[int (letter)].next);
          break;
        default:
          break;
        }
      }
      co_yield Point { .wait = is (reeled_in) };
      cut_to (Shot::shore);
    }

    Thread firelight () {
      bool tossed = facts.turned;
      while (!finished) {
        const auto beat = co_yield any ();
        switch (beat) {
        case picked:
          if (facts.pan)
            break;
          cut_to (Shot::gathering);
          suggest (facts.fire ? "Cook your find by the fire."
                              : "Light a fire on level ground.");
          say ("Remember the dent in the ceiling?");
          break;
        case light:
          cut_to (Shot::flame);
          suggest (facts.provisions ? "Set the pan on the fire."
                                    : mail[int (letter)].next);
          break;
        case frying:
          tossed = false;
          cut_to (Shot::skillet);
          suggest ("Turn the pan when the food starts to brown.");
          say ("That was your first pancake.");
          break;
        case turned:
          tossed = true;
          cut_to (Shot::toss, true);
          break;
        case cooked:
          cut_to (Shot::serve);
          suggest ("Supper is ready. Eat it while it is hot.");
          break;
        case ate:
          cut_to (Shot::supper);
          if (burnt)
            sign ("The pan is black on both sides now.",
                  "You would have scraped off the burnt bits.");
          else if (!tossed)
            sign ("I left it to the cook. There was nothing left over.",
                  "I had a little help this time.");
          else
            sign (fish_supper
                    ? "I flipped the fish. It landed right in the pan."
                    : "I tossed my supper a foot in the air and caught it.",
                  "Good thing there was no ceiling.");
          break;
        default:
          break;
        }
      }
    }

    Thread night () {
      bool saw_dawn = false;
      while (!finished) {
        const auto beat = co_yield any ();
        switch (beat) {
        case hung:
          cut_to (Shot::hung);
          suggest ("Lie down in the hammock.");
          say ("Your first night outside.");
          break;
        case packed:
          cut_to (Shot::birches);
          suggest (mail[int (letter)].next);
          break;
        case light:
          if (facts.hung && !facts.asleep)
            cut_to (Shot::sparks);
          break;
        case sleeping:
          saw_dawn = false;
          cut_to (Shot::rest, true);
          say ("I stayed up by the window.");
          suggest ("Stay for sunrise or get up early.");
          break;
        case midnight:
          cut_to (Shot::sky);
          break;
        case sunrise:
          saw_dawn = true;
          cut_to (Shot::sunrise);
          suggest ("It is morning. Climb out of the hammock.");
          break;
        case up:
          if (shot == Shot::sunrise) {
            shot = Shot::awake;
            since = now;
          } else
            cut_to (Shot::awake);
          if (saw_dawn)
            sign ("I was still there when the sun came up. Did you see me?",
                  "I kept my feet inside this time.");
          else
            sign ("I was up before the light could find me.",
                  "I wanted to be the one to wake you.");
          break;
        default:
          break;
        }
      }
    }

    nxtrt::task<void> run () {
      nxtrt::game<Beat> play;
      play.add (witness ());
      switch (letter) {
      case Letter::cork:
        play.add (water ());
        break;
      case Letter::pan:
        play.add (firelight ());
        break;
      case Letter::dawn:
        play.add (night ());
        break;
      }
      if (staged) {
        play.add (actor ());
        if (letter == Letter::cork && reading == Reading::reel)
          play.add (leave_one ());
      }
      return play.run ();
    }
  };

  Letters::Letters () = default;
  Letters::~Letters () = default;

  void Letters::reset () {
    put_back ();
    m_replies = {};
  }

  void Letters::put_back () {
    m_play.reset ();
  }

  void
  Letters::carry (Letter letter, Reading reading, const GameLogicState& state) {
    m_play = std::make_unique<Play> (
      letter, reading, state, m_replies.at (int (letter)));
  }

  LetterBox Letters::read () const {
    LetterBox box {};
    for (std::size_t n = 0; n < box.size (); ++n) {
      const auto& text = mail[n];
      const bool current = carried () == static_cast<Letter> (n);
      box[n] = { text.title,
                 text.text,
                 current ? m_play->hint : text.next,
                 m_replies[n],
                 current };
    }
    return box;
  }

  void Letters::direct (const GameLogicState& state, InputFrame& input) {
    if (!reel ())
      return;
    auto& p = *m_play;
    p.now = state.m_total_time;
    if (p.finished) {
      input = {};
      return;
    }
    const auto& camp = state.m_camp;
    switch (p.letter) {
    case Letter::cork:
      if (state.m_fishing.line.phase == Line::Phase::biting && input.use) {
        input.use = false;
        if (!p.tried) {
          p.tried = true;
          p.send (nibble);
        }
      }
      break;
    case Letter::pan:
      if (camp.pan.on) {
        input.use = false;
        const auto age = seconds_between (p.now, camp.pan.since);
        if (!p.tried && p.reading == Reading::reel && age >= 3.9f * u::s &&
            age < Pan::auto_turn) {
          p.tried = true;
          p.send (turn_time);
        }
        if (age >= Pan::frying + 1.65f * u::s && !p.served) {
          p.served = true;
          p.send (hungry);
        }
      }
      break;
    case Letter::dawn:
      if (camp.resting) {
        input.use = false;
        const bool early = p.reading == Reading::alternate;
        if (!p.tried && ((early && age () > 4.f * u::s) ||
                         (p.shot == Shot::sunrise && age () > 1.24f * u::s))) {
          p.tried = true;
          p.send (first_light);
        }
      }
      break;
    }
    if (std::exchange (p.press, false))
      input.use = true;
  }

  void Letters::observe (const GameLogicState& s) {
    if (!m_play)
      return;
    auto& p = *m_play;
    p.now = s.m_total_time;
    // The picture can linger after the reply. A landed fish has one
    // last cut when the line comes in, then nothing more is of interest.
    if (p.finished && p.shot != Shot::landed)
      return;
    const auto& line = s.m_fishing.line;
    const auto& creel = s.m_fishing.creel;
    const auto& camp = s.m_camp;
    const auto before = std::exchange (p.facts, Facts (s));
    const auto& f = p.facts;
    switch (p.letter) {
    case Letter::cork:
      if (before.phase != f.phase) {
        p.tried = false;
        p.rippled = false;
        using Phase = Line::Phase;
        if (f.phase == Phase::casting)
          p.send (cast);
        if (f.phase == Phase::waiting && before.phase == Phase::casting)
          p.send (afloat);
        if (f.phase == Phase::playing)
          p.send (hooked);
        if (f.phase == Phase::idle)
          p.send (reeled_in);
      }
      if (before.catch_time != f.catch_time) {
        p.catch_of_day = creel.last;
        p.send (creel.last_lost ? lost : landed);
      }
      if (f.phase == Line::Phase::waiting && !p.rippled &&
          seconds_between (line.bite_at, p.now) < 2.45f * u::s) {
        p.send (ripple);
        p.rippled = true;
      }
      break;
    case Letter::pan:
      if (f.provisions > before.provisions)
        p.send (picked);
      if (f.fire && !before.fire)
        p.send (light);
      if (f.pan && !before.pan) {
        p.tried = p.served = false;
        p.send (frying);
      }
      if (f.turned && !before.turned)
        p.send (turned);
      if (f.hot && !before.hot)
        p.send (cooked);
      if (f.meal_time != before.meal_time) {
        p.burnt = camp.ate_cooked > 1.4f * proportion[one];
        p.fish_supper = camp.ate_fish;
        p.send (ate);
      }
      break;
    case Letter::dawn:
      if (f.hung != before.hung)
        p.send (f.hung ? hung : packed);
      if (f.fire && !before.fire)
        p.send (light);
      if (f.asleep && !before.asleep) {
        p.tried = false;
        p.send (sleeping);
      }
      if (before.asleep) {
        if (crossed (before.clock, f.clock, 0.f * si::hour))
          p.send (midnight);
        if (crossed (before.clock, f.clock, 6.f * si::hour))
          p.send (sunrise);
        if (!f.asleep)
          p.send (up);
      }
      break;
    }
    if (filming () && !reel () &&
        (s.m_doing != Doing::on_foot () || age () > 2.35f * u::s))
      dismiss ();
  }

  void Letters::dismiss () {
    if (filming () && !reel ()) {
      m_play->changed = true;
      m_play->rolling = false;
    }
  }

  bool Letters::cut () {
    return m_play && std::exchange (m_play->changed, false);
  }

  bool Letters::filming () const {
    return m_play && m_play->rolling;
  }

  bool Letters::reel () const {
    return m_play && m_play->staged;
  }

  bool Letters::finished () const {
    return m_play && m_play->finished;
  }

  std::optional<Letter> Letters::carried () const {
    return m_play ? std::optional (m_play->letter) : std::nullopt;
  }

  Letters::Shot Letters::shot () const {
    return m_play->shot;
  }

  seconds_t Letters::age () const {
    return seconds_between (m_play->now, m_play->since);
  }

  seconds_t Letters::elapsed () const {
    return seconds_between (m_play->now, m_play->start);
  }

  seconds_t Letters::note_age () const {
    return seconds_between (m_play->now, m_play->noted);
  }

  std::string_view Letters::note () const {
    return m_play->hint;
  }

  std::string_view Letters::title () const {
    return mail[int (m_play->letter)].title;
  }

  std::string_view Letters::caption () const {
    return m_play->words;
  }

  seconds_t Letters::caption_age () const {
    return seconds_between (m_play->now, m_play->spoken);
  }
}
