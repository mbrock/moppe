#pragma once

#include <moppe/render/dial.hh>

#include <optional>

namespace moppe::shared {
  // Applications own the choices. The dial only needs their count and focus.
  class ActionWheel {
  public:
    void offer (int count, int focus = 0);
    bool open () const {
      return m_count > 0;
    }
    void close () {
      *this = {};
    }
    int count () const {
      return m_count;
    }
    using Point = std::pair<points_t, points_t>;
    void beside (points_t x, points_t y, std::optional<Point> actor = {}) {
      m_anchor = Point { x, y };
      m_actor = actor;
    }
    struct Layout : render::Dial {
      // A zero hub joins two half circles with a strip of the same
      // height. The renderer and hit test both use ratio for the ends.
      bool paired () const {
        return divisions == 2 && boss == proportion_t {};
      }
      bool contains (points_t px, points_t py) const;
      points_t tab_x (int i) const {
        return x + (i - 1.5f) * .54f * radius;
      }
      points_t tab_y () const {
        return y - radius * 1.22f;
      }
    };
    int index () const {
      return m_index;
    }
    // HUD angles turn counterclockwise, zero at three o'clock.
    radians_t angle (int i) const;
    void advance (int step);
    enum class Arrow { up, right, down, left };
    void arrow (Arrow direction);
    void tick (seconds_t dt);
    proportion_t emphasis () const {
      return m_emphasis;
    }
    enum class Style { nearby, overhead, centred };
    Layout
    layout (points_t width, points_t height, Style style = Style::nearby) const;
    std::optional<int> option (const Layout&,
                               points_t x,
                               points_t y,
                               bool confirmation = false) const;
    bool point (const Layout&, points_t x, points_t y, bool tap);

  protected:
    int m_count = 0;
    void focus (int i);
    int aimed_index (radians_t direction, radians_t margin) const;
    std::optional<Point> m_anchor, m_actor;
    int m_index = 0;
    seconds_t m_age {};
    proportion_t m_emphasis {};
  };
}
