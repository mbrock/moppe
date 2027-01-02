#include <moppe/game/game.hh>
#include <moppe/platform/input.hh>
#include <moppe/render/panels.hh>

#include <iostream>

namespace moppe::game {
  namespace {
    using W = WheelAction;
    struct Trip {
      W picture;
      const char *name, *short_name, *goal, *solo;
      W first, second;
      const char *one, *two, *keys, *pad, *touch;
    };
    constexpr Trip trips[] { { Machine::crane_truck,
                               "The Little Country",
                               "Sand",
                               "Reach the garden",
                               "Fill a gap, then ride across",
                               Machine::crane_truck,
                               Machine::bike,
                               "Dig and tip",
                               "Ride and jump",
                               "A D   Space     /     Arrows",
                               "L1 R1   Y     /     D-pad   A",
                               "Bucket     /     Ride + Jump" },
                             { W::cable_car,
                               "The Last Cable Car",
                               "Cable car",
                               "Three lights to supper",
                               "Follow red flags to Oskars",
                               W::cable_car,
                               W::skis,
                               "Wind the drum",
                               "Start and brake",
                               "W A S D   /   E   Use",
                               "Stick   /   A   Use",
                               "Ski   /   Tap the action" },
                             { W::toboggan,
                               "The Summer Toboggan Run",
                               "Sled",
                               "Land on the raft",
                               "Build a bank, ramp and raft",
                               W::toboggan,
                               W::bank,
                               "Take seat",
                               "Build and send",
                               "Space   Menu     S   Brake",
                               "A   Menu     Stick down   Brake",
                               "Sled menu   /   Brake" },
                             { W::football,
                               "Last Leaves",
                               "Football",
                               "Score in the teal goal",
                               "Shoot past Alex",
                               W::football,
                               W::rally_start,
                               "Pass the ball",
                               "Shoot at goal",
                               "E   Kick     Enter   Add Alex",
                               "Stick   /   A   Kick",
                               "Move   /   Kick" },
                             { W::target,
                               "Sun Clocks",
                               "Bells",
                               "Ring all five bells",
                               "Copy three, then pick two",
                               W::target,
                               W::target,
                               "Play three",
                               "Copy, add two",
                               "Arrows   Space   /   Click",
                               "D-pad   /   A   Ring",
                               "Tap the gold rings" },
                             { Machine::bike,
                               "Two Echoes",
                               "Laps",
                               "Two laps, three matches",
                               "Match your first lap",
                               Machine::bike,
                               W::rally_start,
                               "Set a time",
                               "Match within 2 s",
                               "W   Ride     A D   Turn",
                               "Stick up   /   Steer",
                               "Push up   /   Steer" } };
    bool echo_track (const terrain::DownhillRun& run) {
      return !run.rally && run.jumps.size () >= 2;
    }
  }

  bool MoppeGame::available (OutingId trip) const {
    switch (trip) {
    case OutingId::country:
      return bool (m_places.riga.kalna);
    case OutingId::cable:
      return bool (m_heads_up.ski_run);
    case OutingId::summer:
      return bool (m_run);
    case OutingId::leaves:
      return bool (m_places.city.sports_entrance ());
    case OutingId::sun:
      return true;
    case OutingId::echoes:
      return !generated_world ().trails ().downhills.empty ();
    case OutingId::none:
      return false;
    }
    return false;
  }

  bool MoppeGame::outing_access () const {
    const auto& ui = m_heads_up;
    return !ui.multiplayer_editing && !logic ().m_game_over &&
           !m_company.watching &&
           (ui.wheel.welcome ||
            (ui.wheel.open () && ui.wheel.page () == ActionWheel::menu) ||
            (ui.multiplayer_open && m_inviter) ||
            (!ui.hud.hidden () && !logic ().m_on_moon && !m_opening.active () &&
             !m_point.sauna_camera && !using_spyglass () &&
             play_plan ().in_field () &&
             (!overlay_open () ||
              (m_run && m_run->active () && ui.wheel.sheet ()))));
  }

