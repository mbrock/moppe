#ifndef MOPPE_GAME_ALPINE_CITY_HH
#define MOPPE_GAME_ALPINE_CITY_HH

#include <moppe/game/city_style.hh>
#include <moppe/game/rescue.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/renderer.hh>
#include <moppe/shared/building_materials.hh>
#include <moppe/terrain/site_earthworks.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace moppe::game {
  class BusLine;
  struct CompanionSnapshot;
  struct PitchSignal;
  struct FrameView;
  struct PlacesPlan;
  class SceneLights;
  class Walker;
  struct WorldGround;

  class AlpineCity {
  public:
    // Lay out both towns on the ground as `graded` leaves it: the pads
    // planned before the city, which the world applies before its own.
    void plan (const WorldGround& ground,
               const BusLine& rail,
               PlacesPlan& layout,
               const terrain::SiteEarthworks& graded);
    void rebuild (render::Renderer& renderer);
    void draw (render::Renderer& renderer,
               const position_t& camera,
               const CityStyle& style) const;
    bool empty () const {
      return m_plots.empty ();
    }
    void illuminate (SceneLights&,
                     const FrameView&,
                     const WorldGround&,
                     const CityStyle&) const;
    void draw_water (render::Renderer& renderer,
                     const position_t& camera) const;
    struct Entrance {
      plan_position_t pavement;
      direction_t inward;
    };
    std::optional<Entrance> arrival () const;
    std::optional<Entrance> sports_entrance () const;
    std::optional<Entrance> hotel_entrance () const;
    position_t sports_camera (position_t feet, direction_t heading) const;
    enum class Room {
      outside,
      shop,
      pizzeria,
      pitch,
      skatepark,
      lobby,
      landing,
      vent,
      suite
    };
    enum class Hunt { idle, counting, seeking, found, hidden };
    Hunt hunt () const {
      return m_hunt;
    }
    void hotel_lift (Walker&, bool sneak);
    std::string hotel_hint (Room) const;
    bool guest () const {
      return m_guest;
    }
    bool kick (position_t feet, direction_t heading);
    bool partner_key (platform::Key key, bool down);
    bool paired () const {
      return m_pair.active;
    }
    bool online () const {
      return m_pair.partner != 0;
    }
    PitchSignal share_pitch (std::uint64_t me,
                             position_t feet,
                             std::span<const CompanionSnapshot> peers);
    bool autumn () const {
      return m_pair.leaves > seconds_t {};
    }
    direction_t pitch_forward () const {
      return -m_plots[*m_pitch].front;
    }
    bool in_reach (position_t feet) const;
    int goals () const {
      return m_goals;
    }
    int conceded () const {
      return m_conceded;
    }
    bool goal_for_player () const {
      return scored () && m_ball_x > meters_t {};
    }
    bool scored () const {
      return m_goal_time > seconds_t {};
    }
    Room room (position_t feet) const;
    bool paved (plan_position_t at) const;
    const char* conversation () const;
    void talk ();
    void step (seconds_t dt,
               const WorldGround& ground,
               position_t traveller,
               hours_t hour,
               proportion_t wetness,
               bool on_foot);
    void draw_streets (render::Renderer&,
                       render::DrawList&,
                       const WorldGround&,
                       const Walker* player,
                       position_t camera,
                       seconds_t time) const;

    // Physical lots in drawing order, with the stone under the roofs.
    struct Footprint {
      plan_position_t center;
      direction_t front;
      plan_extent_t half_size;
      DisplayColor material;
      bool paving;
    };
    std::vector<Footprint> footprints () const;

    const std::vector<mov::Trunk>& colliders () const noexcept {
      return m_colliders;
    }
    std::span<const mov::SolidBox> rooms () const {
      return m_rooms;
    }
    std::span<const MachineBody> cars () const {
      return m_cars;
    }
    // A level pad under each plot and its half of the streets, for the
    // world's earthworks: the paving is laid on the graded ground.
    const terrain::SiteEarthworks& earthworks () const noexcept {
      return m_earthworks;
    }

  private:
    void reset_pitch ();
    void step_pitch (seconds_t dt, position_t traveller, Room where);

    struct Flag {
      int x, z;
      std::array<meters_t, 4> levels;
    };
    enum Item {
      lamp,
      linden,
      maple,
      linden_far,
      maple_far,
      bench,
      fountain,
      cafe,
      planter,
      kiosk,
      bicycle,
      folk_coat,
      folk_dress,
      folk_jacket,
      folk_mac,
      folk_seated,
      folk_reader,
      football,
      leaf,
      items
    };
    struct Fixture {
      Item item;
      Mat4 pose;
    };
    struct Plot {
      position_t at;
      direction_t front;
      std::size_t design;
      bool alstad;
      std::vector<Flag> flags;
      std::vector<Fixture> fixtures;
      render::MeshPtr paving;
      bool complete_lane = true;
      bool crossing = false;
    };
    struct Facade {
      render::MeshPtr near, far;
    };
    struct Driver {
      meters_t distance {};
      speed_t speed {};
      radians_t glance {};
      bool braking = false;
    };
    struct Block {
      std::size_t shop;
      std::array<Driver, 2> drivers;
      std::array<Driver, 4> walkers;
      std::array<bool, 2> crossings {};
      int outside = 0;
    };
    struct Neighbour {
      std::size_t plot;
      int slot; // Negative for walkers, non-negative for fixtures.
      bool operator== (const Neighbour&) const = default;
    };
    std::optional<Neighbour> m_neighbour;
    const char* m_reply = nullptr;
    seconds_t m_chat_time {};
    std::vector<Block> m_blocks;
    std::vector<mov::SolidBox> m_rooms;
    std::vector<MachineBody> m_cars;
    plan_extent_t m_period {};
    std::vector<Plot> m_plots;
    std::optional<std::size_t> m_pitch;
    std::optional<std::size_t> m_hotel;
    bool m_guest = false;
    Hunt m_hunt = Hunt::idle;
    seconds_t m_search {};
    position_t m_seeker {};
    direction_t m_seeker_heading = unit_direction (Vec3 (0, 0, 1));
    meters_t m_ball_x {}, m_ball_z {};
    speed_t m_roll_x {}, m_roll_z {};
    struct Rival {
      meters_t x = 4.f * u::m, z = 2.85f * u::m, travel {};
      speed_t speed {};
      radians_t facing {};
      seconds_t kickoff = 4.f * u::s, reaction {}, touch {};
    } m_rival;
    struct Pair {
      bool active = false;
      std::uint64_t partner = 0;
      bool guest = false;
      std::uint32_t kicks = 0;
      bool left = false, right = false, up = false, down = false;
      seconds_t first {}, second {}, leaves {};
      enum Boot { none, player, alex } passer = none;
      bool shot = false;
    } m_pair;
    int m_goals = 0, m_conceded = 0;
    seconds_t m_goal_time {};
    std::vector<mov::Trunk> m_colliders;
    terrain::SiteEarthworks m_earthworks;
    BuildingMaterials m_materials;
    render::TexturePtr m_asphalt, m_pavement;
    std::vector<Facade> m_designs;
    std::array<render::MeshPtr, items> m_items;
    render::MeshPtr m_water;
  };
}

#endif
