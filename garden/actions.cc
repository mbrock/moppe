#include "garden.hh"

namespace moppe::garden {
  namespace {
    using A = Action;

    Icon icon_for (Kind kind) {
      switch (kind) {
      case Kind::fruit:
      case Kind::broadleaf:
      case Kind::spruce:
        return Icon::tree;
      case Kind::bed:
      case Kind::compost:
      case Kind::path:
      case Kind::patio:
        return Icon::spade;
      case Kind::house:
      case Kind::shed:
        return Icon::house;
      case Kind::post:
      case Kind::fence:
        return Icon::log;
      case Kind::bench:
        return Icon::chair;
      case Kind::barrel:
        return Icon::drop;
      default:
        return Icon::sprout;
      }
    }
  }

  void Garden::draw_cursor (render::Renderer& r) {
    using Cue = game::CursorCue;
    auto cue = Cue::point;
    const auto [x, y] = *m_cursor;
    if (m_wheel.open ())
      cue = Cue::menu;
    else if (m_dragged && m_down)
      cue = Cue::drag;
    else if (!m_inspect.conflict.empty ())
      cue = Cue::blocked;
    else if (!m_inspect.fixture.empty () || m_panel.button (x, y) ||
             (!m_inspect.placing && bed_here ()))
      cue = Cue::choose;
    m_curves.clear ();
    if (m_walk_tap.time >= seconds_t {})
      game::append_tap (
        m_curves, m_walk_tap.x, m_walk_tap.y, m_view.elapsed - m_walk_tap.time);
    game::append_cursor (m_curves, x, y, cue);
    r.draw_hud_curves (m_curves);
  }

  namespace {
    position_t backpack (const Gardener& g) {
      return moved (g.feet (), displacement ({}, 1.15f * u::m, {}));
    }
  }

  bool Garden::actor_hit () const {
    if (m_view.mode != Mode::garden)
      return false;
    const auto frame = camera ();
    const auto delta = backpack (m_person) - frame.eye;
    const auto ray = frame.ray (m_x, m_y);
    const auto along_ray =
      dot (displacement_value (delta), direction_value (ray)) * u::m;
    return along_ray > meters_t {} &&
           (delta - along (ray, along_ray)).magnitude () < .37f * u::m;
  }

  void Garden::pack () {
    cancel ();
    m_view.hud = true;
    m_view.help = false;
    m_held.clear ();
    const auto frame = camera ();
    m_inspect.menu = frame.screen (backpack (m_person))
                       .value_or (Vec2 (points_value (frame.width) / 2,
                                        points_value (frame.height) / 2));
    offer (Page::pack);
  }

  std::optional<Garden::Choice> Garden::house_action () const {
    if (!m_view.on_foot () ||
        (m_site.interior.doors.empty () && !m_site.interior.stairs))
      return {};
    const auto frame = camera ();
    const auto ray = frame.ray (m_x, m_y);
    if (m_person.stair_hit (frame.eye, ray))
      return Choice { A::stairs, 0 };
    if (auto door = m_person.door_hit (frame.eye, ray)) {
      if (m_person.doors ()[*door].open)
        return Choice { A::toggle_door, *door };
      return Choice { A::enter, *door };
    }
    return {};
  }

  std::string Garden::house_label (Choice c) const {
    if (c.action == A::stairs)
      return m_person.upstairs () ? "Go downstairs" : "Go upstairs";
    if (c.action == A::toggle_door)
      return "Close door";
    return (m_person.indoors () ? "Go outside · " : "Enter · ") +
           m_site.interior.doors[c.arg].name;
  }

