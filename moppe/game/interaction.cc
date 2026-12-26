#include <moppe/game/interaction.hh>

#include <moppe/game/directions.hh>
#include <moppe/game/field_guide.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/runtime/process.hh>
#include <moppe/shared/fishing.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>
#include <nxtui/presentation.hpp>

namespace moppe::game {
  namespace {
    std::string first_capital (std::string word) {
      if (!word.empty () && word[0] >= 'a' && word[0] <= 'z')
        word[0] += 'A' - 'a';
      return word;
    }

    // Only offers the player can actually perform go on the camp page.
    const char* camp_verb (const Affordance& act) {
      using enum Affordance::Verb;
      using M = Affordance::Moment;
      switch (act.verb) {
      case tend_line:
        return act.moment == M::strike ? "Strike!"
               : act.moment == M::wind ? "Reel in"
                                       : nullptr;
      case get_up:
        return act.button == Button::use ? "Get up" : nullptr;
      case lift_plank:
        return "Pick up the plank";
      case lower_plank:
        return "Put the plank down";
      case load_plank:
        return "Stow the plank";
      case unload_plank:
        return "Take the plank ashore";
      case return_plank:
        return "Return the plank";
      case mend_pier:
        return "Fit the last plank";
      case sit_bench:
        return "Sit on the bench";
      case steam_stones:
        return "Steam the stones";
      case rest_shelter:
        return act.object ? "Sleep in bed" : "Rest in the shelter";
      case light_fire:
        return "Light a fire";
      case douse_fire:
        return "Put out the fire";
      case cook:
        return act.moment == M::eat     ? "Eat supper"
               : act.moment == M::burnt ? "Eat it anyway"
               : act.moment == M::turn  ? "Turn the pan"
               : act.moment == M::busy  ? nullptr
                                        : "Cook over the fire";
      case hang_hammock:
        return "Hang the hammock";
      case take_down_hammock:
        return "Pack up the hammock";
      case lie_down:
        return "Lie down";
      case take_water:
        return "Fill the canteen";
      case filter_water:
        return "Filter the water";
      case drink_water:
        return "Drink from the canteen";
      case cast:
        return "Cast a line";
      case mount_pogo:
        return "Take out the pogo stick";
      default:
        return nullptr;
      }
    }

    // The shared field guide is also the vocabulary for Q and the pack.
    const char* habitat (MushroomKind kind) {
      using enum MushroomKind;
      switch (kind) {
      case porcini:
        return "Look for a chestnut cap and a pale, thick stem in the moss "
               "under spruce and birch.";
      case chanterelle:
        return "A gold, fluted cap. Look closely at the moss nearby. "
               "Chanterelles often grow in little groups.";
      case funnel_chanterelle:
        return "The dark funnel blends into spruce needles. Its slim yellow "
               "stem is easier to spot.";
      case fly_agaric:
        return "A scarlet cap with white flecks under the birches. "
               "Poisonous. Leave it where it grows.";
      }
      return "";
    }

