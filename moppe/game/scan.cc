#include <moppe/game/game_session.hh>
#include <moppe/game/scan.hh>

#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <numbers>

namespace moppe::game {
  namespace {
    // A find's mark stands this far over it, metres.
    constexpr meters_t k_mark_rise = 1.6f * u::m;
    // The ring's width on the ground, and its crisp front's.
    constexpr meters_t k_ring_width = 2.5f * u::m;
    constexpr meters_t k_ring_edge = 0.18f * u::m;
    // The labels' cyan, and the poisonous one's red.
    constexpr DisplayColor k_scan_ink { 0.62f, 0.95f, 1.0f };
    constexpr DisplayColor k_warn_ink { 1.0f, 0.42f, 0.32f };
    constexpr DisplayColor k_camp_ink { 1.0f, 0.86f, 0.52f };
    const direction_t k_up = unit_direction (Vec3 (0, 1, 0));

    // What moves a place by an offset (docs/typed-quantities.md).
    auto scan_shift (const displacement_t& d) {
      return quantity_cast<isq::position_vector> (d);
    }

    proportion_t scan_ease (proportion_t t) {
      if (!std::isfinite (t.numerical_value_in (one)))
        return 0.0f * proportion[one];
      const float x = std::clamp (t.numerical_value_in (one), 0.0f, 1.0f);
      return x * x * (3.0f - 2.0f * x) * proportion[one];
    }

    proportion_t scan_ease (seconds_t elapsed, seconds_t span) {
      if (!(span > seconds_t::zero ()) ||
          !std::isfinite (seconds_value (elapsed)) ||
          !std::isfinite (seconds_value (span)))
        return 0.0f * proportion[one];
      return scan_ease ((elapsed / span).numerical_value_in (one) *
                        proportion[one]);
    }

    proportion_t scan_light (seconds_t since) {
      if (since < 0.0f * u::s)
        return 0.0f * proportion[one];
      const proportion_t rise = scan_ease (since, 0.25f * u::s);
      const proportion_t fade = scan_ease (since - scan_lit, scan_fade);
      return rise * (1.0f - fade.numerical_value_in (one));
    }

    DisplayColor scan_ink_of (const ScanFind& find) {
      switch (find.kind) {
      case ScanFind::Kind::poisonous:
        return k_warn_ink;
      case ScanFind::Kind::hammock:
        return k_camp_ink;
      default:
        return k_scan_ink;
      }
    }

    position_t scan_mark_point (const ScanFind& find) {
      const meters_t rise =
        find.kind == ScanFind::Kind::hammock ? 0.4f * u::m : k_mark_rise;
      return find.at + scan_shift (along (k_up, rise));
    }

  }

  std::vector<ScanFind> scan_mushrooms (const MushroomPatch& patch,
                                        const position_t& from) {
    if (!std::isfinite (position_value (from)[0]) ||
        !std::isfinite (position_value (from)[1]) ||
        !std::isfinite (position_value (from)[2]))
      return {};
    std::vector<std::uint32_t> near = patch.within (from, scan_reach);
    std::ranges::sort (near, [&] (std::uint32_t a, std::uint32_t b) {
      const displacement_t da = patch.base_near (a, from) - from;
      const displacement_t db = patch.base_near (b, from) - from;
      return dot (da, da) < dot (db, db);
    });
    std::vector<ScanFind> finds;
    std::vector<displacement_t> sums;
    for (const std::uint32_t index : near) {
      const MushroomSite& site = patch.site (index);
      const position_t base = patch.base_near (index, from);
      const ScanFind::Kind kind = mushroom_edible (site.kind)
                                    ? ScanFind::Kind::mushrooms
                                    : ScanFind::Kind::poisonous;
      bool joined = false;
      for (std::size_t i = 0; i < finds.size (); ++i) {
        ScanFind& f = finds[i];
        const plan_displacement_t apart = plan (f.at) - plan (base);
        if (f.kind == kind && f.mushroom == site.kind &&
            libm::hypot (x_of (apart), z_of (apart)) < 4.0f * u::m) {
          sums[i] = sums[i] + quantity_cast<isq::displacement> (base - from);
          ++f.count;
          f.sites.push_back (index);
          f.at = from + scan_shift (sums[i] / static_cast<float> (f.count));
          joined = true;
          break;
        }
      }
      if (joined)
        continue;
      ScanFind find;
      find.kind = kind;
      find.at = base;
      find.mushroom = site.kind;
      find.sites.push_back (index);
      finds.push_back (std::move (find));
      sums.push_back (quantity_cast<isq::displacement> (base - from));
    }
    return finds;
  }

