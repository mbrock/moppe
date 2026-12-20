#pragma once

#include <moppe/gfx/math.hh>

#include <functional>
#include <optional>
#include <vector>

namespace moppe::carpentry {
  // Everything in the sawyer's frame. Station runs out from the bank,
  // offset to port. All heights are measured above still water.
  struct Sounding {
    meters_t surface {}; // the visible triangle
    meters_t floor {};   // the ground under a walker
  };
  using Soundings = std::function<Sounding (meters_t, meters_t)>;

  struct Bearing {
    enum class Kind { stone, pile };
    Kind kind = Kind::pile;
    meters_t station {};
    meters_t offset {};
    meters_t ground {};
    meters_t bottom {};
    // The stone is levelled with a packing piece. A pile goes straight
    // to the beam, but its foot may have moved sideways under the ice.
    meters_t packing {};
    meters_t drift {};
  };

  struct Brygga {
    static constexpr meters_t plank = .05f * u::m;
    static constexpr meters_t beam = .12f * u::m;
    static constexpr meters_t inset = .13f * u::m;
    static constexpr meters_t joint = .009f * u::m;
    static constexpr meters_t radius = .08f * u::m;

    meters_t length {};
    meters_t half_width {};
    meters_t deck {};
    meters_t step {};
    proportion_t care {};
    std::vector<Bearing> feet;
    int boards = 0;
    meters_t pitch () const {
      return length / boards;
    }
    meters_t underside () const {
      return deck - plank - beam;
    }
    bool tended () const {
      return care >= .45f * proportion[one];
    }
    bool missing_end () const {
      return care < .25f * proportion[one];
    }
    meters_t floor_length () const {
      return length - (missing_end () ? pitch () : meters_t {});
    }
  };

  // Leave the bank as found. Decline a deck that needs stairs or grading.
  std::optional<Brygga> fit_brygga (meters_t length,
                                    meters_t half_width,
                                    proportion_t care,
                                    const Soundings& bed);
}
