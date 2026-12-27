#ifndef MOPPE_GAME_INTERACTION_HH
#define MOPPE_GAME_INTERACTION_HH

#include <moppe/game/affordances.hh>
#include <moppe/game/basket.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/letters.hh>
#include <moppe/game/sauna_visit.hh>
#include <moppe/render/forest_kinds.hh>
#include <moppe/shared/walker_pose.hh>

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace moppe::game {
  // What the pointer is over. Keep the identity, even when a Q label
  // stands for a group of similar caps. A localised name is never a key.
  struct Specimen {
    std::uint32_t site;
    MushroomKind kind;
  };
  struct NestBox {
    std::uint32_t site;
    int eggs;
  };
  struct Scoop {
    position_t bank;
    position_t water;
  };
  struct FishingSpot {
    position_t bank;
    std::optional<Scoop> fill {};
  };
  struct Campfire {
    bool provisions;
    std::optional<std::size_t> beacon {};
    enum Kind { open, cold_grill, hot_grill } kind = open;
  };
  struct CookingPan {
    play_time_t placed;
    Affordance action;
    std::optional<FishKind> fish;
    int eggs, mushrooms;
  };
  CookingPan inspect_pan (const Pan& pan, play_time_t now);
  struct HammockTree {
    std::uint32_t id;
    render::ForestSpecies species;
    std::vector<HammockTie> partners;
  };
  using TreeChoice = std::shared_ptr<const HammockTree>;
  struct HungBed {};
  struct Backpack {
    bool plan = false;
    std::optional<Letter> letter;
    bool basket = false;
  };
  struct Directions;
  struct Signpost {
    std::size_t post;
    // Only expand the directions once the player stops to read.
    std::shared_ptr<const Directions> guide {};
  };
  // A fixture with several uses, such as a plunge or a shower. Each
  // option is the live offer at its stance, labelled as it was seen.
  struct FixtureChoice {
    std::string title;
    position_t part;
    std::vector<Affordance> options;
    std::vector<std::string> labels;
  };
  using Subject = std::variant<Machine,
                               Specimen,
                               NestBox,
                               HammockSite,
                               HammockTree,
                               FishingSpot,
                               Scoop,
                               Campfire,
                               CookingPan,
                               HungBed,
                               Backpack,
                               Signpost,
                               SaunaOffer,
                               FixtureChoice>;

  std::string name_of (const Subject& subject);
  // The actual clear distance from knot to knot, shared by Q, the
  // second-tree preview and field notes.
  std::string hammock_span_label (const HammockSite& site);
  position_t anchor_of (position_t at, const Subject& subject);

  struct Pack {
    enum Goods { mushroom, egg, fish, blueberries, apple, goods_count };
    struct Item {
      std::string name;
      Goods goods;
      int count;
      int plate = -1;
      meters_t longest {};
      std::string measurement () const;
    };
    std::vector<Item> items;
    struct Order {
      const char* buyer;
      const char* item;
      const char* hint;
      int price;
    };
    static constexpr Order orders[goods_count] {
      { "Otto", "Mushroom", "Woods   /   Edible caps", 3 },
      { "Liv", "Egg", "Barn   /   Nest boxes", 2 },
      { "Finn", "Fish", "Shore   /   Cast", 5 },
      { "Alva", "Blueberries", "Pine or spruce   /   Pick", 4 },
      { "Nils", "Apple", "Apple tree   /   Pick", 3 }
    };
    int coins = 0;
    std::array<int, goods_count> stock {};
    struct Harvest {
      Goods goods;
      std::uint32_t tree;
      bool operator== (const Harvest&) const = default;
    };
    std::optional<Harvest> harvest;
    std::optional<Affordance> gather;
    Canteen::State canteen = Canteen::State::empty;
    bool flashlight = false;
    std::vector<Load> stored;
    std::string contents, water, gear;
    std::vector<Affordance> actions;
    bool winter = false;
    std::optional<LetterBox> letters;
  };
  Pack pack_for (const GameSession& session,
                 const WorldGround& ground,
                 const Surroundings& around);
  const char* camp_verb (const Affordance& act);
  WheelAction::Kind camp_icon (const Affordance& act);

  // The host can act on exactly one terminal choice. Only the game
  // session may decide whether it can still be performed on arrival.
  struct Decision {
    enum Kind {
      cancel,
      return_to_pack,
      sell,
      pick_fruit,
      use,
      haul,
      walk,
      scan,
      equipment,
      camp,
      hang,
      fill,
      carry,
      file,
      pin,
      sauna,
      ride,
      fixture
    } kind = cancel;
    Affordance act {};
    Letter letter = Letter::cork;
    Reading reading = Reading::quiet;
    std::shared_ptr<const PostedRoute> route {};
    HammockSite hammock {};
    SaunaIntent intent = SaunaIntent::none;
    Pack::Goods goods = Pack::mushroom;
    std::optional<Pack::Harvest> harvest {};
  };

  class Interaction {
  public:
    Interaction ();
    ~Interaction ();

    void show (Subject subject, Pack pack = {});
    Sheet current () const;
    // The second question can be painted directly on the trees.
    TreeChoice trees () const;
    bool tie (const TreeChoice& seen, int index);
    // A sighting and a control callback can arrive in either order.
    // Each concerns only the question visible to that caller.
    struct Presence {
      bool present;
      bool operator== (const Presence&) const = default;
    };
    struct Controls {
      bool riding, manual;
      bool operator== (const Controls&) const = default;
    };
    using Observation = std::variant<Presence, Controls>;
    enum class Status { stale, open, withdrawn };
    Status observe (const Sheet& seen, Observation fact);
    Status observe (const TreeChoice& seen, Presence sighting);

    // A withdrawn or already answered question rejects a stale tap.
    bool answer (const Sheet& seen, int index);
    // The navigator can act directly on a visible board.
    bool depart (const Sheet& seen, int index);
    void withdraw ();
    std::optional<Decision> outcome () const;

  private:
    struct Play;
    std::unique_ptr<Play> m_play;
  };
}

#endif