  std::vector<ScanFind> scan_hammocks (std::span<const HammockSite> sites) {
    std::vector<ScanFind> finds;
    for (const HammockSite& site : sites) {
      ScanFind find;
      find.kind = ScanFind::Kind::hammock;
      find.at = hammock_middle (site);
      find.hammock = site;
      finds.push_back (find);
    }
    return finds;
  }

  void Scan::start (const position_t& origin,
                    play_time_t now,
                    std::vector<ScanFind> finds) {
    m_origin = origin;
    m_start = now;
    m_finds = std::move (finds);
  }

  void Scan::refresh (const MushroomPatch& patch) {
    std::erase_if (m_finds, [&] (ScanFind& find) {
      if (find.kind == ScanFind::Kind::hammock)
        return false;
      const auto changed = std::erase_if (find.sites, [&] (auto site) {
        return !patch.has_site (site) || patch.is_picked (site);
      });
      if (find.sites.empty ())
        return true;
      if (changed) {
        find.count = int (find.sites.size ());
        auto offset = displacement_t {};
        for (auto site : find.sites)
          offset += quantity_cast<isq::displacement> (
            patch.base_near (site, m_origin) - m_origin);
        find.at = m_origin + scan_shift (offset / float (find.count));
      }
      return false;
    });
  }

  meters_t Scan::radius (play_time_t now) const {
    if (now <= m_start)
      return 0.0f * u::m;
    return std::min (scan_reach,
                     meters_t (value_cast<float> (now - m_start) * scan_speed));
  }

  bool Scan::showing (play_time_t now) const {
    return now >= m_start &&
           now - m_start < scan_reach / scan_speed + scan_lit + scan_fade;
  }

  seconds_t Scan::since_found (const ScanFind& find, play_time_t now) const {
    const plan_displacement_t out = plan (find.at) - plan (m_origin);
    const meters_t away = libm::hypot (x_of (out), z_of (out));
    return value_cast<float> (now - m_start) - away / scan_speed;
  }

  proportion_t Scan::shown (const ScanFind& find, play_time_t now) const {
    return scan_light (since_found (find, now));
  }

  proportion_t Scan::shown_at (const position_t& at,
                               const plan_extent_t& period,
                               play_time_t now) const {
    const meters_t range =
      length (terrain::torus_offset (plan (m_origin), plan (at), period));
    if (!(range <= scan_reach))
      return 0.0f * proportion[one];
    return scan_light (seconds_between (now, m_start) - range / scan_speed);
  }

