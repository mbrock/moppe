#pragma once

#include <moppe/shared/yard.hh>

#include <algorithm>
#include <cmath>

namespace moppe::game::yard {
  // The lens sweep is wider than a doorway or a stair tread. Over
  // these open passages keep the high view, even when the ordinary
  // collision probe brushes a door, the slide or the playhouse wall.
  inline bool keep_overhead (const KalnaSite& plot,
                             const YardPlay& play,
                             position_t feet,
                             direction_t look,
                             plan_extent_t period) {
    const auto p = platform (plot).local (feet, period);
    if (direction_value (look)[1] < -.25f && x_of (p) > -5.76f * u::m &&
        x_of (p) < 3.80f * u::m && z_of (p) > -4.66f * u::m &&
        z_of (p) < 2.45f * u::m && y_of (p) > -.64f * u::m &&
        y_of (p) < 2.58f * u::m)
      return true;
    // A diagonal approach to the stopcock takes the walker past the
    // wire gatepost. Keep a high crossing view above the mesh instead
    // of snapping into the walker's hat as the wide probe grazes it.
    const auto ahead = direction_value (look);
    if (ahead[1] < -.32f &&
        std::abs (dot (ahead, direction_value (plot.gate.forward))) > .55f) {
      const auto gate = plot.gate.local (feet, period);
      if (abs (x_of (gate)) < 3.2f * u::m && abs (z_of (gate)) < 4.1f * u::m &&
          abs (y_of (gate)) < 1.1f * u::m)
        return true;
    }
    for (auto door : { store, tunnel, toilet }) {
      const auto& leaf = play.doors[door];
      if (!leaf.open || leaf.travel < .64f * proportion[one])
        continue;
      const auto sill = threshold (plot, door);
      const auto d = sill.local (feet, period);
      if (abs (x_of (d)) < (door == store ? 1.21f : .65f) * u::m &&
          z_of (d) > -.18f * u::m && z_of (d) < 3.40f * u::m &&
          dot (direction_value (sill.forward), direction_value (look)) < -.2f)
        return true;
    }
    return false;
  }

  // Stage the live ride and the film from the clear side of the chute.
  // Lead the rider a little on the slope, then settle on the runout.
  struct SlideView {
    displacement_t eye, target;
    degrees_t field;
  };

  inline SlideView slide_view (seconds_t elapsed) {
    const auto t = std::clamp (scalar_value (elapsed / ride_time), 0.f, 1.f);
    const auto run = smoothstep (.47f, 2.02f, seconds_value (elapsed));
    return { displacement (
               Vec3 (1.84f + 1.59f * t, 3.54f - 1.04f * t, -5.3f + .64f * t)),
             displacement (
               Vec3 (.21f + 1.03f * run, 1.72f - .84f * run, -1.3f)),
             49.f * u::deg };
  }
}
