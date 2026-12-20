#pragma once

#include <moppe/shared/mesh_primitives.hh>

namespace moppe::game::market::grocer {
  using namespace mesh_primitives;
  using List = render::DrawList;
  inline constexpr auto m = u::m;
  inline constexpr DisplayColor birch { .84f, .648f, .44f };
  inline constexpr DisplayColor fir { .62f, .415f, .26f };
  inline constexpr DisplayColor tar { .214f, .142f, .097f };
  inline constexpr DisplayColor linen { .99f, .868f, .644f };
  inline constexpr DisplayColor brass { .8f, .487f, .159f };
  inline constexpr DisplayColor bottle { .073f, .27f, .222f };
  inline constexpr DisplayColor blue { .075f, .311f, .428f };
  inline constexpr DisplayColor rust { .674f, .175f, .071f };
  inline constexpr DisplayColor moss { .283f, .47f, .173f };
  inline constexpr DisplayColor leaf { .55f, .688f, .18f };

  inline void block (List& dl,
                     meters_t x,
                     meters_t y,
                     meters_t z,
                     meters_t w,
                     meters_t h,
                     meters_t d,
                     DisplayColor col) {
    emit_box (dl,
              x - w / 2,
              y - h / 2,
              z - d / 2,
              x + w / 2,
              y + h / 2,
              z + d / 2,
              col);
  }

  inline void oval (List& dl,
                    meters_t x,
                    meters_t y,
                    meters_t z,
                    meters_t a,
                    meters_t b,
                    meters_t c,
                    DisplayColor col) {
    dl.push ();
    dl.translate (displacement (x, y, z));
    dl.scale (meters_value (a), meters_value (b), meters_value (c));
    dl.color (col);
    dl.sphere (1.f * m, 8, 5);
    dl.pop ();
  }

}