  void draw_scan_glow (render::DrawList& dl,
                       const Scan& scan,
                       play_time_t now,
                       const position_t& eye,
                       const GroundHeight& ground) {
    if (!scan.showing (now))
      return;
    render::DrawState glow;
    glow.blend = true;
    glow.additive = true;
    glow.depth_write = false;
    glow.cull = false;
    dl.state (glow);
    dl.lit (false);
    dl.fogged (false);
    dl.begin (render::Prim::Triangles);

    // The ring: a band lying on the ground, brightest at its front edge
    // and fading as it nears its reach.
    const meters_t r = scan.radius (now);
    const proportion_t travel = r / scan_reach * proportion[one];
    const proportion_t strength =
      1.0f * proportion[one] -
      scan_ease (((travel.numerical_value_in (one) - 0.75f) / 0.25f) *
                 proportion[one]);
    if (r < scan_reach && strength > 0.0f * proportion[one]) {
      const plan_position_t o = plan (scan.origin ());
      constexpr int segments = 240;
      const meters_t inner = std::max (0.0f * u::m, r - k_ring_width);
      const meters_t edge = std::max (0.0f * u::m, r - k_ring_edge);
      const auto on_ground = [&] (meters_t radius, radians_t a) {
        const plan_position_t at =
          o +
          plan_displacement (radius * libm::cos (a), radius * libm::sin (a));
        return at_height (
          at,
          (ground (meters_value (x_of (at)), meters_value (z_of (at))) +
           0.08f) *
            u::m);
      };
      constexpr radians_t turn = 2.0f * std::numbers::pi_v<float> * u::rad;
      position_t p0 = on_ground (inner, 0.0f * u::rad);
      position_t q0 = on_ground (r, 0.0f * u::rad);
      position_t e0 = on_ground (edge, 0.0f * u::rad);
      for (int i = 0; i < segments; ++i) {
        const radians_t a1 = turn * (i + 1) / segments;
        const position_t p1 = on_ground (inner, a1);
        const position_t q1 = on_ground (r, a1);
        const position_t e1 = on_ground (edge, a1);
        // The wake, fading back toward the walker...
        dl.color (k_scan_ink, 0.0f);
        dl.vertex (p0);
        dl.color (k_scan_ink, 0.45f * strength);
        dl.vertex (q0);
        dl.vertex (q1);
        dl.color (k_scan_ink, 0.0f);
        dl.vertex (p0);
        dl.color (k_scan_ink, 0.45f * strength);
        dl.vertex (q1);
        dl.color (k_scan_ink, 0.0f);
        dl.vertex (p1);
        // ...and the crisp front.
        dl.color (k_scan_ink, strength);
        dl.vertex (e0);
        dl.vertex (q0);
        dl.vertex (q1);
        dl.vertex (e0);
        dl.vertex (q1);
        dl.vertex (e1);
        p0 = p1;
        q0 = q1;
        e0 = e1;
      }
    }

    // A thin line from each find up to its mark, facing the camera, and
    // a pool of light on the ground under it.
    for (const ScanFind& find : scan.finds ()) {
      const proportion_t shown = scan.shown (find, now);
      if (shown <= 0.0f * proportion[one])
        continue;
      const DisplayColor ink = scan_ink_of (find);
      const position_t& foot = find.at;
      const position_t top =
        scan_mark_point (find) - scan_shift (along (k_up, 0.12f * u::m));
      const auto square = cross (top - foot, eye - foot);
      if (length2 (square.numerical_value_in (u::m2)) < 1e-8f)
        continue;
      const auto side = scan_shift (
        along (unit_direction (normalized (square.numerical_value_in (u::m2))),
               0.012f * u::m));
      dl.color (ink, 0.0f);
      dl.vertex (foot - side);
      dl.vertex (foot + side);
      dl.color (ink, 0.8f * shown);
      dl.vertex (top + side);
      dl.color (ink, 0.0f);
      dl.vertex (foot - side);
      dl.color (ink, 0.8f * shown);
      dl.vertex (top + side);
      dl.vertex (top - side);
      if (find.kind == ScanFind::Kind::hammock) {
        // The span itself, strap to strap.
        const position_t& a = find.hammock.strap[0];
        const position_t& b = find.hammock.strap[1];
        const auto span = cross (b - a, eye - a);
        if (length2 (span.numerical_value_in (u::m2)) > 1e-8f) {
          const auto aside = scan_shift (along (
            unit_direction (normalized (span.numerical_value_in (u::m2))),
            0.015f * u::m));
          dl.color (ink, 0.7f * shown);
          dl.vertex (a - aside);
          dl.vertex (b - aside);
          dl.vertex (b + aside);
          dl.vertex (a - aside);
          dl.vertex (b + aside);
          dl.vertex (a + aside);
        }
      }
    }
    dl.end ();
  }

