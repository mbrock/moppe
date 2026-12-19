#include "selection.hh"
#include "edit.hh"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace moppe::garden {
  bool Selection::contains (int index) const {
    return std::ranges::binary_search (m_indices, index);
  }

  void Selection::toggle (const Plan& plan, int index) {
    if (m_motion || plan.items.at (index).existing)
      return;
    auto it = std::ranges::lower_bound (m_indices, index);
    if (it != m_indices.end () && *it == index)
      m_indices.erase (it);
    else
      m_indices.insert (it, index);
  }

  void Selection::all (const Plan& plan, int first) {
    clear ();
    for (int i = first; i < int (plan.items.size ()); ++i)
      if (!plan.items[i].existing)
        m_indices.push_back (i);
  }

  void Selection::clear () {
    cancel ();
    m_indices.clear ();
  }

  namespace {
    ParcelBounds extent (std::size_t count, const auto& item) {
      if (!count)
        return {};
      const auto centre = item (0).at;
      ParcelBounds box { centre, centre };
      for (std::size_t i = 0; i < count; ++i)
        for (auto corner : item (i).outline ().corners ())
          box.include (corner);
      return box;
    }
  }

  ParcelBounds Plan::bounds () const {
    return extent (items.size (),
                   [&] (auto i) -> const Proposal& { return items[i]; });
  }

  ParcelBounds Selection::bounds (const Plan& plan) const {
    return extent (m_indices.size (), [&] (auto i) -> const Proposal& {
      return plan.items.at (m_indices[i]);
    });
  }

  Plan Selection::relative (const Plan& plan) const {
    Plan copy;
    const auto pivot = bounds (plan).centre ();
    for (auto index : m_indices) {
      auto& item = copy.items.emplace_back (plan.items.at (index));
      item.at = plan_position_t {} + (item.at - pivot);
    }
    return copy;
  }

  void Selection::insert (const Survey& site,
                          const Plan& plan,
                          Plan group,
                          plan_position_t target) {
    if (group.items.empty ())
      return;
    clear ();
    auto& move = m_motion.emplace (Motion { true, {}, target });
    move.source = std::move (group.items);
    move.pieces.reserve (move.source.size ());
    for (const auto& item : move.source)
      move.pieces.push_back ({ item });
    preview (site, plan);
  }

  namespace {
    degrees_t reduced (degrees_t turn) {
      return std::remainder (turn.numerical_value_in (u::deg), 360.f) * u::deg;
    }

  }

  void Selection::begin (const Survey& site, const Plan& plan, bool copy) {
    if (m_indices.empty ())
      return;
    auto pivot = bounds (plan).centre ();
    auto& move = m_motion.emplace (Motion { copy, pivot, pivot });
    move.pieces.reserve (m_indices.size ());
    for (auto i : m_indices)
      move.pieces.push_back ({ plan.items.at (i) });
    preview (site, plan);
  }

  void Selection::preview (const Survey& site,
                           const Plan& plan,
                           std::optional<plan_position_t> target,
                           degrees_t turn,
                           bool snap) {
    if (!m_motion)
      return;
    auto& move = *m_motion;
    if (target)
      move.target = snap ? snapped (*target) : *target;
    move.turn = reduced (move.turn + turn);
    const auto frame = spatial::PlanFrame::rotated (move.target, move.turn);
    for (size_t j = 0; j < move.pieces.size (); ++j) {
      const auto& from =
        move.source.empty () ? plan.items.at (m_indices[j]) : move.source[j];
      auto& to = move.pieces[j].item;
      if (move.turn == degrees_t {}) {
        to.at = from.at + (move.target - move.pivot);
        to.angle = from.angle;
      } else {
        const auto d = from.at - move.pivot;
        to.at = frame.world (x_of (d), z_of (d));
        if (!from.round ())
          to.angle = reduced (from.angle + move.turn);
      }
    }
    validate (site, plan);
  }

  void Selection::line_up (const Survey& site, const Plan& plan, Line line) {
    if (m_indices.size () < 2)
      return;
    begin (site, plan, false);
    auto& pieces = m_motion->pieces;
    const bool row = line == Line::row;
    const auto along = [&] (size_t i) {
      auto at = pieces[i].item.at;
      return row ? x_of (at) : z_of (at);
    };
    // Preserve the outermost centres along the chosen axis. Reorder
    // only the indices, so a change never alters the drawing order.
    std::vector<size_t> by_distance (pieces.size ());
    std::iota (by_distance.begin (), by_distance.end (), 0);
    std::ranges::stable_sort (by_distance, {}, along);
    auto lo = along (by_distance.front ());
    auto hi = along (by_distance.back ());
    auto first = pieces.front ().item.at;
    ParcelBounds centres { first, first };
    for (auto& piece : pieces)
      centres.include (piece.item.at);
    auto middle = centres.centre ();
    for (size_t i = 0; i < by_distance.size (); ++i) {
      const auto step =
        lo + (hi - lo) * (float (i) / (by_distance.size () - 1));
      pieces[by_distance[i]].item.at = row
                                         ? plan_position (step, z_of (middle))
                                         : plan_position (x_of (middle), step);
    }
    validate (site, plan);
  }

  void Selection::validate (const Survey& site, const Plan& plan) {
    auto& move = *m_motion;
    auto skip = move.copying ? std::span<const int> {} : std::span (m_indices);
    move.problem = plan.check (site, move.pieces, skip);
  }

  void Selection::cancel () {
    m_motion.reset ();
  }

  bool Selection::apply (const Survey& site, Plan& plan, History& history) {
    if (!m_motion)
      return false;
    validate (site, plan);
    auto& move = *m_motion;
    if (!move.problem.empty ())
      return false;
    if (!move.copying && std::ranges::equal (m_indices,
                                             move.pieces,
                                             [&] (int i, const Placement& p) {
                                               return plan.items[i] == p.item;
                                             })) {
      cancel ();
      return false;
    }
    history.remember (plan);
    if (move.copying) {
      const int first = int (plan.items.size ());
      plan.items.reserve (plan.items.size () + move.pieces.size ());
      for (auto& piece : move.pieces)
        plan.items.push_back (std::move (piece.item));
      all (plan, first);
    } else {
      for (size_t j = 0; j < m_indices.size (); ++j)
        plan.items[m_indices[j]] = std::move (move.pieces[j].item);
      cancel ();
    }
    return true;
  }

  bool Selection::erase (Plan& plan, History& history) {
    if (m_indices.empty () || m_motion)
      return false;
    history.remember (plan);
    auto index = 0;
    std::erase_if (plan.items,
                   [&] (const Proposal&) { return contains (index++); });
    clear ();
    return true;
  }
}
