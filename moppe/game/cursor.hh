#ifndef MOPPE_GAME_CURSOR_HH
#define MOPPE_GAME_CURSOR_HH

#include <moppe/render/curves.hh>

namespace moppe::game {
  enum class CursorCue { point, choose, drag, blocked };

  // The tip, in full view points. Draw last, outside safe-inset translations.
  void append_cursor (render::CurveList& curves,
                      points_t x,
                      points_t y,
                      CursorCue cue = CursorCue::point,
                      seconds_t coasting = {});
}

#endif
