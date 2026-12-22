#include <moppe/terrain/roadbed.hh>

#include <moppe/correct_math.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>

// The twin of roadbed-at in moppe/renderer/shaders/world/roadbed.lisp,
// which explains the shape. Change the two together.
namespace moppe::terrain {
  namespace bed {
    using Lane = std::uint32_t;
    // A plain share of something, or a place on a noise lattice.
    using ratio_t = quantity<one, float>;

    struct Spot {
      ratio_t x, y;
    };

    std::uint32_t scramble (std::uint32_t v) {
      const auto a = (v ^ (v >> 16)) * 0x7feb352du;
      const auto b = (a ^ (a >> 15)) * 0x846ca68bu;
      return b ^ (b >> 16);
    }

    ratio_t share (blend_weight_t w) {
      return w.numerical_value_in (one) * one;
    }

    blend_weight_t random (Spot cell, Lane lane) {
      const auto word = [] (ratio_t at) {
        return std::uint32_t (std::int32_t (at.numerical_value_in (one)));
      };
      const auto h =
        scramble (word (cell.x) * 0x9e3779b9u ^ word (cell.y) * 0x85ebca6bu ^
                  lane * 0xc2b2ae35u);
      return float (h & 0x00ffffffu) / 16777216.f * blend_weight[one];
    }

    blend_weight_t mix (blend_weight_t a, blend_weight_t b, ratio_t t) {
      return a + (b - a) * t.numerical_value_in (one);
    }

    blend_weight_t noise (Spot p, Lane lane) {
      const auto ease = [] (auto f) {
        return f * f * f * (f * (f * 6.f - 15.f) + 10.f);
      };
      const auto x = floor<one> (p.x), y = floor<one> (p.y);
      const auto u = ease (p.x - x), v = ease (p.y - y);
      return mix (
        mix (random ({ x, y }, lane), random ({ x + 1.f, y }, lane), u),
        mix (random ({ x, y + 1.f }, lane),
             random ({ x + 1.f, y + 1.f }, lane),
             u),
        v);
    }

    blend_weight_t wander (ratio_t at, Lane lane) {
      const auto x = floor<one> (at), f = at - x;
      return mix (random ({ x, 0.f * one }, lane),
                  random ({ x + 1.f, 0.f * one }, lane),
                  f * f * (3.f - 2.f * f));
    }

    template <typename T>
    ratio_t step (T low, T high, T value) {
      const ratio_t t = std::clamp (
        ratio_t ((value - low) / (high - low)), 0.f * one, 1.f * one);
      return t * t * (3.f - 2.f * t);
    }

    ratio_t sway (ratio_t turn) {
      return cr::sin (turn.numerical_value_in (one)) * one;
    }

    ratio_t heap (meters_t offset, meters_t half) {
      const ratio_t u = offset / half;
      const ratio_t b = std::max (0.f * one, 1.f * one - u * u);
      return b * b;
    }

    meters_t
    pothole (meters_t along, meters_t x, meters_t wheel, ratio_t chance) {
      const ratio_t number = floor<one> (.3125f * along / u::m);
      const auto draw = [number] (Lane lane) {
        return share (random ({ number, 0.f * one }, lane));
      };
      const meters_t reach = (.24f + .30f * draw (46)) * u::m;
      const meters_t on =
        along - (3.2f * number + .6f + 2.f * draw (47)) * u::m;
      const auto which = draw (48);
      const auto shift = (2.f * which - floor<one> (2.f * which)) * .30f;
      const meters_t middle = wheel + (shift - .10f) * u::m;
      const meters_t off = which < .5f * one ? x + middle : x - middle;
      const auto u = ratio_t (on / reach);
      const auto v = ratio_t (off / (.76f * reach));
      if (draw (45) > chance)
        return {};
      const meters_t depth = .030f * u::m + .10f * (reach - .24f * u::m);
      return depth *
             (1.f - step (.22f * one, 1.f * one, ratio_t (u * u + v * v)));
    }

    // A tree root across the way, at most one every 1.6 m in each lane.
    // It is thick on the side of its tree and dives under at the other.
    struct Root {
      ratio_t cover;
      meters_t top;
    };