    ActionSheet field_notes (const Subject& subject) {
      ActionSheet sheet { .form = ActionSheet::Form::notes,
                          .section = "FIELD NOTES",
                          .title = name_of (subject) };
      if (const auto* m = std::get_if<Machine> (&subject)) {
        const auto& kind = machine_kind (*m);
        sheet.section = kind.medium == Medium::air     ? "AIRCRAFT"
                        : kind.medium == Medium::water ? "WATERCRAFT"
                        : kind.pedalled                ? "BICYCLES"
                                                       : "MOTOR VEHICLES";
        sheet.copy = kind.medium == Medium::land
                       ? "Choose a road to follow it. Hold and drag over open "
                         "ground to steer."
                     : kind.medium == Medium::water
                       ? "Choose a spot on the water to sail there."
                       : "Take the controls and look around as you fly.";
        sheet.detail = std::string (kind.take) + " when close";
      } else if (const auto* cap = std::get_if<Specimen> (&subject)) {
        sheet.section = "WOODLAND FUNGI";
        sheet.plate = FieldGuide::plate (cap->kind);
        sheet.copy = habitat (cap->kind);
        sheet.detail = mushroom_edible (cap->kind)
                         ? "BASKET   /   Cook at a fire"
                         : "POISONOUS";
      } else if (const auto* nest = std::get_if<NestBox> (&subject)) {
        sheet.section = "FARMYARD";
        sheet.copy = "Check the straw in the henhouse. A fresh egg can go "
                     "straight into the pan with your mushrooms.";
        sheet.detail = nest->eggs == 1
                         ? "One egg in the nest"
                         : std::to_string (nest->eggs) + " eggs in the nest";
      } else if (const auto* spot = std::get_if<FishingSpot> (&subject)) {
        sheet.section = "AT THE WATER";
        sheet.copy = "Leave the bait out until the red float ducks under. "
                     "Tap the float while the fish is biting to strike.";
        sheet.detail =
          spot->fill ? "Or fill the canteen at the bank" : "Strike or reel in";
      } else if (std::holds_alternative<Scoop> (subject)) {
        sheet.section = "AT THE WATER";
        sheet.copy = "Walk to the water's edge with an empty canteen. "
                     "Filter the water in your pack before drinking.";
        sheet.detail = "Backpack   /   Camp";
      } else if (const auto* meal = std::get_if<CookingPan> (&subject)) {
        using M = Affordance::Moment;
        sheet.section = "SUPPER";
        if (meal->fish) {
          sheet.detail = first_capital (fish_name (*meal->fish));
          sheet.plate = FieldGuide::plate (*meal->fish);
        }
        const auto count = [&] (int n, const char* item) {
          if (!n)
            return;
          if (!sheet.detail.empty ())
            sheet.detail += "   /   ";
          sheet.detail += std::to_string (n) + " " + item + (n > 1 ? "s" : "");
        };
        count (meal->eggs, "egg");
        count (meal->mushrooms, "mushroom");
        sheet.copy = meal->action.moment == M::busy
                       ? "Still frying. Come back to the pan to turn or eat."
                     : meal->action.moment == M::turn
                       ? "Time to turn the pan. The cook will toss it soon."
                     : meal->action.moment == M::burnt
                       ? "The meal caught on the bottom. You can still eat it."
                       : "Supper is ready. Eat it before it burns.";
      } else if (const auto* fire = std::get_if<Campfire> (&subject)) {
        sheet.section = "SUPPER";
        sheet.copy =
          fire->kind != Campfire::open
            ? "Light the grill and let the fire catch. Set the pan on "
              "the grate, then turn the food as it browns."
            : "Lay a pan on the warm stones. Toss the food when it "
              "browns, then take it off the heat before it burns.";
        sheet.detail = fire->provisions
                         ? "Cook, turn or eat"
                         : "Bring a fish, eggs or edible mushrooms";
      } else if (std::holds_alternative<HungBed> (subject)) {
        sheet.section = "SHELTER";
        sheet.copy = "Watch the stars from here. The hours hurry by. "
                     "Get up whenever you like.";
        sheet.detail = "Lie down or get up";
      } else if (const auto* tree = std::get_if<HammockTree> (&subject)) {
        sheet.section = "SHELTER";
        sheet.copy = tree->partners.empty ()
                       ? "No clear span from this trunk. Look for two sturdy "
                         "trees on level ground with high branches."
                       : "Choose another marked trunk. Trace the hammock "
                         "between them, then click to walk over and hang it.";
        sheet.detail = "2.6 to 6 m between trunks";
      } else if (const auto* pair = std::get_if<HammockSite> (&subject)) {
        sheet.section = "SHELTER";
        sheet.copy = "A pair of trees with room for a hammock. Walk between "
                     "the trunks to hang it, then lie back under the canopy.";
        sheet.detail = hammock_span_label (*pair) + " span   /   R   Hang";
      }
      return sheet;
    }

    std::optional<WheelAction> primary_for (const Subject& subject) {
      if (const auto* m = std::get_if<Machine> (&subject))
        return WheelAction (*m);
      if (const auto* cap = std::get_if<Specimen> (&subject)) {
        if (mushroom_edible (cap->kind))
          return WheelAction::mushroom;
      } else if (std::holds_alternative<NestBox> (subject)) {
        return WheelAction::egg;
      } else if (std::holds_alternative<HammockSite> (subject)) {
        return WheelAction::hammock;
      } else if (const auto* tree = std::get_if<HammockTree> (&subject)) {
        if (!tree->partners.empty ())
          return WheelAction::hammock;
      } else if (std::holds_alternative<FishingSpot> (subject)) {
        return WheelAction::cast_line;
      } else if (std::holds_alternative<Scoop> (subject)) {
        return WheelAction::canteen;
      } else if (std::holds_alternative<CookingPan> (subject)) {
        return WheelAction::skillet;
      } else if (const auto* fire = std::get_if<Campfire> (&subject)) {
        if (fire->kind == Campfire::cold_grill)
          return WheelAction::flame;
        if (fire->provisions)
          return WheelAction::skillet;
      } else if (std::holds_alternative<HungBed> (subject)) {
        return WheelAction::rest;
      }
      return {};
    }

    std::string primary_word (WheelAction action, const Subject& subject) {
      if (action.kind == WheelAction::flame)
        return "Light grill";
      if (const auto* meal = std::get_if<CookingPan> (&subject)) {
        if (const auto* verb = camp_verb (meal->action))
          return verb;
        return "Check pan";
      }
      if (action.kind == WheelAction::vehicle)
        return machine_kind (action.machine).take;
      if (action.kind == WheelAction::mushroom)
        return "Pick";
      if (action.kind == WheelAction::egg)
        return "Take";
      if (action.kind == WheelAction::hammock)
        return "Hang hammock";
      return action.name ();
    }
  }

  std::string hammock_span_label (const HammockSite& site) {
    const auto span = (site.strap[1] - site.strap[0]).magnitude () -
                      site.girth[0] - site.girth[1];
    const auto dm = std::lround (meters_value (span) * 10.f);
    return std::to_string (dm / 10) + "." + std::to_string (dm % 10) + " m";
  }

  CookingPan inspect_pan (const Pan& pan, play_time_t now) {
    return { pan.since,
             cooking_offer (supper_in_pan (pan, now)),
             pan.has_fish ? std::optional { pan.fish.kind } : std::nullopt,
             pan.eggs,
             pan.count };
  }