  void MoppeGame::open_outings () {
    auto sheet = std::make_shared<ActionSheet> ();
    sheet->form = ActionSheet::Form::outings;
    for (const auto& t : trips)
      sheet->options.push_back ({ t.picture, t.short_name });
    sheet->focus =
      std::max (0, int (m_inviter ? m_invitation.outing : m_outing) - 1);
    m_heads_up.gallery.keys = {};
    auto& sand = logic ().m_sand.country;
    sand.left = sand.right = sand.go = sand.back = sand.held = false;
    if (m_heads_up.multiplayer_open)
      close_multiplayer_menu ();
    dismiss_wheel ();
    m_heads_up.wheel.offer (sheet, m_heads_up.using_gamepad);
    m_point.cancel_route ();
    m_live_input.clear ();
    session ().clear_controls ();
    sync_pointer_capture ();
  }

  void MoppeGame::start_outing (OutingId trip, bool together) {
    if (!available (trip))
      return;
    const auto host =
      together && m_inviter && m_invitation.outing == trip ? m_inviter : 0;
    const bool invite = together && !host;
    if (invite && !m_company.link) {
      connect_multiplayer ("");
      if (!m_company.link)
        return;
    }
    if (host)
      m_joined_serial = m_invitation.serial;
    if (m_heads_up.multiplayer_open)
      close_multiplayer_menu ();
    dismiss_wheel ();
    m_first_play = false;
    if (logic ().m_on_moon)
      return_to_earth ();
    m_company.invite = {};
    if (invite)
      m_company.invite = { trip, ++m_invite_serial };
    if (logic ().m_sand.active)
      focus_sand (false);
    if (m_run && m_run->active ())
      m_run->choose (Toboggan::leave);
    auto& gallery = m_heads_up.gallery;
    gallery.active = false;
    if (trip != OutingId::cable)
      logic ().m_cable = {};
    m_outing = trip;
    m_joined = host;
    m_point.cancel_route ();
    m_point.target.reset ();
    m_point.orbiting = false;
    session ().orbit.reset ();
    logic ().m_cam_mode = CAM_CHASE;
    m_live_input.clear ();
    Companionship::leave_ride (session ());
    session ().set_mode (Doing::on_foot ());
    switch (trip) {
    case OutingId::country: {
      const auto& house = m_places.riga.kalna->playhouse;
      const auto feet = house.world (displacement ({ -.35f, 0, 1.42f }));
      travel_to (plan (feet));
      session ().walker ().spawn (feet, -house.forward);
      country::enter (logic ().m_sand);
      logic ().m_sand.country.driving = invite;
      focus_sand (true);
      break;
    }
    case OutingId::cable:
      start_cable ();
      break;
    case OutingId::summer:
      visit_run ();
      break;
    case OutingId::leaves: {
      const auto hall = *m_places.city.sports_entrance ();
      const auto across =
        unit_direction (cross (direction_value (hall.inward), Vec3 (0, 1, 0)));
      const auto centre =
        hall.pavement + plan (along (hall.inward, 7.4f * u::m));
      const auto at =
        centre + plan (along (across, (m_joined ? 2.f : -.9f) * u::m));
      travel_to (at);
      session ().walker ().spawn (world_ground ().on_ground (at), across);
      break;
    }
    case OutingId::sun:
      gallery.reset ();
      gallery.equip ();
      handle_key (platform::Key::G, true, m_heads_up.using_gamepad);
      break;
    case OutingId::echoes: {
      const auto& runs = generated_world ().trails ().downhills;
      const auto trail = std::ranges::find_if (runs, echo_track);
      const auto& run = trail == runs.end () ? runs.front () : *trail;
      session ().set_mode (Doing::driving (Machine::bike));
      travel_to (run.points[run.start]);
      m_heads_up.downhill.phase = DownhillClock::Phase::Idle;
      break;
    }
    case OutingId::none:
      break;
    }
    session ().clear_controls ();
    session ().settle_camera (surface ());
    sync_pointer_capture ();
    m_teleport_cut = true;
    std::cerr << "moppe: outing: " << trips[int (trip) - 1].name
              << (invite     ? " (inviting)"
                  : m_joined ? " (joined)"
                             : "")
              << '\n';
  }

