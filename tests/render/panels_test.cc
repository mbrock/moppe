#include <moppe/render/label_layout.hh>
#include <moppe/render/panels.hh>

#include <tests/test.hh>

#include <cmath>
#include <numbers>

#ifdef MOPPE_PROFILE_ALLOCATIONS
#include <nxtrt/alloc_trace.hpp>
#endif

namespace moppe::render::ui {
  namespace {
    using u::pt;

    MOPPE_TEST (labels_keep_symbols_and_words_inside_the_sheet) {
      LabelLayout map;
      map.reset ({ {}, {}, 200 * pt, 100 * pt });
      auto label = [&] (points_t x, bool left = false) {
        return map.beside (x, 50 * pt, 8 * pt, 45 * pt, 20 * pt, left);
      };
      auto right = label (100 * pt);
      MOPPE_CHECK (right && right->left == 108 * pt);
      auto left = label (100 * pt, true);
      MOPPE_CHECK (left && left->right == 92 * pt);
      MOPPE_CHECK (label (195 * pt)->right == 187 * pt);
      map.occupied.push_back (*right);
      MOPPE_CHECK (label (100 * pt)->left == left->left);
      map.occupied.push_back (*left);
      MOPPE_CHECK (!label (100 * pt));
      auto above = map.beside (100 * pt, 50 * pt, 12 * pt, 45 * pt, 20 * pt);
      MOPPE_CHECK (above && above->bottom == 38 * pt);
      MOPPE_CHECK (!map.clear (*right));
      map.reset ({ {}, {}, 40 * pt, 100 * pt });
      MOPPE_CHECK (!label (20 * pt));
      MOPPE_CHECK (map.occupied.empty ());
    }

    // Sum absolute areas to catch repeated coverage of translucent edges.
    constexpr auto square_pt = pt * pt;
    using panel_area_t = decltype (1.f * square_pt);

    panel_area_t area (const DrawList& dl) {
      auto& v = dl.vertices ();
      panel_area_t sum {};
      for (std::size_t i = 0; i < v.size (); i += 3) {
        const auto& a = v[i];
        const auto& b = v[i + 1];
        const auto& c = v[i + 2];
        sum += std::abs ((b.px - a.px) * (c.py - a.py) -
                         (b.py - a.py) * (c.px - a.px)) *
               (.5f * square_pt);
      }
      return sum;
    }

    MOPPE_TEST (panels_keep_the_layout_transform_and_restore_the_brush) {
      DrawList dl;
      dl.scale (2.f, 2.f, 1.f);
      dl.color (0, 1, 0, 1);
      dl.state ().blend = true;
      const auto original = dl.state ();
      {
        const Overlay overlay (dl);
        fade (dl,
              { 3 * pt, 5 * pt, 28 * pt, 15 * pt },
              { .1f, .8f, .3f },
              {},
              1.f * opacity[one]);
        MOPPE_CHECK (area (dl) == 1000.f * square_pt);
        MOPPE_CHECK (dl.vertices ().front ().px == 6.f);
        MOPPE_CHECK (dl.vertices ().front ().color.a == 0);
        MOPPE_CHECK (dl.vertices ().back ().color.a == 255);
        MOPPE_CHECK (dl.runs ().size () == 1);
        const auto& state = dl.runs ().front ().state;
        MOPPE_CHECK (state.blend && !state.depth_test && !state.depth_write);
      }
      MOPPE_CHECK (dl.state () == original);
      rectangle (dl, { 5 * pt, 0 * pt, 6 * pt, 1 * pt });
      MOPPE_CHECK (area (dl) == 1004.f * square_pt);
      MOPPE_CHECK (dl.vertices ().back ().color.r == 0);
    }

    MOPPE_TEST (panels_cover_each_corner_once_and_limit_large_radii) {
      DrawList dl;
      const ScreenBounds bounds { {}, {}, 20 * pt, 10 * pt };
      border (dl, bounds, 2 * pt);
      MOPPE_CHECK (area (dl) == 104.f * square_pt);
      dl.clear ();
      border (dl, bounds, 6 * pt);
      MOPPE_CHECK (area (dl) == 200.f * square_pt);
      dl.clear ();
      rounded (dl, bounds, 8 * pt);
      MOPPE_CHECK_NEAR (area (dl).numerical_value_in (square_pt),
                        100.f + 25.f * std::numbers::pi_v<float>,
                        2.1f);
      dl.clear ();
      rounded (dl, {}, 2 * pt);
      disc (dl, {}, {}, {});
      MOPPE_CHECK (dl.empty ());
      stroke_circle (
        dl, {}, {}, 100 * pt, { 1, 0, 0 }, 1.f * opacity[one], 2 * pt);
      MOPPE_CHECK_NEAR (area (dl).numerical_value_in (square_pt),
                        400.f * std::numbers::pi_v<float>,
                        1.2f);
    }

#ifdef MOPPE_PROFILE_ALLOCATIONS
    MOPPE_TEST (panels_reuse_the_recorder_on_a_warm_frame) {
      DrawList dl;
      auto draw = [&] {
        dl.clear ();
        const Overlay overlay (dl);
        for (int i = 1; i < 80; ++i) {
          auto r = i * 2.f * pt;
          rounded (dl, { {}, {}, 400 * pt, 330 * pt }, r);
          disc (dl, 30 * pt, 80 * pt, r);
        }
      };
      draw ();
      auto before = nxtrt::alloc_trace::snapshot ();
      draw ();
      MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == before.calls);
    }
#endif
  }
}