  std::string name_of (const Subject& subject) {
    if (const auto* machine = std::get_if<Machine> (&subject))
      return machine_labels[int (*machine)];
    if (const auto* cap = std::get_if<Specimen> (&subject))
      return first_capital (mushroom_name (cap->kind));
    if (std::holds_alternative<NestBox> (subject))
      return "Nest box";
    if (std::holds_alternative<FishingSpot> (subject))
      return "Fishing spot";
    if (std::holds_alternative<Scoop> (subject))
      return "Water's edge";
    if (const auto* fire = std::get_if<Campfire> (&subject))
      return fire->kind != Campfire::open ? "Grill"
             : fire->beacon               ? "Beacon"
                                          : "Campfire";
    if (std::holds_alternative<CookingPan> (subject))
      return "Frying pan";
    if (const auto* tree = std::get_if<HammockTree> (&subject)) {
      using enum render::ForestSpecies;
      switch (tree->species) {
      case Broadleaf:
        return "Birch";
      case Pine:
        return "Scots pine";
      case Conifer:
        return "Spruce";
      case FellBirch:
        return "Fell birch";
      case Apple:
        return "Apple tree";
      case Snag:
        return "Snag";
      case Oak:
        return "Oak";
      }
      return "Tree";
    }
    if (std::holds_alternative<HammockSite> (subject) ||
        std::holds_alternative<HungBed> (subject))
      return "Hammock";
    if (const auto* room = std::get_if<SaunaOffer> (&subject)) {
      const auto temperature = [&] {
        return "  " +
               std::to_string (
                 std::lround (sauna_degrees (room->temperature))) +
               " °C";
      };
      switch (room->fixture) {
      case SaunaOffer::left:
      case SaunaOffer::right:
        return "Porch chair";
      case SaunaOffer::stairs:
        return "Loft ladder";
      case SaunaOffer::futon_left:
        return "Wool blanket";
      case SaunaOffer::futon_right:
        return "Blue quilt";
      case SaunaOffer::rack:
        return "Coat pegs";
      case SaunaOffer::bag:
        return "Rucksack";
      case SaunaOffer::lobby:
        return "Changing room";
      case SaunaOffer::hot_room:
        return "Hot room" + temperature ();
      case SaunaOffer::landing:
        return "Sleeping loft";
      case SaunaOffer::partition:
        return "Hot room door";
      case SaunaOffer::sill:
        return "Sauna door";
      case SaunaOffer::block:
        return "Woodpile";
      case SaunaOffer::stove:
        return "Stones" + temperature ();
      case SaunaOffer::pail:
        return "Water bucket";
      case SaunaOffer::bench:
        return "Upper bench" + temperature ();
      }
    }
    if (const auto* fixture = std::get_if<FixtureChoice> (&subject))
      return fixture->title;
    if (const auto* sign = std::get_if<Signpost> (&subject)) {
      if (const auto path = sign->guide ? sign->guide->path () : nullptr)
        return path->name + "  ·  " + path->length_label ();
      return "Fingerpost";
    }
    return "Backpack";
  }

  position_t anchor_of (position_t at, const Subject& subject) {
    if (std::holds_alternative<Signpost> (subject))
      return at + quantity_cast<isq::position_vector> (
                    displacement (Vec3 (0, 2.12f, 0)));
    // Sight the tank, not the origin midway between the hubs.
    if (const auto* m = std::get_if<Machine> (&subject))
      return at + quantity_cast<isq::position_vector> (displacement (
                    Vec3 (0, *m == Machine::bike ? .68f : .45f, 0)));
    if (std::holds_alternative<Campfire> (subject) ||
        std::holds_alternative<CookingPan> (subject))
      return at + quantity_cast<isq::position_vector> (
                    displacement (Vec3 (0, .45f, 0)));
    // `at` is where to stand. Frame the plunge or shower itself.
    if (const auto* fixture = std::get_if<FixtureChoice> (&subject))
      return fixture->part;
    return at;
  }