  void MoppeGame::update_outing () {
    const auto& city = m_places.city;
    auto& gallery = m_heads_up.gallery;
    if ((m_outing == OutingId::country && !logic ().m_sand.country.active) ||
        (m_outing == OutingId::cable && !logic ().m_cable.line.outing) ||
        (m_outing == OutingId::summer && (!m_run || !m_run->active ())) ||
        (m_outing == OutingId::sun && !gallery.active) ||
        (m_outing == OutingId::echoes &&
         logic ().m_doing != Doing::driving (Machine::bike)) ||
        (m_outing == OutingId::leaves &&
         (logic ().m_doing != Doing::on_foot () ||
          city.room (session ().walker ().position ()) !=
            AlpineCity::Room::pitch)))
      m_outing = OutingId::none;
    auto& sent = m_company.invite;
    if (!m_company.link || sent.outing != m_outing)
      sent = {};
    if (sent.outing == OutingId::sun) {
      const auto& b = gallery.bells;
      for (int i = 0; i < 3; ++i)
        sent.notes[i] = i < b.count ? b.answer[i] + 1 : 0;
    }
    const auto previous = m_inviter;
    m_inviter = 0;
    bool waiting = false;
    for (const auto& peer : m_company.snapshots ()) {
      const auto& invitation = peer.invite;
      if (invitation.outing == OutingId::none)
        continue;
      if (peer.player == m_joined && invitation.serial == m_joined_serial) {
        if (m_outing == OutingId::sun && invitation.outing == OutingId::sun &&
            !gallery.bells.count && !gallery.bells.friend_call) {
          waiting = std::ranges::contains (invitation.notes, 0);
          if (!waiting) {
            gallery.bells = {};
            gallery.bells.friend_call = invitation.notes;
          }
        }
        continue;
      }
      if (!m_inviter && available (invitation.outing)) {
        m_inviter = peer.player;
        m_invitation = invitation;
      }
    }
    gallery.bells.waiting = waiting;
    auto& dial = m_heads_up.wheel;
    if (m_inviter && !previous && dial.outings ())
      dial.advance (int (m_invitation.outing) - 1 - dial.index ());
  }