    Root root (meters_t along,
               meters_t x,
               meters_t half,
               ratio_t chance,
               ratio_t pace,
               Lane lane) {
      const ratio_t turn = pace * (along / u::m);
      const ratio_t number = floor<one> (turn);
      const auto draw = [number, lane] (float row) {
        return share (random ({ number, row * one }, lane));
      };
      if (draw (0.f) > chance)
        return {};
      const ratio_t a = x / u::m;
      const meters_t on =
        (turn - number - .32f - .36f * draw (1.f)) / pace * u::m -
        (1.7f * (draw (2.f) - .5f) * a +
         .30f * (share (wander (1.7f * a + 31.f * draw (3.f), lane)) - .5f)) *
          u::m;
      const auto rim = std::min (turn - number, number + 1.f - turn);
      const bool left = draw (4.f) < .5f * one;
      const auto thick = draw (5.f);
      const meters_t girth =
        (.022f + .038f * thick * thick) * u::m *
        (1.f - .7f * step (-.5f * half, 1.1f * half, left ? -x : x));
      // The thin end lies flush with the soil.
      const auto proud = step (.012f * u::m, .036f * u::m, girth);
      const auto shape = heap (on, 2.1f * girth) *
                         step (0.f * one, .16f * one, rim) *
                         (1.f - step (1.3f * u::m, 1.8f * u::m, abs (x)));
      return { shape * proud, 1.1f * girth };
    }
  }

  proportion_t single_track (meters_t half_width) {
    return (1.f - bed::step (2.f * u::m, 2.8f * u::m, half_width))
             .numerical_value_in (one) *
           proportion[one];
  }

  proportion_t on_foot (meters_t half_width) {
    return (1.f - bed::step (.95f * u::m, 1.65f * u::m, half_width))
             .numerical_value_in (one) *
           proportion[one];
  }