  Pack pack_for (const GameSession& session,
                 const WorldGround& ground,
                 const Surroundings& around) {
    const auto& state = session.logic ();
    const auto& basket = state.m_basket;
    const auto& creel = state.m_fishing.creel;
    Pack pack;
    pack.coins = state.m_coins;
    pack.stock = { basket.total (),
                   basket.eggs,
                   creel.kept (),
                   basket.blueberries,
                   basket.apples };
    const auto here = session.subject_position ();
    auto reach = 5.f * u::m;
    for (const auto& tree : ground.trunks.gather (here, reach)) {
      using enum render::ForestSpecies;
      const auto species = static_cast<render::ForestSpecies> (tree.species);
      const auto distance = (tree.root - here).magnitude ();
      if (tree.tree_index == mov::Trunk::no_tree || distance > reach ||
          (species != Apple && species != Pine && species != Conifer) ||
          std::ranges::contains (basket.harvested_trees, tree.tree_seed))
        continue;
      reach = distance;
      pack.harvest =
        Pack::Harvest { species == Apple ? Pack::apple : Pack::blueberries,
                        tree.tree_seed };
    }
    for (int i = 0; i < mushroom_kind_count; ++i) {
      if (basket.count[i] <= 0)
        continue;
      const auto kind = static_cast<MushroomKind> (i);
      pack.items.push_back (
        { first_capital (mushroom_name (kind)),
          std::to_string (basket.count[i]) + " in the basket",
          FieldGuide::plate (kind) });
    }
    if (basket.eggs)
      pack.items.push_back (
        { "Egg", std::to_string (basket.eggs) + " in the basket", -1 });
    for (auto fruit : { Pack::blueberries, Pack::apple })
      if (pack.stock[fruit])
        pack.items.push_back (
          { Pack::orders[fruit].item,
            std::to_string (pack.stock[fruit]) + " in the basket",
            -1 });
    std::array<int, fish_kind_count> fish {};
    std::array<meters_t, fish_kind_count> longest {};
    for (std::size_t n = creel.used; n < creel.fish.size (); ++n) {
      const auto& f = creel.fish[n];
      const int i = int (f.kind);
      ++fish[i];
      longest[i] = std::max (longest[i], f.length);
    }
    for (int i = 0; i < fish_kind_count; ++i) {
      if (!fish[i])
        continue;
      const auto kind = static_cast<FishKind> (i);
      const auto cm = std::lround (meters_value (longest[i]) * 100.f);
      pack.items.push_back ({ first_capital (fish_name (kind)),
                              std::to_string (fish[i]) +
                                " in the creel   /   " + std::to_string (cm) +
                                " cm" + (fish[i] > 1 ? " longest" : ""),
                              FieldGuide::plate (kind) });
    }
    const auto total = basket.total () + basket.eggs + creel.kept () +
                       basket.blueberries + basket.apples;
    pack.contents = total == 0
                      ? "Basket empty"
                      : std::to_string (total) +
                          (total == 1 ? " ingredient" : " ingredients");
    using enum Canteen::State;
    switch (state.m_canteen.state) {
    case empty:
      pack.water = "Canteen empty";
      break;
    case raw:
      pack.water = "Water to filter";
      break;
    case filtering:
      pack.water = "Filtering water";
      break;
    case filtered:
      pack.water = "Filtered water";
      break;
    }
    pack.gear = session.walker ().skating ()  ? "Ice skates"
                : session.walker ().skiing () ? "Touring skis"
                                              : "Hiking boots";
    pack.winter = winter_gear (session, ground).has_value ();
    for (const auto& action : affordances (session, ground.surface (), &around))
      if (!action.refused && camp_verb (action) &&
          !(pack.winter && action.verb == Affordance::Verb::mount_pogo))
        pack.actions.push_back (action);
    return pack;
  }

  // The conversation outlives each page, all the way to a second
  // question painted on the trees. The world can interrupt any page.
  struct Interaction::Play {
    enum Event {
      choose,
      depart,
      observed,
      gone,
      settled,
      offer_ride,
      map_only
    };
    struct Reply {
      Event event;
      int index = -1;
      Observation fact = Presence { true };
      bool operator== (const Reply&) const = default;
      // A rule's event sets are masks over the events, whatever the row.
      friend constexpr Event event_kind (const Reply& r) {
        return r.event;
      }
    };
    using Thread = nxtrt::bthread<Reply>;
    using Point = nxtrt::sync_spec<Reply>;
    Subject subject;
    Pack pack;
    std::optional<Decision> decision;
    nxtui::presentation<ActionSheet, Reply> menu;
    nxtui::presentation<HammockTree, Reply> trees;
    nxtrt::inbox<Reply> world;
    // The game, one live offer acceptance and its inbox reader.
    nxtrt::static_deck_task_storage<3> tasks;
    runtime::Process process;

    Play (Subject what, Pack held)
        : subject (std::move (what)), pack (std::move (held)),
          process (tasks.ref (), [this] { return run (); }) {
      process.pump ();
    }

    Status send (Reply reply) {
      if (!world.try_send (reply))
        throw std::logic_error ("Unconsumed interaction observation");
      return process.pump () ? Status::open : Status::withdrawn;
    }

    Thread watch () {
      for (;;) {
        const auto reply =
          co_yield Point { .wait = nxtrt::kinds (settled, gone),
                           .input = &world };
        if (reply.event != observed)
          co_return;
      }
    }

    // Losing the subject and taking the bars are independent reasons
    // to leave. Either invalidates both kinds of answer for this turn.
    template <class Fact>
    static Thread leave_if (bool (*leave) (Fact)) {
      for (;;) {
        const auto reply =
          co_yield Point { .wait = nxtrt::kinds (observed, settled, gone) };
        if (reply.event != observed)
          co_return;
        const auto* fact = std::get_if<Fact> (&reply.fact);
        if (fact && leave (*fact)) {
          co_yield Point { .post = { Reply { gone } },
                           .halt = nxtrt::kinds (choose, depart) };
          co_return;
        }
      }
    }

    // The board stays live through the election. Its preview identifies
    // the same road for a shortcut and for opening the detail page.
    Thread roads_only () {
      co_yield Point {
        .wait = nxtrt::kinds (settled, gone),
        .halt = nxtrt::kinds (offer_ride).where ([this] (Reply r) {
          return !menu.current ()->preview (r.index)->rideable ();
        })
      };
    }

