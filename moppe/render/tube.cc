#include <moppe/render/tube.hh>

#include <moppe/render/draw.hh>
#include <moppe/spatial/geometry.hh>

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <stdexcept>

namespace moppe::render {
  namespace {
    constexpr int max_sides = 32;

    // The pair of rings swaps roles after each link. Build both sets of
    // corners once, with outward winding. Indices never grow with the path.
    struct Rim {
      struct Sample {
        scale_factor_t cosine, sine;
      };
      std::array<Sample, max_sides> samples;
      std::array<std::array<std::uint16_t, 6 * max_sides>, 2> corners;

      void set (int sides) {
        for (int j = 0; j < sides; ++j) {
          const radians_t t = PI2 * j / sides * u::rad;
          samples[j] = { moppe::cos (t) * scale_factor[one],
                         moppe::sin (t) * scale_factor[one] };
          for (int ring : { 0, 1 }) {
            const int a = ring * sides + j;
            const int b = ring * sides + (j + 1) % sides;
            const int flip = (1 - 2 * ring) * sides;
            auto at = j * 6;
            for (int k : { a, b, b + flip, a, b + flip, a + flip })
              corners[ring][at++] = static_cast<std::uint16_t> (k);
          }
        }
      }
    };

    // Pots, taps and branches repeat a small set of regular polygons.
    // Share their circle samples, including the two strip windings.
    const Rim& polygon (int sides) {
      struct Table {
        std::array<Rim, max_sides + 1> rims;
        Table () {
          for (int n = 3; n <= max_sides; ++n)
            rims[n].set (n);
        }
      };
      static const Table table;
      return table.rims[sides];
    }
  }

  void tube (DrawList& dl, position_t from, position_t to, Tube shape) {
    const displacement_t delta = to - from;
    const auto length = delta.magnitude ();
    if (shape.sides < 3 || !(length >= .000001f * u::m) ||
        !std::isfinite (meters_value (length)))
      return;

    const direction_t axis = direction_of (delta);
    const auto& d = direction_value (axis);
    auto side = cross (d, Vec3 (0, 1, 0));
    if (length2 (side) < 1e-6f)
      side = cross (d, Vec3 (1, 0, 0));
    const auto u_axis = normalized (side);
    const auto v_axis = cross (d, u_axis);
    const auto slope = scalar_value ((shape.start - shape.end) / length);
    const Rim* circle =
      shape.sides <= max_sides ? &polygon (shape.sides) : nullptr;
    const auto radial = [&] (int i) {
      // Close the seam exactly, even on a large radius.
      if (i == shape.sides)
        return unit_direction (u_axis);
      if (circle) {
        const auto& s = circle->samples[i];
        return unit_direction (u_axis * s.cosine.numerical_value_in (one) +
                               v_axis * s.sine.numerical_value_in (one));
      }
      const radians_t t = PI2 * i / shape.sides * u::rad;
      return unit_direction (u_axis * moppe::cos (t) + v_axis * moppe::sin (t));
    };
    const auto normal = [&] (const direction_t& r) {
      return shape.start == shape.end
               ? r
               : unit_direction (normalized (direction_value (r) + d * slope));
    };
    const auto cap =
      [&] (position_t a0, position_t a1, position_t b0, position_t b1) {
        if (shape.caps == Caps::start || shape.caps == Caps::both) {
          dl.normal (-axis);
          dl.vertex (from);
          dl.vertex (a1);
          dl.vertex (a0);
        }
        if (shape.caps == Caps::end || shape.caps == Caps::both) {
          dl.normal (axis);
          dl.vertex (to);
          dl.vertex (b0);
          dl.vertex (b1);
        }
      };

    const auto first = unit_direction (u_axis);
    auto n0 = normal (first);
    auto a0 = spatial::moved (from, first, shape.start);
    auto b0 = spatial::moved (to, first, shape.end);
    for (int i = 0; i < shape.sides; ++i) {
      const auto next = radial (i + 1);
      const auto n1 = normal (next);
      const auto a1 = spatial::moved (from, next, shape.start);
      const auto b1 = spatial::moved (to, next, shape.end);
      dl.normal (n0);
      dl.vertex (a0);
      dl.normal (n1);
      dl.vertex (a1);
      dl.vertex (b1);
      dl.normal (n0);
      dl.vertex (a0);
      dl.normal (n1);
      dl.vertex (b1);
      dl.normal (n0);
      dl.vertex (b0);
      if (!shape.end_grain)
        cap (a0, a1, b0, b1);
      n0 = n1;
      a0 = a1;
      b0 = b1;
    }
    if (!shape.end_grain || shape.caps == Caps::none)
      return;
    dl.color (*shape.end_grain);
    for (int i = 0; i < shape.sides; ++i) {
      const auto next = radial (i + 1);
      const auto a1 = spatial::moved (from, next, shape.start);
      const auto b1 = spatial::moved (to, next, shape.end);
      cap (a0, a1, b0, b1);
      a0 = a1;
      b0 = b1;
    }
  }

  void tube (
    DrawList& dl, position_t from, position_t to, meters_t radius, int sides) {
    tube (dl, from, to, { radius, radius, sides });
  }

  void tube (DrawList& dl,
             displacement_t from,
             displacement_t to,
             meters_t radius,
             int sides) {
    tube (dl,
          position_t {} + as_move (from),
          position_t {} + as_move (to),
          radius,
          sides);
  }

  void cord (DrawList& dl,
             Cord shape,
             std::size_t count,
             nxt::function_ref<displacement_t (std::size_t)> point) {
    if (count < 2)
      return;
    const int sides = shape.sides;
    if (sides < 3 || sides > max_sides)
      throw std::invalid_argument ("a cord needs 3 to 32 sides");

    const auto& rim = polygon (sides);
    const auto writer = dl.vertex_writer ();
    const auto body = writer.attributes.color;
    const auto stripe = shape.stripe ? PackedRgba8 (shape.stripe->red,
                                                    shape.stripe->green,
                                                    shape.stripe->blue)
                                     : body;
    std::array<Vertex, 2 * max_sides> rings;
    auto axis = Vec3 (0, 1, 0);
    auto first = Vec3 (0, 0, 1);
    auto current = point (0);
    auto before = current;
    for (std::size_t i = 0; i < count; ++i) {
      const auto after = i + 1 < count ? point (i + 1) : current;
      const auto direction = after - before;
      if (direction.magnitude () > .0001f * u::m)
        axis = normalized (displacement_value (direction));
      auto projected = first - axis * dot (first, axis);
      if (length2 (projected) < 1e-5f)
        projected = cross (
          axis, std::abs (axis[0]) > .8f ? Vec3 (0, 1, 0) : Vec3 (1, 0, 0));
      first = normalized (projected);
      const auto second = cross (axis, first);
      const auto slice = i % 2;
      for (int j = 0; j < sides; ++j) {
        const auto& s = rim.samples[j];
        const auto n =
          unit_direction (first * s.cosine.numerical_value_in (one) +
                          second * s.sine.numerical_value_in (one));
        rings[slice * sides + j] = writer.pack (
          current + along (n, shape.radius), n, j == 0 ? stripe : body);
      }
      if (i)
        dl.append_triangles (
          rings, std::span (rim.corners[1 - slice]).first (sides * 6));
      before = current;
      current = after;
    }
  }
}
