#include <moppe/carpentry/brygga.hh>

#include <algorithm>
#include <cmath>

namespace moppe::carpentry {
  std::optional<Brygga> fit_brygga (meters_t length,
                                    meters_t half_width,
                                    proportion_t care,
                                    const Soundings& bed) {
    if (!(length >= 2.f * u::m && length <= 80.f * u::m &&
          half_width >= .45f * u::m && half_width <= 2.f * u::m &&
          care >= proportion_t {} && care <= 1.f * proportion[one]) ||
        !bed)
      return std::nullopt;

    Brygga stage;
    stage.length = length;
    stage.half_width = half_width;
    stage.boards = int (std::round (scalar_value (length / (.19f * u::m))));
    stage.care = care;
    // Leave room for planks, both stringers and the smallest pair of
    // wedges. Check every board seam, including both ends and both edges.
    constexpr auto air = Brygga::plank + Brygga::beam + .022f * u::m;
    // On a level strand a 32 cm deck would need stairs. Only lower it
    // where the bank is dry and the head actually stands in water.
    const auto lip = bed ({}, {});
    const auto bank = std::min (lip.surface, lip.floor);
    const auto end = bed (length, {});
    const bool strand = bank >= meters_t {} && bank < .04f * u::m &&
                        std::max (end.surface, end.floor) < meters_t {};
    stage.deck = (strand ? .25f : .32f) * u::m;
    const auto sound = [&] (const Sounding& h) {
      if (!std::isfinite (meters_value (h.surface)) ||
          !std::isfinite (meters_value (h.floor)))
        return false;
      stage.deck = std::max (stage.deck, std::max (h.surface, h.floor) + air);
      return true;
    };
    for (int i = 0; i <= stage.boards; ++i)
      for (int j = -4; j <= 4; ++j)
        if (!sound (bed (i * stage.pitch (), half_width * (.25f * j))))
          return std::nullopt;

    // First and last bays bear close to the ends. A high side may
    // carry stone where the opposite side already stands in the lake.
    const auto start = .26f * u::m;
    const auto run = length - start * 2;
    const int bays = int (std::ceil (scalar_value (run / (2.4f * u::m))));
    for (int i = 0; i <= bays; ++i) {
      const auto station = start + i * run / bays;
      for (int side : { -1, 1 }) {
        const auto offset = side * (half_width - Brygga::inset);
        const auto h = bed (station, offset);
        if (!sound (h))
          return std::nullopt;
        stage.feet.push_back (
          { .station = station, .offset = offset, .ground = h.surface });
      }
    }

    stage.step = stage.deck - bank;
    if (stage.step > .28f * u::m || stage.deck > .65f * u::m)
      return std::nullopt;
    for (auto& foot : stage.feet) {
      const auto room = stage.underside () - foot.ground;
      if (foot.ground >= meters_t {} && room < .38f * u::m) {
        foot.kind = Bearing::Kind::stone;
        foot.bottom = foot.ground - .16f * u::m;
        foot.packing = std::min (.05f * u::m, room * .48f);
      } else {
        foot.bottom = foot.ground - .60f * u::m;
        if (!stage.tended ()) {
          const auto weather =
            1.f - scalar_value (care / (.45f * proportion[one]));
          const auto lean = foot.offset < meters_t {} ? -.19f : .085f;
          const auto reach =
            std::min (stage.underside () - foot.bottom, 1.4f * u::m);
          foot.drift = reach * (weather * lean);
        }
      }
    }
    return stage;
  }
}