    ActionSheet::Option sauna_option (SaunaIntent intent) {
      using enum SaunaIntent;
      using W = WheelAction;
      switch (intent) {
      case climb_up:
        return { W::ladder, "Climb up" };
      case climb_down:
        return { W::ladder, "Climb down" };
      case sleep_left:
        return { W::blanket, "Red blanket" };
      case sleep_right:
        return { W::quilt, "Blue quilt" };
      case hang_pack:
        return { W::pack, "Hang pack" };
      case fetch_pack:
        return { W::pack, "Take pack" };
      case bathe:
        return { W::sauna, "Enter sauna" };
      case cool:
        return { W::approach, "Cool off" };
      case enter:
        return { W::sauna, "Go inside" };
      case leave:
        return { W::approach, "Step outside" };
      case open_inner:
      case open:
        return { W::door, "Open door" };
      case close_inner:
      case close:
        return { W::door, "Close door" };
      case light:
        return { W::flame, "Light stove" };
      case feed:
        return { W::log, "Add a log" };
      case split:
        return { W::log, "Split wood" };
      case bank:
        return { W::draft, "Bank fire" };
      case draw:
        return { W::draft, "Open vent" };
      case pour:
        return { W::ladle, "Pour water" };
      case refill:
        return { W::canteen, "Fill bucket" };
      case sit:
        return { W::chair, "Sit down" };
      case left_seat:
      case right_seat:
        return { W::chair, "Sit outside" };
      case rise:
        return { W::approach, "Get up" };
      case none:
        return { W::back, "Back" };
      }
      return { W::back, "Back" };
    }

    WheelAction fixture_icon (RigaAction action) {
      using A = RigaAction;
      using W = WheelAction;
      switch (action) {
      case A::dip:
      case A::splash:
        return W::approach;
      case A::warm_shower:
        return W::sauna;
      case A::cannonball:
      case A::cold_shower:
        return W::ladle;
      case A::shower_off:
        return W::quit;
      case A::lounge:
        return W::rest;
      case A::perch:
        return W::chair;
      case A::spin:
      case A::stopwatch:
        return W::resume;
      case A::reset_watch:
        return W::back;
      case A::confetti:
        return W::fukusima;
      case A::lantern:
        return W::flame;
      case A::tea:
      case A::lemonade:
        return W::canteen;
      default:
        return W::inspect;
      }
    }

    // The same dial as the bathhouse, over the Affordances seen.
    Thread uses (const FixtureChoice& fixture) {
      ActionSheet sheet;
      sheet.title = fixture.title;
      for (std::size_t i = 0; i < fixture.options.size (); ++i)
        sheet.options.push_back (
          { fixture_icon (fixture.options[i].activity), fixture.labels[i] });
      sheet.options.push_back (sauna_option (SaunaIntent::none));
      auto question = menu.present (std::move (sheet));
      const auto reply = co_yield Point { .wait = nxtrt::kinds (gone),
                                          .exec = question.accept () };
      decision = Decision {};
      if (reply.event == choose && reply.index >= 0 &&
          std::size_t (reply.index) < fixture.options.size ())
        decision = Decision { .kind = Decision::fixture,
                              .act = fixture.options[reply.index] };
      if (reply.event != gone) {
        Point finish;
        finish.post.push_back ({ settled });
        co_yield std::move (finish);
      }
    }

    Thread tend (const SaunaOffer& room) {
      ActionSheet sheet;
      sheet.title = name_of (subject);
      for (unsigned i = 0; i < room.count; ++i) {
        auto choice = sauna_option (room.options[i]);
        if (room.fixture != SaunaOffer::landing &&
            (room.options[i] == SaunaIntent::sleep_left ||
             room.options[i] == SaunaIntent::sleep_right))
          choice.label = "Sleep here";
        sheet.options.push_back (std::move (choice));
      }
      sheet.options.push_back (sauna_option (SaunaIntent::none));
      auto question = menu.present (std::move (sheet));
      const auto reply = co_yield Point { .wait = nxtrt::kinds (gone),
                                          .exec = question.accept () };
      decision = Decision {};
      if (reply.event == choose && reply.index >= 0 &&
          unsigned (reply.index) < room.count)
        decision = Decision { .kind = Decision::sauna,
                              .intent = room.options[reply.index] };
      if (reply.event != gone) {
        Point finish;
        finish.post.push_back ({ settled });
        co_yield std::move (finish);
      }
    }

