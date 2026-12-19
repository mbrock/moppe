#ifndef MOPPE_GAME_ACTION_WHEEL_HH
#define MOPPE_GAME_ACTION_WHEEL_HH

#include <moppe/game/machine.hh>
#include <moppe/render/dial.hh>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace moppe::game {
  enum class Letter;
  struct PostedRoute;

  // A wedge can name a machine, an action on foot or a menu item.
  // Neither the layout nor its input handling performs that action.
  struct WheelAction {
    enum Kind {
      vehicle,
      skates,
      skis,
      boots,
      pogo,
      station,
      ferry,
      lake,
      ski_run,
      resume,
      controls,
      quit,
      new_world,
      mushroom,
      egg,
      inspect,
      approach,
      hammock,
      cast_line,
      canteen,
      skillet,
      rest,
      chair,
      blanket,
      quilt,
      pack,
      row,
      sauna,
      fukusima,
      kalna,
      door,
      flame,
      log,
      draft,
      ladle,
      ladder,
      sprout,
      spade,
      tree,
      drop,
      back
    } kind;
    Machine machine = Machine::bike;
    constexpr WheelAction (Kind k) : kind (k) {}
    constexpr WheelAction (Machine m) : kind (vehicle), machine (m) {}
    const char* name () const;
  };

  // Owned by the question that is waiting for a choice. Keeping the
  // snapshot with the focused index also identifies the offer a tap saw.
  struct ActionSheet {
    enum class Form { dial, notes, pack };
    struct Option {
      WheelAction icon;
      std::string label;
      std::shared_ptr<const PostedRoute> board {};
    };
    Form form = Form::dial;
    std::string section, title, copy, detail;
    std::optional<int> plate;
    std::optional<Letter> letter;
    std::string reply;
    std::shared_ptr<const PostedRoute> route {};
    std::vector<Option> options;
    int focus = 0;
    bool riding = false;

    std::shared_ptr<const PostedRoute> preview (int index) const {
      if (route)
        return route;
      return index >= 0 && index < int (options.size ()) ? options[index].board
                                                         : nullptr;
    }
  };
  using Sheet = std::shared_ptr<const ActionSheet>;

  class ActionWheel {
  public:
    enum Page { road, work, travel, gear, menu, guide, confirm, interact };
    void offer (Sheet sheet, bool pad = false);
    using Point = std::pair<points_t, points_t>;
    void beside (points_t x, points_t y, std::optional<Point> actor = {}) {
      m_anchor = Point { x, y };
      m_actor = actor;
    }
    const Sheet& sheet () const {
      return m_sheet;
    }
    bool reading () const {
      return m_sheet && m_sheet->form != ActionSheet::Form::dial;
    }
    struct Layout : render::Dial {
      // A zero hub joins two half circles with a strip of the same
      // height. The renderer and hit test both use ratio for the ends.
      bool paired () const {
        return divisions == 2 && boss == proportion_t {};
      }
      points_t tab_x (int i) const {
        return x + (i - 1) * 0.73f * radius;
      }
      points_t tab_y () const {
        return y - radius * 1.17f;
      }
    };
    Layout layout (points_t width, points_t height) const;
    static const char* title (Page page);
    // The vehicle tabs, in fleet wheel order.
    static constexpr int page_count = 3;

    // The guide uses the wheel's focus and buttons. Stack the two
    // columns in portrait and share the tab rectangles with hit testing.
    struct GuideLayout {
      points_t x, y, em;
      bool portrait;
      points_t tab_x (int i) const {
        return x +
               (i - .5f * (chapter_count - 1)) * (portrait ? 5.17f : 8.f) * em;
      }
      points_t tab_y () const {
        return y - (portrait ? 17.4f : 8.3f) * em;
      }
      points_t footer_y () const {
        return y + (portrait ? 18.65f : 10.1f) * em;
      }
      points_t back_x () const {
        return x + 3.65f * em;
      }
    };
    static GuideLayout guide_layout (points_t width, points_t height);
    enum Chapter { basics, adventure, outdoors, gamepad, chapter_count };
    void main_menu (bool pad);
    bool menu_open () const {
      return m_open && (m_page == menu || m_page == guide || m_page == confirm);
    }
    bool fleet () const {
      return m_page == road || m_page == work || m_page == travel;
    }
    // Returns true if the choice (or Back) opened another page. Only
    // actions that leave the menu may reach the game.
    bool navigate (std::optional<WheelAction> choice);

    // The cursor asks the same question as a tap, without moving focus
    // or choosing a chapter. A hit is used only against its current page.
    struct Hit {
      enum Kind { none, option, fleet_tab, chapter, back, depart } kind = none;
      int index = 0;
      explicit operator bool () const {
        return kind != none;
      }
    };
    Hit hit (const Layout&, points_t x, points_t y) const;
    Hit hit (const GuideLayout&, points_t x, points_t y) const;
    bool point (Hit, bool tap);
    bool guide_point (const GuideLayout& l, points_t x, points_t y) {
      return point (hit (l, x, y), true);
    }

    void equipment (WheelAction::Kind gear, bool pad = false);
    struct Destinations {
      bool ferry = false;
      bool lake = false;
      bool ski_run = false;
      bool sauna = false;
      bool fukusima = false;
      bool kalna = false;
    };
    void vehicles (Machine initial, Destinations available);
    // The destination keys stay live across all three vehicle pages.
    Destinations destinations () const {
      return m_open && fleet () ? m_available : Destinations {};
    }
    void close () {
      m_open = false;
      if (m_page == interact) {
        m_page = road;
        m_index = 0;
      }
      m_sheet.reset ();
    }
    bool open () const {
      return m_open;
    }
    bool controller () const {
      return m_pad;
    }
    void controller (bool pad) {
      m_pad = pad;
    }
    Page page () const {
      return m_page;
    }
    int count () const;
    int index () const {
      return m_index;
    }
    WheelAction action (int i) const;
    WheelAction selected () const {
      return action (m_index);
    }
    // HUD angles turn counterclockwise, zero at three o'clock.
    radians_t angle (int i) const;
    void advance (int step);
    enum class Arrow { up, right, down, left };
    void arrow (Arrow direction);
    void change_page (int step);
    void stick (control_signal_t right, control_signal_t up);
    // Hover selects. A tap inside the ring confirms the highlighted
    // action. A tap on a tab switches group without taking a vehicle.
    bool point (const Layout& l, points_t x, points_t y, bool tap) {
      return point (hit (l, x, y), tap);
    }
    void tick (seconds_t dt);
    proportion_t emphasis () const {
      return m_emphasis;
    }

  private:
    void focus (int i);
    int aimed_index (radians_t direction, radians_t margin) const;

    bool m_open = false;
    bool m_pad = false;
    Destinations m_available;
    WheelAction::Kind m_gear = WheelAction::skates;
    Sheet m_sheet;
    std::optional<Point> m_anchor, m_actor;
    bool m_armed = false;
    Page m_page = road;
    int m_index = 0;
    int m_parent = 0;
    seconds_t m_age {};
    proportion_t m_emphasis {};
  };
}

#endif
