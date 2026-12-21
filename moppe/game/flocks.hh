#pragma once

#include <moppe/game/animals.hh>
#include <moppe/shared/game_clock.hh>

namespace moppe::render {
  class DrawList;
}

namespace moppe::game {
  struct WorldGround;
  struct WorldPlaces;
  class ForestLandscape;
  struct FrameCamera;

  namespace sky {
    enum class Kind {
      wagtail,
      tit,
      swallow,
      starling,
      mallard,
      sandpiper,
      oystercatcher,
      crane,
      eagle
    };
    enum class Site {
      wire,
      fence,
      roof,
      sign,
      tree,
      field,
      water,
      afloat,
      bank,
      coast,
      crag,
      roost,
      passage
    };
    enum class Voice {
      whistle,
      trumpet,
      silent,
      tsi_litt,
      pipe,
      twitter,
      quack,
      teacher,
      wee
    };
    struct Species {
      meters_t span;
      frequency_t beat;
      meters_t wary;
      speed_t cruise;
      meters_t height;
      Voice voice = Voice::silent;
    };
    const Species& traits (Kind);

    inline constexpr meters_t tit_twig_reach = .76f * u::m;

    // One seat per resident. On passage the leader is the only anchor.
    // A solitary sandpiper keeps its alternate landing in the second seat.
    struct Flock {
      Kind kind = Kind::starling;
      Site site = Site::field;
      unsigned seed = 0;
      std::vector<position_t> seats;
      int count = 0;
      position_t centre {};
      seconds_t lift {}, safe {};
      radians_t escape {};
      bool returning = false;
      // A solitary wagtail has several alternative seats.
      int perch = 0, destination = 0;
      radians_t outward {};
      seconds_t paddle {};
      bool feeding = false, sleeping = false;
      play_time_t departed {};
      displacement_t refuge {}; // From the feeding twig to the next tree.
    };
    struct Pose {
      position_t feet;
      radians_t yaw, pitch, bank, stroke;
      proportion_t spread;
      radians_t tail {}, stride {}, pick {};
      proportion_t fan {}, retract {};
    };

    std::vector<Flock> settle (const WorldPlaces&,
                               const WorldGround&,
                               const ForestLandscape&,
                               position_t home,
                               unsigned seed);
    void step (std::span<Flock>,
               const AnimalGround&,
               std::span<const Presence>,
               play_time_t now,
               clock_time_t day,
               seconds_t dt);
    Pose pose (const Flock&,
               int member,
               play_time_t now,
               const WorldGround* land = nullptr);
    void draw (render::DrawList&,
               std::span<const Flock>,
               const FrameCamera&,
               plan_extent_t period,
               play_time_t now,
               const WorldGround* land = nullptr,
               const std::function<meters_t (position_t)>& level = {});
  }
}