    Thread consult () {
      enum Page {
        dial,
        notes,
        pack_list,
        plan,
        buyer,
        provisions,
        camp,
        post,
        letter,
        footpath,
        boards,
        route
      };
      enum Command {
        back,
        inspect,
        use,
        haul,
        fill,
        walk,
        open_camp,
        open_plan,
        meet,
        sell,
        pick_fruit,
        browse,
        next,
        gear,
        pulse,
        open_post,
        unfold,
        follow,
        film,
        file,
        read_board,
        turn_page,
        ride,
        pin,
        act
      };
      const auto primary = primary_for (subject);
      const auto* water = std::get_if<FishingSpot> (&subject);
      const bool bank = water || std::holds_alternative<Scoop> (subject);
      auto* tree = std::get_if<HammockTree> (&subject);
      bool choose_tree = false;
      const auto* self = std::get_if<Backpack> (&subject);
      const auto* sign = std::get_if<Signpost> (&subject);
      const auto* guide = sign ? sign->guide.get () : nullptr;
      Page page = guide && guide->path () ? footpath
                  : guide                 ? boards
                  : self                  ? (self->plan ? plan : pack_list)
                  : primary               ? dial
                                          : notes;
      constexpr std::size_t page_size = 6;
      std::size_t start = 0;
      Directions::Way chosen;
      bool can_ride = false;
      std::size_t item = 0;
      Pack::Goods goods = Pack::mushroom;
      std::array<Pack::Goods, Pack::goods_count> buyers {};
      Letter selection = Letter::cork;
      while (!sign || (guide && !guide->ways.empty ())) {
        if (choose_tree) {
          // The dial has retired. The same rules still guard the
          // choice in the clearing.
          auto question = trees.present (std::move (*tree));
          const auto reply = co_yield Point { .wait = nxtrt::kinds (gone),
                                              .exec = question.accept () };
          if (reply.event == gone) {
            decision = Decision {};
            co_return;
          }
          const auto& tie = trees.current ()->partners.at (reply.index);
          decision = Decision { .kind = Decision::hang, .hammock = tie.site };
          break;
        }
        ActionSheet sheet;
        std::vector<Command> commands;
        const auto add = [&] (Command cmd,
                              std::string name,
                              WheelAction icon = WheelAction::row) {
          sheet.options.push_back ({ icon, std::move (name) });
          commands.push_back (cmd);
        };
        switch (page) {
        case dial:
          sheet.title = name_of (subject);
          add (use, primary_word (*primary, subject), *primary);
          if (water && water->fill)
            add (fill, "Fill canteen", WheelAction::canteen);
          add (inspect, "Inspect", WheelAction::inspect);
          add (walk, bank ? "Walk to bank" : "Walk", WheelAction::approach);
          if (std::holds_alternative<Machine> (subject))
            add (
              haul, WheelAction (WheelAction::haul).name (), WheelAction::haul);
          break;
        case notes:
          sheet = field_notes (subject);
          if (primary)
            add (use, primary_word (*primary, subject));
          if (water && water->fill)
            add (fill, "Fill canteen");
          if (std::holds_alternative<Machine> (subject))
            add (haul, WheelAction (WheelAction::haul).name ());
          add (walk, "Walk over");
          break;
        case footpath:
          chosen = guide->path ();
          sheet.title = name_of (subject);
          if (!guide->riding)
            add (walk, chosen->walk_label (), WheelAction::sauna);
          else if (chosen->rideable ())
            add (ride, chosen->ride_label ());
          add (pin, "Show on map", WheelAction::inspect);
          break;
        case boards: {
          sheet.form = ActionSheet::Form::notes;
          sheet.section = "AT THE CROSSROADS";
          sheet.title = "Fingerpost";
          sheet.riding = guide->riding;
          const auto end = std::min (start + page_size, guide->ways.size ());
          // Keep the order on the post. Start on a ride all the way
          // there, or on the shortest walk from a road if none exist.
          // Returning from a preview always restores the actual choice.
          if (sheet.riding && !chosen) {
            const PostedRoute* best = nullptr;
            for (auto i = start; i < end; ++i) {
              const auto& way = *guide->ways[i];
              if (way.rideable () && (!best || way.walk < best->walk)) {
                best = &way;
                sheet.focus = int (i - start);
                if (!way.finishes_on_foot ())
                  break;
              }
            }
          }
          sheet.copy = sheet.riding ? "Choose a place to see the route."
                                    : "Mark a place to ride there later.";
          for (auto index = start; index < end; ++index) {
            const auto& way = guide->ways[index];
            if (chosen == way)
              sheet.focus = int (index - start);
            add (read_board, way->name);
            sheet.options.back ().board = way;
          }
          if (end < guide->ways.size () || start > 0)
            add (turn_page,
                 end == guide->ways.size () ? "First boards" : "More boards");
          break;
        }
        case route:
          sheet.form = ActionSheet::Form::notes;
          sheet.title = chosen->name;
          sheet.route = chosen;
          sheet.riding = guide->riding;
          sheet.section =
            chosen->compass () + "   /   " + chosen->length_label ();
          sheet.copy = chosen->description ();
          if (chosen->finishes_on_foot ())
            sheet.copy += " " + chosen->last_stretch () + ".";
          if (!guide->riding && chosen->rideable ())
            sheet.copy += " Get on a bike or in a car to ride there.";
          if (chosen->bridges)
            sheet.detail = std::to_string (chosen->bridges) +
                           (chosen->bridges == 1 ? " BRIDGE" : " BRIDGES");
          if (can_ride)
            add (ride, chosen->ride_label ());
          add (pin, "Show on map");
          break;
        case pack_list:
          sheet.form = ActionSheet::Form::kit;
          sheet.section = "TRAIL KIT";
          sheet.title = "Backpack";
          sheet.copy = pack.contents;
          sheet.detail = pack.gear + "   /   " + pack.water;
          if (!pack.items.empty ())
            add (browse, "Basket", WheelAction::basket);
          if (pack.winter)
            add (gear, "Gear", WheelAction::boots);
          if (!pack.actions.empty ())
            add (open_camp, "Camp", WheelAction::flame);
          add (pulse, "Scan", WheelAction::scan);
          if (pack.letters)
            add (open_post, "Letters", WheelAction::mail);
          add (open_plan, "Market", WheelAction::sell);
          break;
        case plan: {
          sheet.form = ActionSheet::Form::pack;
          sheet.section = "BACKPACK   /   PLAN";
          sheet.title = std::to_string (pack.coins) + " coins";
          sheet.copy = "Choose a buyer to see their order.";
          sheet.detail = "BUYER   /   WANTED   /   IN PACK";
          for (bool ready : { true, false })
            for (int i = 0; i < Pack::goods_count; ++i) {
              if ((pack.stock[i] > 0) != ready)
                continue;
              buyers[commands.size ()] = static_cast<Pack::Goods> (i);
              const auto& order = Pack::orders[i];
              add (meet,
                   std::string (order.buyer) + "   /   " + order.item +
                     "   /   " + std::to_string (pack.stock[i]));
            }
          if (pack.harvest)
            add (pick_fruit,
                 pack.harvest->goods == Pack::apple ? "Pick an apple"
                                                    : "Pick blueberries");
          break;
        }
        case buyer: {
          const auto& order = Pack::orders[goods];
          sheet.form = ActionSheet::Form::pack;
          sheet.section =
            "PLAN   /   " + std::to_string (pack.coins) + " COINS";
          sheet.title = order.buyer;
          sheet.copy = order.request;
          sheet.detail = order.hint;
          if (pack.stock[goods])
            add (sell,
                 std::string ("Sell 1   /   +") + std::to_string (order.price) +
                   " coins");
          break;
        }
        case post:
          sheet.form = ActionSheet::Form::pack;
          sheet.section = "BACKPACK   /   LETTERS";
          sheet.title = "From Signe";
          sheet.copy = "Four letters folded into the lining of your pack.";
          for (const auto& page : *pack.letters) {
            add (unfold,
                 std::string (page.title) + (page.carried ? "   /   In hand"
                                             : !page.reply.empty ()
                                               ? "   /   Answered"
                                               : ""));
          }
          break;
        case letter: {
          const auto& page = pack.letters->at (int (selection));
          sheet.form = ActionSheet::Form::pack;
          sheet.section = "FROM SIGNE   /   " +
                          std::to_string (int (selection) + 1) + " OF " +
                          std::to_string (pack.letters->size ());
          sheet.title = page.title;
          sheet.copy = page.text;
          sheet.letter = selection;
          sheet.route = page.route;
          sheet.reply = page.reply;
          sheet.detail = page.next;
          if (page.carried)
            add (file, "Put the letter back");
          else {
            add (film, "Carry with close-ups");
            add (follow, "Carry without close-ups");
          }
          break;
        }
        case provisions: {
          const auto& held = pack.items.at (item);
          sheet.form = ActionSheet::Form::pack;
          sheet.section = "PROVISIONS   /   " + std::to_string (item + 1) +
                          " OF " + std::to_string (pack.items.size ());
          sheet.title = held.name;
          sheet.copy = held.detail;
          if (held.plate >= 0)
            sheet.plate = held.plate;
          if (pack.items.size () > 1)
            add (next, "Next item");
          break;
        }
        case camp:
          sheet.form = ActionSheet::Form::kit;
          sheet.section = "TRAIL KIT";
          sheet.title = "Camp";
          for (const auto& action : pack.actions) {
            using enum Affordance::Verb;
            auto icon = WheelAction::log;
            switch (action.verb) {
            case cast:
            case tend_line:
              icon = WheelAction::cast_line;
              break;
            case get_up:
              icon = WheelAction::approach;
              break;
            case sit_bench:
              icon = WheelAction::chair;
              break;
            case steam_stones:
              icon = WheelAction::ladle;
              break;
            case rest_shelter:
            case lie_down:
              icon = WheelAction::rest;
              break;
            case light_fire:
              icon = WheelAction::flame;
              break;
            case douse_fire:
              icon = WheelAction::ladle;
              break;
            case cook:
              icon = WheelAction::skillet;
              break;
            case hang_hammock:
            case take_down_hammock:
              icon = WheelAction::hammock;
              break;
            case take_water:
            case filter_water:
            case drink_water:
              icon = WheelAction::canteen;
              break;
            case mount_pogo:
              icon = WheelAction::pogo;
              break;
            default:
              break; // Carrying or fitting a plank.
            }
            add (act, camp_verb (action), icon);
          }
          break;
        }
        if (page != dial && page != pack_list)
          add (back, "Back", WheelAction::back);
        auto question = menu.present (std::move (sheet));
        const auto reply = co_yield Point { .wait = nxtrt::kinds (gone),
                                            .exec = question.accept () };
        if (reply.event == gone) {
          decision = Decision {};
          co_return;
        }
        // The large control on the navigator answers the very same
        // live question as the list. An old preview dies with its page.
        if (reply.event == depart || commands.at (reply.index) == read_board) {
          const auto page = menu.current ();
          chosen = page->preview (reply.index);
          Point options;
          if (page->riding)
            options.post.push_back ({ offer_ride, reply.index });
          options.post.push_back ({ map_only });
          can_ride = (co_yield std::move (options)).event == offer_ride;
          if (reply.event == depart) {
            decision =
              Decision { .kind = can_ride ? Decision::ride : Decision::pin,
                         .route = chosen };
            break;
          }
        }
        switch (commands.at (reply.index)) {
        case back:
          if (page == buyer) {
            page = plan;
            continue;
          }
          if (page == route) {
            page = boards;
            continue;
          }
          if (page == notes && primary) {
            page = dial;
            continue;
          }
          if (page == letter) {
            page = post;
            continue;
          }
          if (page == camp || page == provisions || page == post ||
              (page == plan && !self->plan)) {
            page = pack_list;
            continue;
          }
          decision = Decision {};
          break;
        case read_board:
          page = route;
          continue;
        case turn_page:
          chosen.reset ();
          start += page_size;
          if (start >= guide->ways.size ())
            start = 0;
          continue;
        case ride:
        case pin:
          decision =
            Decision { .kind = commands[reply.index] == ride ? Decision::ride
                                                             : Decision::pin,
                       .route = chosen };
          break;
        case inspect:
          page = notes;
          continue;
        case open_camp:
          page = camp;
          continue;
        case open_plan:
          page = plan;
          continue;
        case meet:
          goods = buyers.at (reply.index);
          page = buyer;
          continue;
        case sell:
          decision = Decision { .kind = Decision::sell, .goods = goods };
          break;
        case pick_fruit:
          decision =
            Decision { .kind = Decision::pick_fruit, .harvest = pack.harvest };
          break;
        case browse:
          page = provisions;
          continue;
        case next:
          item = (item + 1) % pack.items.size ();
          continue;
        case walk:
          decision = Decision { .kind = Decision::walk, .route = chosen };
          break;
        case fill:
          decision = Decision { Decision::fill };
          break;
        case haul:
          decision = Decision { Decision::haul };
          break;
        case use:
          if (tree) {
            choose_tree = true;
            continue;
          }
          decision = Decision { Decision::use };
          break;
        case gear:
          decision = Decision { Decision::equipment };
          break;
        case pulse:
          decision = Decision { Decision::scan };
          break;
        case open_post:
          page = post;
          continue;
        case unfold:
          selection = static_cast<Letter> (reply.index);
          page = letter;
          continue;
        case file:
          decision = Decision { Decision::file };
          break;
        case follow:
        case film:
          decision = Decision { .kind = Decision::carry,
                                .letter = selection,
                                .reading = commands[reply.index] == film
                                             ? Reading::close_ups
                                             : Reading::quiet };
          break;
        case act:
          decision = Decision { Decision::camp, pack.actions.at (reply.index) };
          break;
        }
        break;
      }
      if (!decision)
        decision = Decision {};
      Point finish;
      finish.post.push_back ({ settled });
      co_yield std::move (finish);
    }

