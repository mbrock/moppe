#include <moppe/renderer/world/tread_tiles.hh>

#include <tests/test.hh>

#include <algorithm>
#include <bitset>
#include <limits>
#include <vector>

namespace moppe::nhal::world::tread_test {
  constexpr unsigned columns = 29;
  constexpr int ticks = 1 << (TreadTiles::levels - 1);
  constexpr auto pitch = 80000.f * u::m / 16384.f;

  TreadTiles::Page path (meters_t a, meters_t b, unsigned rows) {
    return { .rows = rows,
             .columns = columns,
             .from = plan_position (meters_t {}, a),
             .to = plan_position (meters_t {}, b),
             .elevation_a = 100.f * u::m,
             .elevation_b = 100.f * u::m,
             .half_width = 1.f * u::m,
             .shoulder = .3f * u::m,
             .path = true,
             .paved = false };
  }

  struct Knot {
    int x, y;
  };

  // Mirror tile-tick in tread-tiles.lisp on a common integer lattice.
  // Compare exact shared knots, including the collapsed parent edges.
  struct Tile {
    int n = 0, across = 0, along = 0;
    unsigned ends = 0;

    int tick (int i, int j, int pair) const {
      const auto step = j == 0 ? pair % 128 : j == n ? pair / 128 : 1;
      return ((i + step / 2) / step) * step * ticks / n;
    }

    Knot node (int x, int y) const {
      return { tick (x, y, across), tick (y, x, along) };
    }

    auto edge (int pair, int j) const {
      std::bitset<ticks + 1> nodes;
      for (int i = 0; i <= n; ++i)
        nodes.set (tick (i, j, pair));
      return nodes;
    }
  };

  std::vector<Tile> decode (const TreadTiles& tiles,
                            unsigned ribbon_quads,
                            unsigned side = 0,
                            unsigned stride_width = columns) {
    std::vector<Tile> result (tiles.size ());
    unsigned cost = 0;
    for (bool field : { false, true }) {
      unsigned count = 0;
      const auto stride = field ? side : stride_width;
      for (unsigned level = 0; level < TreadTiles::levels; ++level) {
        const auto n = 1 << level;
        for (const auto& words : tiles.batches (field)[level]) {
          const auto origin = unsigned (words[0]);
          auto& tile = result.at (origin);
          const auto ends = unsigned (words[1] * 4.f) % 4;
          MOPPE_CHECK (!tile.n && origin + stride + 1 < result.size ());
          MOPPE_CHECK (words[1] == float (stride) + .25f * float (ends));
          MOPPE_CHECK (!field || !ends);
          tile = { n, int (words[2]), int (words[3]), ends };
          for (auto pair : { tile.across, tile.along })
            for (auto step : { pair % 128, pair / 128 })
              MOPPE_CHECK (step > 0 && n % step == 0);
          cost += (n + 1) * (n + 1);
          ++count;
        }
      }
      const auto field_quads = side ? (side - 1) * (side - 1) : 0;
      MOPPE_CHECK (count == (field ? field_quads : ribbon_quads));
    }
    MOPPE_CHECK (cost == tiles.cost () && cost <= TreadTiles::vertices);
    return result;
  }

  void match (const Tile& a, const Tile& b, int Tile::* axis) {
    const auto nodes = a.edge (a.*axis, a.n);
    MOPPE_CHECK (nodes == b.edge (b.*axis, 0));
    MOPPE_CHECK (nodes.count () == unsigned (std::min (a.n, b.n) + 1));
  }

  void check_strip (const Tile& t) {
    const auto area = [] (Knot a, Knot b, Knot c) {
      return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    };
    int sum = 0;
    for (int y = 0; y < t.n; ++y)
      for (int x = 0; x < t.n; ++x) {
        const auto a = t.node (x, y), b = t.node (x + 1, y);
        const auto c = t.node (x, y + 1), d = t.node (x + 1, y + 1);
        // The triangle strip runs along the b-c diagonal. A collapsed
        // edge may yield zero area, but must never reverse the winding.
        const auto first = area (a, b, c), second = area (d, c, b);
        MOPPE_CHECK (first >= 0 && second >= 0);
        if (x + y + 1 == t.n)
          MOPPE_CHECK (b.x + b.y == ticks && c.x + c.y == ticks);
        sum += first + second;
      }
    MOPPE_CHECK (sum == 2 * ticks * ticks);
  }

