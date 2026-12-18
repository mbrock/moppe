#include <moppe/game/camp.hh>

#include <moppe/game/camp_tube.hh>
#include <moppe/game/figure.hh>
#include <moppe/game/fishing.hh>
#include <moppe/game/hens.hh>
#include <moppe/game/sprites.hh>
#include <moppe/game/walker_render.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/ground_contact.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

namespace moppe::game {
  // Named, not anonymous: the game builds as one unit, where another
  // file's helpers of the same name would collide.
  namespace camp_parts {
    constexpr radians_t tau = 6.2831853f * u::rad;
    constexpr radians_t pi = 3.14159265f * u::rad;
    const direction_t world_up = unit_direction (Vec3 (0, 1, 0));
    constexpr proportion_t whole = 1.0f * proportion[one];
    using span_coordinate_t = quantity<span_coordinate[one], float>;

    // A loaded hammock's lowest point sits this far above the higher of
    // its trees' roots, and sags by this much of its span; empty it hangs
    // shallower. Its cloth takes the middle of the span and lines the rest.
    constexpr meters_t seat_height = 0.60f * u::m;
    constexpr proportion_t loaded_sag = 0.20f * proportion[one];
    constexpr proportion_t empty_sag = 0.12f * proportion[one];
    constexpr proportion_t cloth_from = 0.15f * proportion[one];
    constexpr proportion_t cloth_to = 0.85f * proportion[one];

    // What a tree must be to carry a strap, and how level its roots must
    // be with its partner's.
    constexpr meters_t least_height = 5.0f * u::m;
    constexpr meters_t least_girth = 0.07f * u::m;
    constexpr meters_t most_girth = 0.6f * u::m;
    constexpr meters_t root_span = hammock_most_span + 2.0f * most_girth;
    constexpr meters_t most_step = 0.7f * u::m;
    constexpr meters_t highest_strap = 2.5f * u::m;
    // Its branches must start above the strap and the head of whoever
    // sits up in the hammock; and a tree that is mostly crown -- a spruce
    // -- hangs its boughs wide and low, so it must be bare much higher.
    constexpr meters_t least_clear = 2.4f * u::m;
    constexpr meters_t least_clear_under_deep_crown = 4.5f * u::m;
    constexpr proportion_t deep_crown = 0.6f * proportion[one];
    // Nothing else may stand this near the line between them.
    constexpr meters_t clear_way = 0.55f * u::m;

    const direction_t east = unit_direction (Vec3 (1, 0, 0));
    const direction_t north = unit_direction (Vec3 (0, 0, 1));

    displacement_t flat (displacement_t v) {
      v.numerical_value_ref_in (u::m)[1] = 0.0f;
      return v;
    }

    template <typename Q>
    Q mix (Q a, Q b, proportion_t t) {
      return a + (b - a) * t.numerical_value_in (one);
    }

    // A length, a share, or an offset scaled by shares, which leave it
    // what it was (docs/typed-quantities.md).
    template <Quantity Q>
    meters_t as_length (const Q& q) {
      return quantity_cast<isq::length> (q);
    }
    template <Quantity Q>
    proportion_t as_share (const Q& q) {
      return quantity_cast<proportion> (q);
    }
    template <Quantity Q>
    displacement_t as_offset (const Q& q) {
      return quantity_cast<isq::displacement> (q);
    }
    // What moves a place by an offset, or by a way times a length.
    template <Quantity Q>
    auto shift (const Q& d) {
      return quantity_cast<isq::position_vector> (d);
    }

    // The dot product of two offsets, as an area.
    square_meters_t dot_m2 (const displacement_t& a, const displacement_t& b) {
      return dot (displacement_value (a), displacement_value (b)) * u::m2;
    }

    // How far a straight offset reaches.
    meters_t length_of (const displacement_t& d) {
      return length (displacement_value (d)) * u::m;
    }

    // A place's east-west lane, and its height.
    meters_t east_of (const position_t& p) {
      return position_value (p)[0] * u::m;
    }
    meters_t height_of (const position_t& p) {
      return position_value (p)[1] * u::m;
    }

    // Halfway between two places.
    position_t halfway (const position_t& a, const position_t& b) {
      return position ((position_value (a) + position_value (b)) * 0.5f);
    }

    // The way `v` points; it must have some length.
    template <Quantity Q>
    direction_t unit_of (const Q& v) {
      return unit_direction (normalized (v.numerical_value_ref_in (Q::unit)));
    }

    // `v` with its part along `way` taken out.
    template <Quantity Q>
    Q square_off (const Q& v, const direction_t& way) {
      const Vec3& raw = v.numerical_value_ref_in (Q::unit);
      return Q (raw - direction_value (way) * dot (raw, direction_value (way)),
                Q::reference);
    }

    // The level way round the up axis `a` turns from east toward south.
    direction_t compass (radians_t a) {
      return unit_direction (Vec3 (libm::cos (a), 0.0f, libm::sin (a)));
    }

    // Take the short arc in yaw, even arriving facing exactly into
    // the hammock. A linear blend of opposing headings would flip.
    direction_t turn (direction_t a, direction_t b, proportion_t t) {
      const auto v = direction_value (a);
      const auto w = direction_value (b);
      const auto angle =
        std::atan2 (v[0] * w[2] - v[2] * w[0], dot (v, w)) * u::rad;
      return compass (std::atan2 (v[2], v[0]) * u::rad +
                      angle * t.numerical_value_in (one));
    }

    // The hung hammock's geometry: a parabola between the two points where
    // its lines leave the bark, swung about the line between them, with
    // the cloth spread across it and gathered to a point at each end.
    struct Shape {
      position_t hang[2];
      displacement_t run;
      direction_t down, side, up;
      meters_t sag = 0.0f * u::m;
      meters_t half_width = 0.0f * u::m;
      meters_t gather {};
      meters_t lift = 0.0f * u::m;

      // A point on the sagging centre line, 0 at the foot's tree to 1 at
      // the head's, and the line's direction there, headward.
      position_t centre (proportion_t t) const {
        return hang[0] + shift (run * t.numerical_value_in (one)) +
               shift (down * as_length (4.0f * sag * t * (whole - t)));
      }
      direction_t tangent (proportion_t t) const {
        return unit_of (
          run + as_offset (down * as_length (4.0f * sag * (whole - 2.0f * t))));
      }
      // The way a body lying at `t` faces: square to the line, upward.
      direction_t normal (proportion_t t) const {
        return unit_of (square_off (up, tangent (t)));
      }
      // The cloth: `lengthwise` along it from foot to head, `across` from
      // -1 to 1 across its half width. Its edges run
      // straighter than its middle, so they rise.
      position_t cloth (proportion_t lengthwise,
                        span_coordinate_t across_at) const {
        const float across = across_at.numerical_value_in (one);
        const proportion_t t =
          cloth_from + as_share ((cloth_to - cloth_from) * lengthwise);
        const proportion_t bell =
          libm::sin (pi * lengthwise.numerical_value_in (one)) *
          proportion[one];
        const auto width = half_width - as_length (gather * bell * bell);
        return centre (t) +
               shift (side *
                      (width *
                       std::pow (std::max (bell.numerical_value_in (one), 0.0f),
                                 0.55f) *
                       across)) +
               shift (up * as_length (lift * bell * across * across));
      }
    };

    Shape
    shape_of (const HammockSite& site, proportion_t load, radians_t swing) {
      Shape s;
      const direction_t along = hammock_along (site);
      s.hang[0] = site.strap[0] + shift (along * site.girth[0]);
      s.hang[1] = site.strap[1] - shift (along * site.girth[1]);
      s.run = s.hang[1] - s.hang[0];
      meters_t span = length_of (s.run);
      if (span < 0.05f * u::m) {
        span = 0.05f * u::m;
        s.run = moppe::along (along, span);
      }
      const direction_t axis = direction_of (s.run);
      const direction_t up = unit_of (square_off (world_up, axis));
      const direction_t side = quantity_cast<direction> (cross (axis, up));
      s.down = side * libm::sin (swing) - up * libm::cos (swing);
      s.up = -s.down;
      s.side = side * libm::cos (swing) + up * libm::sin (swing);
      // Weight reaches the bed as the hips settle. The hem folds down
      // under the thighs, then cups the legs once both boots are in.
      const auto seated =
        band (.14f * proportion[one], .48f * proportion[one], load);
      const auto in =
        band (.59f * proportion[one], .92f * proportion[one], load);
      const auto weight = .82f * seated + .18f * in;
      s.sag = as_length (span * mix (empty_sag, loaded_sag, weight));
      s.half_width = mix (.394f * u::m, .553f * u::m, weight);
      // Draw the edge back under the hips while the calves hang outside.
      // Gather the middle more than the ends to keep the pillow supported.
      s.gather =
        as_length ((s.half_width - .245f * u::m) *
                   band (.08f * proportion[one], .34f * proportion[one], load) *
                   band (.9f * proportion[one], .65f * proportion[one], load));
      s.lift = mix (mix (.147f * u::m, .045f * u::m, seated), .317f * u::m, in);
      return s;
    }

    bool finite_position (const position_t& p) {
      return std::isfinite (position_value (p)[0]) &&
             std::isfinite (position_value (p)[1]) &&
             std::isfinite (position_value (p)[2]);
    }

    bool finite_trunk (const mov::Trunk& trunk) {
      return finite_position (trunk.root) &&
             std::isfinite (meters_value (trunk.height)) &&
             std::isfinite (meters_value (trunk.radius)) &&
             std::isfinite (meters_value (trunk.clear));
    }

    bool same_tree (const mov::Trunk& a, const mov::Trunk& b) {
      return position_value (a.root)[0] == position_value (b.root)[0] &&
             position_value (a.root)[2] == position_value (b.root)[2];
    }

    bool carries (const mov::Trunk& trunk) {
      const meters_t height = trunk.height;
      const meters_t radius = trunk.radius;
      const meters_t clear = trunk.clear;
      if (height < least_height || radius < least_girth || radius > most_girth)
        return false;
      const bool deep = height - clear > deep_crown * height;
      return clear >= (deep ? least_clear_under_deep_crown : least_clear);
    }

    // Whether a hammock hangs between `a` and `b`, with `others` the trees
    // that might stand in its way; fills `site` if so.
    bool fits (const mov::Trunk& a,
               const mov::Trunk& b,
               std::span<const mov::Trunk> others,
               const terrain::ElevationField& ground,
               HammockSite& site) {
      if (!carries (a) || !carries (b))
        return false;
      const displacement_t between = flat (b.root - a.root);
      const meters_t apart = length_of (between);
      const meters_t span = apart - a.radius - b.radius;
      if (span < hammock_least_span || span > hammock_most_span)
        return false;
      if (abs (height_of (a.root) - height_of (b.root)) > most_step)
        return false;
      const meters_t top = std::max (height_of (a.root), height_of (b.root));
      const meters_t strap = top + seat_height + as_length (loaded_sag * span);
      if (strap - std::min (height_of (a.root), height_of (b.root)) >
          highest_strap)
        return false;
      const direction_t along = unit_direction (displacement_value (between) *
                                                (1.0f / meters_value (apart)));
      // The ground must not rise into the cloth.
      for (int i = 1; i < 6; ++i) {
        const position_t at = a.root + shift (between * (i / 6.0f));
        if (ground (plan (at)) >
            terrain::surface_elevation_point (top + 0.2f * u::m))
          return false;
      }
      for (const mov::Trunk& other : others) {
        if (same_tree (other, a) || same_tree (other, b) ||
            other.height < 0.8f * u::m)
          continue;
        const displacement_t to = flat (other.root - a.root);
        const meters_t reach = as_length (dot (to, along));
        if (reach < 0.0f * u::m || reach > apart)
          continue;
        const meters_t off = length_of (to - as_offset (along * reach));
        if (off < clear_way + other.radius)
          return false;
      }
      // The head lies toward the higher root, looking out over the feet.
      const bool swap = height_of (a.root) > height_of (b.root);
      const mov::Trunk& foot = swap ? b : a;
      const mov::Trunk& head = swap ? a : b;
      // Each strap goes round its trunk where the trunk, leaning as it
      // does, passes the strap's height; a trunk is a little slimmer there
      // than at its foot.
      const auto up_trunk = [strap] (const mov::Trunk& trunk) {
        return trunk.root +
               shift (
                 trunk.axis *
                 ((strap - height_of (trunk.root)) /
                  std::max (0.5f, float (direction_value (trunk.axis)[1]))));
      };
      site.strap[0] = up_trunk (foot);
      site.strap[1] = up_trunk (head);
      site.girth[0] = 0.9f * foot.radius;
      site.girth[1] = 0.9f * head.radius;
      return true;
    }

    // A round bar from `a` to `b`, as triangles.
    void tube (render::DrawList& dl,
               const position_t& a,
               const position_t& b,
               meters_t radius,
               int sides) {
      const displacement_t delta (b - a);
      if (sides <= 0 || length_of (delta) < 1e-6f * u::m)
        return;
      const direction_t axis = direction_of (delta);
      const auto level = cross (axis, world_up);
      const direction_t rim_x = length2 (level.numerical_value_in (one)) < 1e-6f
                                  ? unit_of (cross (axis, east))
                                  : unit_of (level);
      const direction_t rim_y = quantity_cast<direction> (cross (axis, rim_x));
      const auto put = [&] (const position_t& p, const direction_t& n) {
        dl.normal (n);
        dl.vertex (p + shift (n * radius));
      };
      for (int i = 0; i < sides; ++i) {
        const radians_t t0 = tau * i / sides;
        const radians_t t1 = tau * (i + 1) / sides;
        const direction_t n0 = rim_x * libm::cos (t0) + rim_y * libm::sin (t0);
        const direction_t n1 = rim_x * libm::cos (t1) + rim_y * libm::sin (t1);
        put (a, n0);
        put (b, n0);
        put (b, n1);
        put (a, n0);
        put (b, n1);
        put (a, n1);
        // The ends, closed.
        dl.normal (-axis);
        dl.vertex (a);
        dl.vertex (a + shift (n1 * radius));
        dl.vertex (a + shift (n0 * radius));
        dl.normal (axis);
        dl.vertex (b);
        dl.vertex (b + shift (n0 * radius));
        dl.vertex (b + shift (n1 * radius));
      }
    }

    // A soft sprite facing the camera, stretched along `axis`; seen end-on
    // it rounds out.
    void flame_sprite (render::DrawList& dl,
                       const position_t& camera,
                       const position_t& centre,
                       const direction_t& axis,
                       meters_t half_length,
                       meters_t half_width,
                       DisplayColor colour,
                       proportion_t alpha) {
      const displacement_t to_cam = camera - centre;
      if (dot_m2 (to_cam, to_cam) < 1e-8f * u::m2)
        return;
      const direction_t view = unit_of (to_cam);
      const auto level = cross (axis, view);
      const direction_t fallback =
        std::fabs (direction_value (view)[0]) < 0.9f ? east : north;
      const direction_t side = length2 (level.numerical_value_in (one)) < 1e-8f
                                 ? unit_of (cross (fallback, view))
                                 : unit_of (level);
      const direction_t up = quantity_cast<direction> (cross (view, side));
      const proportion_t end_on =
        std::fabs (dot (axis, view).numerical_value_in (one)) * proportion[one];
      const meters_t along =
        half_length + as_length ((half_width - half_length) * end_on * end_on);
      const auto l = shift (up * along);
      const auto b = shift (side * half_width);
      dl.color (colour, alpha);
      dl.uv (0, 0);
      dl.vertex (centre - l - b);
      dl.uv (1, 0);
      dl.vertex (centre - l + b);
      dl.uv (1, 1);
      dl.vertex (centre + l + b);
      dl.uv (0, 1);
      dl.vertex (centre + l - b);
    }
  }

