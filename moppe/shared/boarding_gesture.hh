#pragma once

#include <moppe/shared/boarding_pose.hh>

namespace moppe::game {
  namespace boarding {
    direction_t pole (position_t root, position_t joint, position_t end);
    radians_t lean (const AvatarSkeleton&);
    constexpr auto full = 1.f * proportion[one];

    // Hermite ease, also used in reverse for stepping off.
    struct Gesture {
      proportion_t progress;

      auto operator() (auto start, auto end) const {
        const auto t = std::clamp ((progress.numerical_value_in (one) - start) /
                                     (end - start),
                                   0.f,
                                   1.f);
        return t * t * (3.f - 2.f * t);
      }
    };

    auto arc (auto t) {
      return 4.f * t * (1.f - t);
    }

    auto mix (const auto& a, const auto& b, auto t) {
      return a + (b - a) * t;
    }

    inline position_t board_move (position_t p, displacement_t step) {
      return p + quantity_cast<isq::position_vector> (step);
    }

    // Work in the machine's tangent plane. Starting with one's back
    // to the handlebars is common. A linear blend would flip halfway.
    direction_t
    turn (direction_t from, direction_t to, direction_t up, auto t) {
      const auto a = direction_value (from);
      const auto b = direction_value (to);
      const auto n = direction_value (up);
      const auto side = normalized (cross (n, b));
      const auto angle =
        std::atan2 (dot (a, side), dot (a, b)) * (1.f - t) * u::rad;
      return unit_direction (normalized (cross (side, n) * libm::cos (angle) +
                                         side * libm::sin (angle)));
    }

    direction_t blend (direction_t a, direction_t b, auto t) {
      const auto v = mix (direction_value (a), direction_value (b), t);
      return length2 (v) > 1e-8f ? unit_direction (normalized (v)) : b;
    }

    // A safe verge can be across the cab. Give the weight transfer
    // between seats its own time, keeping the opening gesture intact.
    constexpr auto doorway = 2.06f * u::s;
    constexpr auto across_cab = 3.f * u::s;

    inline Gesture door_step (proportion_t progress, bool passenger) {
      return { passenger
                 ? std::min (full,
                             progress * scalar_value (across_cab / doorway))
                 : progress };
    }

    inline radians_t door_swing (Gesture step) {
      return 1.14f * step (.13f, .37f) * step (.83f, .55f) * u::rad;
    }
  }
}