    nxtrt::task<void> run () {
      nxtrt::game<Reply> game;
      game.add (watch (), 1);
      game.add (leave_if<Presence> ([] (Presence p) { return !p.present; }));
      game.add (
        leave_if<Controls> ([] (Controls c) { return c.riding && c.manual; }));
      if (std::holds_alternative<Signpost> (subject))
        game.add (roads_only ());
      if (const auto* room = std::get_if<SaunaOffer> (&subject))
        game.add (tend (*room));
      else if (const auto* fixture = std::get_if<FixtureChoice> (&subject))
        game.add (uses (*fixture));
      else
        game.add (consult ());
      return game.run ();
    }
  };

  Interaction::Interaction () = default;
  Interaction::~Interaction () = default;

  void Interaction::show (Subject subject, Pack pack) {
    m_play = std::make_unique<Play> (std::move (subject), std::move (pack));
  }

  Sheet Interaction::current () const {
    return m_play ? m_play->menu.current () : nullptr;
  }

  TreeChoice Interaction::trees () const {
    return m_play ? m_play->trees.current () : nullptr;
  }

  Interaction::Status Interaction::observe (const Sheet& seen,
                                            Observation fact) {
    if (!seen || seen != current ())
      return Status::stale;
    return m_play->send ({ .event = Play::observed, .fact = fact });
  }