  position_t hammock_middle (const HammockSite& site) {
    using namespace camp_parts;
    return halfway (site.strap[0], site.strap[1]);
  }

  direction_t hammock_along (const HammockSite& site) {
    using namespace camp_parts;
    const displacement_t between = flat (site.strap[1] - site.strap[0]);
    return dot_m2 (between, between) > 1e-6f * u::m2 ? unit_of (between)
                                                     : north;
  }

  direction_t hammock_across (const HammockSite& site) {
    using namespace camp_parts;
    return quantity_cast<direction> (cross (hammock_along (site), world_up));
  }

  meters_t hammock_distance (const HammockSite& site, const position_t& feet) {
    using namespace camp_parts;
    if (!finite_position (feet) || !finite_position (site.strap[0]) ||
        !finite_position (site.strap[1]))
      return std::numeric_limits<float>::infinity () * u::m;
    const displacement_t between = flat (site.strap[1] - site.strap[0]);
    const square_meters_t apart2 =
      std::max (dot_m2 (between, between), 1e-6f * u::m2);
    const displacement_t to = flat (feet - site.strap[0]);
    const proportion_t t = std::clamp<proportion_t> (
      dot_m2 (to, between) / apart2, 0.0f * proportion[one], whole);
    return length_of (to - as_offset (between * t));
  }

  proportion_t hammock_load (const Camp& camp, play_time_t now) {
    using namespace camp_parts;
    // Sitting on a bench must not pull the hiker back to a hammock
    // left hanging elsewhere.
    if (camp.place_rest.kind != PlaceRest::Kind::none)
      return {};
    return rest_transfer (camp,
                          seconds_between (now, camp.rest_time),
                          (camp.resting ? 2.92f : 1.95f) * u::s);
  }

  std::vector<HammockTie>
  hammock_partners (std::span<const mov::Trunk> trunks,
                    std::uint32_t first,
                    const terrain::ElevationField& ground) {
    using namespace camp_parts;
    std::vector<HammockTie> partners;
    const auto a = std::ranges::find (trunks, first, &mov::Trunk::tree_index);
    if (first == mov::Trunk::no_tree || a == trunks.end () ||
        !finite_trunk (*a) || !carries (*a))
      return partners;
    for (const auto& b : trunks) {
      if (b.tree_index == mov::Trunk::no_tree || b.tree_index == first ||
          !finite_trunk (b))
        continue;
      HammockSite site;
      if (fits (*a, b, trunks, ground, site)) {
        const int end = height_of (a->root) > height_of (b.root) ? 0 : 1;
        partners.push_back ({ b, site, end });
      }
    }
    return partners;
  }

  bool same_hammock_trees (const HammockSite& a, const HammockSite& b) {
    const auto matches = [&] (int i, int j) {
      return (a.strap[i] - b.strap[j]).magnitude () < .12f * u::m &&
             abs (a.girth[i] - b.girth[j]) < .02f * u::m;
    };
    return (matches (0, 0) && matches (1, 1)) ||
           (matches (0, 1) && matches (1, 0));
  }

  std::optional<HammockSite>
  hammock_site_at (std::span<const mov::Trunk> trunks,
                   const position_t& feet,
                   const terrain::ElevationField& ground,
                   const HammockSite* requested) {
    using namespace camp_parts;
    std::optional<HammockSite> best;
    meters_t best_score = std::numeric_limits<float>::infinity () * u::m;
    for (std::size_t i = 0; i < trunks.size (); ++i)
      for (std::size_t j = i + 1; j < trunks.size (); ++j) {
        const mov::Trunk& a = trunks[i];
        const mov::Trunk& b = trunks[j];
        const displacement_t between = flat (b.root - a.root);
        const square_meters_t apart2 = dot_m2 (between, between);
        if (apart2 < 1.0f * u::m2 || apart2 > root_span * root_span)
          continue;
        // Standing between them: along the middle of the line, and near it.
        const displacement_t to = flat (feet - a.root);
        const proportion_t t = dot_m2 (to, between) / apart2;
        if (t < 0.12f * proportion[one] || t > 0.88f * proportion[one])
          continue;
        const meters_t off = length_of (to - as_offset (between * t));
        if (off > 1.5f * u::m)
          continue;
        HammockSite site;
        if (!fits (a, b, trunks, ground, site) ||
            (requested && !same_hammock_trees (site, *requested)))
          continue;
        const meters_t score =
          off +
          0.5f *
            std::fabs ((t - 0.5f * proportion[one]).numerical_value_in (one)) *
            sqrt (apart2);
        if (score < best_score) {
          best_score = score;
          best = site;
        }
      }
    return best;
  }

  std::optional<HammockSite>
  nearest_hammock_site (std::span<const mov::Trunk> trunks,
                        const position_t& near,
                        const terrain::ElevationField& ground,
                        meters_t shade) {
    using namespace camp_parts;
    if (!finite_position (near))
      return std::nullopt;
    // Sorted along x, a tree's possible partners are its neighbours in the
    // order.
    std::vector<mov::Trunk> sorted;
    sorted.reserve (trunks.size ());
    for (const mov::Trunk& trunk : trunks)
      if (finite_trunk (trunk))
        sorted.push_back (trunk);
    std::ranges::sort (sorted, [] (const mov::Trunk& a, const mov::Trunk& b) {
      return east_of (a.root) < east_of (b.root);
    });
    constexpr meters_t window = root_span;
    // The crown standing over a place: each tree round it by the depth of
    // its crown over its distance, found by a walk through the order from
    // where the place's x falls.
    const auto overhead = [&] (const position_t& middle) {
      scale_factor_t crown = 0.0f * scale_factor[one];
      const auto from = std::ranges::lower_bound (
        sorted, east_of (middle) - open_sky, {}, [] (const mov::Trunk& trunk) {
          return east_of (trunk.root);
        });
      for (auto trunk = from;
           trunk != sorted.end () &&
           east_of (trunk->root) <= east_of (middle) + open_sky;
           ++trunk)
        if (const meters_t away = length_of (flat (trunk->root - middle));
            trunk->height > 3.0f * u::m && away < open_sky)
          crown += quantity_cast<scale_factor> ((trunk->height - trunk->clear) /
                                                (away + 2.0f * u::m));
      return crown;
    };
    std::optional<HammockSite> best;
    meters_t best_distance = std::numeric_limits<float>::infinity () * u::m;
    std::size_t first = 0;
    for (std::size_t i = 0; i < sorted.size (); ++i) {
      const mov::Trunk& a = sorted[i];
      if (!carries (a))
        continue;
      while (east_of (sorted[first].root) < east_of (a.root) - window)
        ++first;
      std::size_t last = i;
      while (last + 1 < sorted.size () &&
             east_of (sorted[last + 1].root) <= east_of (a.root) + window)
        ++last;
      const std::span<const mov::Trunk> around (sorted.data () + first,
                                                last - first + 1);
      for (std::size_t j = i + 1; j <= last; ++j) {
        const mov::Trunk& b = sorted[j];
        const position_t middle = halfway (a.root, b.root);
        meters_t distance = length_of (flat (middle - near));
        if (distance >= best_distance)
          continue;
        HammockSite site;
        if (!fits (a, b, around, ground, site))
          continue;
        if (shade > 0.0f * u::m)
          distance += as_length (shade * overhead (middle));
        if (distance >= best_distance)
          continue;
        best_distance = distance;
        best = site;
      }
    }
    return best;
  }

  std::vector<HammockSite>
  hammock_sites_near (std::span<const mov::Trunk> trunks,
                      const position_t& near,
                      meters_t within,
                      const terrain::ElevationField& ground) {
    using namespace camp_parts;
    if (!finite_position (near) || !(within >= 0.0f * u::m))
      return {};
    std::vector<mov::Trunk> sorted;
    sorted.reserve (trunks.size ());
    for (const mov::Trunk& trunk : trunks)
      if (finite_trunk (trunk))
        sorted.push_back (trunk);
    std::ranges::sort (sorted, [] (const mov::Trunk& a, const mov::Trunk& b) {
      return east_of (a.root) < east_of (b.root);
    });
    constexpr meters_t window = root_span;
    struct Found {
      meters_t distance;
      std::size_t a, b;
      HammockSite site;
    };
    std::vector<Found> found;
    std::size_t first = 0;
    for (std::size_t i = 0; i < sorted.size (); ++i) {
      const mov::Trunk& a = sorted[i];
      if (!carries (a))
        continue;
      while (east_of (sorted[first].root) < east_of (a.root) - window)
        ++first;
      std::size_t last = i;
      while (last + 1 < sorted.size () &&
             east_of (sorted[last + 1].root) <= east_of (a.root) + window)
        ++last;
      const std::span<const mov::Trunk> around (sorted.data () + first,
                                                last - first + 1);
      for (std::size_t j = i + 1; j <= last; ++j) {
        const position_t middle = halfway (a.root, sorted[j].root);
        const meters_t distance = length_of (flat (middle - near));
        HammockSite site;
        if (distance > within || !fits (a, sorted[j], around, ground, site))
          continue;
        found.push_back ({ distance, i, j, site });
      }
    }
    std::ranges::sort (found, {}, &Found::distance);
    std::vector<bool> used (sorted.size ());
    std::vector<HammockSite> sites;
    for (const Found& f : found) {
      if (used[f.a] || used[f.b])
        continue;
      used[f.a] = used[f.b] = true;
      sites.push_back (f.site);
    }
    return sites;
  }

  HammockOutline hammock_outline (const HammockSite& site) {
    using namespace camp_parts;
    const auto shape = shape_of (site, {}, {});
    HammockOutline outline { { shape.hang[0], shape.hang[1] } };
    for (std::size_t i = 0; i < outline.cloth.size (); ++i) {
      const auto t = float (i) / (outline.cloth.size () - 1) * proportion[one];
      for (int j = 0; j < 3; ++j)
        outline.cloth[i][j] = shape.cloth (t, (j - 1.f) * span_coordinate[one]);
    }
    return outline;
  }

  void draw_hammock (render::DrawList& dl,
                     const HammockSite& world,
                     proportion_t load,
                     radians_t swing) {
    using namespace camp_parts;
    const auto mid = hammock_middle (world);
    const auto detail = (mid - dl.origin ()).magnitude () < 29.f * u::m;
    // Keep the gathered ends and fine piping in a frame at the bed.
    dl.push ();
    dl.translate (mid);
    auto site = world;
    for (auto& end : site.strap)
      end -= mid.delta_from_zero ();
    const Shape s = shape_of (site, load, swing);
    render::DrawState both_sides;
    both_sides.cull = false;
    dl.state (both_sides);
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);

    // The long warp stripes narrow into the whippings. Use extra
    // columns at the selvage, where the canvas folds under tension.
    constexpr auto rust = DisplayColor (.730f, .294f, .158f);
    constexpr auto red = DisplayColor (.655f, .222f, .121f);
    constexpr auto wine = DisplayColor (.414f, .123f, .086f);
    constexpr auto cream = DisplayColor (.966f, .854f, .623f);
    constexpr auto gold = DisplayColor (.944f, .593f, .201f);
    constexpr auto pine = DisplayColor (.079f, .271f, .264f);
    constexpr auto hem = DisplayColor (.061f, .156f, .156f);
    constexpr auto rope = DisplayColor (.789f, .687f, .472f);
    constexpr auto bronze = DisplayColor (.845f, .521f, .206f);
    constexpr int rows = 32, columns = 36;
    constexpr std::array widths { 0.f,   .086f, .168f, .251f, .318f,
                                  .376f, .441f, .498f, .558f, .585f,
                                  .631f, .655f, .723f, .772f, .849f,
                                  .884f, .932f, .969f, 1.f };
    constexpr std::array stripe { rust, rust, rust, rust,  red,  red,
                                  wine, red,  gold, cream, red,  pine,
                                  pine, pine, gold, cream, pine, hem };
    auto cloth = stripe;
    if (site.weave != HammockSite::Weave::striped) {
      const auto purple = DisplayColor (.368f, .061f, .166f);
      const auto citron = DisplayColor (.996f, .727f, .152f);
      const bool dark = site.weave == HammockSite::Weave::merlot;
      cloth.fill (dark ? purple : citron);
      for (const int lane : { 2, 8, 11, 12, 16 })
        cloth[lane] = dark ? DisplayColor (.556f, .114f, .235f) : gold;
      cloth[9] = cloth[15] = dark ? rust : cream;
      cloth[17] = dark ? hem : wine;
    }
    static_assert (widths.size () == columns / 2 + 1 &&
                   stripe.size () == columns / 2);
    const int along = detail ? rows : 12;
    const int across = detail ? columns : 10;
    dl.material (0.f, .86f, .04f);
    position_t grid[rows + 1][columns + 1];
    for (int i = 0; i <= along; ++i) {
      const auto lengthwise = static_cast<float> (i) / along;
      const auto bell = std::max (0.f, libm::sin (pi * lengthwise));
      const auto fold = .009f + .038f * (1.f - bell);
      for (int j = 0; j <= across; ++j) {
        const auto half = j - across / 2;
        const auto x = detail
                         ? widths[std::abs (half)] * (half < 0 ? -1.f : 1.f)
                         : 2.f * j / across - 1.f;
        const auto ripple =
          libm::sin ((x * 33.f + 1.47f * bell) * u::rad) +
          .47f * libm::sin ((x * 16.f - 8.3f * lengthwise) * u::rad);
        const auto fullness = .245f + .755f * x * x;
        const auto height = fold * fullness * ripple * std::sqrt (bell) * u::m;
        grid[i][j] =
          s.cloth (lengthwise * proportion[one], x * span_coordinate[one]) +
          shift (moppe::along (s.up, height));
      }
    }
    direction_t normals[rows + 1][columns + 1];
    for (int i = 0; i <= along; ++i)
      for (int j = 0; j <= across; ++j) {
        const displacement_t du =
          grid[std::min (i + 1, along)][j] - grid[std::max (i - 1, 0)][j];
        const displacement_t dv =
          grid[i][std::min (j + 1, across)] - grid[i][std::max (j - 1, 0)];
        const auto square = cross (du, dv);
        if (length2 (square.numerical_value_in (u::m2)) < 1e-10f) {
          normals[i][j] = s.up;
        } else {
          const direction_t n = unit_of (square);
          normals[i][j] =
            dot (n, s.up).numerical_value_in (one) < 0.0f ? -n : n;
        }
      }
    for (int j = 0; j < across; ++j) {
      const int lane = j < across / 2 ? across / 2 - 1 - j : j - across / 2;
      dl.color (detail      ? cloth[lane]
                : lane == 4 ? pine
                : lane == 3 ? cream
                            : cloth[0]);
      for (int i = 0; i < along; ++i) {
        const auto put = [&] (int a, int b) {
          dl.normal (normals[a][b]);
          dl.vertex (grid[a][b]);
        };
        put (i, j);
        put (i + 1, j);
        put (i + 1, j + 1);
        put (i, j);
        put (i + 1, j + 1);
        put (i, j + 1);
      }
    }