  MOPPE_TEST (ribbon_lod_keeps_close_and_long_bends_dense) {
    const auto along = [] (float length, float nearest, float lens = 250.f) {
      return TreadTiles::ribbon_lod (
        length * u::m, nearest * u::m, lens * u::px);
    };
    // At 25 m a half-metre interval projects to five pixels.
    MOPPE_CHECK (along (4, 25) == 2);
    MOPPE_CHECK (along (5, 25) == 1);
    MOPPE_CHECK (along (9, 25) == 0);
    MOPPE_CHECK (along (4, 25, 500) == 1);
    MOPPE_CHECK (along (4, 10) == 0);
    MOPPE_CHECK (along (1, -3) == 0);
    MOPPE_CHECK (along (1, 25, 0) == 0);
    MOPPE_CHECK (along (20, 200) == 0);
  }

  MOPPE_TEST (tread_tiles_match_edges_through_unequal_survey_rows) {
    TreadTiles tiles;
    auto a = path (-2.f * u::m, meters_t {}, 17);
    auto b = path (meters_t {}, 20.f * u::m, 33);
    a.segment = 0;
    a.starts_run = true;
    b.segment = 1;
    const auto eye = at_height (b.from, 102.f * u::m);
    // The bucket walk can encounter the second page first.
    MOPPE_CHECK (tiles.add (b, eye, false));
    MOPPE_CHECK (tiles.add (a, eye, false));
    tiles.finish ();
    const auto rows = a.rows + b.rows - 2;
    const auto grid = decode (tiles, rows * (columns - 1));
    const auto origin = [&] (unsigned r) {
      return (r < a.rows - 1 ? b.rows + r : r - (a.rows - 1)) * columns;
    };
    const Tile coarse { 1, 129, 129 };
    bool transition = false;
    for (unsigned r = 0; r < rows; ++r)
      for (unsigned c = 0; c + 1 < columns; ++c) {
        const auto i = origin (r) + c;
        const auto& here = grid.at (i);
        const auto& above = r ? grid.at (origin (r - 1) + c) : coarse;
        MOPPE_CHECK (here.n > 0);
        MOPPE_CHECK (here.ends == (!r ? 1u : r + 1 == rows ? 2u : 0u));
        check_strip (here);
        match (above, here, &Tile::across);
        match (c ? grid.at (i - 1) : coarse, here, &Tile::along);
        if (r + 1 == rows)
          match (here, coarse, &Tile::across);
        if (c + 2 == columns)
          match (here, coarse, &Tile::along);
        if (r == a.rows - 1 && here.n != above.n)
          transition = true;
      }
    MOPPE_CHECK (transition);
  }

  MOPPE_TEST (tread_tiles_taper_only_unpaired_survey_ends) {
    auto a = path (-2.f * u::m, meters_t {}, 2);
    auto b = path (meters_t {}, 2.f * u::m, 2);
    auto fork = b;
    fork.to = plan_position (2.f * u::m, 2.f * u::m);
    fork.starts_run = true;
    fork.segment = 90;
    a.segment = 40;
    b.segment = 41;
    const auto eye = at_height (b.from, 101.f * u::m);
    // Wrapped end positions can differ by one float step at 80 km.
    b.from = plan_position (meters_t {}, .0078125f * u::m);
    const Tile coarse { 1, 129, 129 };
    for (bool restart : { false, true }) {
      TreadTiles tiles;
      b.starts_run = restart;
      MOPPE_CHECK (tiles.add (fork, eye, true));
      MOPPE_CHECK (tiles.add (a, eye, true));
      MOPPE_CHECK (tiles.add (b, eye, true));
      tiles.finish ();
      const auto grid = decode (tiles, 3 * (columns - 1));
      for (unsigned c = 0; c + 1 < columns; ++c) {
        const auto& spur = grid.at (c);
        const auto& in = grid.at (c + 2 * columns);
        const auto& out = grid.at (c + 4 * columns);
        MOPPE_CHECK (spur.ends == 3);
        match (coarse, spur, &Tile::across);
        match (spur, coarse, &Tile::across);
        MOPPE_CHECK (in.ends == (restart ? 3u : 1u));
        MOPPE_CHECK (out.ends == (restart ? 3u : 2u));
        if (restart) {
          match (in, coarse, &Tile::across);
          match (coarse, out, &Tile::across);
        } else
          match (in, out, &Tile::across);
      }
    }
  }

