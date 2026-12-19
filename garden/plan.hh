#pragma once

#include "proposal.hh"
#include "sun.hh"
#include "undo.hh"

#include <span>

namespace moppe::garden {
  struct Placement {
    Proposal item;
    bool blocked = false;
  };

  struct Plan {
    std::vector<Proposal> items;
    // Zero inherits the property's hose, even if the layout predates it.
    meters_t hose {};
    bool operator== (const Plan&) const = default;
    unsigned posts (const Survey&) const;
    bool valid_service (const Survey&) const;

    std::optional<int> find (plan_position_t p) const;
    // A single placement rule for the pointer, live preview and commit.
    std::string_view
    conflict (const Survey&, const Proposal&, int except = -1) const;
    bool accepts (const Survey& s, const Proposal& p, int except = -1) const {
      return conflict (s, p, except).empty ();
    }
    // Validate a whole gesture against the site, the untouched items
    // and itself. Replacements are sorted, unique plan indices.
    std::string_view
    check (const Survey&,
           std::span<Placement>,
           std::span<const int> replace = {},
           std::string_view crossing = "Leave more space between items") const;
    std::optional<int> sow (const Proposal&);
    cubic_meters_t required (Covering) const;
    Shade shadows (const Survey& site) const;
    void save (const Survey&, const fs::path& file) const;
    static Plan read (const Survey&, const fs::path& file);

    // Saved groups have a relative origin and no property or utilities.
    ParcelBounds bounds () const;
    void save_group (const fs::path&) const;
    static Plan read_group (const fs::path&);
  };

  // The same occupied ground blocks a walking route and a moving body.
  inline void
  visit_obstacles (const Survey& s, const Plan& plan, const auto& visit) {
    auto add = [&] (const Proposal& p) {
      if (!p.walkable () && !p.existing)
        visit (p);
    };
    for (const auto& p : s.hardscape)
      add (p);
    for (const auto& p : plan.items)
      add (p);
  }

  using History = UndoStack<Plan>;
}
