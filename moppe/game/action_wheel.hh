#ifndef MOPPE_GAME_ACTION_WHEEL_HH
#define MOPPE_GAME_ACTION_WHEEL_HH

#include <moppe/game/machine.hh>
#include <moppe/game/weather.hh>
#include <moppe/shared/action_wheel.hh>
#include <moppe/shared/world.hh>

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
      radar_station,
      fire_station,
      rally_start,
      downhill_start,
      airfield,
      station,
      ferry,
      lake,
      ski_run,
      cable_car,
      toboggan,
      bank,
      jump_ramp,
      raft,
      kiosk,
      queue,
      dispatch,
      resume,
      controls,
      quit,
      customize,
      weather,
      season,
      next_hour,
      freeze_time,
      run_time,
      mountains,
      forests,
      snow,
      lakes,
      coast,
      layout_seed,
      places,
      town,
      grove,
      peak,
      pond,
      crater,
      undo,
      defaults,
      create_world,
      new_world,
      mushroom,
      egg,
      inspect,
      approach,
      haul,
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
      hola,
      door,
      flame,
      log,
      draft,
      ladle,
      ladder,
      rides,
      chart,
      phone,
      pause,
      view,
      scan,
      leave,
      mail,
      sell,
      basket,
      football,
      target,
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
    enum class Form { dial, kit, notes, pack, outings };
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

  class ActionWheel : public shared::ActionWheel {
  public:
    enum Page {
      road,
      work,
      travel,
      places,
      gear,
      shortcuts,
      menu,
      guide,
      confirm,
      interact,
      world,
      landscape,
      sites
    };
    void offer (Sheet sheet, bool pad = false);
    const Sheet& sheet () const {
      return m_sheet;
    }
    bool outings () const {
      return m_sheet && m_sheet->form == ActionSheet::Form::outings;
    }
    bool reading () const {
      return m_sheet && (m_sheet->form == ActionSheet::Form::notes ||
                         m_sheet->form == ActionSheet::Form::pack);
    }
    Layout layout (points_t width, points_t height) const;
    static const char* title (Page page);
    // The vehicle tabs, in fleet wheel order.
    static constexpr int page_count = 4;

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
    struct WorldSettings {
      hours_t clock;
      std::optional<SkyKind> weather;
      bool frozen;
      Landscape landscape {};
      bool fresh = true;
    };
    std::optional<WorldSettings> settings;
    std::optional<Landscape::Site> placing;
    bool welcome = false;
    static WheelAction site_action (Landscape::Site site) {
      return static_cast<WheelAction::Kind> (WheelAction::town + int (site));
    }
    void main_menu (bool pad, std::optional<WorldSettings> solo = {});
    void adventure_menu (bool driving, bool can_scan);
    bool menu_open () const {
      return open () &&
             (m_page == shortcuts || m_page == menu || m_page == guide ||
              m_page == confirm || m_page == world || m_page == landscape ||
              m_page == sites || outings ());
    }
    bool fleet () const {
      return m_page == road || m_page == work || m_page == travel ||
             m_page == places;
    }
    // Returns true if the choice (or Back) opened another page. Only
    // actions that leave the menu may reach the game.
    bool navigate (std::optional<WheelAction> choice);

    // The cursor asks the same question as a tap, without moving focus
    // or choosing a chapter. A hit is used only against its current page.
    struct Hit {
      enum Kind {
        none,
        outside,
        option,
        mode,
        fleet_tab,
        chapter,
        back,
        depart
      } kind = none;
      int index = 0;
      explicit operator bool () const {
        return kind != none && kind != outside;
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
      bool toboggan = false;
      bool sauna = false;
      bool fukusima = false;
      bool kalna = false;
      bool hola = false;
      bool radar = false, fire = false, airfield = false;
      bool rally = false, downhill = false;
      bool driving = false;
      int badges = 4;
    };
    void vehicles (Machine initial, Destinations available);
    // The hub always explains what confirming a wedge will do.
    bool can_switch () const {
      return fleet () && (m_page != places || m_available.driving);
    }
    void toggle_mode () {
      if (can_switch ())
        m_swap = !m_swap;
    }
    bool swap () const {
      return can_switch () && m_swap;
    }
    const char* mode_label () const {
      if (m_page == places)
        return swap () ? "Keep ride" : "On foot";
      return swap () ? "Bring here" : "Go to ride";
    }
    Destinations destinations () const {
      return open () && fleet () ? m_available : Destinations {};
    }
    void close () {
      *this = {};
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
    WheelAction action (int i) const;
    const char* landscape_value (WheelAction item) const;
    WheelAction selected () const {
      return action (m_index);
    }
    void arrow (Arrow direction);
    void change_page (int step);
    void stick (control_signal_t right, control_signal_t up);
    // Hover selects. A tap inside the ring confirms the highlighted
    // action. A tap on a tab switches group without taking a vehicle.
    bool point (const Layout& l, points_t x, points_t y, bool tap) {
      return point (hit (l, x, y), tap);
    }

  private:
    void set_page (Page page);
    int page_size () const;

    bool m_pad = false;
    Destinations m_available;
    bool m_swap = false;
    std::vector<WheelAction> m_places;
    WheelAction::Kind m_gear = WheelAction::skates;
    Sheet m_sheet;
    bool m_armed = false;
    Page m_page = road;
    int m_parent = 0;
    bool m_confirm_from_creator = false;
  };
}

#endif