  void Garden::offer (Page page) {
    m_choices.clear ();
    auto add =
      [&] (Icon icon, std::string_view text, Action action, int arg = 0) {
        m_choices.push_back ({ action, arg, icon, std::string (text) });
      };
    auto branch = [&] (Icon icon, std::string_view text, Page sub) {
      add (icon, text, A::none, int (sub));
    };
    auto fitting = [&] (const Chore& t) {
      add (t.door ? Icon::door : Icon::drop,
           t.label (m_person.supply ().service),
           A::use_fixture,
           t.id ());
    };
    auto change_view = [&] {
      const bool eye = m_view.mode == Mode::walk;
      add (Icon::inspect,
           eye ? "Overhead" : "Eye level",
           eye ? A::garden : A::walk);
    };
    if (page == Page::pack) {
      if (auto t = m_person.nearby ())
        fitting (*t);
      if (m_person.water ().carrying ())
        for (const auto& t : m_person.tasks ())
          if (t.target.radius == meters_t {})
            fitting (t);
      const auto& home = m_site.interior;
      if (m_person.indoors () && home.stairs)
        add (Icon::ladder, house_label ({ A::stairs, 0 }), A::stairs);
      if (!m_person.indoors () && m_view.visibility.proposed) {
        for (int i = 0; i < int (m_plan.items.size ()); ++i)
          if (m_plan.items[i].kind == Kind::bed) {
            add (Icon::sprout, "Walk to beds", A::visit_bed, i);
            break;
          }
      }
      if (!m_person.upstairs () && !home.doors.empty ())
        branch (Icon::door,
                m_person.indoors () ? "Go outside" : "Go inside",
                Page::doors);
      if (m_person.supply ().installed () && !m_person.indoors ())
        add (Icon::drop, "Water supply", A::water);
      change_view ();
      branch (Icon::approach, "Change avatar", Page::avatars);
      add (Icon::pack, "Layouts", A::layouts);
      add (Icon::controls, "Controls", A::help);
    } else if (page == Page::avatars) {
      for (int i = 0; i < int (looks.size ()); ++i)
        add (Icon::approach, looks[i].name, A::avatar, i);
      add (Icon::back, "Back", A::close);
    } else if (page == Page::doors) {
      const auto& doors = m_site.interior.doors;
      for (int i = 0; i < int (doors.size ()); ++i)
        add (Icon::door, doors[i].name, A::enter, i);
      add (Icon::back, "Back", A::close);
    } else if (page == Page::ground) {
      if (auto h = house_action ()) {
        if (h->action == A::stairs)
          add (Icon::ladder, house_label (*h), A::stairs);
        else {
          add (Icon::approach,
               m_person.indoors () ? "Go outside" : "Go inside",
               A::enter,
               h->arg);
          add (Icon::door,
               m_person.doors ()[h->arg].open ? "Close" : "Open",
               A::toggle_door,
               h->arg);
        }
      } else if (auto t = fixture ()) {
        fitting (*t);
        for (const auto& other : m_person.tasks ())
          if (other.id () != t->id () &&
              (other.target.at - t->target.at).magnitude () < 1.f * u::m)
            fitting (other);
        add (Icon::inspect, "Water supply", A::water);
      } else if (digger_hit ()) {
        add (Icon::spade, "Ride digger", A::digger);
      } else if (m_person.indoors ()) {
        if (m_inspect.at)
          add (Icon::approach, "Walk here", A::walk_to);
        if (m_site.interior.stairs)
          add (Icon::ladder, house_label ({ A::stairs, 0 }), A::stairs);
        change_view ();
      } else if (m_inspect.at) {
        const auto p = *m_inspect.at;
        if (auto bed = bed_here (); bed && !m_view.editing_site) {
          branch (Icon::sprout, "Sow", Page::plant);
          add (Icon::spade, "Mulch", A::mulch_menu, 1);
        } else if (m_site.parcel.contains (p)) {
          branch (Icon::sprout, "Grow", Page::grow);
          branch (Icon::spade, "Build", Page::build);
        }
        if (m_view.visibility.proposed && m_plan.find (p))
          add (Icon::controls, "Edit", A::edit);
        add (Icon::approach, "Walk here", A::walk_to);
        add (Icon::inspect, "Inspect sun", A::inspect);
        add (Icon::ladder, "Measure", A::start_ruler);
      }
      if (m_choices.size () < 2)
        add (Icon::back, "Back", A::close);
    } else {
      if (page == Page::plant) {
        for (int i = 1; i < int (std::size (crops)); ++i)
          add (Icon::sprout, name (crops[i]), A::sow, i);
        add (Icon::spade, "Clear crop", A::sow);
      } else {
        for (auto k :
             tools (page == Page::grow ? Collection::grow : Collection::build))
          if (!m_view.editing_site || site_feature (k))
            add (icon_for (k), tool (k).name, A::place, int (k));
      }
      add (Icon::back, "Back", A::close);
    }
    if (m_choices.size () < 2)
      return cancel ();
    show ();
  }

  void Garden::show () {
    m_wheel.offer (int (m_choices.size ()));
    const auto anchor = *m_inspect.menu;
    std::optional<shared::ActionWheel::Point> actor;
    if (m_view.mode == Mode::garden)
      if (auto p = camera ().screen (backpack (m_person)))
        actor = { p->x () * u::pt, p->z () * u::pt };
    m_wheel.beside (anchor.x () * u::pt, anchor.z () * u::pt, actor);
  }

  void Garden::back () {
    if (m_parent.empty ())
      return cancel ();
    // Keep the original question even after pointing at a different wedge.
    m_choices = std::move (m_parent);
    m_parent.clear ();
    show ();
  }

  void Garden::choose () {
    const auto& choice = m_choices.at (m_wheel.index ());
    const auto action = choice.action;
    const auto arg = choice.arg;
    if (action == A::close)
      return back ();
    if (action == A::none) {
      m_parent = std::move (m_choices);
      return offer (Page (arg));
    }
    m_wheel.close ();
    m_parent.clear ();
    if (action != A::mulch_menu)
      m_inspect.menu.reset ();
    act (action, arg);
  }

  void Garden::point_wheel (bool tap) {
    const auto frame = camera ();
    const auto dial = m_wheel.layout (frame.width, frame.height);
    if (m_wheel.point (dial, m_x, m_y, tap))
      choose ();
    else if (tap)
      back ();
  }
}