    if (detail) {
      // Rolled edges support the cloth. Tighten them to the two eyes.
      dl.color (gold);
      for (int j : { 0, across })
        for (int i = 0; i < along; ++i)
          tube (dl, grid[i][j], grid[i + 1][j], .006f * u::m, 5);
    }

    // A small travel pillow. A softly tufted top, a boxed edge sewn
    // into the canvas and two bands of ticking on the short ends.
    const auto span = std::max (.25f * u::m, length_of (s.run));
    const auto rest =
      .46f * proportion[one] +
      std::min (.263f * proportion[one], as_share (.722f * u::m / span));
    const auto centre = s.centre (rest);
    const auto normal = s.normal (rest);
    const auto axis = s.tangent (rest);
    constexpr int stitches = 12;
    const auto pillow_point = [&] (int i, int j) {
      const auto x = 2.f * i / stitches - 1.f;
      const auto y = 2.f * j / stitches - 1.f;
      const auto loft = std::max (.0f, (1.f - x * x) * (1.f - y * y));
      const auto crown = .035f + .052f * std::sqrt (loft) -
                         .019f * load.numerical_value_in (one) * loft * loft +
                         .039f * y * y;
      return centre +
             shift (
               moppe::along (axis, .147f * x * (1.f - .19f * y * y) * u::m) +
               moppe::along (s.side, .231f * y * (1.f - .074f * x * x) * u::m) +
               moppe::along (normal, crown * u::m));
    };
    const int stride = detail ? 1 : 3;
    for (int j = 0; j < stitches; j += stride) {
      const auto tint = j == 1 || j == 10  ? gold
                        : j == 2 || j == 9 ? pine
                                           : cream;
      for (int i = 0; i < stitches; i += stride) {
        const auto put = [&] (int a, int b, bool bottom) {
          const auto x = (2.f * a / stitches - 1.f);
          const auto y = (2.f * b / stitches - 1.f);
          dl.color (bottom ? wine : tint);
          dl.normal (unit_of (normal * (bottom ? -1.f : 1.f) +
                              axis * (.54f * x) + s.side * (.32f * y)));
          dl.vertex (
            pillow_point (a, b) -
            shift (moppe::along (normal, bottom ? .031f * u::m : meters_t {})));
        };
        put (i, j, false);
        put (i + stride, j, false);
        put (i + stride, j + stride, false);
        put (i, j, false);
        put (i + stride, j + stride, false);
        put (i, j + stride, false);
        const auto seam = [&] (int a, int b, int c, int d) {
          put (a, b, false);
          put (c, d, false);
          put (c, d, true);
          put (c, d, true);
          put (a, b, true);
          put (a, b, false);
        };
        if (i == 0 || i + stride == stitches) {
          const int k = i == 0 ? 0 : stitches;
          seam (k, j, k, j + stride);
        }
        if (j == 0 || j + stride == stitches) {
          const int k = j == 0 ? 0 : stitches;
          seam (i, k, i + stride, k);
        }
      }
    }