  void Scanner::start (const position_t& at,
                       play_time_t now,
                       const MushroomPatch& mushrooms,
                       const mov::TrunkField& trunks,
                       const GroundHeight& ground) {
    std::vector<ScanFind> finds = scan_mushrooms (mushrooms, at);
    const std::vector<mov::Trunk> near =
      trunks.gather (at, scan_reach + 6.0f * u::m);
    const std::vector<ScanFind> trees = scan_hammocks (hammock_sites_near (
      near, at, scan_reach, [&ground] (const plan_position_t& spot) {
        return terrain::surface_elevation_point (
          ground (plan_value (spot).x (), plan_value (spot).z ()) * u::m);
      }));
    finds.insert (finds.end (), trees.begin (), trees.end ());
    std::cerr << "moppe: scan from " << meters_value (x_of (at)) << " "
              << meters_value (y_of (at)) << " " << meters_value (z_of (at))
              << " found " << finds.size () << "\n";
    m_tags.clear ();
    m_scan.start (at, now, std::move (finds));
  }

  void Scanner::glow (render::Renderer& r,
                      play_time_t now,
                      const position_t& eye,
                      const GroundHeight& ground,
                      const MushroomPatch& mushrooms) {
    m_tags.clear ();
    if (!m_scan.showing (now))
      return;
    m_scan.refresh (mushrooms);
    m_dl.clear ();
    draw_scan_glow (m_dl, m_scan, now, eye, ground);
    r.draw_list (m_dl, 0);
  }

  const ScanTag* Scanner::pick (points_t x, points_t y) const {
    // Nearer names get the first say, then the smaller unnamed marks.
    for (bool named : { true, false })
      for (const auto& tag : m_tags)
        if (tag.named == named && tag.bounds.contains (x, y, named))
          return &tag;
    return nullptr;
  }

  bool Scanner::marked (Machine machine) const {
    // At the edges a readable label and the older off-screen cue can
    // both fit on screen. Give a clickable label priority there too.
    return std::ranges::any_of (m_tags, [machine] (const ScanTag& tag) {
      auto* shown = std::get_if<Machine> (&tag.item);
      return shown && *shown == machine;
    });
  }