  MOPPE_TEST (tread_tiles_only_reside_near_the_eye_and_clear_each_frame) {
    TreadTiles tiles;
    const auto page = path (meters_t {}, 4.f * u::m, 17);
    const auto eye = at_height (page.from, 101.f * u::m);
    MOPPE_CHECK (!tiles.add (path ({}, {}, 17), eye, true));
    MOPPE_CHECK (!tiles.add (path (40.f * u::m, 45.f * u::m, 17), eye, true));
    MOPPE_CHECK (!tiles.add (page, at_height (page.from, 125.f * u::m), true));
    MOPPE_CHECK (!tiles.size () && !tiles.cost ());
    MOPPE_CHECK (tiles.add (page, eye, true));
    tiles.finish ();
    const auto quads = (page.rows - 1) * (columns - 1);
    MOPPE_CHECK (tiles.cost () > 4 * quads);
    tiles.clear ();
    MOPPE_CHECK (!tiles.size () && !tiles.cost ());
    for (const auto& batch : tiles.batches ())
      MOPPE_CHECK (batch.empty ());
    MOPPE_CHECK (tiles.add (page, at_height (page.from, 111.f * u::m), true));
    tiles.finish ();
    MOPPE_CHECK (tiles.batches ()[0].size () == quads);
    MOPPE_CHECK (tiles.cost () == 4 * quads);
  }

  MOPPE_TEST (tread_tiles_keep_the_bank_but_spend_detail_ahead) {
    const core::PlanFrustum view (
      Mat4::perspective_reversed (70 * u::deg, 1, .10f, 45000));
    TreadTiles full, seen;
    const auto lane = path (-4.f * u::m, 4.f * u::m, 33);
    const auto eye = position (Vec3 (0, 101, 0));
    MOPPE_CHECK (full.add (lane, eye, false));
    MOPPE_CHECK (seen.add (lane, eye, false, &view));
    MOPPE_CHECK (seen.size () == full.size ());
    MOPPE_CHECK (seen.cost () < full.cost ());
    seen.finish ();
    const auto grid = decode (seen, 32 * (columns - 1));
    const auto middle = columns / 2;
    MOPPE_CHECK (grid.at (9 * columns + middle).n > 2);
    MOPPE_CHECK (grid.at (23 * columns + middle).n <= 2);
    for (unsigned r = 0; r < 32; ++r)
      for (unsigned c = 0; c + 1 < columns; ++c) {
        const auto i = r * columns + c;
        const auto& t = grid.at (i);
        check_strip (t);
        if (r)
          match (grid.at (i - columns), t, &Tile::across);
        if (c)
          match (grid.at (i - 1), t, &Tile::along);
      }
  }

  MOPPE_TEST (tread_tiles_field_groups_share_the_parent_lattice) {
    // Match field-survey-compute for tiny previews through the 160 km
    // map. Every 8 by 8 group reads only parents written before its
    // barrier. The last partial group includes the window perimeter.
    for (const auto pitch :
         { .1f, .22f, .41f, .73f, 1.22f, 2.44f, 4.8828125f, 9.765625f }) {
      TreadTiles tiles;
      const auto step = pitch * u::m;
      const auto w =
        tiles.field (plan_position (-step, 8.f * step), step, false);
      MOPPE_CHECK (w.has_value ());
      const unsigned split = w->split;
      MOPPE_CHECK (float (split) * w->step == step);
      MOPPE_CHECK ((w->side - 1) % split == 0);
      if (split == 1)
        continue;
      const unsigned span = std::max (2u, 1 + 8 / split);
      MOPPE_CHECK (span * span <= 64);
      for (unsigned x = 0; x < w->side; ++x) {
        const auto first = (x / 8) * 8 / split;
        const auto cell = x / split - first;
        MOPPE_CHECK (cell + 1 < span);
        const auto f = float (x) / split - float (first);
        MOPPE_CHECK (f - float (cell) == float (x % split) / split);
      }
    }
  }

