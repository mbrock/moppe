#ifndef MOPPE_GAME_CURSOR_HH
#define MOPPE_GAME_CURSOR_HH

#include <moppe/render/curves.hh>

namespace moppe::game {
  enum class CursorCue { point, choose, drag, blocked, menu };

  void append_tap (render::CurveList&, points_t x, points_t y, seconds_t age);

  // The tip, in full view points. Draw last, outside safe-inset translations.
  void append_cursor (render::CurveList& curves,
                      points_t x,
                      points_t y,
                      CursorCue cue = CursorCue::point,
                      seconds_t coasting = {});
}

#endif
