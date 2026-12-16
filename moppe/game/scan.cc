#include <moppe/game/fingerposts.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/pointing.hh>
#include <moppe/game/scan.hh>
#include <moppe/game/world_ground.hh>

#include <moppe/render/renderer.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <numbers>

namespace moppe::game {
  namespace {
    // A find's mark stands this far over it, metres.
    constexpr meters_t k_mark_rise = 1.6f * u::m;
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
                       const WorldGround& ground) {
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
      // A single, feathered crest. The old solid band added the front
      // twice, blowing out the colour of the grass and the road beneath.
      // Keep the crest on the radius that reveals finds. Follow the
      // slope on both sides, without laying another bright disc at r=0.
      struct Band {
        meters_t offset;
        proportion_t light;
      };
      constexpr Band profile[] { { -2.2f * u::m, {} },
                                 { -1.16f * u::m, .012f * proportion[one] },
                                 { -.48f * u::m, .042f * proportion[one] },
                                 { -.14f * u::m, .12f * proportion[one] },
                                 { {}, .32f * proportion[one] },
                                 { .12f * u::m, .075f * proportion[one] },
                                 { .38f * u::m, {} } };
      constexpr radians_t turn = 2.0f * std::numbers::pi_v<float> * u::rad;
      const int segments =
        std::clamp (int (std::ceil (4.f * meters_value (r))), 72, 240);
      const auto slice = [&] (radians_t angle) {
        const auto dx = libm::cos (angle), dz = libm::sin (angle);
        std::array<position_t, std::size (profile)> row;
        for (std::size_t j = 0; j < row.size (); ++j) {
          const auto radius = std::max (meters_t {}, r + profile[j].offset);
          const auto at = o + plan_displacement (radius * dx, radius * dz);
          // The terrain field runs under the asphalt and bridge decks.
          // Follow the same surface the walker stands on across the verge.
          row[j] = ground.on_ground (at, .08f * u::m);
        }
        return row;
      };
      const auto first = slice (radians_t {});
      auto before = first;
      const auto fade = strength.numerical_value_in (one) *
                        scan_ease ((r / (1.3f * u::m)) * proportion[one])
                          .numerical_value_in (one);
      for (int i = 1; i <= segments; ++i) {
        const auto after = i == segments ? first : slice (turn * i / segments);
        const auto put = [&] (const auto& row, std::size_t j) {
          dl.color (k_scan_ink, profile[j].light * fade);
          dl.vertex (row[j]);
        };
        for (std::size_t j = 1; j < after.size (); ++j) {
          put (before, j - 1);
          put (before, j);
          put (after, j);
          put (before, j - 1);
          put (after, j);
          put (after, j - 1);
        }
        before = after;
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
                      const WorldGround& ground,
                      const MushroomPatch& mushrooms) {
    m_tags.clear ();
    if (!m_scan.showing (now))
      return;
    m_scan.refresh (mushrooms);
    m_dl.clear (m_scan.origin ());
    draw_scan_glow (m_dl, m_scan, now, eye, ground);
    r.draw_list (m_dl, 0);
  }

  bool place_scan_tag (ScanTag& tag,
                       points_t width,
                       points_t height,
                       std::span<const ScanTag> nearer,
                       std::span<const HudBox> reserved) {
    auto& box = tag.bounds;
    const auto overlaps = [] (const HudBox& a, const HudBox& b, points_t gap) {
      return a[0] < b[2] + gap && b[0] < a[2] + gap && a[1] < b[3] + gap &&
             b[1] < a[3] + gap;
    };
    const auto mark = [] (const Hud::Callout& b) -> HudBox {
      const auto r = .46f * b.em;
      return { b.x - r, b.y - r, b.x + r, b.y + r };
    };
    const auto lead = [] (const Hud::Callout& b) -> HudBox {
      const auto x = b.label[b.left ? 2 : 0];
      return { std::min (b.x, x),
               std::min (b.y, b.line_y),
               std::max (b.x, x),
               std::max (b.y, b.line_y) };
    };
    const auto dot = mark (box);
    for (const auto& hud : reserved)
      if (overlaps (hud, dot, 2.f * u::pt))
        return false;
    bool can_name = tag.named;
    tag.named = false;
    for (const auto& other : nearer) {
      if (other.bounds.contains (box.x, box.y, other.named) ||
          (other.named && overlaps (other.bounds.label, dot, 1.f * u::pt)))
        return false;
      if (other.named && overlaps (lead (other.bounds), dot, points_t {}))
        can_name = false;
    }
    if (!can_name)
      return true;

    const auto fits = [&] (const Hud::Callout& b) {
      constexpr auto edge = 5.f * u::pt;
      if (b.label[0] < edge || b.label[2] > width - edge || b.label[1] < edge ||
          b.label[3] > height - edge)
        return false;
      const auto line = lead (b);
      for (const auto& hud : reserved)
        if (overlaps (b.label, hud, edge) || overlaps (line, hud, points_t {}))
          return false;
      for (const auto& other : nearer) {
        const auto& a = other.bounds;
        if (overlaps (b.label, mark (a), edge) ||
            overlaps (line, mark (a), points_t {}))
          return false;
        if (other.named && (overlaps (a.label, b.label, .58f * b.em) ||
                            overlaps (a.label, line, 2.f * u::pt) ||
                            overlaps (lead (a), b.label, 2.f * u::pt)))
          return false;
      }
      return true;
    };

    // The diamond stays on the object. Try both sides of the short
    // leader, then above or below with a steeper line for narrow gaps.
    const auto opposite =
      box.y + (box.line_y < box.y ? 2.45f : -1.18f) * box.em;
    for (auto y : { box.line_y,
                    opposite,
                    box.y - 2.7f * box.em,
                    box.y + 3.2f * box.em }) {
      const auto steep = y != box.line_y && y != opposite;
      auto candidate = box;
      candidate.label[1] += y - box.line_y;
      candidate.label[3] += y - box.line_y;
      candidate.line_y = y;
      if (steep) {
        const auto shift = (box.left ? .84f : -.84f) * box.em;
        candidate.label[0] += shift;
        candidate.label[2] += shift;
      }
      for (int side = 0; side < 2; ++side) {
        if (fits (candidate)) {
          tag.named = true;
          box = candidate;
          return true;
        }
        candidate.left = !candidate.left;
        const auto start = candidate.label[0];
        candidate.label[0] = 2.f * box.x - candidate.label[2];
        candidate.label[2] = 2.f * box.x - start;
      }
    }
    return true;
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
                          const RoadSigns& signs,
                          const plan_extent_t& period) {
    m_tags.clear ();
    if (!hud.font () || !m_scan.showing (now))
      return;
    const pointing_detail::Lens lens (view.camera, r);
    const auto width = 2.f * lens.cx, height = 2.f * lens.cy;
    if (!(width > points_t {}) || !(height > points_t {}) ||
        !(lens.focal > points_t {}) ||
        !std::isfinite (points_value (lens.focal)))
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
    const auto offer = [&] (Subject item,
                            position_t at,
                            position_t mark,
                            DisplayColor ink,
                            proportion_t shown,
                            std::string name = {},
                            std::string extra = {}) {
      if (!(shown > .025f * proportion[one]))
        return;
      const auto anchor = lens.project (mark);
      if (!anchor)
        return;
      const auto [x, y] = *anchor;
      constexpr auto edge = 9.f * u::pt;
      if (!(x > edge && x < width - edge && y > edge && y < height - edge))
        return;
      const auto away = length (plan (at) - plan (walker));
      if (!std::isfinite (meters_value (away)))
        return;
      if (name.empty ())
        name = name_of (item);
      auto detail =
        extra + std::to_string (std::lround (meters_value (away))) + " m";
      const auto box = hud.callout (x, y, width, height, name, detail, false);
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
        const auto span = hammock_span_label (find.hammock) + " span  /  ";
        offer (find.hammock, find.at, mark, k_camp_ink, shown, {}, span);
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
    const auto timber = signs.timber ();
    for (std::size_t i = 0; i < timber.size (); ++i) {
      const auto foot = terrain::nearest_image (timber[i].foot, walker, period);
      const auto shown = m_scan.shown_at (foot, period, now);
      if (shown > proportion_t {}) {
        const Signpost sign { i };
        offer (sign, foot, anchor_of (foot, sign), k_camp_ink, shown);
      }
    }
    if (view.vehicles)
      for_each_machine (
        session.fleet (), [&] (Machine machine, const Drivable auto& body) {
          if ((machine == Machine::bike && session.can_drop_bike ()) ||
              (machine == Machine::jeep && session.jeep_in_pickup ()))
            return;
          const auto& kind = machine_kind (machine);
          const auto near = terrain::nearest_image (
            body.position (), view.camera.position, period);
          const auto at = terrain::nearest_image (
            body.point (kind.reach_from), view.camera.position, period);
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
    std::array<HudBox, 3> reserved {};
    std::size_t used = 0;
    if (hud.last_chart_view ())
      reserved[used++] = hud.chart_bounds (width, height);
    if (const auto prompt = hud.prompt_hit ())
      reserved[used++] = prompt->box;
    // A name can look like it belongs to the walker if it lies across
    // their coat. Leave the projected silhouette free to click.
    if (view.show_walker) {
      auto feet = lens.project (walker);
      auto head =
        lens.project (walker + scan_shift (along (k_up, 1.87f * u::m)));
      if (feet && head) {
        const auto half =
          std::max (6.f * u::pt, .19f * abs (head->second - feet->second));
        reserved[used++] = { std::min (head->first, feet->first) - half,
                             std::min (head->second, feet->second),
                             std::max (head->first, feet->first) + half,
                             std::max (head->second, feet->second) };
      }
    }
    const auto under = [&] (const ScanTag& tag, bool named) {
      return view.pointer && tag.bounds.contains (view.pointer->first,
                                                  view.pointer->second,
                                                  named);
    };
    std::size_t names = 0;
    for (auto& s : seen) {
      auto& tag = s.tag;
      tag.named = names < 5 || under (tag, false);
      if (!place_scan_tag (
            tag, width, height, m_tags, std::span (reserved).first (used)))
        continue;
      if (tag.named)
        ++names;
      hud.draw_callout (
        m_curves,
        m_text,
        tag.bounds,
        s.name,
        s.detail,
        { .ink = s.ink,
          .alpha = tag.named ? s.alpha : .73f * s.alpha,
          .named = tag.named,
          .hovered = s.alpha > .21f * opacity[one] && under (tag, tag.named),
          .pin = !view.pointer || hypot (view.pointer->first - tag.bounds.x,
                                         view.pointer->second - tag.bounds.y) >
                                    .49f * tag.bounds.em });
      if (s.alpha > .21f * opacity[one])
        m_tags.push_back (tag);
    }
    r.draw_hud_curves (m_curves);
    r.draw_hud_text (m_text);
    m_dl.clear ();
    r.draw_hud (m_dl);
  }
}
