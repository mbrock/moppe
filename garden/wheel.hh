#pragma once

#include "panel.hh"

#include <algorithm>

namespace moppe::garden {
  // Keep each answer with its target. Neither moving the pointer nor going
  // back through the wheel should pick a different bed or fitting.
  class GardenWheel {
    struct Row {
      WheelChoice choice;
      std::vector<Row> children;
    };
    std::vector<Row> m_rows;
    std::vector<int> m_path;
    int m_focus = 0;

    const auto& current () const {
      auto rows = &m_rows;
      for (int i : m_path)
        rows = &rows->at (i).children;
      return *rows;
    }

    // At most eight wedges, including Back and, on long lists, More.
    int start () const {
      return current ().size () <= 7 ? 0 : m_focus / 6 * 6;
    }

    int end () const {
      const int n = int (current ().size ());
      return n <= 7 ? n : std::min (start () + 6, n);
    }

  public:
    WheelChoice& add (Icon icon,
                      std::string_view label,
                      Action action,
                      int arg = 0,
                      std::string_view caption = {}) {
      return m_rows
        .emplace_back (Row { { action,
                               arg,
                               icon,
                               std::string (label),
                               std::string (caption),
                               {},
                               {} },
                             {} })
        .choice;
    }

    void branch (Icon icon,
                 std::string_view label,
                 GardenWheel menu,
                 std::string_view caption = {}) {
      if (menu.m_rows.empty ())
        return;
      add (icon, label, Action::none, 0, caption);
      m_rows.back ().children = std::move (menu.m_rows);
    }

    int focus () const {
      return m_focus - start ();
    }

    std::vector<WheelChoice> question () const {
      const auto& rows = current ();
      if (rows.empty ())
        return {};
      std::vector<WheelChoice> choices;
      const int n = int (rows.size ());
      const int first = start ();
      const int last = end ();
      for (int i = first; i < last; ++i)
        choices.push_back (rows[i].choice);
      if (n > 7)
        choices.push_back ({ Action::none,
                             0,
                             Icon::controls,
                             last == n ? "First page" : "More",
                             {},
                             {},
                             {} });
      choices.push_back ({ Action::close, 0, Icon::back, "Back", {}, {}, {} });
      return choices;
    }

    void back () {
      if (m_path.empty ()) {
        *this = {};
        return;
      }
      m_focus = m_path.back ();
      m_path.pop_back ();
    }

    void open (int index) {
      const int row = start () + index;
      if (row == end ()) {
        m_focus = row % int (current ().size ());
        return;
      }
      m_path.push_back (row);
      m_focus = 0;
    }
  };
}
