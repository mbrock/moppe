#pragma once

#include "outline.hh"
#include "undo.hh"

#include <optional>
#include <string>

namespace moppe::garden {
  enum class OutlineCommand {
    cancel,
    done,
    rectangle,
    notch,
    bevel,
    undo,
    redo,
    remove,
    split,
    corner,
    gate,
    snap,
    east,
    south,
    offset,
    previous,
    next
  };

  struct OutlineEditor {
    using Command = OutlineCommand;
    struct Pick {
      enum Part { corner, gate, side } part;
      size_t index;
    };
    struct Input {
      Command field;
      std::string text;
      bool replace = true;
    };

    OutlineEditor (PlotOutline, Perimeter);
    std::optional<Pick> pick (plan_position_t, meters_t radius) const;
    void press (plan_position_t, meters_t radius);
    void move (plan_position_t);
    void release ();
    bool dragging () const {
      return m_drag.has_value ();
    }
    bool cancel_edit ();
    bool accept_input ();
    void act (Command);
    std::string reading (Command) const;
    bool gate_selected () const {
      return m_gate;
    }

    PlotOutline drawing;
    Perimeter fence;
    size_t selected = 0;
    bool snap = true;
    std::optional<Input> input;
    std::optional<Property> preview;
    std::string error;
    UndoStack<PlotOutline> history;

  private:
    struct Drag {
      PlotOutline before;
      plan_position_t press, anchor;
      meters_t threshold;
    };
    std::optional<Drag> m_drag;
    bool m_gate = false;
    bool validate ();
    void replace (PlotOutline);
    void preset (Command);
  };
}