  meters_t roadbed_height (const BedSite& site) {
    using namespace bed;
    constexpr auto m = u::m;
    const meters_t half = site.half_width;
    const ratio_t s = site.along / m, a = site.across / m;
    const ratio_t foot = on_foot (half).numerical_value_in (one) * one;
    const ratio_t track = single_track (half).numerical_value_in (one) * one;
    const auto between = [track] (ratio_t wide, ratio_t slim) {
      return wide + (slim - wide) * track;
    };
    const auto walk = [foot] (auto wheels, auto feet) {
      return wheels + (feet - wheels) * foot;
    };
    const meters_t drift =
      (1.f + .35f * foot) *
      (.13f * sway (s * .11f) + .058f * sway (1.7f * one + s * .27f)) * m;
    const meters_t x = site.across - drift;
    // The edges of a walk wander with it.
    const meters_t lateral = site.across - foot * drift;
    const meters_t wheel =
      walk (between (.95f * one, .78f * one), 0.f * one) * m;
    const auto here =
      [s] (proportion_t field, ratio_t reach, ratio_t pace, Lane n) {
        return std::clamp (
          ratio_t (field.numerical_value_in (one) * one +
                   reach * (share (wander (pace * s, n)) - .5f * one)),
          0.f * one,
          1.f * one);
      };
    const auto& ground = site.ground;
    const auto damp = here (ground.damp, .42f * one, .019f * one, 57);
    const auto stone = here (ground.stone, .46f * one, .027f * one, 58);
    const ratio_t care = ground.care.numerical_value_in (one) * one;
    const auto graded =
      (1.f - .5f * track) * (1.f - .5f * foot) *
      step (.66f * one,
            .97f * one,
            ratio_t (care + .40f * (share (wander (.007f * s, 59)) - .5f)));
    const auto clod = share (noise ({ 2.3f * s, 2.9f * a }, 44)) - .5f;
    const auto crumb = share (noise ({ 5.3f * s, 6.1f * a }, 55)) - .5f;
    const auto crust = share (noise ({ 12.f * s, 13.f * a }, 56)) - .5f;
    const auto broad = share (noise ({ .61f * s, .97f * a }, 43)) - .5f;
    const ratio_t rock = ground.rock.numerical_value_in (one) * one *
                         walk (between (.50f * one, .57f * one), 1.f * one) *
                         (1.f - .6f * graded);
    const auto slab = step (
      .48f * one, .62f * one, ratio_t (rock + .70f * broad + .22f * clod));
    const auto sandy =
      (1.f - damp) * (1.f - step (.14f * one, .42f * one, stone));
    const meters_t d =
      abs (abs (x) - wheel) + (.09f * clod + .09f * crumb + .05f * crust) * m;
    const bool left = site.across < meters_t {};
    // The two ruts wear on their own. A walk has only one hollow.
    const auto wear =
      walk (ratio_t (share (wander (.13f * s, x < meters_t {} ? 41 : 42))),
            ratio_t (share (wander (.13f * s, 41))));
    const auto give = (.62f + 1.45f * damp + .55f * sandy) *
                      (1.f - .62f * stone) * (1.f - .74f * graded) *
                      (1.f - .94f * slab);
    const meters_t depth =
      std::min (
        ratio_t (walk (.21f * one, .16f * one)),
        ratio_t (walk (between (.115f * one, .098f * one), .088f * one) * give *
                 (walk (.18f * one, .06f * one) + .95f * share (wear)))) *
      m;
    const meters_t floor_edge = walk (meters_t ((.10f + .06f * damp) * m),
                                      meters_t ((.24f + .10f * damp) * half));
    const meters_t wall_edge = walk (meters_t ((.28f + .09f * damp) * m),
                                     meters_t ((.74f + .14f * damp) * half));
    const auto trough = 1.f - step (floor_edge, wall_edge, d);
    const auto berm =
      heap (d - walk (.45f * m, .98f * half), walk (.21f * m, .28f * half));
    const auto rough = (.72f + .80f * stone) * (1.f - .55f * graded) *
                       (1.f - .25f * foot) * (1.f - .7f * slab);
    const meters_t lumps =
      (rough * (.044f * broad + .026f * clod + .017f * crumb) *
         (1.f - .65f * trough) +
       slab * (.050f * broad + .010f * crumb)) *
      m;

    const meters_t crumbs =
      .011f * crust * (1.f - .4f * trough) * (1.f - .6f * slab) * m;

    const auto barren = step (.62f * one, 1.f * one, stone) * (1.f - damp);
    const auto right = step (-.3f * m, .3f * m, site.across);
    const auto creep = share (wander (.17f * s, 49)) * (1.f - right) +
                       share (wander (.17f * s, 50)) * right;
    const auto ragged = share (noise ({ 1.25f * s, 1.7f * a }, 51)) - .5f;
    // People step round a wet place, and the way grows wider there.
    const meters_t skirt =
      .34f * foot * step (.50f * one, .95f * one, damp) * half;
    const meters_t v = abs (lateral) - half - skirt +
                       (between (.30f, 0.f) * (1.f - .8f * graded) +
                        walk (between (.62f * one, .25f * one), .12f * one) *
                          creep * (1.f - .75f * graded) +
                        walk (.46f * one, .28f * one) * ragged + .13f * crumb -
                        walk (.48f * one, .20f * one) * barren) *
                         m;
    const meters_t mat =
      (.055f + .075f * share (wander (.41f * s, left ? 52 : 53))) *
      (1.f - .4f * foot) * m;
    const auto turf = step (-.045f * m, .085f * m, v) * (1.f - slab);
    const meters_t windrow = heap (v + .36f * m, .30f * m) *
                             (1.f - .75f * foot) *
                             (.022f + .026f * clod + .030f * graded) * m;
    const auto quiet =
      step (.36f * one,
            .62f * one,
            ratio_t (share (wander (.043f * s, 54)) + between (0.f, .17f) +
                     .60f * (.72f - care) - .80f * graded - .40f * barren));
    const auto median =
      step (.22f * one, .52f * one, ratio_t (.80f * quiet + .62f * ragged)) *
      (1.f - step (-.06f * m, .09f * m, abs (x) - (.37f + .26f * ragged) * m)) *
      (1.f - foot) * (1.f - slab);
    // Tussocks stand in the mire, and one steps from one to the next.
    const auto tussock =
      foot * (1.f - slab) * step (.45f * one, .85f * one, damp) *
      step (.13f * one,
            .56f * one,
            ratio_t (.55f * broad + clod + .30f * crumb + .10f * crust));
    const auto apron = 1.f - step (meters_t {},
                                   std::max (site.shoulder, .01f * m),
                                   abs (site.across) - half);
    const meters_t layer =
      between (.030f * one, .015f * one) * (1.f - foot) * m;
    const ratio_t woods = ground.wood.numerical_value_in (one) * one *
                          walk (between (0.f * one, .42f * one), .95f * one) *
                          (1.f - .8f * graded) *
                          (.25f + .85f * share (wander (.11f * s, 63)));
    const auto first = root (site.along, x, half, woods, .625f * one, 61);
    const auto second = root (site.along, x, half, woods, .43f * one, 62);
    const auto raise = [&] (const Root& r) {
      return r.cover * (r.top + .45f * depth * trough) * (1.f - slab);
    };
    return apron * (layer + mat * turf + windrow + lumps + crumbs) +
           walk (.30f * one, .16f * one) * depth * berm + .036f * median * m +
           tussock * (.060f * m + 1.05f * depth * trough) - depth * trough +
           std::max (raise (first), raise (second)) -
           (1.f - .45f * foot) * (1.f - slab) *
             pothole (site.along, x, wheel, .14f + .66f * damp);
  }
}