  Interaction::Status Interaction::observe (const TreeChoice& seen,
                                            Presence sighting) {
    if (!seen || seen != trees ())
      return Status::stale;
    return m_play->send ({ .event = Play::observed, .fact = sighting });
  }

  bool Interaction::tie (const TreeChoice& seen, int index) {
    if (!m_play || !seen || index < 0 ||
        index >= int (seen->partners.size ()) ||
        !m_play->trees.answer (seen, { Play::choose, index }))
      return false;
    m_play->process.pump ();
    return true;
  }

  bool Interaction::answer (const Sheet& seen, int index) {
    if (!m_play || !seen || index < 0 || index >= int (seen->options.size ()) ||
        !m_play->menu.answer (seen, { Play::choose, index }))
      return false;
    m_play->process.pump ();
    return true;
  }

  bool Interaction::depart (const Sheet& seen, int index) {
    if (!m_play || !seen || index < 0 || index >= int (seen->options.size ()) ||
        !seen->preview (index) ||
        !m_play->menu.answer (seen, { Play::depart, index }))
      return false;
    m_play->process.pump ();
    return true;
  }

  void Interaction::withdraw () {
    if (current () || trees ())
      m_play->send ({ Play::gone });
  }

  std::optional<Decision> Interaction::outcome () const {
    return m_play ? m_play->decision : std::nullopt;
  }
}