  MOPPE_TEST (tread_tiles_field_window_follows_the_parent_lattice) {
    TreadTiles tiles;
    const auto page = path (-2.f * u::m, 4.f * u::m, 17);
    const auto eye = plan_position (.49f * pitch, -.49f * pitch);
    MOPPE_CHECK (tiles.add (page, at_height (eye, 101.f * u::m), true));
    const auto base = tiles.size ();
    MOPPE_CHECK (tiles.cost () < TreadTiles::vertices);
    const auto w = tiles.field (eye, pitch, true);
    MOPPE_CHECK (w.has_value ());
    MOPPE_CHECK (w->side == 65 && w->step == pitch / 16.f);
    MOPPE_CHECK (w->radius == 2.f * pitch);
    MOPPE_CHECK (w->origin == plan_position (-w->radius, -w->radius));
    MOPPE_CHECK (float (w->side - 1) * w->step == 2.f * w->radius);
    const auto shift = plan_displacement (pitch, -pitch);
    const auto count = tiles.size (), cost = tiles.cost ();
    MOPPE_CHECK (count == base + w->side * w->side);
    MOPPE_CHECK (cost > TreadTiles::vertices);
    MOPPE_CHECK (!tiles.field (eye + shift, pitch, false));
    MOPPE_CHECK (tiles.size () == count && tiles.cost () == cost);
    tiles.finish ();
    const auto grid = decode (tiles, (page.rows - 1) * (columns - 1), w->side);
    const Tile coarse { 1, 129, 129 };
    for (unsigned r = 0; r + 1 < w->side; ++r)
      for (unsigned c = 0; c + 1 < w->side; ++c) {
        const auto i = base + r * w->side + c;
        const auto& here = grid.at (i);
        MOPPE_CHECK (here.n > 0);
        check_strip (here);
        match (r ? grid.at (i - w->side) : coarse, here, &Tile::across);
        match (c ? grid.at (i - 1) : coarse, here, &Tile::along);
        if (r + 2 == w->side)
          match (here, coarse, &Tile::across);
        if (c + 2 == w->side)
          match (here, coarse, &Tile::along);
      }

    tiles.clear ();
    for (const auto& batch : tiles.batches (true))
      MOPPE_CHECK (batch.empty ());
    const auto next = plan_position (.51f * pitch, -.51f * pitch);
    const auto moved = tiles.field (next, pitch, false);
    MOPPE_CHECK (moved && moved->origin == w->origin + shift);
    MOPPE_CHECK (tiles.size () == w->side * w->side);
  }

  MOPPE_TEST (tread_tiles_reject_invalid_grids_before_charging_budget) {
    TreadTiles tiles;
    auto page = path (meters_t {}, 4.f * u::m, 17);
    const auto eye = at_height (page.from, 101.f * u::m);
    for (auto width : { 0u, 13u, 28u, std::numeric_limits<unsigned>::max () }) {
      page.columns = width;
      MOPPE_CHECK (!tiles.add (page, eye, false));
    }
    page.columns = columns;
    page.rows = std::numeric_limits<unsigned>::max ();
    MOPPE_CHECK (!tiles.add (page, eye, false));
    const auto bad = std::numeric_limits<float>::quiet_NaN () * u::m;
    MOPPE_CHECK (!tiles.field (plan (eye), bad, false));
    MOPPE_CHECK (!tiles.field (plan_position (bad, pitch), pitch, false));
    MOPPE_CHECK (!tiles.field (plan (eye), meters_t {}, false));
    MOPPE_CHECK (!tiles.field (plan (eye), .099f * u::m, false));
    MOPPE_CHECK (!tiles.size () && !tiles.cost ());
    // At the smallest supported pitch the eye can be halfway between
    // parent nodes, still outside the fade at every window edge.
    const auto step = .1f * u::m;
    const auto corner = plan_position (.5f * step, -.5f * step);
    const auto w = tiles.field (corner, step, false);
    MOPPE_CHECK (w && w->side == 97 && w->step == step);
    MOPPE_CHECK (w->radius - .5f * step >= 4.75f * u::m);
  }

  MOPPE_TEST (tread_tiles_keep_the_paved_bevel_and_fund_both_shoulders) {
    constexpr unsigned width = 53;
    auto road = path (-8.f * u::m, 8.f * u::m, 33);
    road.columns = width;
    road.half_width = 4.f * u::m;
    road.shoulder = .93f * u::m;
    road.path = false;
    road.paved = true;
    const auto count = (width - 1) * (road.rows - 1);
    // The survey runs north, with its first columns to the west.
    for (const int side : { -1, 1 }) {
      const auto eye = position (Vec3 (4.f * side, 100.71f, 0));
      TreadTiles tiles;
      MOPPE_CHECK (tiles.add (road, eye, false));
      tiles.finish (730);
      const auto grid = decode (tiles, count, 0, width);
      const auto at = [&] (unsigned c) -> const Tile& {
        return grid.at (16 * width + (side < 0 ? c : width - 2 - c));
      };
      // Three batter intervals, four of gravel, the bevel itself,
      // two to the painted line, then bitumen.
      MOPPE_CHECK (at (7).n >= 8);
      MOPPE_CHECK (at (7).n > at (11).n);
      MOPPE_CHECK (at (7).n > at (44).n);
      MOPPE_CHECK (at (6).n > at (2).n);
      MOPPE_CHECK (at (9).n > at (12).n);
      for (unsigned r = 0; r + 1 < road.rows; ++r)
        for (unsigned c = 0; c + 1 < width; ++c) {
          const auto i = r * width + c;
          if (c)
            match (grid[i - 1], grid[i], &Tile::along);
          if (r)
            match (grid[i - width], grid[i], &Tile::across);
        }
      // A second road too narrow for the bevel must leave every
      // previously admitted quad intact.
      const auto before = tiles.cost ();
      auto invalid = road;
      invalid.shoulder = .054f * u::m;
      MOPPE_CHECK (!tiles.add (invalid, eye, true));
      MOPPE_CHECK (tiles.cost () == before);
    }
  }

