#pragma once

#include "plan.hh"

namespace moppe::garden {
  enum class Field {
    label,
    width,
    depth,
    height,
    turn,
    rise,
    outlet,
    east,
    south
  };

  // Corner order matches spatial::Footprint::corners. The pointer can
  // land anywhere inside a handle. Use the drag delta from that press
  // so that a slightly off-centre press never moves the opposite end.
  enum class Grip {
    move,
    corner0,
    corner1,
    corner2,
    corner3,
    start,
    end,
    spread,
    rotate
  };
  Proposal dragged (const Proposal&,
                    Grip,
                    plan_position_t press,
                    plan_position_t now,
                    bool snap);

  // Field order is also the tab order. An existing bed cannot be resized.
  std::span<const Field> dimensions (const Proposal&, bool position);
  std::string_view caption (const Proposal&, Field);
  std::string value_of (const Proposal&, Field, bool units);

  // Typing and stepping change a copy. The caller checks the candidate's
  // footprint once before putting either kind of edit in the history.
  struct ItemEdit {
    Field field = Field::label;
    std::string text;
    bool replace = true;

    void type (std::string_view input);
    void backspace ();
    std::string_view apply (Proposal&) const;
  };
  void nudge (Proposal&, Field, int steps);
}
