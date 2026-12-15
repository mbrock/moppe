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

    // A closed polygon as Slug lines.
    render::OutlineContour
    scan_polygon (std::span<const render::OutlinePoint> at) {
      render::OutlineContour contour;
      for (std::size_t i = 0; i < at.size (); ++i)
        contour.push_back (
          render::outline_line (at[i], at[(i + 1) % at.size ()]));
      return contour;
    }

    render::OutlineContour scan_round (scale_factor_t radius, bool clockwise) {
      constexpr int sides = 40;
      constexpr radians_t turn = 2.0f * std::numbers::pi_v<float> * u::rad;
      std::vector<render::OutlinePoint> at;
      at.reserve (sides);
      for (int i = 0; i < sides; ++i) {
        const radians_t a = (clockwise ? -1.0f : 1.0f) * turn * i / sides;
        at.push_back ({ radius.numerical_value_in (one) * libm::cos (a),
                        radius.numerical_value_in (one) * libm::sin (a) });
      }
      return scan_polygon (at);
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
      finds.push_back (find);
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

  ScanMarks make_scan_marks (render::Renderer& renderer) {
    render::SlugAtlasBuilder builder;
    ScanMarks marks;
    {
      const render::OutlinePoint outer[] = {
        { 0, 1 }, { 1, 0 }, { 0, -1 }, { -1, 0 }
      };
      const render::OutlinePoint inner[] = {
        { 0, 0.62f }, { -0.62f, 0 }, { 0, -0.62f }, { 0.62f, 0 }
      };
      const render::OutlinePoint core[] = {
        { 0, 0.32f }, { 0.32f, 0 }, { 0, -0.32f }, { -0.32f, 0 }
      };
      const render::OutlineContour contours[] = { scan_polygon (outer),
                                                  scan_polygon (inner),
                                                  scan_polygon (core) };
      marks.diamond = builder.add (contours);
    }
    {
      const render::OutlineContour contours[] = {
        scan_round (1.0f * scale_factor[one], true),
        scan_round (0.74f * scale_factor[one], false),
      };
      marks.ring = builder.add (contours);
    }
    marks.set = renderer.create_glyph_set (builder.data ());
    return marks;
  }

  void draw_scan_labels (render::TextList& text,
                         const render::Font& font,
                         const ScanMarks& marks,
                         const Scan& scan,
                         play_time_t now,
                         const position_t& walker_at,
                         const ScanView& view) {
    if (!marks.set || !scan.showing (now) || !(view.width_pts > 0.0f * u::pt) ||
        !(view.height_pts > 0.0f * u::pt) ||
        !(view.tan_half_height > 0.0f * scale_factor[one]) ||
        !std::isfinite (view.width_pts.numerical_value_in (u::pt)) ||
        !std::isfinite (view.height_pts.numerical_value_in (u::pt)) ||
        !std::isfinite (view.tan_half_height.numerical_value_in (one)))
      return;
    // The finds in sight, nearest the walker first, with where each
    // falls on screen in points.
    struct Seen {
      const ScanFind* find;
      meters_t away;
      // Where it falls on screen, in points.
      points_t x, y;
    };
    std::vector<Seen> seen;
    const aspect_ratio_t aspect =
      (view.width_pts / std::max (view.height_pts, 1.0f * u::pt))
        .numerical_value_in (one) *
      aspect_ratio[one];
    for (const ScanFind& find : scan.finds ()) {
      if (scan.shown (find, now) <= 0.0f * proportion[one])
        continue;
      const displacement_t rel = scan_mark_point (find) - view.eye;
      const meters_t depth =
        quantity_cast<isq::length> (dot (rel, view.forward));
      if (!(depth >= 0.3f * u::m) || !std::isfinite (meters_value (depth)))
        continue;
      const scale_factor_t nx =
        (dot (rel, view.right) /
         (depth * view.tan_half_height.numerical_value_in (one) *
          aspect.numerical_value_in (one)))
          .numerical_value_in (one) *
        scale_factor[one];
      const scale_factor_t ny =
        (dot (rel, view.up) /
         (depth * view.tan_half_height.numerical_value_in (one)))
          .numerical_value_in (one) *
        scale_factor[one];
      if (!(std::fabs (nx.numerical_value_in (one)) <= 1.2f) ||
          !(std::fabs (ny.numerical_value_in (one)) <= 1.2f))
        continue;
      const plan_displacement_t away = plan (find.at) - plan (walker_at);
      const meters_t away_m = libm::hypot (x_of (away), z_of (away));
      if (!std::isfinite (meters_value (away_m)))
        continue;
      seen.push_back (
        { &find,
          away_m,
          (0.5f + 0.5f * nx.numerical_value_in (one)) * view.width_pts,
          (0.5f - 0.5f * ny.numerical_value_in (one)) * view.height_pts });
    }
    std::ranges::sort (seen, {}, &Seen::away);

    render::TextStyle title;
    title.size = 21.0f;
    render::TextStyle small;
    small.size = 14.0f;
    small.tracking = 0.04f;
    struct Box {
      points_t x0, y0, x1, y1;
    };
    std::vector<Box> named;
    constexpr int most_named = 7;

    for (const Seen& s : seen) {
      const ScanFind& find = *s.find;
      const proportion_t shown = scan.shown (find, now);
      const DisplayColor ink = scan_ink_of (find);
      const seconds_t since = scan.since_found (find, now);

      std::string name;
      std::string detail;
      char buffer[64];
      std::snprintf (buffer, sizeof buffer, "%.0f m", meters_value (s.away));
      const std::string distance = buffer;
      switch (find.kind) {
      case ScanFind::Kind::mushrooms:
      case ScanFind::Kind::poisonous:
        if (find.count > 1) {
          name =
            std::to_string (find.count) + " " + mushroom_plural (find.mushroom);
        } else {
          name = mushroom_name (find.mushroom);
          if (!name.empty ())
            name[0] = static_cast<char> (
              std::toupper (static_cast<unsigned char> (name[0])));
        }
        detail = find.kind == ScanFind::Kind::poisonous
                   ? "POISONOUS  \xC2\xB7  " + distance
                   : distance;
        break;
      case ScanFind::Kind::hammock: {
        const plan_displacement_t apart =
          plan (find.hammock.strap[1]) - plan (find.hammock.strap[0]);
        const meters_t span = libm::hypot (x_of (apart), z_of (apart));
        std::snprintf (buffer, sizeof buffer, "%.1f", meters_value (span));
        std::string metres = buffer;
        std::replace (metres.begin (), metres.end (), '.', ',');
        name = "Hammock";
        detail = metres + " m apart  \xC2\xB7  " + distance;
        break;
      }
      }

      // Named if it is among the nearest and its label covers none
      // already named.
      const points_t width = (24.0f + std::max (font.measure (name, title),
                                                font.measure (detail, small))) *
                             u::pt;
      const Box box { s.x - 14.0f * u::pt,
                      s.y - 22.0f * u::pt,
                      s.x + width,
                      s.y + 26.0f * u::pt };
      bool clear = static_cast<int> (named.size ()) < most_named;
      for (const Box& b : named)
        if (clear && box.x0 < b.x1 && b.x0 < box.x1 && box.y0 < b.y1 &&
            b.y0 < box.y1)
          clear = false;
      if (clear)
        named.push_back (box);

      // The mark lands from a little larger, as if it had just been
      // struck; a mark alone is smaller and dimmer.
      const scale_factor_t pop =
        (1.0f +
         0.6f *
           (1.0f - scan_ease (since, 0.35f * u::s).numerical_value_in (one))) *
        scale_factor[one];
      const std::size_t first = text.quads ().size ();
      const render::SlugGlyph& shape =
        find.kind == ScanFind::Kind::hammock ? marks.ring : marks.diamond;
      const points_t size =
        (clear ? 11.0f : 7.0f) * pop.numerical_value_in (one) * u::pt;
      for (const bool shade : { true, false }) {
        render::GlyphQuad quad {};
        quad.origin[3] = shade ? 5.0f : 1.0f;
        quad.axis_x[0] = size.numerical_value_in (u::pt);
        quad.axis_y[1] = -size.numerical_value_in (u::pt);
        quad.bounds[0] = shape.min_x;
        quad.bounds[1] = shape.min_y;
        quad.bounds[2] = shape.max_x;
        quad.bounds[3] = shape.max_y;
        quad.color[0] = shade ? 0.0f : ink.red;
        quad.color[1] = shade ? 0.0f : ink.green;
        quad.color[2] = shade ? 0.0f : ink.blue;
        quad.color[3] = (shade ? 0.4f : 1.0f) * (clear ? 1.0f : 0.7f) *
                        shown.numerical_value_in (one);
        quad.glyph[0] = shape.band_offset;
        quad.glyph[1] = shape.horizontal_bands;
        quad.glyph[2] = shape.vertical_bands;
        text.add (marks.set, quad);
      }

      if (clear) {
        // Its name over its distance, to the right, the lettering typing
        // itself in over a moment.
        const std::size_t typed = static_cast<std::size_t> (
          seconds_value (std::max (0.0f * u::s, since - 0.1f * u::s)) * 40.0f);
        const auto typing = [&] (const std::string& line,
                                 std::size_t start) -> std::string_view {
          if (typed <= start)
            return {};
          // Whole UTF-8 characters only.
          std::size_t n = std::min (line.size (), typed - start);
          while (n < line.size () &&
                 (static_cast<unsigned char> (line[n]) & 0xC0u) == 0x80u)
            ++n;
          return std::string_view (line).substr (0, n);
        };
        // A soft dark shadow under each line, so it reads over the sky.
        for (const bool shade : { true, false }) {
          render::TextStyle t = title, d = small;
          t.red = d.red = shade ? 0.0f : ink.red;
          t.green = d.green = shade ? 0.0f : ink.green;
          t.blue = d.blue = shade ? 0.0f : ink.blue;
          t.alpha = (shade ? 0.5f : 1.0f) * shown.numerical_value_in (one);
          d.alpha = (shade ? 0.5f : 0.85f) * shown.numerical_value_in (one);
          if (shade)
            t.softness = d.softness = 5.0f;
          font.draw (text, 20.0f, 3.0f, typing (name, 0), t);
          font.draw (text, 20.0f, 21.0f, typing (detail, name.size ()), d);
        }
      }
      text.stand (position_value (scan_mark_point (find)),
                  points_value (view.height_pts),
                  first);
    }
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
    m_scan.start (at, now, std::move (finds));
  }

  void Scanner::draw (render::Renderer& r,
                      const render::Font* font,
                      play_time_t now,
                      const ScanView& view,
                      const position_t& walker,
                      const GroundHeight& ground) {
    if (!m_scan.showing (now) || !font)
      return;
    if (!m_marks.set)
      m_marks = make_scan_marks (r);
    m_dl.clear ();
    draw_scan_glow (m_dl, m_scan, now, view.eye, ground);
    r.draw_list (m_dl, 0);
    m_text.clear ();
    draw_scan_labels (m_text, *font, m_marks, m_scan, now, walker, view);
    r.draw_world_labels (m_text);
  }
}