  void Scanner::captions (render::Renderer& r,
                          const Hud& hud,
                          play_time_t now,
                          const ScanView& view,
                          const GameSession& session,
                          const MushroomPatch& patch,
                          const plan_extent_t& period,
                          bool vehicles) {
    m_tags.clear ();
    if (!hud.font () || !m_scan.showing (now) ||
        !(view.width_pts > points_t {}) || !(view.height_pts > points_t {}) ||
        !(view.tan_half_height > scale_factor_t {}) ||
        !std::isfinite (points_value (view.width_pts)) ||
        !std::isfinite (points_value (view.height_pts)))
      return;
    struct Seen {
      ScanTag tag;
      meters_t away;
      std::string name, detail;
      DisplayColor ink;
      opacity_t alpha;
    };
    std::vector<Seen> seen;
    const auto& walker = session.walker ().position ();
    const auto half = .5f * view.height_pts;
    const auto focal = half / view.tan_half_height.numerical_value_in (one);
    const auto offer = [&] (Subject item,
                            position_t at,
                            position_t mark,
                            DisplayColor ink,
                            proportion_t shown,
                            std::string name = {},
                            std::string extra = {}) {
      if (!(shown > .025f * proportion[one]))
        return;
      const displacement_t rel = mark - view.eye;
      const auto z = dot (rel, view.forward);
      if (!(z.numerical_value_in (u::m) > .3f))
        return;
      const auto x =
        .5f * view.width_pts +
        focal * (dot (rel, view.right) / z).numerical_value_in (one);
      const auto y =
        half - focal * (dot (rel, view.up) / z).numerical_value_in (one);
      constexpr auto edge = 9.f * u::pt;
      if (!(x > edge && x < view.width_pts - edge && y > edge &&
            y < view.height_pts - edge))
        return;
      const auto away = length (plan (at) - plan (walker));
      if (!std::isfinite (meters_value (away)))
        return;
      if (name.empty ())
        name = name_of (item);
      auto detail =
        extra + std::to_string (std::lround (meters_value (away))) + " m";
      const auto box = hud.callout (
        x, y, view.width_pts, view.height_pts, name, detail, false);
      seen.push_back ({ { box, at, item, false },
                        away,
                        std::move (name),
                        std::move (detail),
                        ink,
                        shown.numerical_value_in (one) * opacity[one] });
    };
    for (const auto& find : m_scan.finds ()) {
      const auto shown = m_scan.shown (find, now);
      if (shown <= proportion_t {})
        continue;
      const auto mark = scan_mark_point (find);
      if (find.kind == ScanFind::Kind::hammock) {
        const auto span =
          length (plan (find.hammock.strap[0]) - plan (find.hammock.strap[1]));
        char buffer[40];
        std::snprintf (
          buffer, sizeof buffer, "%.1f m apart  /  ", meters_value (span));
        offer (find.hammock, find.at, mark, k_camp_ink, shown, {}, buffer);
      } else if (!find.sites.empty ()) {
        const auto id = find.sites.front ();
        auto name = find.count > 1 ? std::to_string (find.count) + " " +
                                       mushroom_plural (find.mushroom)
                                   : "";
        const auto base = patch.base_near (id, walker);
        const auto at = base + scan_shift (along (k_up, .14f * u::m));
        offer (Specimen { id, find.mushroom },
               at,
               mark,
               scan_ink_of (find),
               shown,
               std::move (name),
               find.kind == ScanFind::Kind::poisonous ? "POISONOUS  /  " : "");
      }
    }
    if (vehicles)
      for_each_machine (
        session.fleet (), [&] (Machine machine, const Drivable auto& body) {
          if ((machine == Machine::bike && session.can_drop_bike ()) ||
              (machine == Machine::jeep && session.jeep_in_pickup ()))
            return;
          const auto& kind = machine_kind (machine);
          const auto near =
            terrain::nearest_image (body.position (), view.eye, period);
          const auto at = terrain::nearest_image (
            body.point (kind.reach_from), view.eye, period);
          const auto mark = near + scan_shift (along (k_up, kind.mark_height));
          offer (
            machine, at, mark, k_camp_ink, m_scan.shown_at (near, period, now));
        });
    if (seen.empty ())
      return;
    std::stable_sort (
      seen.begin (), seen.end (), [] (const Seen& a, const Seen& b) {
        return a.away < b.away;
      });
    m_text.clear ();
    m_curves.clear ();
    std::size_t names = 0;
    for (auto& s : seen) {
      auto& tag = s.tag;
      const auto& box = tag.bounds;
      bool clear = names < 5 && box.label[0] >= points_t {} &&
                   box.label[2] <= view.width_pts &&
                   box.label[1] >= points_t {} &&
                   box.label[3] < view.height_pts;
      // Preserve the nearer title if a second mark would punch through
      // its letters. Don't stack tiny marks on top of each other either.
      bool covered = false;
      for (const auto& other : m_tags) {
        if (other.bounds.contains (box.x, box.y, other.named)) {
          covered = true;
          break;
        }
        if ((other.named && other.bounds.overlaps (box)) ||
            box.contains (other.bounds.x, other.bounds.y, true))
          clear = false;
      }
      if (covered)
        continue;
      tag.named = clear;
      if (clear)
        ++names;
      hud.draw_callout (m_curves,
                        m_text,
                        box,
                        s.name,
                        s.detail,
                        s.ink,
                        clear ? s.alpha : .73f * s.alpha,
                        clear);
      if (s.alpha > .21f * opacity[one])
        m_tags.push_back (tag);
    }
    r.draw_hud_curves (m_curves);
    r.draw_hud_text (m_text);
    m_dl.clear ();
    r.draw_hud (m_dl);
  }
}