    // Short bridles, bronze snap hooks and several turns of cord
    // around the gathered ends, then the main line to each tree.
    for (int end = 0; end < 2; ++end) {
      const auto knot = grid[end ? along : 0][across / 2];
      const auto run = s.hang[end] - knot;
      if (length_of (run) < .02f * u::m)
        continue;
      const auto dir = unit_of (run);
      const auto at = [&] (auto f) { return knot + shift (run * f); };
      dl.color (rope);
      tube (dl, knot, s.hang[end], .011f * u::m, 7);
      if (!detail)
        continue;
      const auto row = end ? along - 1 : 1;
      for (int j : { 1, across / 2, across - 1 }) {
        dl.color (pine);
        tube (dl, grid[row][j], at (.087f), .012f * u::m, 6);
      }
      for (int k = 0; k < 6; ++k) {
        dl.color (k == 1 || k == 4 ? cream : gold);
        tube (dl,
              at (k * .015f),
              at ((k + 1) * .015f),
              (.023f + .002f * (k % 2)) * u::m,
              8);
      }
      dl.material (.61f, .31f, .165f);
      const auto hook = [&] (int i) {
        const auto a = tau * i / 12;
        return at (.16f) +
               shift (moppe::along (dir, .048f * u::m * libm::cos (a)) +
                      moppe::along (s.up, .027f * u::m * libm::sin (a)));
      };
      for (int j = 0; j < 12; ++j) {
        dl.color (j >= 7 && j <= 9 ? cream : bronze);
        tube (dl, hook (j), hook (j + 1), .0075f * u::m, 6);
      }
      dl.plain ();
      dl.color (hem);
      tube (dl, at (.88f), at (1.f), .019f * u::m, 8);
    }
    dl.plain ();
    dl.color (0.17f, 0.16f, 0.15f);
    for (int end = 0; end < 2; ++end) {
      constexpr int sides = 14;
      const meters_t radius = site.girth[end] + 0.008f * u::m;
      const position_t low =
        site.strap[end] - shift (moppe::along (world_up, 0.03f * u::m));
      const position_t high =
        site.strap[end] + shift (moppe::along (world_up, 0.03f * u::m));
      for (int i = 0; i < sides; ++i) {
        const direction_t n0 = compass (tau * i / sides);
        const direction_t n1 = compass (tau * (i + 1) / sides);
        const auto put = [&] (const position_t& p, const direction_t& n) {
          dl.normal (n);
          dl.vertex (p + shift (n * radius));
        };
        put (low, n0);
        put (high, n0);
        put (high, n1);
        put (low, n0);
        put (high, n1);
        put (low, n1);
      }
    }
    dl.end ();
    dl.pop ();
    dl.state (render::DrawState ());
  }

  static HoldPose sleeper (const HammockSite& site,
                           radians_t swing,
                           const direction_t& gaze,
                           seconds_t time,
                           const BodyPose& vitals) {
    using namespace camp_parts;
    const Shape s = shape_of (site, whole, swing);
    const meters_t span = length_of (s.run);
    // The hips lie a little toward the foot from the lowest point, so the
    // whole body is cradled.
    const proportion_t at = 0.46f * proportion[one];
    const direction_t facing = s.normal (at + 0.04f * proportion[one]);
    const direction_t headward = s.tangent (at + 0.06f * proportion[one]);
    const direction_t right = unit_of (cross (headward, facing));
    const meters_t breath =
      0.006f * u::m * scalar_value (breathing_wave (vitals, time));

    HoldPose hold;
    hold.body = vitals;
    hold.wearing_pack = false;
    hold.relax[0] = hold.relax[1] = .82f * blend_weight[one];
    hold.facing = facing;
    hold.up = headward;
    hold.pelvis = s.centre (at) + shift (along (s.normal (at), 0.14f * u::m));
    hold.lean = 0.16f * u::rad;
    // The head rests back; it turns only part of the way after the eyes.
    hold.gaze = direction_value (unit_of (facing + unit_of (gaze) * 0.7f));
    hold.head_up = direction_value (s.tangent (at + 0.22f * proportion[one]));
    const proportion_t cross_ankles =
      0.86f * u::m / std::max (span, 0.5f * u::m);
    for (int i = 0; i < 2; ++i) {
      const float side = i == 0 ? -1.0f : 1.0f;
      hold.wrist[i] = hold.pelvis + shift (along (headward, 0.25f * u::m)) +
                      shift (along (facing, 0.13f * u::m + breath)) +
                      shift (along (right, side * 0.035f * u::m));
      hold.elbow_pole[i] = direction_value (right * side - facing * 0.4f);
      const proportion_t foot = at - cross_ankles;
      hold.ankle[i] =
        s.centre (foot) +
        shift (along (s.normal (foot), (0.10f + 0.05f * i) * u::m)) +
        shift (along (s.side, side * 0.03f * u::m));
      hold.knee_pole[i] = direction_value (facing + right * (side * 0.2f));
    }
    // The feet fall slack, toes up and a little away.
    const direction_t at_feet = s.normal (at - cross_ankles);
    const direction_t to_head = s.tangent (at - cross_ankles);
    hold.sole = unit_of (at_feet * 0.82f - to_head * 0.57f);
    hold.instep = unit_of (to_head * 0.82f + at_feet * 0.57f);
    return hold;
  }

  AvatarSkeleton pose_resting (const HammockSite& site,
                               radians_t swing,
                               const direction_t& gaze,
                               seconds_t time,
                               const BodyPose& vitals) {
    auto body = pose_holding (sleeper (site, swing, gaze, time, vitals));
    body.eyes_closed = 1.f * blend_weight[one];
    return body;
  }

  namespace camp_parts {
    // Roll the wrist around the horizontal loop as the bag comes
    // off the shoulder. The forearm leads over the lid on release.
    // On a long approach keep the pack with the hand until the
    // traveller is close enough to set it down.
    void carry_pack (HoldPose& h,
                     int arm,
                     AvatarSkeleton::Pack& bag,
                     proportion_t weight,
                     proportion_t swing,
                     meters_t clearance,
                     proportion_t tuck = {},
                     radians_t tip = {}) {
      if (!figure::ScopedAvatar::has_backpack ())
        return;
      // Lead with the elbow before taking the load and let it
      // settle last. A sideways pole can align with the strap on
      // release and throw the elbow inside out as it passes.
      const auto right = unit_of (cross (h.up, h.facing));
      const auto side = arm ? right : -right;
      // Tuck in to turn the pack lengthwise between hip and armrest.
      const auto lead = side * .4f + h.facing * .9f - h.up;
      const auto inside = h.facing * .11f - side * 1.86f - h.up;
      h.elbow_pole[arm] = mix (
        h.elbow_pole[arm], direction_value (mix (lead, inside, tuck)), swing);
      if (weight <= proportion_t {})
        return;
      const auto wrist = h.wrist[arm];
      const auto open = h.relax[arm];
      const auto pitch = tip - .12f * u::rad;
      const auto fingers =
        -bag.forward * libm::cos (pitch) - bag.up * libm::sin (pitch);
      const auto knuckles =
        bag.up * libm::cos (pitch) - bag.forward * libm::sin (pitch);
      h.grasp (arm, bag.handle (), { fingers, knuckles });
      const auto span = h.wrist[arm] - held_shoulder (h, arm);
      constexpr auto limit =
        .984f * (avatar_size::upper_arm + avatar_size::forearm);
      if (span.magnitude () > limit) {
        const auto offset =
          shift (along (direction_of (span), span.magnitude () - limit));
        bag.centre -= offset * weight.numerical_value_in (one);
        h.wrist[arm] -= offset;
      }
      const auto arc = 4.f * weight.numerical_value_in (one) *
                       (whole - weight).numerical_value_in (one);
      h.wrist[arm] = mix (wrist, h.wrist[arm], weight) +
                     shift (along (h.facing, .043f * arc * u::m) +
                            along (world_up, clearance * arc));
      h.relax[arm] = mix (open, .09f * blend_weight[one], weight);
    }

    void ease_hand (AvatarSkeleton& pose,
                    int i,
                    const HandPose& goal,
                    proportion_t weight) {
      if (weight <= proportion_t {})
        return;
      const auto side = unit_of (cross (pose.chest_up, pose.chest_forward));
      const auto forearm = direction_of (pose.wrist[i] - pose.elbow[i]);
      const auto outward = square_off (i ? side : -side, forearm);
      const auto free_back = length2 (direction_value (outward)) > 1e-6f
                               ? unit_of (outward)
                               : unit_of (square_off (pose.chest_up, forearm));
      const auto from = pose.hand[i].value_or (HandPose { forearm, free_back });
      const auto fingers = unit_of (mix (from.fingers, goal.fingers, weight));
      const auto back = mix (from.knuckles, goal.knuckles, weight);
      pose.hand[i] = HandPose { fingers, unit_of (square_off (back, fingers)) };
    }

    void slip_straps (AvatarSkeleton& pose,
                      const AvatarSkeleton& standing,
                      proportion_t release,
                      proportion_t carry) {
      release_shoulders (pose, standing, whole - release);
      pose.strap_pull = mix (standing.strap_pull, meters_t {}, release);
      pose.strap_hold = mix (standing.strap_hold, blend_weight_t {}, release);
      pose.scarf_pitch = mix (standing.scarf_pitch, radians_t {}, release);
      pose.scarf_sway = mix (standing.scarf_sway, radians_t {}, release);
      for (int i = 0; i < 2; ++i) {
        const auto gripping = pose.hand[i];
        pose.hand[i].reset ();
        if (standing.hand[i])
          ease_hand (pose, i, *standing.hand[i], whole - release);
        if (gripping)
          ease_hand (pose, i, *gripping, carry);
      }
    }
  }

  AvatarSkeleton pose_settling (const HammockSite& site,
                                radians_t swing,
                                const direction_t& gaze,
                                seconds_t time,
                                const WalkerPose& walker,
                                proportion_t load,
                                Footing footing) {
    using namespace camp_parts;
    // Turn with the back to the bed, sit on the hem, then brace with
    // both palms while swinging the boots up one at a time. Solve IK
    // after moving the targets so no limb stretches between poses.
    const auto across = hammock_across (site);
    const auto way = hammock_along (site);
    const auto middle = hammock_middle (site);
    const auto entry = dot (displacement_value (walker.position - middle),
                            direction_value (across)) < 0.f
                         ? -across
                         : across;
    const auto luggage =
      middle + shift (along (way, .54f * u::m) + along (entry, .67f * u::m));
    const auto ground =
      footing.surface
        ? mov::mesh_contact (*footing.surface,
                             plan (footing.origin + luggage.delta_from_zero ()))
              .height -
            height_of (footing.origin)
        : height_of (walker.position);
    const auto base = at_height (plan (luggage), ground + .268f * u::m);
    const auto seated = unit_of (entry - way * .46f);
    if (load >= whole) {
      auto body = pose_resting (site, swing, gaze, time, walker.body);
      if (figure::ScopedAvatar::has_backpack ())
        body.loose_pack = AvatarSkeleton::Pack { base, seated, world_up };
      return body;
    }
    const auto standing = pose_avatar (walker, time, false, footing);
    if (load <= proportion_t {})
      return standing;
    const auto s = shape_of (site, load, swing);
    const auto lying = sleeper (site, swing, gaze, time, walker.body);
    const auto stage = [load] (auto start, auto end) {
      return band (start * proportion[one], end * proportion[one], load);
    };
    const auto arc = [] (proportion_t phase) {
      const auto t = phase.numerical_value_in (one);
      return 4.f * t * (1.f - t);
    };
    const auto sit = stage (.085f, .435f);
    const auto swivel = stage (.403f, .805f);
    const auto recline = stage (.485f, .99f);
    const auto seated_right = unit_of (cross (world_up, seated));
    const auto lifting_hand =
      dot (direction_value (way), direction_value (seated_right)) > 0.f ? 1 : 0;
    // Drop the near shoulder as the roll touches the ground. On the way
    // out the hand reaches the strap before the bag starts to rise.
    const bool backpack = figure::ScopedAvatar::has_backpack ();
    const auto stoop =
      backpack ? as_share (stage (.185f, .348f) * stage (.498f, .377f))
               : proportion_t {};
    const auto reach = stoop.numerical_value_in (one);
    const auto level =
      turn (turn (standing.forward, seated, stage (0.f, .32f)), -way, swivel);
    const auto seat =
      s.centre (.477f * proportion[one]) +
      shift (along (entry, .254f * u::m) + along (s.up, .153f * u::m));
    HoldPose h;
    h.body = walker.body;
    h.pelvis =
      mix (mix (standing.pelvis, seat, sit), lying.pelvis, stage (.42f, .87f)) +
      shift (along (world_up, (.028f * arc (swivel) - .044f * reach) * u::m) +
             along (way, .072f * reach * u::m));
    h.wearing_pack = backpack && load < .131f * proportion[one];
    const auto roll = .5f * pi * recline.numerical_value_in (one);
    h.facing =
      unit_of (level * libm::cos (roll) + lying.facing * libm::sin (roll));
    h.up = unit_of (square_off (mix (world_up, lying.up, recline), h.facing));
    const auto bank = (lifting_hand ? .58f : -.58f) * reach * u::rad;
    h.up = h.up * libm::cos (bank) +
           unit_of (cross (h.up, h.facing)) * libm::sin (bank);
    const auto right = unit_of (cross (h.up, h.facing));
    h.lean = mix ((.036f + .255f * arc (sit) + .114f * reach) * u::rad,
                  lying.lean,
                  recline);
    h.sole = unit_of (mix (level, lying.sole, swivel));
    h.instep =
      unit_of (square_off (mix (world_up, lying.instep, swivel), h.sole));
    // Swing the bag around the shoulder on the side nearest the head
    // of the bed. Its roll reaches the ground just as the hand lets go.
    const auto lower = stage (.046f, .368f);
    const auto back = h.pelvis + shift (along (h.up, .275f * u::m) -
                                        along (level, .224f * u::m));
    const auto outer = lifting_hand ? right : -right;
    const auto lower_arm = stage (.032f, .156f);
    const auto around =
      back + shift (along (outer, .389f * u::m) - along (h.up, .182f * u::m));
    const auto centre =
      mix (mix (back, around, lower_arm), base, stage (.148f, .368f));
    // The lift follows the turning shoulders. Leave the loop
    // across the palm once the pack is safely on the ground.
    const auto bag_face = turn (standing.forward, seated, stage (0.f, .32f));
    const auto tip = (.195f * arc (lower)) * u::rad;
    const auto bag_up = world_up * libm::cos (tip) + bag_face * libm::sin (tip);
    const auto bag_front =
      bag_face * libm::cos (tip) - world_up * libm::sin (tip);
    AvatarSkeleton::Pack pack { centre, bag_front, bag_up };
    const auto looking =
      unit_of (h.facing - h.up * .26f + (way * .44f - world_up * .41f) * reach);
    h.gaze = mix (mix (direction_value (standing.head_forward),
                       direction_value (looking),
                       stage (0.f, .14f)),
                  lying.gaze,
                  stage (.74f, .99f));
    h.head_up = mix (direction_value (mix (h.up, world_up, .55f * stoop)),
                     lying.head_up,
                     recline);
    for (int i = 0; i < 2; ++i) {
      const auto sign = i ? 1.f : -1.f;
      const auto outside = right * sign;
      // Lead with the leg nearest the foot of the hammock, regardless
      // of which side we approached. Keep the standing foot planted.
      const auto delay = i == lifting_hand ? .119f : 0.f;
      const auto step = stage (.012f + .7f * delay, .295f + .7f * delay);
      const auto lift = stage (.39f + delay, .812f + delay);
      const auto foot =
        middle + shift (along (entry, .714f * u::m) +
                        along (seated_right, sign * .143f * u::m) -
                        along (way, .091f * u::m));
      const auto planted =
        at_height (plan (foot), height_of (standing.ankle[i]));
      h.ankle[i] =
        mix (mix (standing.ankle[i], planted, step), lying.ankle[i], lift) +
        shift (
          along (world_up, (.089f * arc (step) + .616f * arc (lift)) * u::m) +
          along (entry, .137f * u::m * arc (lift)));
      h.knee_pole[i] =
        direction_value (level + outside * .2f + world_up * arc (lift));
      h.knee_pole[i] = mix (h.knee_pole[i], lying.knee_pole[i], lift);

      const auto brace = stage (.04f, .41f);
      const auto release = stage (.57f + .5f * delay, .937f + .5f * delay);
      // Follow the turning shoulder until seated, then brace on the
      // near hem. Let go before the swivel takes it behind the elbow.
      const auto hem = dot (direction_value (entry), direction_value (s.side));
      const auto cloth =
        s.cloth ((i == lifting_hand ? .62f : .36f) * proportion[one],
                 hem * span_coordinate[one]) +
        shift (along (s.up, .068f * u::m));
      const auto hip = h.pelvis + shift (along (outside, .345f * u::m) +
                                         along (world_up, .052f * u::m) -
                                         along (level, .072f * u::m));
      const auto edge = mix (hip, cloth, as_share (sit * stage (.69f, .48f)));
      h.wrist[i] =
        mix (mix (standing.wrist[i], edge, brace), lying.wrist[i], release) +
        shift (along (world_up, .123f * u::m * arc (release)));
      h.elbow_pole[i] = mix (
        direction_value (outside - level * .48f), lying.elbow_pole[i], release);
      h.relax[i] =
        mix (mix (standing.relax[i], .18f * blend_weight[one], brace),
             lying.relax[i],
             release);
    }
    const auto carry = as_share (stage (.04f, .16f) * stage (.48f, .37f));
    carry_pack (h,
                lifting_hand,
                pack,
                carry,
                as_share (stage (0.f, .097f) * stage (.66f, .455f)),
                .074f * u::m * stage (.25f, .37f).numerical_value_in (one),
                {},
                1.35f * u::rad * stage (.117f, .342f).numerical_value_in (one));
    auto body = pose_holding (h);
    const auto released = stage (0.f, .14f);
    slip_straps (body, standing, released, carry);
    body.eyes_aside = mix (standing.eyes_aside, meters_t {}, released);
    body.eyes_closed =
      stage (.88f, .995f).numerical_value_in (one) * blend_weight[one];
    if (backpack)
      body.loose_pack = pack;
    return body;
  }

  namespace camp_parts {
    direction_t horizontal (direction_t way, direction_t fallback) {
      const auto flat = square_off (way, world_up);
      return length2 (direction_value (flat)) > 1e-6f ? unit_of (flat)
                                                      : fallback;
    }

    // Keep the eye on the chosen point while the head catches up to it.
    meters_t seated_glance (const BodyPose& body) {
      const auto& p = body.posture;
      const auto residual = std::clamp<radians_t> (
        p.attention - p.head_turn, -.217f * u::rad, .217f * u::rad);
      return .020f * u::m * libm::tan (residual);
    }

    // One arm can take some load on the edge of the seat. The other
    // rests on the actual thigh as it moves with the hip. The hand
    // clears the shorts on the way between the two supports.
    void settle_hands (HoldPose& h,
                       const PlaceRest& rest,
                       direction_t fwd,
                       direction_t right,
                       control_signal_t support,
                       control_signal_t fore) {
      const auto bench = rest.kind == PlaceRest::Kind::bench;
      const auto pose = pose_holding (h);
      for (int i = 0; i < 2; ++i) {
        const auto s = i ? 1.f : -1.f;
        const auto outside = right * s;
        const auto arm = s * support;
        const auto brace =
          band (.016f * control_signal[one], .399f * control_signal[one], arm);
        const auto t = brace.numerical_value_in (one);
        const auto clear = 4.f * t * (1.f - t);
        const auto thigh = direction_of (pose.knee[i] - pose.hip[i]);
        const auto lap = [&] {
          if (bench) {
            const auto reach =
              (.667f + .11f * input_value (fore) + s * .054f) * proportion[one];
            return mix (pose.hip[i], pose.knee[i], reach) +
                   shift (along (world_up, .069f * u::m));
          }
          return pose.pelvis + shift (along (pose.chest_up, .145f * u::m) +
                                      along (pose.chest_forward, .145f * u::m) +
                                      along (outside, .082f * u::m));
        }();
        // wayside.py: fingers drape over the front of the last slat.
        // On the sleeping platform the arm props up the reclining torso.
        const auto edge =
          rest.seat + shift (along (outside, (bench ? .241f : .322f) * u::m) +
                             along (fwd, (bench ? .184f : -.449f) * u::m) +
                             along (world_up, (bench ? .495f : -.058f) * u::m));
        const auto palm = mix (lap, edge, brace) +
                          shift (along (world_up, .073f * clear * u::m) +
                                 along (outside, .022f * clear * u::m));
        const auto along_lap =
          bench ? unit_of (thigh - outside * .28f - world_up * .065f)
                : unit_of (fwd - outside * .84f - world_up * .52f);
        const auto along_edge = bench ? unit_of (fwd - world_up * .78f)
                                      : unit_of (fwd - outside * .28f);
        const auto fingers = unit_of (mix (along_lap, along_edge, brace));
        h.grasp (i, palm, { fingers, world_up });
        h.relax[i] =
          mix (.84f * blend_weight[one], .97f * blend_weight[one], brace);
      }
    }

    HoldPose place_hold (const PlaceRest& rest,
                         radians_t gaze_yaw,
                         inclination_t gaze_pitch,
                         seconds_t time,
                         const BodyPose& vitals,
                         proportion_t free = whole) {
      const auto fwd = horizontal (rest.forward, north);
      // Camera yaw grows opposite to the character's right arm.
      const auto right = unit_of (cross (world_up, fwd));
      const bool bench = rest.kind == PlaceRest::Kind::bench;
      const auto& p = vitals.posture;
      const auto pressure =
        vitals.active ? p.support : .56f * control_signal[one];
      const auto support = bench
                             ? pressure * free.numerical_value_in (one)
                             : (.49f * control_signal[one] + .42f * pressure);
      const auto side = input_value (support);
      const auto fore = p.fore * free.numerical_value_in (one);
      const auto shift_forward = input_value (fore);
      const auto adjusting = p.adjustment.numerical_value_in (one);
      const auto tense = p.readiness.numerical_value_in (one);
      const auto tired = vitals.fatigue.numerical_value_in (one);
      const auto breath =
        vitals.active
          ? (vitals.breath - .42f * vitals.depth).numerical_value_in (one)
          : .12f * scalar_value (breathing_wave (vitals, time));
      const auto look = gaze_yaw - p.head_turn * free.numerical_value_in (one);
      const auto pitch =
        gaze_pitch.numerical_value_in (u::rad) * u::rad +
        p.head_pitch * free.numerical_value_in (one) +
        (.052f * breath - .083f * tired - .053f * adjusting) * u::rad;
      const auto gaze = (fwd * libm::cos (look) - right * libm::sin (look)) *
                          libm::cos (pitch) +
                        world_up * libm::sin (pitch);
      // As load comes onto one palm that shoulder drops and comes
      // forward. Turn the chest a little after the head, keeping the
      // feet fixed. A breath lifts the ribs and the hip angle yields.
      const auto twist =
        p.chest_turn * free.numerical_value_in (one) - .154f * side * u::rad;
      const auto front = fwd * libm::cos (twist) + right * libm::sin (twist);
      HoldPose hold;
      hold.body = vitals;
      hold.wearing_pack = false;
      hold.gaze = direction_value (
        unit_of (fwd * (bench ? .24f : .45f) + gaze * (bench ? .76f : .55f)));
      const auto offset = along (right, (.066f * side) * u::m) +
                          along (fwd, (.043f * shift_forward) * u::m) +
                          along (world_up, (.012f * adjusting) * u::m);
      if (bench) {
        hold.facing = front;
        hold.up =
          unit_of (square_off (world_up + right * (.226f * side), front));
        // The porch cushions and ledge are lower than a roadside seat.
        // On the ledge both soles must also fit one shallow step.
        const auto rise = (rest.animated () ? .54f : .617f) * u::m;
        hold.pelvis =
          rest.seat +
          shift (along (world_up, rise + .012f * std::abs (side) * u::m) +
                 along (fwd, .04f * u::m) + offset);
        hold.lean = (.096f + .16f * tired + .192f * shift_forward +
                     .058f * tense - .048f * breath) *
                    u::rad;
        hold.head_up = direction_value (world_up + right * (.066f * side));
        hold.sole = fwd;
        hold.instep = world_up;
      } else {
        const auto back = -front * .8f + world_up * .6f;
        hold.facing = front * .6f + world_up * .8f;
        hold.up =
          unit_of (square_off (back + right * (.123f * side), hold.facing));
        hold.pelvis =
          rest.seat + shift (along (world_up, .096f * u::m) -
                             along (fwd, .12f * u::m) + .57f * offset);
        hold.lean = (.18f + .125f * shift_forward - .037f * breath) * u::rad;
        hold.head_up = direction_value (world_up * .85f - fwd * .52f);
        hold.sole = unit_of (fwd * .53f + world_up * .85f);
        hold.instep = unit_of (world_up * .53f - fwd * .85f);
      }
      for (int i = 0; i < 2; ++i) {
        const auto s = i ? 1.f : -1.f;
        const auto outside = right * s;
        hold.ankle[i] =
          rest.seat +
          shift (
            along (world_up, bench ? avatar_size::ankle_height : .051f * u::m) +
            along (fwd,
                   (bench ? .412f + s * .069f : .693f + s * .026f) * u::m) +
            along (outside, (bench ? .168f + s * .019f : .119f) * u::m));
        if (rest.transfer == PlaceRest::Transfer::ledge)
          hold.ankle[i] =
            rest.seat +
            shift (along (world_up, avatar_size::ankle_height) +
                   along (fwd, .44f * u::m) + along (outside, .14f * u::m));
        hold.knee_pole[i] = direction_value ((bench ? fwd : world_up) +
                                             outside * (bench ? .26f : .18f));
        hold.elbow_pole[i] =
          direction_value (outside * (bench ? .25f : .68f) -
                           fwd * (bench ? .67f : 1.1f) - world_up * .53f);
      }
      settle_hands (hold, rest, fwd, right, support, fore);
      return hold;
    }

    // The full canteen rides at the hip. The empty one disappears
    // behind the hip after being tucked away.
    CanteenFrame hip_bottle (const AvatarSkeleton& pose, proportion_t sit) {
      const auto at =
        pose.pelvis +
        shift (along (pose.right, mix (.195f * u::m, .27f * u::m, sit)) +
               along (pose.chest_forward, .105f * u::m) -
               along (pose.chest_up, .088f * u::m));
      return { .base = at, .axis = pose.chest_up, .front = pose.chest_forward };
    }

    constexpr auto pour_duration = 2.2f * u::s;
    CanteenFrame pouring (HoldPose& h, seconds_t age) {
      const auto stage = [age] (auto start, auto end) {
        return band (start * u::s, end * u::s, age);
      };
      const auto hold = as_share (stage (0.f, .22f) * stage (2.20f, 1.96f));
      const auto lift = as_share (stage (.22f, .67f) * stage (1.96f, 1.40f));
      const auto lean = as_share (stage (.25f, .75f) * stage (2.08f, 1.36f));
      const auto tilt =
        as_share (band (.52f * u::s, pour_release, age) * stage (1.69f, 1.36f));
      const auto right = unit_of (cross (world_up, h.facing));
      const auto rest = pose_holding (h);
      const auto belt = hip_bottle (rest, whole);
      // Brace the other hand on the knee, look down to the stones
      // before reaching out and tipping the spout.
      h.lean = mix (h.lean, .63f * u::rad, lean);
      h.gaze = mix (
        h.gaze,
        direction_value (unit_of (h.facing - world_up * .81f + right * .11f)),
        as_share (stage (0.f, .47f) * stage (2.14f, 1.53f)));
      const auto a = 2.07f * u::rad * tilt.numerical_value_in (one);
      const auto axis = unit_of (mix (
        belt.axis, world_up * libm::cos (a) + h.facing * libm::sin (a), lift));
      const auto front = unit_of (cross (right, axis));
      const auto raised = h.pelvis + shift (along (h.facing, .57f * u::m) +
                                            along (world_up, .27f * u::m) +
                                            along (right, .153f * u::m));
      const auto base =
        mix (belt.base, raised, lift) -
        shift (
          along (h.facing,
                 .195f * u::m * stage (1.86f, 2.20f).numerical_value_in (one)));
      const auto offset =
        shift (along (axis, .085f * u::m) + along (right, .051f * u::m));
      h.grasp (1, base + offset, { front, right });
      h.wrist[1] = mix (rest.wrist[1], h.wrist[1], hold);
      h.relax[1] = mix (rest.relax[1], .45f * blend_weight[one], hold);
      h.elbow_pole[1] =
        mix (h.elbow_pole[1], direction_value (right - world_up * .84f), lift);
      const auto fingers = unit_of (mix (rest.hand[1]->fingers, front, hold));
      h.hand[1] =
        HandPose { fingers,
                   unit_of (square_off (
                     mix (rest.hand[1]->knuckles, right, hold), fingers)) };
      const auto pose = pose_holding (h);
      // Do not tug at the bottle while the hand is still reaching.
      const auto secure = as_share (stage (.163f, .22f) * stage (2.06f, 1.96f));
      return { .base = mix (base, hand_grip (pose, 1) - offset, secure),
               .axis = axis,
               .front = front };
    }

    // wayside.py: bench slats top out at .484, platform at .302.
    // The platform's interaction marker sits .36 above its footing.
    AvatarSkeleton::Pack stowed (const PlaceRest& rest, bool basket = false) {
      const auto right = unit_of (cross (world_up, rest.forward));
      const bool bench = rest.kind == PlaceRest::Kind::bench;
      const auto deck = (bench ? .484f : -.058f) * u::m;
      // Stand it on end between hip and armrest. The long side runs
      // along the bench depth so the elbow clears a full side pocket.
      const auto inward = basket ? -right : right;
      const auto facing =
        bench ? inward + rest.forward * .06f : rest.forward - inward * .18f;
      return { rest.seat +
                 shift (along (world_up, deck + .268f * u::m) -
                        along (inward, (bench ? .54f : .47f) * u::m) +
                        along (rest.forward, (bench ? .012f : .52f) * u::m)),
               unit_of (facing),
               world_up };
    }

    position_t basket_landing (const PlaceRest& rest) {
      const auto left = unit_of (cross (rest.forward, world_up));
      const bool bench = rest.kind == PlaceRest::Kind::bench;
      return rest.seat +
             shift (along (left, (bench ? .507f : .43f) * u::m) +
                    along (rest.forward, (bench ? .045f : .555f) * u::m) +
                    along (world_up, (bench ? .484f : -.058f) * u::m));
    }
  }

  position_t rest_basket_floor (const PlaceRest& rest,
                                const AvatarSkeleton& pose,
                                proportion_t load) {
    using namespace camp_parts;
    const auto held =
      hand_grip (pose, 0) - shift (along (world_up, basket_handle_height));
    return mix (held,
                basket_landing (rest),
                band (.56f * proportion[one], .615f * proportion[one], load));
  }

  PlaceView place_view (const Camp& camp,
                        const PlaceView& approach,
                        proportion_t load,
                        bool first_person,
                        meters_t breath) {
    using namespace camp_parts;
    const auto& rest = camp.place_rest;
    const bool bench = rest.kind == PlaceRest::Kind::bench;
    const auto out = horizontal (rest.forward, north);
    const auto from = horizontal (approach.gaze, out);
    // Turn toward the fixed seat bearing before adding the look
    // offset. Two opposite vectors would cancel halfway through a
    // linear blend. Looking around must not flip the chosen arc.
    const auto base = turn (from, out, load);
    const auto yaw = camp.gaze_yaw * load.numerical_value_in (one);
    const auto level = base * libm::cos (yaw) +
                       unit_of (cross (base, world_up)) * libm::sin (yaw);
    const auto pitch = mix (
      std::asin (std::clamp (
        static_cast<float> (direction_value (approach.gaze)[1]), -1.f, 1.f)) *
        u::rad,
      camp.gaze_pitch.numerical_value_in (u::rad) * u::rad,
      load);
    const auto gaze =
      unit_of (level * libm::cos (pitch) + world_up * libm::sin (pitch));
    if (first_person || !bench) {
      const auto end =
        rest.seat +
        shift (along (out, (bench ? .14f : .30f) * u::m) +
               along (world_up, (bench ? 1.12f : .64f) * u::m + breath));
      return { mix (approach.eye, end, load), gaze };
    }

    // Carry the eye round with the turn. Interpolating the two
    // positions directly can pass through the seated hiker's head.
    const auto span = approach.eye - rest.seat;
    const auto distance = [&] (direction_t axis, meters_t end) {
      const meters_t start = quantity_cast<isq::length> (dot (span, axis));
      return mix (start, end, load);
    };
    const auto depth =
      distance (from, (-2.15f + .55f * libm::sin (camp.gaze_yaw)) * u::m);
    const auto offset = distance (unit_of (cross (from, world_up)),
                                  .55f * libm::cos (camp.gaze_yaw) * u::m);
    const auto height = distance (world_up, 1.63f * u::m + breath);
    return { rest.seat +
               shift (along (level, depth) +
                      along (unit_of (cross (level, world_up)), offset) +
                      along (world_up, height)),
             gaze };
  }

  AvatarSkeleton pose_place_rest (const PlaceRest& rest,
                                  radians_t yaw,
                                  inclination_t pitch,
                                  seconds_t time,
                                  const BodyPose& vitals) {
    auto body =
      pose_holding (camp_parts::place_hold (rest, yaw, pitch, time, vitals));
    body.eyes_aside = camp_parts::seated_glance (vitals);
    if (figure::ScopedAvatar::has_backpack ())
      body.loose_pack = camp_parts::stowed (rest);
    return body;
  }

  AvatarSkeleton pose_sitting (const PlaceRest& rest,
                               radians_t yaw,
                               inclination_t pitch,
                               seconds_t time,
                               const WalkerPose& walker,
                               proportion_t load,
                               Footing footing,
                               seconds_t pour_age,
                               bool basket) {
    using namespace camp_parts;
    if (load <= proportion_t {})
      return pose_avatar (walker, time, basket, footing);
    const bool pour = rest.fireside && rest.kind == PlaceRest::Kind::bench &&
                      pour_age >= seconds_t {} && pour_age < pour_duration;
    const auto free =
      pour ? whole - as_share (band (seconds_t {}, .47f * u::s, pour_age) *
                               band (2.20f * u::s, 1.53f * u::s, pour_age))
           : whole;
    auto final = place_hold (rest, yaw, pitch, time, walker.body, free);
    const auto glance =
      seated_glance (walker.body) * free.numerical_value_in (one);
    const bool backpack = figure::ScopedAvatar::has_backpack ();
    const auto pack = stowed (rest, basket);
    std::optional<CanteenFrame> bottle;
    if (pour)
      bottle = pouring (final, pour_age);
    if (load >= whole) {
      auto body = pose_holding (final);
      body.eyes_aside = glance;
      if (backpack)
        body.loose_pack = pack;
      if (bottle)
        body.canteen = bottle;
      else if (walker.canteen)
        body.canteen = hip_bottle (body, whole);
      return body;
    }
    const auto standing = pose_avatar (walker, time, basket, footing);
    const bool deck = rest.kind == PlaceRest::Kind::shelter;
    const auto stage = [load] (auto start, auto end) {
      return band (start * proportion[one], end * proportion[one], load);
    };
    const auto arc = [] (proportion_t phase) {
      const auto t = phase.numerical_value_in (one);
      return 4.f * t * (1.f - t);
    };

    // Finish the turn before sitting. On the shelter first land on
    // the front edge, then scoot back and swing the boots up in turn.
    const auto orient = stage (0.f, .43f);
    const auto lower = stage (.225f, .673f);
    const auto slide = stage (.45f, .876f);
    const auto recline = stage (.58f, 1.f);
    const auto release = stage (0.f, .16f);
    const auto level = turn (standing.forward, rest.forward, orient);
    const auto side = unit_of (cross (world_up, level));
    const auto edge =
      rest.seat + shift (along (rest.forward, (deck ? .699f : .092f) * u::m) +
                         along (world_up, (deck ? .096f : .609f) * u::m));
    const auto ready =
      rest.seat + shift (along (rest.forward, (deck ? 1.16f : .337f) * u::m) +
                         along (world_up, (deck ? .493f : .853f) * u::m));
    const auto dip = arc (lower);
    HoldPose h;
    h.body = walker.body;
    h.pelvis = mix (mix (mix (standing.pelvis, ready, orient), edge, lower),
                    final.pelvis,
                    slide);
    h.facing = unit_of (mix (level, final.facing, recline));
    const auto up = mix (world_up - side * (.192f * dip), final.up, recline);
    h.up = unit_of (square_off (up, h.facing));
    // Hinge over planted feet before leaving the seat, then let the
    // legs extend. The reverse sequence cushions the descent.
    const auto fold = as_share (stage (.116f, .403f) * stage (.885f, .539f));
    h.lean = mix (.051f * u::rad, final.lean, recline) +
             .398f * fold.numerical_value_in (one) * u::rad;
    const auto look =
      unit_of (level - world_up * (.13f + .54f * dip) - side * (.45f * dip));
    h.gaze = mix (mix (direction_value (standing.head_forward),
                       direction_value (look),
                       release),
                  final.gaze,
                  recline);
    h.head_up = mix (mix (direction_value (standing.head_up),
                          direction_value (world_up),
                          release),
                     final.head_up,
                     recline);
    h.sole = level;
    h.instep = world_up;
    h.wearing_pack = backpack && load < .155f * proportion[one];

    // With a full basket the left hand is occupied. Peel the pack
    // off the other shoulder so both can land on the seat together.
    const int pack_arm = basket ? 1 : 0;
    const auto pack_side = basket ? side : -side;
    // Take its weight by the top strap, then let that arm rest too.
    const auto transfer = stage (.116f, .62f);
    const auto carry = as_share (stage (.073f, .27f) * stage (.733f, .605f));
    const auto chest =
      unit_of (h.up * libm::cos (h.lean) + h.facing * libm::sin (h.lean));
    const auto front =
      unit_of (h.facing * libm::cos (h.lean) - h.up * libm::sin (h.lean));
    const auto worn =
      standing.chest +
      shift (along (standing.chest_up, standing.pack_lift - .093f * u::m) -
             along (standing.chest_forward, .224f * u::m));
    const auto back = mix (worn,
                           h.pelvis + shift (along (h.up, .10f * u::m) +
                                             along (chest, .177f * u::m) -
                                             along (front, .224f * u::m)),
                           release);
    // Peel the strap out and down before pivoting. Keep the loop
    // facing the approaching palm until it takes the weight.
    const auto around = as_share (stage (.105f, .236f) * stage (.398f, .246f))
                          .numerical_value_in (one);
    auto centre =
      mix (back, pack.centre, transfer) +
      shift (along (pack_side, (.19f * arc (transfer) + .1f * around) * u::m) -
             along (level, .08f * around * u::m) -
             along (world_up, .105f * around * u::m));
    const auto bag_up = unit_of (
      mix (mix (standing.chest_up, chest, release), world_up, transfer));
    const auto bag_face =
      unit_of (mix (level, pack.forward, stage (.379f, .57f)));
    const auto bag_front = unit_of (
      square_off (mix (standing.chest_forward, bag_face, release), bag_up));
    AvatarSkeleton::Pack loose { centre, bag_front, bag_up };

    for (int i = 0; i < 2; ++i) {
      const auto sign = i ? 1.f : -1.f;
      const auto delay = i ? .092f : 0.f;
      const auto step = stage (.012f + delay, .39f + delay);
      const auto lift = stage (.327f + delay, .84f + delay);
      const auto plant =
        deck ? rest.seat + shift (along (rest.forward, 1.248f * u::m) +
                                  along (side, sign * .15f * u::m) -
                                  along (world_up, .28f * u::m))
             : final.ankle[i];
      h.ankle[i] =
        mix (mix (standing.ankle[i], plant, step), final.ankle[i], lift) +
        shift (along (world_up,
                      (.107f * arc (step) + (deck ? .289f * arc (lift) : 0.f)) *
                        u::m));
      const auto straight = direction_of (standing.ankle[i] - standing.hip[i]);
      const auto knee =
        unit_of (square_off (standing.knee[i] - standing.hip[i], straight));
      h.knee_pole[i] = mix (mix (direction_value (knee),
                                 direction_value (level + side * (.26f * sign)),
                                 release),
                            final.knee_pole[i],
                            lift);
      if (deck)
        h.foot_pitch[i] =
          std::atan2 (.85f, .53f) * lift.numerical_value_in (one) * u::rad;
      const auto brace = stage (.025f, .442f);
      const auto release_hand = stage (.536f + delay, .95f + .5f * delay);
      const auto palm = h.pelvis + shift (along (side, sign * .31f * u::m) +
                                          along (level, .072f * u::m));
      h.wrist[i] = mix (mix (standing.wrist[i], palm, brace),
                        final.wrist[i],
                        release_hand) +
                   shift (along (world_up, .13f * arc (release_hand) * u::m));
      if (basket && !i) {
        const auto beside = h.pelvis + shift (along (side, -.44f * u::m) +
                                              along (level, .135f * u::m) +
                                              along (world_up, .055f * u::m));
        const auto hand = mix (mix (hand_grip (standing, 0), beside, release),
                               basket_landing (rest) +
                                 shift (along (world_up, basket_handle_height)),
                               stage (.34f, .56f));
        const auto raised = h.wrist[0];
        h.grasp (0, hand, { -world_up, -side });
        h.wrist[0] = mix (h.wrist[0], raised, stage (.625f, .844f));
        h.hand[0].reset ();
      }
      h.elbow_pole[i] = mix (direction_value (side * sign - level * .44f),
                             final.elbow_pole[i],
                             release_hand);
      h.relax[i] =
        mix (mix (standing.relax[i], .25f * blend_weight[one], brace),
             final.relax[i],
             release_hand);
    }
    carry_pack (h,
                pack_arm,
                loose,
                carry,
                as_share (stage (0.f, .137f) * stage (.90f, .71f)),
                (deck ? .17f : .086f) * u::m *
                  stage (.42f, .605f).numerical_value_in (one),
                deck ? proportion_t {} : stage (.37f, .55f));
    auto body = pose_holding (h);
    slip_straps (body, standing, release, carry);
    body.eyes_aside =
      mix (mix (standing.eyes_aside, meters_t {}, release), glance, recline);
    for (int i = 0; i < 2; ++i) {
      body.heel[i] = mix (standing.heel[i], body.heel[i], release);
      body.toe[i] = mix (standing.toe[i], body.toe[i], release);
      if (basket && !i)
        ease_hand (body,
                   i,
                   { -world_up, -body.right },
                   as_share (release * stage (.885f, .625f)));
      // Keep the palm over the loop until clear. Using a free
      // hand here would roll the wrist over as the forearm swings
      // crosswise in front of the hip.
      if (backpack && i == pack_arm && load >= .605f * proportion[one]) {
        const auto fingers = body.hand[i]
                               ? body.hand[i]->fingers
                               : direction_of (body.wrist[i] - body.elbow[i]);
        const auto up = mix (loose.up, world_up, stage (.605f, .73f));
        body.hand[i] = HandPose { fingers, unit_of (square_off (up, fingers)) };
      }
      if (final.hand[i])
        ease_hand (body, i, *final.hand[i], stage (.645f, .951f));
    }
    if (walker.canteen || (bottle && load > .53f * proportion[one])) {
      auto hip = hip_bottle (body, lower);
      if (bottle) {
        // An early rise can interrupt any stage, even the tip. Bring
        // the canteen back to the hip with the same hand.
        const auto held = stage (.602f, .974f);
        const auto axis = unit_of (mix (hip.axis, bottle->axis, held));
        const auto front = unit_of (cross (body.right, axis));
        body.canteen =
          CanteenFrame { .base = mix (hip.base, bottle->base, held),
                         .axis = axis,
                         .front = front };
      } else {
        body.canteen = hip;
      }
    }
    if (backpack)
      body.loose_pack = loose;
    return body;
  }

  position_t resting_eye (const HammockSite& site, radians_t swing) {
    using namespace camp_parts;
    const Shape s = shape_of (site, whole, swing);
    const AvatarSkeleton k = pose_resting (site, swing, s.up, 0.0f * u::s);
    return k.head +
           shift (along (s.normal (0.6f * proportion[one]), 0.09f * u::m));
  }

  direction_t
  resting_gaze (const HammockSite& site, radians_t yaw, inclination_t pitch) {
    using namespace camp_parts;
    // Yaw turns from the foot of the hammock; a sleeper looks along
    // their own length and up.
    const direction_t ahead = -hammock_along (site);
    const direction_t right =
      quantity_cast<direction> (cross (ahead, world_up));
    return (ahead * libm::cos (yaw) + right * libm::sin (yaw)) *
             libm::cos (pitch) +
           world_up * libm::sin (pitch);
  }

  proportion_t fire_burn (const Camp& camp, play_time_t now) {
    using namespace camp_parts;
    // How long a fire takes to catch, and to die once put out.
    constexpr seconds_t catching = 3.5f * u::s;
    constexpr seconds_t dying = 1.5f * u::s;
    const seconds_t since = seconds_between (now, camp.fire_time);
    if (!std::isfinite (seconds_value (since)))
      return camp.fire ? whole : 0.0f * proportion[one];
    if (camp.fire)
      return 0.12f * proportion[one] +
             0.88f * band (0.0f * u::s, catching, since);
    return since >= seconds_t {} && since < dying
             ? whole - band (0.0f * u::s, dying, since)
             : 0.0f * proportion[one];
  }

  position_t fire_light_position (position_t hearth) {
    using namespace camp_parts;
    return hearth + shift (along (world_up, 0.55f * u::m));
  }

  // The whole plume draws breath together under the quicker, independent
  // folds. The same pulse reaches the faces around it.
  static proportion_t fire_pulse (seconds_t time) {
    const auto phase = time * (1.f * u::rad / u::s);
    return (.78f + .11f * libm::sin (phase * 5.1f + .4f * u::rad) +
            .07f * libm::sin (phase * 11.3f) +
            .04f * libm::sin (phase * 23.7f + 1.3f * u::rad)) *
           proportion[one];
  }

  DisplayColor fire_light_color (proportion_t burn, seconds_t time) {
    using namespace camp_parts;
    if (!std::isfinite (burn.numerical_value_in (one)) ||
        !(burn > 0.0f * proportion[one]))
      return DisplayColor (0.0f, 0.0f, 0.0f);
    const auto flicker =
      fire_pulse (std::isfinite (seconds_value (time)) ? time : seconds_t {});
    // A display colour: the renderer's light is its 2.2 power.
    return scale_display (
      mix_display ({ 1.50f, .69f, .24f },
                   { 1.65f, 1.06f, .52f },
                   flicker.numerical_value_in (one) * blend_weight[one]),
      std::pow (std::clamp (as_share (burn * flicker).numerical_value_in (one),
                            0.0f,
                            1.0f),
                1.0f / 2.2f) *
        scale_factor[one]);
  }

  doneness_t pan_cooked (const Pan& pan, play_time_t now) {
    // Fried in nine seconds, kept until forty, burnt fourteen after.
    constexpr seconds_t frying = Pan::frying;
    constexpr seconds_t keeping = 40.0f * u::s;
    constexpr seconds_t burning = 14.0f * u::s;
    const seconds_t age = seconds_between (now, pan.since);
    if (!pan.on || !(age > seconds_t {}))
      return 0.0f * doneness[one];
    if (age < frying)
      return quantity_cast<doneness> (age / frying);
    if (age < keeping)
      return 1.0f * doneness[one];
    return std::min (2.0f * doneness[one],
                     1.0f * doneness[one] +
                       quantity_cast<doneness> ((age - keeping) / burning));
  }

  proportion_t pan_focus (const Pan& pan, play_time_t now) {
    if (pan.watch_until <= pan.since)
      return {};
    const auto age =
      seconds_between (std::min (now, pan.watch_until), pan.since);
    const auto leaving = seconds_between (now, pan.watch_until);
    return quantity_cast<proportion> (
      band (.07f * u::s, 1.31f * u::s, age) *
      band (.82f * u::s, seconds_t {}, leaving));
  }

  bool can_turn (const Pan& pan, play_time_t now) {
    const auto age = seconds_between (now, pan.since);
    return pan.on && pan.turn_at == Pan::auto_turn && age >= 2.8f * u::s &&
           age < Pan::auto_turn;
  }

  PanMotion pan_motion (seconds_t age, seconds_t turn_at) {
    const seconds_t since = age - turn_at;
    // A little dip, snap up, then catch the food as it comes down.
    const auto phase = std::clamp (seconds_value (since) / .94f, 0.f, 1.f);
    const auto snap = libm::sin (3.141593f * phase * u::rad);
    const auto takeoff =
      std::clamp ((seconds_value (since) - .19f) / .48f, 0.f, 1.f);
    const auto arc = 4.f * takeoff * (1.f - takeoff);
    const auto set_down =
      1.f - band (seconds_t {}, .62f * u::s, age).numerical_value_in (one);
    return { .lift = (.155f * set_down + .047f * snap * snap) * u::m,
             .flight = .104f * arc * u::m,
             .pitch =
               (.18f * set_down - .23f * snap * std::sin (phase * 6.283185f)) *
               u::rad,
             .turned = takeoff * proportion[one] };
  }

  void tend_pan (WalkerPose& walker,
                 const position_t& place,
                 heading_t yaw,
                 seconds_t age,
                 seconds_t turn_at) {
    using namespace camp_parts;
    // The wood grip is 35 cm out along the local +z axis. Follow the
    // tilt of the pan, even in the middle of a flip. Release it when
    // walking past, turning away, or cooking from beyond arm's reach.
    const auto offset = place - walker.position;
    const auto out = compass (yaw.numerical_value_in (u::rad) * u::rad);
    const auto facing =
      dot (direction_value (walker.heading), -direction_value (out)) * one;
    walker.tending = quantity_cast<proportion> (
      band (seconds_t {}, .61f * u::s, age) *
      band (8.95f * u::s, 7.1f * u::s, age) *
      band (.36f * one, .87f * one, facing) *
      band (1.36f * u::m,
            .97f * u::m,
            length (plan (place) - plan (walker.position))));
    if (walker.tending <= proportion_t {})
      return;
    const auto motion = pan_motion (age, turn_at);
    const auto c = libm::cos (motion.pitch);
    const auto s = libm::sin (motion.pitch);
    walker.pan_grip = quantity_cast<isq::displacement> (
      offset + along (out, (.35f * c + .065f * s) * u::m) +
      along (world_up, motion.lift + (.065f * c - .35f * s) * u::m));
  }

  Pan pan_set_on (const position_t& hearth,
                  const position_t& feet,
                  std::optional<position_t> eye) {
    using namespace camp_parts;
    const displacement_t toward = flat (feet - hearth);
    const direction_t way =
      dot_m2 (toward, toward) > 1e-6f * u::m2 ? unit_of (toward) : north;
    Pan pan;
    pan.on = true;
    if (eye) {
      const auto right = unit_of (cross (world_up, way));
      pan.watch_from_right = dot (*eye - hearth, right) > .12f * u::m;
    }
    pan.place = hearth + shift (along (way, 0.36f * u::m)) +
                shift (along (world_up, 0.17f * u::m));
    pan.yaw = std::atan2 (direction_value (way)[2], direction_value (way)[0]) *
              heading[u::rad];
    return pan;
  }

  void draw_pan (render::DrawList& dl,
                 const position_t& place,
                 radians_t yaw,
                 std::span<const MushroomSite> mushrooms,
                 doneness_t cooked,
                 const Fish* fish,
                 int eggs,
                 PanMotion motion,
                 seconds_t time) {
    using namespace camp_parts;
    // Local to the pan. +z runs down the handle, +x from the head of
    // the fish to its tail. Even the oil film is stable on a long hike.
    const direction_t handle = compass (yaw);
    const auto right = unit_of (cross (world_up, handle));
    dl.push ();
    dl.mult (Mat4::basis (direction_value (right),
                          direction_value (world_up),
                          direction_value (handle),
                          position_value (place)));
    dl.translate (displacement (meters_t {}, motion.lift, meters_t {}));
    dl.rotate (motion.pitch, east);
    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);
    // Spun iron, blue-black on the outside, the lip worn bright.
    constexpr auto steel = DisplayColor (.35f, .37f, .385f);
    constexpr auto oiled = DisplayColor (.119f, .105f, .084f);
    constexpr auto iron = DisplayColor (.088f, .101f, .116f);
    constexpr auto ash = DisplayColor (.47f, .232f, .091f);
    constexpr auto brass = DisplayColor (.70f, .47f, .215f);
    struct Section {
      meters_t r, y;
      DisplayColor color;
    };
    constexpr Section profile[] = {
      { .0f * u::m, .0f * u::m, oiled },
      { .144f * u::m, .0f * u::m, oiled },
      { .159f * u::m, .003f * u::m, { .135f, .124f, .11f } },
      { .17f * u::m, .010f * u::m, iron },
      { .182f * u::m, .042f * u::m, { .163f, .16f, .157f } },
      { .183f * u::m, .049f * u::m, steel },
      { .188f * u::m, .0505f * u::m, { .56f, .55f, .52f } },
      { .191f * u::m, .047f * u::m, steel },
      { .190f * u::m, .042f * u::m, iron },
      { .176f * u::m, .004f * u::m, { .125f, .133f, .141f } },
      { .16f * u::m, -.008f * u::m, iron },
      { .0f * u::m, -.008f * u::m, iron },
    };
    constexpr int rim = 48;
    std::array<direction_t, rim + 1> radial;
    for (int j = 0; j <= rim; ++j)
      radial[j] = compass (tau * j / rim);
    for (std::size_t i = 1; i < std::size (profile); ++i) {
      const auto& a = profile[i - 1];
      const auto& b = profile[i];
      if (i <= 2)
        dl.material (.21f, .31f, .54f);
      else if (i >= 5 && i <= 8)
        dl.material (.68f, .29f, .19f);
      else
        dl.material (.38f, .51f, .11f);
      const auto put = [&] (const Section& v, int j) {
        dl.normal (
          unit_of (along (world_up, b.r - a.r) - along (radial[j], b.y - a.y)));
        dl.color (v.color);
        dl.vertex (along (radial[j], v.r) + along (world_up, v.y));
      };
      for (int j = 0; j < rim; ++j) {
        put (a, j);
        put (b, j + 1);
        put (b, j);
        put (a, j);
        put (a, j + 1);
        put (b, j + 1);
      }
    }
    const auto at = [] (auto x, auto y, auto z) {
      return position (Vec3 (x, y, z));
    };
    // Two rivets through a forged yoke, a turned ash grip and ferrules.
    dl.material (.62f, .34f, .15f);
    for (const int side : { -1, 1 }) {
      dl.color (steel);
      tube (dl,
            at (side * .023f, .033f, .178f),
            at (side * .006f, .049f, .242f),
            .0065f * u::m,
            8);
      dl.color (brass);
      tube (dl,
            at (side * .023f, .031f, .173f),
            at (side * .023f, .032f, .181f),
            .008f * u::m,
            10);
    }
    const auto shaft = [&] (auto z) {
      return at (0.f, .049f + .145f * (z - .24f), z);
    };
    dl.color (ash);
    dl.material (0.f, .46f, .18f);
    tube (dl, shaft (.238f), shaft (.449f), .019f * u::m, 12);
    for (int j = 0; j < 9; ++j) {
      const auto a = tau * j / 9;
      const auto grain =
        shift (along (east, .0182f * u::m * libm::cos (a)) +
               along (world_up, .0182f * u::m * libm::sin (a)));
      dl.color (j % 2 ? DisplayColor (.34f, .143f, .053f)
                      : DisplayColor (.59f, .315f, .114f));
      tube (dl, shaft (.255f) + grain, shaft (.431f) + grain, .0012f * u::m, 4);
    }
    dl.material (.52f, .29f, .16f);
    dl.color (brass);
    tube (dl, shaft (.226f), shaft (.251f), .0205f * u::m, 14);
    tube (dl, shaft (.431f), shaft (.449f), .0205f * u::m, 14);
    dl.color (iron);
    for (const int side : { -1, 1 })
      tube (dl,
            at (.037f * side, .039f, -.176f),
            at (.036f * side, .048f, -.215f),
            .0055f * u::m,
            8);
    tube (dl,
          at (-.039f, .048f, -.215f),
          at (.039f, .048f, -.215f),
          .006f * u::m,
          8);
    dl.plain ();
    // Contact shadows, warm reflections on the oil and little bubbles
    // that swell, break and form again. Each has a stable place and phase.
    const auto disc = [&] (position_t centre,
                           meters_t x,
                           meters_t z,
                           DisplayColor inside,
                           DisplayColor outside,
                           int n) {
      dl.normal (world_up);
      const auto edge = [&] (int i) {
        const radians_t a = tau * i / n;
        dl.vertex (centre + shift (along (east, x * libm::cos (a)) +
                                   along (north, z * libm::sin (a))));
      };
      for (int i = 0; i < n; ++i) {
        dl.color (inside);
        dl.vertex (centre);
        dl.color (outside);
        edge (i + 1);
        edge (i);
      }
    };
    const auto done = std::clamp (cooked.numerical_value_in (one), 0.f, 1.f);
    const auto heat =
      std::min (1.f, 4.f * done) *
      std::clamp (2.f - cooked.numerical_value_in (one), 0.f, 1.f);
    const DisplayColor dark (.042f, .029f, .017f);
    const DisplayColor oil (.193f, .114f, .042f);
    const DisplayColor butter (.78f, .51f, .183f);
    const DisplayColor foam (.97f, .856f, .61f);
    eggs = std::clamp (eggs, 0, Pan::room);
    const int count = std::min<int> (Pan::room, eggs + mushrooms.size ());
    const auto slot = [&] (int i) {
      if (fish)
        return at (count <= 1 ? 0.f : (i % 2 ? .066f : -.066f), .0038f, .076f);
      const auto angle = tau * (i + .22f) / std::max (1, count);
      const auto r = (count < 2 ? .0f : count == 2 ? .062f : .087f) * u::m;
      return at (0, .0038f, 0) + shift (along (compass (angle), r));
    };
    const auto fish_z = count ? -.044f : .0f;
    dl.material (.21f, .31f, .54f);
    if (fish)
      disc (at (0, .001f, fish_z), .149f * u::m, .053f * u::m, dark, oiled, 24);
    for (int i = 0; i < count; ++i)
      disc (slot (i) - shift (along (world_up, .0027f * u::m)),
            .065f * u::m,
            .061f * u::m,
            dark,
            oiled,
            14);
    dl.material (.11f, .285f, .43f);
    const auto clock = seconds_value (time);
    for (int i = 0; i < 114; ++i) {
      const auto seed = std::uint32_t (i) * 1543u;
      const auto a = tau * hash_lane (seed, 1);
      const meters_t r =
        (.032f + .107f * std::sqrt (hash_lane (seed, 2))) * u::m;
      const auto beating =
        clock * (.82f + 1.24f * hash_lane (seed, 4)) + hash_lane (seed, 5);
      const auto age = beating - std::floor (beating);
      const auto pulse = 4.f * age * (1.f - age);
      const position_t centre =
        at (0, .0018f, 0) + shift (along (compass (a), r));
      const meters_t spread = (.0028f + .007f * hash_lane (seed, 3)) * u::m;
      disc (centre, spread, spread * .68f, oil, oiled, 7);
      if (pulse * heat < .06f)
        continue;
      const auto bud = centre + shift (along (world_up, .00055f * u::m));
      const meters_t radius = spread * (.18f + .36f * pulse) * heat;
      disc (bud, radius, .82f * radius, oil, butter, 6);
      disc (bud + shift (along (world_up, .00035f * u::m) -
                         along (east, .33f * radius)),
            .24f * radius,
            .29f * radius,
            foam,
            butter,
            5);
    }
    dl.plain ();
    const auto rolled = motion.turned.numerical_value_in (one);
    if (fish && fish->length > 0.f * u::m &&
        std::isfinite (meters_value (fish->length))) {
      // A quick half-turn exposes the newly browned side.
      const meters_t drawn =
        std::clamp (1.5f * fish->length, .256f * u::m, .298f * u::m);
      const auto fit =
        quantity_cast<scale_factor> (drawn / (1.5f * fish->length));
      const meters_t thick =
        drawn * (fish->kind == FishKind::perch || fish->kind == FishKind::roach
                   ? .068f
                   : .053f);
      dl.push ();
      dl.translate (
        at (0.f, .003f + meters_value (thick + motion.flight), fish_z));
      dl.rotate ((count ? .018f : .115f) * u::rad, world_up);
      dl.rotate (pi * rolled, east);
      draw_fish (dl,
                 *fish,
                 at (-.52f * meters_value (drawn), 0, 0),
                 east,
                 -north,
                 fit,
                 .12f * wriggle[one],
                 cooked);
      dl.pop ();
    }
    for (int i = 0; i < eggs && i < count; ++i) {
      // Keep the yolks sunny side up, even as the whites slide.
      const auto around = tau * (i + .18f) / std::max (1, eggs);
      const auto moved =
        slot (i) + shift (along (compass (around), .10f * motion.flight) +
                          along (world_up, .18f * motion.flight));
      dl.material (0.f, .44f, .13f);
      draw_fried_egg (dl,
                      moved,
                      around + 2.f * u::rad,
                      cooked,
                      static_cast<std::uint32_t> (i * 7919 + 13));
      dl.plain ();
    }
    for (std::size_t i = 0; i < mushrooms.size () && eggs + int (i) < count;
         ++i) {
      MushroomSite cap = mushrooms[i];
      const auto turn =
        tau * (i + .2f) / std::max<std::size_t> (1, mushrooms.size ()) +
        (1.46f + .61f * hash_lane (cap.seed, 31)) * u::rad;
      const auto h =
        (.097f + .014f * hash_lane (cap.seed, 32)) * (1.f - .13f * done) * u::m;
      const auto axis = compass (turn);
      cap.scale = quantity_cast<scale_factor> (h / mushroom_stature (cap.kind));
      cap.lean = 1.48f * inclination[u::rad];
      cap.lean_toward = radians_value (turn) * heading[u::rad];
      cap.cooked = cooked;
      dl.push ();
      dl.translate (slot (eggs + int (i)));
      dl.translate (displacement (meters_t {},
                                  .411f * h + motion.flight * (.89f + .14f * i),
                                  meters_t {}));
      dl.rotate (tau * rolled * (i % 2 ? -1.f : 1.f), east);
      dl.rotate ((.64f - .22f * i) * rolled * u::rad, world_up);
      dl.material (.02f, .49f, .145f + .15f * done);
      draw_mushroom (
        dl, cap, position_t {} - shift (along (axis, .57f * h)), true);
      dl.plain ();
      dl.pop ();
    }
    dl.end ();
    dl.pop ();
    dl.state (render::DrawState ());
  }

  void draw_hearth (render::DrawList& dl,
                    const position_t& hearth,
                    proportion_t burn) {
    using namespace camp_parts;
    const auto& centre = position_value (hearth);
    const auto seed = lattice_hash (
      std::lround (centre[0] * 13.f), std::lround (centre[2] * 13.f), 0x6370u);
    const auto hot = burn.numerical_value_in (one);
    const auto up = [] (meters_t h) { return shift (along (world_up, h)); };
    const auto radial = [] (radians_t a, meters_t r) {
      return position_t {} + shift (along (compass (a), r));
    };
    render::DrawState solid;
    solid.cull = false;
    dl.state (solid);
    dl.push ();
    dl.translate (hearth);
    dl.lit (true);
    dl.fogged (true);
    dl.begin (render::Prim::Triangles);
    dl.material (.0f, .88f, .0f);
    // Flattened split fieldstone with a bruised edge. Give each rock
    // its own footprint, frost facets, mineral streaks and buried foot.
    const auto facet = [&] (const position_t& a,
                            const position_t& b,
                            const position_t& c,
                            direction_t expected,
                            DisplayColor tint) {
      const auto cross_v =
        cross (displacement_value (b - a), displacement_value (c - a));
      auto n = length2 (cross_v) > 1.e-13f ? normalized (cross_v)
                                           : direction_value (expected);
      if (dot (n, direction_value (expected)) < 0.f)
        n = -n;
      dl.normal (
        unit_direction (normalized (n + .36f * direction_value (expected))));
      dl.color (tint);
      dl.vertex (a);
      dl.vertex (b);
      dl.vertex (c);
    };
    const auto rock = [&] (position_t place,
                           radians_t yaw,
                           meters_t radius,
                           std::uint32_t key,
                           DisplayColor tint,
                           int sides) {
      std::array<position_t, 10> bottom, waist, top;
      std::array<direction_t, 10> normals;
      const auto x = compass (yaw), z = compass (yaw + .5f * pi);
      const auto flat = .58f + .18f * hash_lane (key, 50);
      for (int k = 0; k < sides; ++k) {
        const auto angle = tau * (k + .28f * hash_lane (key, k)) / sides;
        const auto v = along (x, radius * libm::cos (angle)) +
                       along (z, radius * flat * libm::sin (angle));
        const auto size = .85f + .24f * hash_lane (key, 10 + k);
        const auto rise = .87f + .22f * hash_lane (key, k + 33);
        normals[k] = unit_of (v);
        bottom[k] = place + shift (v * (size * .87f)) - up (.56f * radius);
        waist[k] = place + shift (v * size) + up ((rise - .83f) * radius);
        top[k] = place +
                 shift (v * (size * (.52f + .28f * hash_lane (key, k + 22)))) +
                 up ((rise - .43f) * radius);
      }
      const auto crown =
        place + up (.66f * radius) + shift (along (x, .15f * radius));
      for (int i = 0; i < sides; ++i) {
        const int j = (i + 1) % sides;
        const auto v = normals[i];
        const auto low = scale_display (tint, .47f * scale_factor[one]);
        const auto shade = scale_display (
          tint, (.77f + .31f * hash_lane (key, 90 + i)) * scale_factor[one]);
        facet (bottom[i], bottom[j], waist[i], v, low);
        facet (waist[i], bottom[j], waist[j], v, low);
        facet (waist[i], waist[j], top[i], v, shade);
        facet (top[i], waist[j], top[j], v, shade);
        facet (top[i],
               top[j],
               crown,
               world_up,
               mix_display (shade,
                            DisplayColor (.64f, .60f, .53f),
                            .27f * blend_weight[one]));
      }
    };
    constexpr int stones = 12;
    for (int i = 0; i < stones; ++i) {
      const auto key = seed + 1381u * i;
      const auto a = tau * (i + .22f * hash_lane (key, 72)) / stones;
      const meters_t size = (.117f + .029f * hash_lane (key, 71)) * u::m;
      const auto c = .29f + .14f * hash_lane (key, 70);
      const auto grey = i % 3 ? DisplayColor (c, c * .995f, c * .957f)
                              : DisplayColor (c * 1.1f, c * .906f, c * .84f);
      rock (radial (a, (.427f + .025f * hash_lane (key, 73)) * u::m) +
              up (.055f * u::m),
            a + (.42f + .18f * hash_lane (key, 74)) * pi,
            size,
            key,
            grey,
            8);
      if (hot > .01f) {
        rock (radial (a + .24f * u::rad, .524f * u::m) + up (.015f * u::m),
              a,
              (.036f + .031f * hash_lane (key, 76)) * u::m,
              key + 171u,
              grey,
              5);
      }
    }
    // A blackened scar, then cinders, each with a hotter core.
    const auto bed = position_t {} + up (.027f * u::m);
    constexpr int rim = 28;
    dl.normal (world_up);
    for (int i = 0; i < rim; ++i) {
      const auto a = tau * i / rim;
      dl.color (.071f, .058f, .049f);
      dl.vertex (bed);
      dl.color (.155f, .129f, .102f);
      dl.vertex (radial (a, .434f * u::m) + up (.014f * u::m));
      dl.vertex (radial (tau * (i + 1) / rim, .434f * u::m) +
                 up (.014f * u::m));
    }
    dl.plain ();
    if (hot > .01f) {
      dl.lit (false);
      for (int i = 0; i < 84; ++i) {
        const auto key = seed + i * 499u;
        const auto a = tau * hash_lane (key, 54);
        const auto r = std::sqrt (hash_lane (key, 55));
        const auto c = radial (a, .34f * u::m * r) +
                       up ((.035f + .042f * hash_lane (key, 56)) * u::m);
        const auto size = (.016f + .052f * hash_lane (key, 57)) * u::m;
        const auto glow =
          hot *
          std::clamp (1.38f - 1.11f * r + .27f * hash_lane (key, 58), 0.f, 1.f);
        for (int j = 0; j < 6; ++j) {
          dl.color (.18f + .82f * glow,
                    .064f + .45f * glow * glow,
                    .023f + .047f * glow);
          dl.vertex (c + up (.39f * size));
          dl.color (.102f + .32f * glow, .053f, .031f);
          dl.vertex (c + shift (along (compass (a + tau * j / 6), size)));
          dl.vertex (c + shift (along (compass (a + tau * (j + 1) / 6), size)));
        }
      }
      dl.lit (true);
    }

    // Bark ridges and ember seams on the split logs. The pale end
    // grain is visible even as the centre burns through to charcoal.
    const auto log =
      [&] (position_t a, position_t b, meters_t radius, std::uint32_t key) {
        const auto axis = unit_of (b - a);
        const auto across = unit_of (cross (world_up, axis));
        const auto v = unit_of (cross (axis, across));
        constexpr int ribs = 10;
        const auto n = [&] (int i) {
          return across * libm::cos (tau * i / ribs) +
                 v * libm::sin (tau * i / ribs);
        };
        const auto ray = [&] (int i) {
          return along (n (i),
                        radius * (.86f + .21f * hash_lane (key, i % ribs)));
        };
        for (int j = 0; j < ribs; ++j) {
          const auto n0 = n (j), n1 = n (j + 1);
          const auto p = ray (j), q = ray (j + 1);
          const auto shade =
            (.74f + .54f * hash_lane (key, 11 + j)) * (1.f - .26f * hot);
          const auto bark = scale_display (DisplayColor (.34f, .214f, .123f),
                                           shade * scale_factor[one]);
          dl.normal (unit_of (n0 + n1));
          dl.color (bark);
          dl.vertex (a + shift (p));
          dl.vertex (a + shift (q));
          dl.vertex (b + shift (q));
          dl.vertex (a + shift (p));
          dl.vertex (b + shift (p));
          dl.vertex (b + shift (q));
          dl.normal (-axis);
          dl.color (.62f, .397f, .224f);
          dl.vertex (a);
          dl.color (.386f, .226f, .122f);
          dl.vertex (a + shift (p * .82f));
          dl.vertex (a + shift (q * .82f));
          dl.color (bark);
          dl.vertex (a + shift (p * .82f));
          dl.vertex (a + shift (p));
          dl.vertex (a + shift (q));
          dl.vertex (a + shift (p * .82f));
          dl.vertex (a + shift (q));
          dl.vertex (a + shift (q * .82f));
          // A tilted stick has its sawn end in the heart of the fire.
          // Show the grain through the crust as it chars from inside.
          dl.normal (axis);
          const auto heat =
            hot *
            std::clamp (
              1.8f * dot (axis, world_up).numerical_value_in (one), 0.f, 1.f);
          if (heat > .01f) {
            dl.lit (false);
            dl.color (.36f + .64f * heat, .15f + .47f * heat, .063f);
          }
          dl.vertex (b);
          if (heat > .01f) {
            const auto red = (.32f + .39f * hash_lane (key, 88 + j)) * heat;
            dl.color (.12f + red, .063f + .13f * red, .028f);
          }
          dl.vertex (b + shift (p));
          dl.vertex (b + shift (q));
          dl.lit (true);
          if (hot > .03f) {
            const auto split = a + shift (p * 1.012f);
            const auto start = .09f + .53f * hash_lane (key, 54 + j);
            const auto end = .72f + .27f * hash_lane (key, 67 + j);
            const auto width = .08f + .28f * hash_lane (key, 39 + j);
            dl.lit (false);
            dl.color (.14f + .34f * hot, .039f, .016f);
            dl.vertex (split + shift ((b - a) * start));
            dl.color (.15f + .67f * hot, .035f + .24f * heat, .018f);
            dl.vertex (split + shift ((b - a) * end));
            dl.color (.16f + .84f * hot, .04f + .35f * hot, .027f);
            dl.vertex (split + shift ((b - a) * (.5f * (start + end)) +
                                      (q - p) * width));
            dl.lit (true);
          }
        }
      };
    // Keep the outside of the pile low all the way round the stone
    // ring. A cook can set the pan down from any compass bearing.
    for (int i = 0; i < 3; ++i) {
      const auto a = 1.16f * u::rad + i * pi * .3333f;
      const auto root =
        radial (a, .289f * u::m) + up ((.049f + .024f * i) * u::m);
      const auto tip =
        radial (a + pi, .279f * u::m) + up ((.062f + .021f * i) * u::m);
      log (root, tip, (.04f + .005f * i) * u::m, seed + i * 47u);
    }
    for (int i = 0; i < 4; ++i) {
      const auto a = tau * (i + .21f) / 4;
      log (radial (a, .196f * u::m) + up (.084f * u::m),
           radial (a + 2.58f * u::rad, .064f * u::m) +
             up ((.218f + .089f * hash_lane (seed, i)) * u::m),
           (.028f + .014f * hash_lane (seed, 7 + i)) * u::m,
           seed + i * 163u);
    }
    dl.end ();
    dl.pop ();
    dl.state (render::DrawState ());
  }

  void draw_fire (render::Renderer& renderer,
                  const position_t& hearth,
                  const position_t& camera,
                  proportion_t burn,
                  seconds_t time,
                  scale_factor_t size) {
    using namespace camp_parts;
    if (burn <= 0.01f * proportion[one])
      return;
    const float clock = seconds_value (time);
    const auto wind = WildfireSystem::wind_direction (time);
    const auto pulse = fire_pulse (time).numerical_value_in (one);
    const auto near = length_of (camera - hearth) < 18.f * u::m;
    const auto up_by = [] (meters_t height) {
      return shift (along (world_up, height));
    };
    const render::Texture* disc = soft_disc_texture (renderer);
    static render::DrawList dl;
    dl.clear (hearth);
    // At 70 km even a spark's half-width can vanish if we add it to a
    // world position. Build the whole fire in hearth coordinates.
    dl.translate (hearth);
    dl.scale (size);
    const auto eye =
      position_t {} + shift ((camera - hearth) / size.numerical_value_in (one));
    render::DrawState glow;
    glow.blend = true;
    glow.additive = true;
    glow.depth_write = false;
    glow.cull = false;
    dl.state (glow);
    dl.lit (false);
    dl.fogged (true);
    dl.set_texture (disc);
    dl.begin (render::Prim::Quads);

    // The distant halo is two camera-facing discs. When the lens is
    // inside the halo these planes would slice through the pan and the
    // cook. Let the physical light and bloom carry the close view.
    const auto air =
      burn * band (1.05f * u::m, 3.3f * u::m, length_of (camera - hearth))
               .numerical_value_in (one);
    flame_sprite (dl,
                  eye,
                  position_t {} + up_by (0.37f * u::m),
                  world_up,
                  1.0f * u::m,
                  1.0f * u::m,
                  DisplayColor (1.0f, 0.42f, 0.12f),
                  0.078f * air);
    flame_sprite (dl,
                  eye,
                  position_t {} + up_by (0.53f * u::m),
                  world_up,
                  2.3f * u::m,
                  2.3f * u::m,
                  DisplayColor (1.0f, 0.40f, 0.12f),
                  0.024f * air);

    dl.end ();
    dl.set_texture (flame_texture (renderer));
    dl.begin (render::Prim::Quads);
    const auto to_eye = position_value (eye);
    const auto side =
      std::hypot (to_eye[0], to_eye[2]) > .002f
        ? unit_direction (normalized (Vec3 (to_eye[2], 0, -to_eye[0])))
        : east;
    const auto strength = std::pow (burn.numerical_value_in (one), .69f);
    constexpr int tongues = 13;
    const int folds = near ? 14 : 5;
    for (int i = 0; i < tongues; ++i) {
      const auto phase = (1.493f * i + .37f * i * i) * u::rad;
      const auto angle = tau * i / tongues;
      const bool inner = i % 3 == 0;
      const auto radius =
        ((inner ? .046f : .153f) + .054f * hash_lane (i, 42)) * u::m;
      const auto foot = along (compass (angle), radius);
      const auto wave = time * ((6.8f + .38f * i) * u::rad / u::s) + phase;
      const auto surge =
        (.48f + .29f * pulse + .15f * libm::sin (wave) +
         .08f * libm::sin (phase * 1.5f + time * 4.29f * u::rad / u::s));
      const meters_t height = (inner ? .72f : .43f) * u::m * strength * surge;
      const meters_t spread = (inner ? .094f : .073f) * u::m * strength;
      const auto slice = [&] (int j) {
        const auto h = 1.f * j / folds;
        const auto curl = wave - h * (inner ? 10.1f : 7.3f) * u::rad;
        const meters_t bend =
          (.022f + .039f * h) * u::m *
          (libm::sin (curl) + .44f * libm::cos (1.7f * curl + phase));
        // A narrow neck travels up the sheet, releasing a wisp ahead
        // of it. Vary width more than position so the base stays put.
        const auto neck = .5f + .5f * libm::sin (curl * 1.38f + phase);
        const auto width =
          spread * std::pow (1.f - h, .57f) *
          (1.f + .23f * libm::cos (curl) - .81f * h * neck * neck);
        const auto at = foot * (1.f - .54f * h) +
                        along (world_up, .078f * u::m + h * height) +
                        along (side, bend * h) +
                        along (wind, (.24f - .15f * pulse) * u::m * h * h);
        const auto edge =
          (1.f - smoothstep (.76f, 1.f, h)) * smoothstep (0.f, .14f, h);
        struct Flame {
          displacement_t at;
          meters_t width;
          proportion_t fade;
          DisplayColor color;
        };
        return Flame { at,
                       width,
                       edge * (1.f - .77f * h * neck * neck) * burn,
                       { 1.f, 1.f - .49f * h, .64f * (1.f - h) * (1.f - h) } };
      };
      auto bottom = slice (0);
      for (int j = 1; j <= folds; ++j) {
        const auto top = slice (j);
        const auto put = [&] (const auto& p, int sign, int row) {
          dl.color (p.color, p.fade);
          dl.uv (sign > 0 ? 1 : 0,
                 .83f * row / folds - .93f * clock + .37f * i);
          dl.vertex (p.at + along (side, sign * p.width));
        };
        put (bottom, -1, j - 1);
        put (bottom, 1, j - 1);
        put (top, 1, j);
        put (top, -1, j);
        bottom = top;
      }
    }
    dl.end ();
    dl.set_texture (disc);
    dl.begin (render::Prim::Quads);
    // Specks breaking away from the embers, swept off in the same
    // prevailing breeze as the smoke. Stagger lifetimes and launch speeds.
    for (int i = 0; near && i < 23; ++i) {
      const auto a = hash_lane (i, 31) * tau;
      const auto age =
        clock * (.52f + .57f * hash_lane (i, 32)) + hash_lane (i, 33);
      const auto t = age - std::floor (age);
      const auto spin = a + t * 7.7f * u::rad;
      const auto offset =
        along (compass (a), .18f * u::m) +
        along (side, .085f * t * libm::cos (spin) * u::m) +
        along (world_up,
               (.15f + t * (.55f + .96f * hash_lane (i, 34))) * u::m *
                 strength) +
        along (wind, (.46f * t * t + .076f * t * libm::sin (spin)) * u::m);
      const auto light =
        libm::sin (pi * t) * (.72f + .28f * libm::sin (spin * 3.f));
      const auto drift =
        unit_of (along (world_up, 1.f * u::m) + along (wind, t * .8f * u::m) -
                 along (side, .65f * t * libm::sin (spin) * u::m));
      flame_sprite (dl,
                    eye,
                    position_t {} + shift (offset),
                    drift,
                    (.018f + .023f * light) * u::m,
                    (.008f + .006f * light) * u::m,
                    DisplayColor (1.f, .94f - .53f * t, .26f * (1.f - t)),
                    light * burn);
    }
    // Pockets among the coals brighten at different times.
    for (int i = 0; near && i < 20; ++i) {
      const auto a = tau * hash_lane (i, 51);
      const auto p =
        along (compass (a), (.13f + .16f * hash_lane (i, 50)) * u::m);
      const auto hot =
        .5f + .5f * libm::sin (a + time * (2.f + .23f * i) * u::rad / u::s);
      flame_sprite (dl,
                    eye,
                    position_t {} + shift (p) + up_by (.081f * u::m),
                    world_up,
                    .038f * u::m,
                    .056f * u::m,
                    { 1.f, .22f + .37f * hot, .043f },
                    hot * burn);
    }
    for (int i = 0; i < 2; ++i)
      flame_sprite (dl,
                    eye,
                    position_t {} + up_by ((0.14f + 0.10f * i) * u::m),
                    world_up,
                    0.12f * u::m,
                    0.085f * u::m,
                    DisplayColor (1.0f, 0.94f, 0.78f),
                    (0.54f - 0.18f * i) * burn);
    dl.end ();
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3000);
  }

  void draw_beacon (render::Renderer& renderer,
                    const position_t& hearth,
                    const position_t& camera,
                    proportion_t burn,
                    proportion_t daylight,
                    seconds_t time) {
    using namespace camp_parts;
    if (burn <= 0.01f * proportion[one])
      return;
    const float clock = seconds_value (time);
    const auto up_by = [] (meters_t height) {
      return shift (along (world_up, height));
    };
    const meters_t far = length_of (camera - hearth);
    // Near, the stack burns as several fires together.
    if (far < 220.0f * u::m) {
      draw_fire (renderer, hearth, camera, burn, time);
      for (int i = 0; i < 3; ++i) {
        const radians_t around = tau * i / 3.0f + 0.5f * u::rad;
        draw_fire (renderer,
                   hearth + shift (along (compass (around), 0.32f * u::m)),
                   camera,
                   0.85f * burn,
                   time + 1.7f * u::s * i);
      }
    }
    const render::Texture* disc = soft_disc_texture (renderer);
    static render::DrawList dl;
    dl.clear ();
    dl.lit (false);
    // Far off it would be lost in the haze; it is what is looked for.
    dl.fogged (false);
    dl.set_texture (disc);

    // The smoke: puffs rising up a column that widens and leans off with
    // the wind, each climbing it and fading as it goes.
    render::DrawState smoke;
    smoke.blend = true;
    smoke.depth_write = false;
    smoke.cull = false;
    dl.state (smoke);
    dl.begin (render::Prim::Quads);
    const direction_t wind =
      unit_direction (normalized (Vec3 (0.35f, 0.0f, 0.12f)));
    const proportion_t shade = 0.08f * proportion[one] + 0.5f * daylight;
    constexpr int puffs = 22;
    for (int i = 0; i < puffs; ++i) {
      const proportion_t raw_phase =
        std::fmod (clock * 0.012f + (i + 0.5f) / puffs, 1.0f) * proportion[one];
      const proportion_t t =
        raw_phase < 0.0f * proportion[one] ? raw_phase + whole : raw_phase;
      const float tv = t.numerical_value_in (one);
      const meters_t rise = 2.0f * u::m + as_length (170.0f * u::m * t);
      // Each puff wanders off the column's line by its own swing.
      const meters_t sway = as_length (2.0f * t * rise * 0.05f);
      const displacement_t wander =
        along (east, sway * std::sin (i * 2.3f + clock * 0.1f)) +
        along (north, sway * std::cos (i * 1.7f));
      const position_t middle =
        hearth + up_by (rise) +
        shift (along (
          wind, as_length (rise * (0.25f * proportion[one] + 0.9f * t)))) +
        shift (wander);
      const meters_t size = 1.0f * u::m + 22.0f * u::m * std::sqrt (tv);
      const proportion_t alpha =
        as_share (burn * (0.1f * proportion[one] + 0.4f * daylight) *
                  smoothstep (0.0f, 0.06f, tv) * (whole - t) * (whole - t));
      flame_sprite (dl,
                    camera,
                    middle,
                    world_up,
                    size,
                    size,
                    DisplayColor ((shade * 1.05f).numerical_value_in (one),
                                  shade.numerical_value_in (one),
                                  (shade * 0.94f).numerical_value_in (one)),
                    alpha);
    }
    dl.end ();

    // The glow: warm light over the flames, grown with distance so that
    // it stays some pixels across from the next summit, and brightest in
    // the dark.
    if (far > 40.0f * u::m) {
      render::DrawState glow;
      glow.blend = true;
      glow.additive = true;
      glow.depth_write = false;
      glow.cull = false;
      dl.state (glow);
      dl.begin (render::Prim::Quads);
      const proportion_t flicker = (0.85f + 0.15f * std::sin (clock * 7.3f) *
                                              std::sin (clock * 3.1f + 0.7f)) *
                                   proportion[one];
      const proportion_t dark = whole - 0.8f * daylight;
      const proportion_t grow = band (40.0f * u::m, 400.0f * u::m, far);
      const meters_t size = 1.5f * u::m + 0.0045f * far;
      flame_sprite (dl,
                    camera,
                    hearth + up_by (1.2f * u::m + 0.002f * far),
                    world_up,
                    size * 1.5f,
                    size,
                    DisplayColor (1.0f, 0.55f, 0.18f),
                    as_share (burn * flicker * dark * grow * 0.9f));
      flame_sprite (dl,
                    camera,
                    hearth + up_by (1.5f * u::m + 0.002f * far),
                    world_up,
                    size * 4.0f,
                    size * 4.0f,
                    DisplayColor (1.0f, 0.38f, 0.10f),
                    as_share (burn * flicker * dark * grow * 0.18f));
      dl.end ();
    }
    dl.set_texture (nullptr);
    dl.state (render::DrawState ());
    renderer.draw_list (dl, 0x3100);
  }
}
