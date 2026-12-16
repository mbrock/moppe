#ifndef MOPPE_GAME_INTERACTION_HH
#define MOPPE_GAME_INTERACTION_HH

#include <moppe/game/affordances.hh>
#include <moppe/game/basket.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/letters.hh>
#include <moppe/render/forest_kinds.hh>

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
  struct FishingSpot {
    position_t bank;
  };
  struct Campfire {
    bool provisions;
  };
  struct HammockTree {
    std::uint32_t id;
    render::ForestSpecies species;
    std::vector<HammockTie> partners;
  };
  using TreeChoice = std::shared_ptr<const HammockTree>;
  struct HungBed {};
  struct Backpack {};
  struct Directions;
  struct Signpost {
    std::size_t post;
    // Only expand the directions once the player stops to read.
    std::shared_ptr<const Directions> guide {};
  };
  using Subject = std::variant<Machine,
                               Specimen,
                               NestBox,
                               HammockSite,
                               HammockTree,
                               FishingSpot,
                               Campfire,
                               HungBed,
                               Backpack,
                               Signpost>;

  std::string name_of (const Subject& subject);
  position_t anchor_of (position_t at, const Subject& subject);

  struct Pack {
    struct Item {
      std::string name, detail;
      int plate;
    };
    std::vector<Item> items;
    std::string contents, water, gear;
    std::vector<Affordance> actions;
    bool winter = false;
    std::optional<LetterBox> letters;
  };
  Pack pack_for (const GameSession& session,
                 const WorldGround& ground,
                 const Surroundings& around);

  // The host can act on exactly one terminal choice. Only the game
  // session may decide whether it can still be performed on arrival.
  struct Decision {
    enum Kind {
      cancel,
      use,
      walk,
      scan,
      equipment,
      camp,
      hang,
      carry,
      file,
      pin,
      ride
    } kind = cancel;
    Affordance act {};
    Letter letter = Letter::cork;
    Reading reading = Reading::quiet;
    std::shared_ptr<const PostedRoute> route {};
    HammockSite hammock {};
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
    // A withdrawn or already answered question rejects a stale tap.
    bool answer (const Sheet& seen, int index);
    void withdraw ();
    std::optional<Decision> outcome () const;

  private:
    struct Play;
    std::unique_ptr<Play> m_play;
  };
}

#endif
