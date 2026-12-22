#pragma once

#include <moppe/nhal/nhal.hh>
#include <moppe/render/renderer.hh>
#include <moppe/renderer/world/boulder_hull.hh>
#include <moppe/renderer/world/root_field.hh>
#include <moppe/renderer/world/tyre_grid.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  // A local index into sections and sculpted stone. A tiny foot can be
  // narrower than a ground texel. Each cell sees every candidate within
  // 60 cm of its edges, including corners in adjacent cells.
  inline Transient contact_grid (auto& arena,
                                 const render::FrameParams& frame,
                                 std::span<const LocalStone> stones = {},
                                 std::span<const RootField> roots = {},
                                 std::uint32_t* tyre_index = nullptr) {
    using ContactLane = std::array<float, 4>;
    constexpr int side = 24;
    constexpr meters_t pitch = 2.f * u::m;
    constexpr meters_t band = .6f * u::m;
    const auto visit =
      [&] (const position_t& centre, meters_t extent, auto emit) {
        const auto delta =
          quantity_cast<isq::displacement> (centre - frame.camera_pos);
        const auto pad = extent + band;
        const auto tile = [&] (meters_t d) {
          return int (std::floor ((d / pitch).numerical_value_in (one))) +
                 side / 2;
        };
        const int x0 = std::max (0, tile (x_of (delta) - pad));
        const int x1 = std::min (side - 1, tile (x_of (delta) + pad));
        const int z0 = std::max (0, tile (z_of (delta) - pad));
        const int z1 = std::min (side - 1, tile (z_of (delta) + pad));
        for (int z = z0; z <= z1; ++z)
          for (int x = x0; x <= x1; ++x)
            emit (z * side + x, delta);
      };

    std::array<std::uint32_t, side * side> cursor {};
    std::array<std::uint32_t, side * side> rock_count {};
    std::uint32_t count = 0;
    std::uint32_t fields = 0;
    const auto reserve = [&] (int cell, displacement_t) {
      ++cursor[cell];
      ++count;
    };
    const auto variants = roots.size () / render::forest_species_count;
    const auto root_of = [&] (const render::GroundContact& c) {
      if (variants && c.tree && c.radius > meters_t {}) {
        const auto i =
          std::size_t (c.tree->species) * variants + c.tree->seed % variants;
        if (i < roots.size () && !roots[i].rows.empty ())
          return i;
      }
      return roots.size ();
    };
    const auto reach = [&] (const render::GroundContact& c, std::size_t i) {
      return i < roots.size ()
               ? c.radius * roots[i].reach.numerical_value_in (one)
               : c.radius + c.half_length;
    };
    std::vector<std::uint32_t> tables (roots.size ());
    if (frame.contact_view != render::ContactView::off) {
      for (const auto& c : frame.contacts) {
        const auto i = root_of (c);
        const auto before = count;
        visit (c.at, reach (c, i), reserve);
        if (count != before && i < roots.size () && !tables[i]) {
          fields += std::uint32_t (roots[i].rows.size ());
          tables[i] = 1;
        }
      }
      for (const auto& s : stones)
        if (s.field && s.coverage > proportion_t {}) {
          visit (s.instance.centre,
                 s.field->bound,
                 [&] (int cell, displacement_t d) {
                   reserve (cell, d);
                   ++rock_count[cell];
                 });
          fields +=
            std::uint32_t (s.field->rows.size () + s.field->mirror.size ());
        }
    }
    // One write-only slice. Shared root and cube tables follow the cell spans.
    std::uint32_t start = 1 + side * side;
    // The last entries of each span are 3-D stones. A reflected ray
    // reads only these. All use one table of triangle indices.
    const auto topology =
      std::ranges::any_of (rock_count, [] (auto n) { return n != 0; })
        ? start + 2 * count
        : 0u;
    if (topology)
      fields += BoulderField::patches;
    const auto tail = count ? start + 2 * count + fields : 1u;
    const auto tyres =
      tyre_grid (frame.tyre_marks, plan (frame.camera_pos), tail);
    if (tyre_index)
      *tyre_index = tyres.empty () ? 0u : tail;
    const auto slice =
      arena.allocate ((tail + tyres.size ()) * sizeof (ContactLane));
    if (!tyres.empty ())
      std::memcpy (static_cast<std::byte*> (slice.data) +
                     sizeof (ContactLane) * tail,
                   tyres.data (),
                   sizeof (ContactLane) * tyres.size ());
    if (!count) {
      // A meadow can have GPU-scattered chips with no big rock,
      // root or building in reach. Keep the inspection flag available
      // while side == 0 still suppresses all cell reads.
      const ContactLane empty { frame.contact_view == render::ContactView::field
                                  ? float (render::ContactView::field)
                                  : 0.f,
                                0.f,
                                0.f,
                                0.f };
      std::memcpy (slice.data, &empty, sizeof empty);
      return slice;
    }
    const auto put = [&] (std::uint32_t i, const ContactLane& value) {
      auto* out = static_cast<std::byte*> (slice.data);
      std::memcpy (
        out + sizeof (ContactLane) * i, &value, sizeof (ContactLane));
    };
    put (0,
         { float (frame.contact_view),
           float (side),
           1.f / meters_value (pitch),
           meters_value (band) });
    for (unsigned i = 0; i < cursor.size (); ++i) {
      const auto n = cursor[i];
      put (
        1 + i,
        { float (start), float (n), float (topology), float (rock_count[i]) });
      cursor[i] = start;
      start += 2 * n;
    }
    const auto append = [&] (std::span<const ContactLane> rows) {
      auto* out = static_cast<std::byte*> (slice.data);
      std::memcpy (
        out + sizeof (ContactLane) * start, rows.data (), rows.size_bytes ());
      start += std::uint32_t (rows.size ());
    };
    if (topology)
      append (BoulderField::reflection_patches ());
    for (std::size_t i = 0; i < roots.size (); ++i) {
      if (!tables[i])
        continue;
      tables[i] = start;
      append (roots[i].rows);
    }
    for (const auto& c : frame.contacts) {
      const auto i = root_of (c);
      visit (c.at, reach (c, i), [&] (int cell, displacement_t delta) {
        const auto d = displacement_value (delta);
        const auto a = direction_value (c.along);
        put (cursor[cell]++,
             { d[0], d[2], meters_value (c.radius), float (c.kind) });
        // A negative half-length denotes a shared root plate. Its
        // magnitude is the absolute offset in float4 rows.
        if (i < roots.size ())
          put (cursor[cell]++,
               { a[0],
                 a[2],
                 -float (tables[i]),
                 roots[i].extent.numerical_value_in (one) });
        else
          put (cursor[cell]++,
               { a[0], a[2], meters_value (c.half_length), d[1] });
      });
    }
    for (const auto& s : stones) {
      if (!s.field || s.coverage <= proportion_t {})
        continue;
      const auto& f = *s.field;
      append (f.mirror);
      // Kind 4 selects a sculpted volume. Keep its absolute
      // lane index, resolution, coverage and vertical offset in row two.
      visit (s.instance.centre, f.bound, [&] (int cell, displacement_t delta) {
        const auto d = displacement_value (delta);
        put (cursor[cell]++, { d[0], d[2], meters_value (f.bound), 4.f });
        put (cursor[cell]++,
             { float (start),
               float (f.side),
               s.coverage.numerical_value_in (one),
               d[1] });
      });
      append (f.rows);
    }
    return slice;
  }
}
