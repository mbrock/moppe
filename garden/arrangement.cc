#include "arrangement.hh"
#include "edit.hh"

#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <cmath>

namespace moppe::garden {
  namespace {
    using u::m;
    // Keep an ordinary plan file manageable even for a long polyline.
    constexpr auto max_segments = 64;
  }

  plan_position_t Arrangement::endpoint (const Survey& site,
                                         const Plan& layout,
                                         const Proposal& model,
                                         plan_position_t at,
                                         bool snap,
                                         meters_t magnet) const {
    auto result = snap ? snapped (at) : at;
    if (!connected || magnet <= meters_t {})
      return result;
    auto near = [&] (plan_position_t p) {
      auto d = moppe::length (p - at);
      if (d < magnet) {
        result = p;
        magnet = d;
      }
    };
    if (m_points.size () >= 3)
      near (m_points.front ());
    auto visit = [&] (const Proposal& item) {
      if (item.kind == model.kind) {
        near (item.point (-.5f, 0));
        near (item.point (.5f, 0));
      }
    };
    for (const auto& p : layout.items)
      visit (p);
    for (const auto& p : site.hardscape)
      visit (p);
    return result;
  }

  void Arrangement::segment (const Proposal& model,
                             plan_position_t a,
                             plan_position_t b) {
    auto delta = b - a;
    auto distance = moppe::length (delta);
    if (!(distance <= max_segments * 50.f * m)) {
      m_problem = "Finish this run before adding more";
      return;
    }
    m_span += distance;
    if (distance < .2f * m)
      m_problem = "Use segments of at least 20 cm";
    // A long run can cross a large lot. Keep each piece within the
    // normal editor limits and retain exactly the clicked end points.
    int n =
      std::max (1, int (std::ceil (scalar_value (distance / (50.f * m)))));
    if (m_pieces.size () + n > max_segments) {
      m_problem = "Finish this run before adding more";
      return;
    }
    auto from = a;
    for (int i = 1; i <= n; ++i) {
      auto to = i == n ? b : a + delta * (float (i) / n);
      m_pieces.push_back ({ model.stretched (from, to, false), false });
      from = to;
    }
  }

  void Arrangement::row (const Proposal& model, plan_position_t end) {
    auto start = m_points.front ();
    auto delta = end - start;
    auto span = moppe::length (delta);
    if (span < .01f * m) {
      m_problem = "Choose a direction for the row";
      return;
    }
    count = std::clamp (count, 2, max_count);
    m_step = spacing.value_or (span / (count - 1));
    if (spacing && !(*spacing >= .2f * m && *spacing <= 50.f * m)) {
      m_problem = "Use spacing from 0.2 to 50 m";
      return;
    }
    m_span = (count - 1) * m_step;
    if (spacing)
      delta *= scalar_value (m_span / span);
    for (int i = 0; i < count; ++i) {
      auto at = start + delta * (float (i) / (count - 1));
      m_pieces.push_back ({ model.placed (at, false), false });
    }
  }

  void Arrangement::preview (const Survey& site,
                             const Plan& layout,
                             const Proposal& model,
                             std::optional<plan_position_t> at,
                             bool snap,
                             meters_t magnet) {
    m_pieces.clear ();
    m_cursor.reset ();
    m_problem = {};
    m_span = m_step = {};
    if (at && !spatial::finite (*at))
      at.reset ();
    if (at && !closed () && (connected || !ready ())) {
      auto q = endpoint (site, layout, model, *at, snap, magnet);
      if (m_points.empty () || moppe::length (m_points.back () - q) >= .01f * m)
        m_cursor = q;
    }
    if (connected) {
      for (size_t i = 1; i < m_points.size (); ++i)
        segment (model, m_points[i - 1], m_points[i]);
      if (m_cursor && !m_points.empty ())
        segment (model, m_points.back (), *m_cursor);
      else if (m_cursor && !site.parcel.contains (*m_cursor))
        m_problem = "Start inside the boundary";
    } else if (ready ())
      row (model, m_points[1]);
    else if (!m_points.empty () && m_cursor)
      row (model, *m_cursor);
    else if (!m_points.empty () || m_cursor) {
      auto first = m_points.empty () ? *m_cursor : m_points.front ();
      m_pieces.push_back ({ model.placed (first, false), false });
    }
    if (model.kind == Kind::post &&
        layout.posts (site) + m_pieces.size () > game::Waterworks::max_taps) {
      m_problem = "One garden can have up to four hose posts";
      for (auto& piece : m_pieces)
        piece.blocked = true;
    }
    for (size_t i = 0; i < m_pieces.size (); ++i) {
      auto& [item, blocked] = m_pieces[i];
      if (auto why = layout.conflict (site, item); !why.empty ()) {
        blocked = true;
        if (m_problem.empty ())
          m_problem = why;
      }
      for (size_t j = 0; j < i; ++j) {
        if (!item.overlaps (m_pieces[j].item))
          continue;
        blocked = m_pieces[j].blocked = true;
        if (m_problem.empty ())
          m_problem = connected ? "The run crosses itself"
                                : "Leave more space between items";
      }
    }
  }

  bool Arrangement::pin () {
    // Let a row stay on screen while the user corrects its count or
    // spacing. In a chain, reject only the faulty next segment.
    if (!m_cursor || (!m_problem.empty () && (connected || m_points.empty ())))
      return false;
    m_points.push_back (*m_cursor);
    m_cursor.reset ();
    return true;
  }

  void Arrangement::back () {
    m_cursor.reset ();
    if (!m_points.empty ())
      m_points.pop_back ();
  }

  bool Arrangement::apply (const Survey& site,
                           Plan& layout,
                           const Proposal& model,
                           History& history) {
    preview (site, layout, model);
    if (!ready () || !m_problem.empty () || m_pieces.empty ())
      return false;
    history.remember (layout);
    for (auto& piece : m_pieces)
      layout.items.push_back (std::move (piece.item));
    m_pieces.clear ();
    m_points.clear ();
    return true;
  }
}