  MOPPE_TEST (tread_tiles_resolution_scales_only_the_extra_detail) {
    const auto bank = path (-2.f * u::m, 4.f * u::m, 33);
    const auto eye = position (Vec3 (0, 100.6f, 0));
    const auto quads = (columns - 1) * (bank.rows - 1);
    unsigned last = 0;
    for (unsigned pixels : { 384u, 730u, 1460u, 4096u }) {
      TreadTiles tiles;
      MOPPE_CHECK (tiles.add (bank, eye, true));
      tiles.finish (pixels);
      const auto h = std::min (2048u, pixels);
      MOPPE_CHECK (tiles.cost () <= 4 * quads + h * h / 20u);
      MOPPE_CHECK (tiles.cost () > last);
      last = tiles.cost ();
      const auto grid = decode (tiles, quads);
      for (unsigned i = 0; i < columns; ++i)
        for (unsigned r = 0; r + 1 < bank.rows; ++r) {
          const auto index = r * columns + i;
          const auto& here = grid.at (index);
          if (i + 1 == columns)
            continue;
          if (i)
            match (grid[index - 1], here, &Tile::along);
          if (r)
            match (grid[index - columns], here, &Tile::across);
        }
    }
  }

  MOPPE_TEST (tread_tiles_spend_the_budget_by_scale_in_either_order) {
    const auto near = path (-3.f * u::m, 4.f * u::m, 33);
    const auto far = path (1.f * u::m, 10.f * u::m, 33);
    const auto eye = position (Vec3 (0, 100.6f, 0));
    const auto nodes = columns * near.rows;
    const auto quads = (columns - 1) * (near.rows - 1);
    const auto fit = [&] (const auto& a, const auto& b) {
      TreadTiles tiles;
      MOPPE_CHECK (tiles.add (a, eye, true));
      MOPPE_CHECK (tiles.add (b, eye, true));
      MOPPE_CHECK (tiles.cost () > TreadTiles::vertices);
      tiles.finish ();
      MOPPE_CHECK (tiles.cost () > TreadTiles::vertices * 8 / 10);
      return decode (tiles, 2 * quads);
    };
    const auto a = fit (near, far);
    const auto b = fit (far, near);
    for (unsigned i = 0; i < nodes; ++i) {
      MOPPE_CHECK (a[i].n == b[i + nodes].n);
      MOPPE_CHECK (a[i + nodes].n == b[i].n);
    }
    const auto col = columns / 2;
    MOPPE_CHECK (a[14 * columns + col].n > a[nodes + col].n);
  }

  MOPPE_TEST (tread_tiles_budget_preserves_each_admitted_parent_quad) {
    TreadTiles tiles;
    const auto page = path (meters_t {}, 20.f * u::m, 33);
    const auto eye = at_height (page.from, 101.f * u::m);
    const auto controls = page.rows * columns;
    const auto pages = TreadTiles::controls / controls;
    for (unsigned i = 0; i < pages; ++i) {
      const auto shift = 2.f * u::m * float (i) / float (pages);
      MOPPE_CHECK (
        tiles.add (path (shift, shift + 20.f * u::m, page.rows), eye, true));
    }
    const auto requested = tiles.cost ();
    MOPPE_CHECK (requested > TreadTiles::vertices);
    MOPPE_CHECK (
      !tiles.add (path (-1.f * u::m, 18.f * u::m, page.rows), eye, true));
    MOPPE_CHECK (!tiles.field (plan (eye), pitch, true));
    MOPPE_CHECK (tiles.size () == pages * controls &&
                 tiles.cost () == requested);
    tiles.finish ();
    tiles.finish ();
    const auto quads = pages * (page.rows - 1) * (columns - 1);
    const auto grid = decode (tiles, quads);
    MOPPE_CHECK (tiles.cost () < requested && tiles.cost () > 4 * quads);
    for (unsigned i = 0; i < grid.size (); ++i) {
      const bool quad =
        i % columns + 1 < columns && (i / columns) % page.rows + 1 < page.rows;
      MOPPE_CHECK ((grid[i].n != 0) == quad);
    }
  }
}
