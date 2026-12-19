#include <moppe/game/letters.hh>

#include <moppe/game/directions.hh>
#include <moppe/game/game_state.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/runtime/process.hh>
#include <moppe/shared/fishing.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <utility>

#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>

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
      { "A name on a sign",
        "You used to read the names out loud until one sounded like home. "
        "Pick a place that way again. Send me a card when you get there.",
        "Read a fingerpost. Pin a name or ride to it." },
    };
    static_assert (std::size (mail) == letter_count);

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
      addressed,
      traffic,
      long_wait,
      clear_to_go,
      open_road,
      halfway,
      last_mile,
      deck_below,
      off_deck,
      entering,
      passing_by,
      settled_here,
      stamped,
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
      return nxtrt::one_of (value);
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
    std::string words;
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
    std::shared_ptr<const PostedRoute> route;
    struct {
      bool inside = false, waiting = false, bridge = false;
      int leg = 0;
      std::optional<play_time_t> quiet_since;
    } passage;
    // Only the optional trace retains the superseded address.
    const PostcardObserver& observe;
    std::shared_ptr<const PostedRoute> proposal_address;
    nxtrt::inbox<Beat> world;
    // The witness listens directly on the game task.
    nxtrt::static_deck_task_storage<1> tasks;
    runtime::Process process;

    Play (Letter which,
          Reading mode,
          const GameLogicState& state,
          std::string& out,
          const PostcardObserver& observer)
        : letter (which), reading (mode),
          staged (mode == Reading::reel || mode == Reading::alternate),
          reply (out), hint (mail[int (letter)].next), facts (state),
          start (state.m_total_time), now (start), since (start), noted (start),
          spoken (start), shot (letter == Letter::cork   ? Shot::bank
                                : letter == Letter::pan  ? Shot::clearing
                                : letter == Letter::dawn ? Shot::birches
                                                         : Shot::departure),
          rolling (staged), observe (observer),
          process (tasks.ref (), [this] { return run (); }) {
      process.pump ();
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
      } else if (letter == Letter::dawn) {
        if (facts.hung)
          send (hung);
        if (facts.asleep)
          send (sleeping);
      }
    }

    void send (Beat beat) {
      if (!world.try_send (beat))
        throw std::logic_error ("Unconsumed letter event");
      process.require_running ();
    }

    void suggest (std::string_view text) {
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

    void sign (std::string result, std::string_view line) {
      reply = std::move (result);
      say (line);
      suggest (line);
      finished = true;
    }

    Thread witness () {
      for (;;)
        co_yield Point { .input = &world };
    }

    // This guard knows only the bargain in the letter. It does not
    // write to the creel, slow the clock or change anyone's input.
    Thread leave_one () {
      co_yield Point { .wait = is (lost), .halt = is (strike) };
    }

    Thread actor () {
      for (;;) {
        const auto beat = co_yield Point {
          .wait = nxtrt::one_of (nibble, hungry, turn_time, first_light)
        };
        if (beat == nibble) {
          // A lost fish withdraws the strike request at exactly the
          // point where leave_one releases its veto.
          Point choice;
          choice.post.push_back (strike);
          choice.wait = nxtrt::one_of (lost, reeled_in);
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
      return Point { .wait = nxtrt::any_event };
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

    // Entering a place proposes a stamp. A traveller in motion can
    // leave again or change the address, withdrawing that same proposal.
    Thread mailbox () {
      for (;;) {
        co_yield Point { .wait = is (entering) };
        Point proposal;
        proposal.post.push_back (stamped);
        proposal.wait = nxtrt::one_of (passing_by, addressed);
        if (observe) {
          proposal_address = route;
          observe ({ PostcardStep::requested, now, proposal_address });
        }
        if ((co_yield std::move (proposal)) == stamped)
          co_return;
        if (observe)
          observe (
            { PostcardStep::withdrawn, now, std::move (proposal_address) });
      }
    }

    Thread wait_for_rest () {
      co_yield Point { .wait = is (settled_here), .halt = is (stamped) };
    }

    // A skipped stamp has no known blocker. The selected observation
    // may withdraw it, or it may still be there at the next election.
    using Election = nxtrt::game<Beat>;
    Election::observer trace (std::uint32_t rest) {
      using Attempt = Election::attempt;
      using Step = PostcardStep;
      if (!observe)
        return {};
      return [this, rest] (const Attempt& a) {
        if (a.event == stamped) {
          const auto kind = a.result == Attempt::selected  ? Step::selected
                            : a.result == Attempt::skipped ? Step::skipped
                            : a.blocker == rest ? Step::waiting_for_rest
                                                : Step::blocked;
          observe ({ kind, now, proposal_address });
        } else if (a.result == Attempt::selected) {
          switch (a.event) {
          case addressed:
            observe ({ Step::addressed, now, route });
            break;
          case entering:
            observe ({ Step::entered, now, route });
            break;
          case passing_by:
            observe ({ Step::left, now, route });
            break;
          case settled_here:
            observe ({ Step::settled, now, route });
            break;
          default:
            break;
          }
        }
      };
    }

    Thread journey () {
      bool waited = false, crossed_water = false;
      while (!finished) {
        const auto beat = co_yield any ();
        switch (beat) {
        case addressed:
          waited = crossed_water = false;
          cut_to (Shot::departure);
          suggest ("Stop at " + route->name + " to write your postcard.");
          say ("I read them all out loud, just like you taught me.");
          break;
        case traffic:
          waited = true;
          cut_to (Shot::yielding);
          say ("There was a little wait at the road.");
          break;
        case long_wait:
          cut_to (Shot::waiting);
          break;
        case clear_to_go:
          cut_to (Shot::rolling);
          break;
        case open_road:
          cut_to (Shot::country);
          break;
        case halfway:
          cut_to (Shot::wheels);
          say (route->name + ". I liked the sound of it.");
          break;
        case last_mile:
          cut_to (Shot::hills);
          break;
        case deck_below:
          crossed_water = true;
          cut_to (Shot::crossing);
          say ("The boards sounded like a drum.");
          break;
        case off_deck:
          cut_to (Shot::approach);
          break;
        case entering:
          if (!passage.bridge)
            cut_to (Shot::approach);
          break;
        case passing_by:
          suggest ("Stop at " + route->name + " when you come back.");
          break;
        case stamped: {
          cut_to (Shot::arrival, true);
          const auto time = hours_since_midnight (facts.clock);
          const int minutes =
            int (std::floor ((time - 24. * std::floor (time / 24.)) * 60.));
          const auto digits = [] (int n) {
            return (n < 10 ? "0" : "") + std::to_string (n);
          };
          const auto at = digits (minutes / 60) + "." + digits (minutes % 60);
          const auto memory =
            waited && crossed_water
              ? "I waited my turn and took the bridge. You'd like it here."
            : waited ? "I had to wait for traffic. I kept saying the name."
            : crossed_water ? "The bridge sounded like your old piano."
                            : "I found a quiet place to write to you.";
          sign (route->name + ", " + at + ". " + memory,
                "A postcard from " + route->name + ".");
          if (observe)
            observe ({ PostcardStep::written, now, route });
          if (staged)
            say ("FOR SIGNE   /   " + route->length_label () + "   /   " + at);
          else
            say (memory);
          break;
        }
        default:
          break;
        }
      }
    }

    void pass (const Passage& v) {
      using terrain::torus_offset;
      const auto remaining = std::min (
        length (torus_offset (v.here, route->place, v.period)),
        length (torus_offset (v.here, route->line.points.back (), v.period)));
      if (passage.waiting != v.waiting) {
        passage.waiting = v.waiting;
        send (v.waiting ? traffic : clear_to_go);
      }
      if (v.waiting && shot == Shot::yielding &&
          seconds_between (now, since) >= 5.2f * u::s)
        send (long_wait);
      if (passage.bridge != v.bridge) {
        passage.bridge = v.bridge;
        send (v.bridge ? deck_below : off_deck);
      }
      // Mark the approach only once. An actual crossing or encounter
      // takes precedence, including when a bridge spans a milestone.
      const int leg = remaining < .34f * route->distance   ? 3
                      : remaining < .55f * route->distance ? 2
                      : remaining < .76f * route->distance ? 1
                                                           : 0;
      if (leg > passage.leg) {
        passage.leg = leg;
        if (!v.waiting && !v.bridge)
          send (leg == 1 ? open_road : leg == 2 ? halfway : last_mile);
      }

      const auto radius =
        std::clamp (.14f * route->distance, 6.f * u::m, 20.f * u::m);
      if (!passage.inside && remaining <= radius) {
        passage.inside = true;
        send (entering);
      } else if (passage.inside && remaining > radius + 1.f * u::m) {
        passage.inside = false;
        send (passing_by);
      }
      if (!v.near_ground || remaining > radius || v.waiting ||
          abs (v.speed) > .4f * u::m / u::s)
        passage.quiet_since.reset ();
      else if (!passage.quiet_since)
        passage.quiet_since = now;
      else if (seconds_between (now, *passage.quiet_since) >= .55f * u::s)
        send (settled_here);
    }

    nxtrt::task<void> run () {
      Election play;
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
      case Letter::postcard: {
        play.add (mailbox ());
        const auto rest = play.add (wait_for_rest ());
        play.add (journey ());
        return play.run (trace (rest));
      }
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
  Letters::Letters (PostcardObserver observe)
      : m_observe (std::move (observe)) {}
  Letters::~Letters () = default;

  void Letters::reset () {
    put_back ();
    m_replies = {};
    m_postmark.reset ();
  }

  void Letters::put_back () {
    m_play.reset ();
  }

  void Letters::carry (Letter letter,
                       Reading reading,
                       const GameLogicState& state,
                       std::shared_ptr<const PostedRoute> pin) {
    m_play = std::make_unique<Play> (
      letter, reading, state, m_replies.at (int (letter)), m_observe);
    // A pin can precede the letter. Reopening at the last destination
    // must not immediately replace the story of getting there.
    if (pin && pin != m_postmark)
      address (std::move (pin));
  }

  LetterBox Letters::read () const {
    LetterBox box {};
    for (std::size_t n = 0; n < box.size (); ++n) {
      const auto& text = mail[n];
      const bool current = carried () == static_cast<Letter> (n);
      box[n] = { text.title,
                 text.text,
                 current ? m_play->hint : text.next,
                 current && !finished () ? std::string {} : m_replies[n],
                 current };
      if (n == std::size_t (Letter::postcard))
        box[n].route = current ? m_play->route : m_postmark;
    }
    return box;
  }

  void Letters::direct (const GameLogicState& state, InputFrame& input) {
    if (!reel () || carried () == Letter::postcard)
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
    case Letter::postcard:
      break;
    }
    if (std::exchange (p.press, false))
      input.use = true;
  }

  void Letters::address (std::shared_ptr<const PostedRoute> route) {
    if (carried () != Letter::postcard || finished () || !route ||
        route->name.empty () || route->line.points.size () < 2)
      return;
    auto& p = *m_play;
    p.route = std::move (route);
    p.passage = {};
    p.send (addressed);
  }

  void Letters::observe (const GameLogicState& s, const Passage* passage) {
    if (!m_play)
      return;
    auto& p = *m_play;
    p.now = s.m_total_time;
    if (filming () && !reel () &&
        ((s.m_doing != Doing::on_foot () && p.letter != Letter::postcard) ||
         age () > 2.35f * u::s))
      dismiss ();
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
    case Letter::postcard:
      if (passage && p.route)
        p.pass (*passage);
      if (p.finished)
        m_postmark = p.route;
      break;
    }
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

  std::string_view Letters::destination () const {
    if (m_play && m_play->route)
      return m_play->route->name;
    return {};
  }

  seconds_t Letters::caption_age () const {
    return seconds_between (m_play->now, m_play->spoken);
  }
}