  void MoppeGame::draw_outings (render::Renderer& r) {
    auto& ui = m_heads_up;
    auto& wheel = ui.wheel;
    auto& dl = ui.dl;
    auto& text = ui.text;
    const auto* font = ui.hud.font ();
    m_trip_button = m_play_button = m_invite_button = {};
    if (!font || (!wheel.outings () && !outing_access ()))
      return;
    const auto safe = platform::safe_insets ();
    const auto width = display_points (r.width_pts ()) - safe.left - safe.right;
    const auto height =
      display_points (r.height_pts ()) - safe.top - safe.bottom;
    const bool pad = ui.using_gamepad;
    const bool touch = platform::touch_controls () && !pad;
    constexpr DisplayColor ink (.055f, .087f, .136f), paper (1, .965f, .85f),
      gold (1, .796f, .295f), mint (.49f, .93f, .77f);
    dl.clear ();
    text.clear ();
    const render::ui::Overlay overlay (dl);
    const auto label = [&] (points_t x,
                            points_t y,
                            std::string_view words,
                            points_t size,
                            points_t span,
                            DisplayColor colour) {
      auto style = render::ui::make_style (size, colour);
      const auto length = font->measure (words, style) * u::pt;
      if (length > span)
        style.size *= scalar_value (span / length);
      font->draw (text,
                  points_value (x),
                  points_value (y) + .34f * style.size,
                  words,
                  style,
                  render::TextAlign::Center);
    };
    const auto button = [&] (render::ScreenBounds box,
                             W icon,
                             std::string words,
                             DisplayColor background,
                             DisplayColor colour) {
      dl.color (background, .97f);
      render::ui::rounded (dl, box, box.height () * .35f);
      const auto em = box.height () * .36f;
      ui.hud.draw_action (
        text, icon, box.left + em * 1.4f, box.y (), em * 1.55f, colour);
      label (
        box.x () + em, box.y (), words, em, box.width () - em * 3.2f, colour);
    };
    if (wheel.outings ()) {
      const auto& t = trips[wheel.index ()];
      const auto trip = OutingId (wheel.index () + 1);
      const bool tall = height > width;
      const auto x = safe.left + (tall ? width / 2 : width * .73f);
      const auto y = safe.top + (tall ? height * .735f : height * .49f);
      const auto em = std::min ({ (tall ? width : width * .51f) / 18.f,
                                  (tall ? height * .49f : height) / 19.f,
                                  25.f * u::pt });
      const auto side = 8.55f * em;
      dl.color (ink, .95f);
      render::ui::rounded (
        dl, { x - side, y - 8.6f * em, x + side, y + 8.8f * em }, 1.1f * em);
      label (x, y - 7.14f * em, t.name, 1.23f * em, 15.7f * em, paper);
      label (x, y - 5.7f * em, t.goal, em, 15.8f * em, gold);
      label (x,
             y - 4.38f * em,
             std::string ("Solo: ") + t.solo,
             .88f * em,
             15.8f * em,
             paper);
      for (int i : { -1, 1 }) {
        const auto cx = x + i * 4.f * em;
        const auto colour = i < 0 ? gold : mint;
        ui.hud.draw_action (text,
                            i < 0 ? t.first : t.second,
                            cx,
                            y - 1.91f * em,
                            2.18f * em,
                            colour);
        label (cx,
               y - .25f * em,
               i < 0 ? "Player 1" : "Player 2",
               .76f * em,
               7.f * em,
               colour);
        label (cx,
               y + .86f * em,
               i < 0 ? t.one : t.two,
               .94f * em,
               7.2f * em,
               paper);
      }
      label (x,
             y + 2.52f * em,
             touch ? t.touch
             : pad ? t.pad
                   : t.keys,
             .91f * em,
             15.8f * em,
             paper);
      if (available (trip)) {
        m_play_button = {
          x - 7.8f * em, y + 3.65f * em, x - .25f * em, y + 6.08f * em
        };
        m_invite_button = {
          x + .25f * em, y + 3.65f * em, x + 7.8f * em, y + 6.08f * em
        };
        button (m_play_button,
                W::resume,
                touch ? "Play"
                : pad ? "A   Play"
                      : "Enter   Play",
                gold,
                ink);
        const bool joining = m_inviter && m_invitation.outing == trip;
        button (m_invite_button,
                W::mail,
                std::string (touch ? ""
                             : pad ? "Y   "
                                   : "J   ") +
                  (joining ? "Join" : "Invite"),
                mint,
                ink);
      } else
        label (x,
               y + 4.8f * em,
               "Missing here  /  Try the 80 km world",
               em,
               15.5f * em,
               gold);
      if (!m_company.link) {
        m_trip_button = {
          x - 7.8f * em, y + 6.4f * em, x + 7.8f * em, y + 8.45f * em
        };
        button (m_trip_button,
                W::mail,
                !m_company.last_error.empty () ? "No connection / Retry"
                : touch                        ? "Find friends on Wi-Fi"
                : pad                          ? "X   Find friends on Wi-Fi"
                                               : "Tab   Find friends on Wi-Fi",
                paper,
                ink);
      } else {
        label (x,
               y + 7.35f * em,
               m_inviter ? "Invitation: " +
                             std::string (
                               trips[int (m_invitation.outing) - 1].short_name)
               : m_company.snapshots ().empty () ? "Looking for friends"
                                                 : "Friends connected",
               .86f * em,
               15.5f * em,
               mint);
      }
    } else {
      // The sand tray owns the top left for passing the seat or catching.
      const auto& sand = logic ().m_sand;
      const auto x = safe.left + 10.f * u::pt;
      const auto y =
        safe.top + (sand.active && !sand.country.active ? 59.f : 9.f) * u::pt;
      const bool menu = wheel.menu_open () || ui.multiplayer_open;
      const std::string key = touch ? ""
                              : pad ? (menu ? "Y   " : "Menu   ")
                                    : "4   ";
      m_trip_button = {
        x, y, x + (m_inviter ? 196.f : 130.f) * u::pt, y + 44.f * u::pt
      };
      if (touch && touch_mode () == TouchMode::direct) {
        ui.hud.offer ("4", m_inviter ? "Invitation" : "Outings");
      } else if (m_inviter) {
        const auto& t = trips[int (m_invitation.outing) - 1];
        button (m_trip_button,
                W::mail,
                key + "Outings  /  " + t.short_name,
                mint,
                ink);
      } else if (m_company.invite.outing != OutingId::none)
        button (m_trip_button, W::mail, key + "Inviting", ink, mint);
      else
        button (m_trip_button, W::rally_start, key + "Outings", ink, gold);
      if (!menu && m_outing != OutingId::none) {
        std::string cue;
        auto picture = trips[int (m_outing) - 1].picture;
        if (m_outing == OutingId::leaves) {
          const auto& city = m_places.city;
          if (touch)
            ui.hud.offer ("E", "Kick");
          cue = city.autumn () || city.goal_for_player () ? "Goal!"
                : !city.in_reach (session ().walker ().position ())
                  ? "Find the ball"
                  : (touch ? "Kick"
                     : pad ? "A   Kick"
                           : "E   Kick");
        } else if (m_outing == OutingId::sun) {
          const auto& b = ui.gallery.bells;
          cue = b.finished () ? (b.echo () ? "Perfect echo!" : "Song complete!")
                : b.count == 5  ? "Listen"
                : b.count == 4  ? "One bell left"
                : b.count == 3  ? "Two free notes"
                : b.friend_call ? "Copy your friend"
                : b.waiting     ? "Wait for three notes"
                : m_company.invite.outing == OutingId::sun ? "Play three notes"
                                                           : "Copy the rings";
        } else if (m_outing == OutingId::summer) {
          using enum RunState::Phase;
          const auto& run = *m_run;
          const bool riding =
            run.me ? run.seat == run.me : run.view == Toboggan::View::ride;
          cue =
            run.phase == landed ? "On the raft!"
            : run.phase == running && !riding
              ? (run.seat ? "Friend riding" : "Guest riding")
            : run.phase == running           ? (touch ? "Pull back to brake"
                                                : pad ? "Stick down   Brake"
                                                      : "S   Brake")
            : run.phase != ready             ? "Back to the gate"
            : run.seat && run.seat == run.me ? "Ready for launch"
            : !run.seat && run.me && m_company.invite.outing == OutingId::summer
              ? "Take seat"
            : !run.works.bank ? "Build / Bank"
            : !run.works.ramp ? "Build / Ramp"
            : !run.works.raft ? "Build / Raft"
            : run.seat        ? "Send friend"
                              : "Ride";
        } else if (m_outing == OutingId::echoes) {
          using enum DownhillClock::Echo;
          const auto& clock = ui.downhill;
          cue = clock.echo == Quiet       ? "Both laps matched!"
                : clock.echo == Matched   ? "Let go and coast"
                : clock.echo == Answering ? "Lap 2   Match the times"
                : clock.echo == Listening ? "Lap 1   Follow the posts"
                                          : "Outings / Try again";
        }
        if (!cue.empty ())
          button ({ x, y + 49.f * u::pt, x + 184.f * u::pt, y + 89.f * u::pt },
                  picture,
                  cue,
                  ink,
                  paper);
      }
    }
    r.draw_hud_text (text);
    r.draw_hud (dl);
  }
}
