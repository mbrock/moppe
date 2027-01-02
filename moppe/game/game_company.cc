// The other players (companionship.hh) as this game meets them: each
// frame's exchange, and making room beside senior peers when first met.

#include <moppe/game/game.hh>
#include <moppe/game/land.hh>
#include <moppe/game/rest_visits.hh>
#include <moppe/game/world_cache.hh>
#include <moppe/shared/figure.hh>

#include <cmath>

namespace moppe {
  namespace game {
    std::uint32_t MoppeGame::this_world () const {
      return m_company_world_tag;
    }

    WorldSummary MoppeGame::this_world_summary () const {
      const meters_t extent = extent_value (recipe ().extent ())[0] * u::m;
      const std::uint8_t profile =
        static_cast<std::uint8_t> (recipe ().generation_profile ()) + 1;
      const std::uint8_t backend =
        m_generated_world ? static_cast<std::uint8_t> (
                              m_generated_world->evolution_backend ()) +
                              1
                          : 0;
      return {
        .tag = m_company_world_tag,
        .seed = static_cast<std::uint32_t> (recipe ().seed ().value),
        .resolution = static_cast<std::uint16_t> (recipe ().resolution ()),
        .extent_hm = static_cast<std::uint16_t> (
          std::lround (meters_value (extent) / 100.0f)),
        .land_version = static_cast<std::uint16_t> (LAND_VERSION),
        .cache_version = world_cache_version (),
        .profile = profile,
        .backend = backend,
      };
    }

    void MoppeGame::make_room (std::span<const CompanionSnapshot> newly_met,
                               bool placing) {
      if (logic ().m_on_moon || m_customizer.open ())
        return;

      const play_time_t my_play = logic ().m_total_time;
      const std::uint64_t my_id =
        m_company.link ? m_company.link->player () : 0;
      constexpr duration_t seniority_margin = 5.0 * si::second;

      // Symmetric seniority: a player who has been in the world clearly
      // longer keeps their spot; simultaneous launches tie-break by player ID
      // so simultaneous newcomers prefer different spaces.
      int senior_count = 0;
      std::vector<Parking::Neighbour> neighbours;
      const auto consider_peer = [&] (const CompanionSnapshot& peer,
                                      const AvatarCustomization& style) {
        const bool they_are_senior =
          peer.play_time > my_play + seniority_margin ||
          (abs (peer.play_time - my_play) <= seniority_margin &&
           peer.player < my_id);
        if (they_are_senior)
          ++senior_count;
        for_each_machine (peer.fleet, [&] (Machine m, const auto& pose) {
          if (!peer.equip.water_cargo.carries (m) &&
              (m != Machine::jeep || !peer.jeep_in_pickup))
            // Someone already at the wheel always keeps the bay.
            neighbours.push_back (
              { m,
                pose.position,
                they_are_senior || driven_machine (peer.mode) == m ||
                  peer.slung (m),
                style.vehicle_scale (m),
                they_are_senior && driven_machine (peer.mode) == m });
        });
      };

      for (const RemotePeer& peer : m_company.peers)
        if (peer.snapshot)
          consider_peer (*peer.snapshot, peer.dressed);
      for (const CompanionSnapshot& arrived : newly_met) {
        const bool already_counted =
          std::ranges::any_of (m_company.peers, [&] (const RemotePeer& p) {
            return p.player == arrived.player && p.snapshot.has_value ();
          });
        if (!already_counted)
          consider_peer (arrived,
                         arrived.customization ? arrived.customization->avatar
                                               : AvatarCustomization {});
      }

      const position_t before = session ().bike ().position ();
      m_company.parking_marks ^= m_parking.make_room (
        parking_lot (), neighbours, std::max (1, senior_count), placing);
      const position_t place = session ().bike ().position ();
      if (place == before || newly_met.empty ())
        return;
      m_spawn_position = place;
      if (logic ().m_doing != Doing::on_foot () ||
          from_spawn (before, session ().walker ().position ()) > 6.0f * u::m)
        return;
      const direction_t heading = session ().bike ().forward ();
      const direction_t side =
        unit_direction (cross (Vec3 (0, 1, 0), direction_value (heading)));
      const auto size = logic ().m_customization.avatar.scale ();
      const meters_t beside = 1.8f * u::m * size.numerical_value_in (one);
      const auto at = plan (
        place + quantity_cast<isq::position_vector> (along (side, beside)));
      session ().walker ().spawn (world_ground ().on_ground (at), heading);
      logic ().m_fp_eye = session ().walker ().eye_position ();
      m_opening.reaim (session (), surface ());
    }

    void MoppeGame::keep_company (seconds_t interval) {
      if (!m_company.link && !m_places.city.online () && !(m_run && m_run->me))
        return;
      const bool playing = m_company.link && !logic ().m_on_moon &&
                           !(m_run && m_run->active ()) &&
                           logic ().m_doing == Doing::on_foot ();
      m_company.pitch = m_places.city.share_pitch (
        playing ? m_company.link->player () : 0,
        session ().walker ().position (),
        playing ? m_company.snapshots ()
                : std::span<const CompanionSnapshot> {});
      if (m_run && (m_run->me || (m_company.link && m_run->active ()))) {
        const bool shared = m_run->me != 0;
        const auto seat = m_run->seat;
        const auto phase = m_run->phase;
        m_run->meet (m_company.link ? m_company.link->player () : 0,
                     m_company.snapshots ());
        if (m_run->active () && !m_heads_up.wheel.outings () &&
            m_heads_up.wheel.sheet () &&
            (shared != (m_run->me != 0) || seat != m_run->seat ||
             phase != m_run->phase))
          run_menu (Toboggan::ride);
      }
      if (!m_company.link)
        return;
      if (m_run && m_run->active ())
        m_company.run = *m_run;
      else
        m_company.run.reset ();
      auto& clock = m_heads_up.downhill;
      m_company.timing_echo = clock.echo != DownhillClock::Echo::Off;
      m_company.echo = clock.first_lap ();
      if (m_company.timing_echo)
        for (const auto& peer : m_company.snapshots ())
          if (peer.echo)
            clock.answer (*peer.echo);
      const WorldSummary world = this_world_summary ();
      const plan_extent_t period = world_ground ().period ();
      auto& wildfire = session ().firefighting ().wildfire;
      std::vector<std::uint32_t> felled;
      const std::vector<CompanionSnapshot> met = m_company.hear (
        m_mushrooms, world, &m_trunk_field, &felled, &wildfire, &period);
      if (m_places.sauna) {
        auto& room = logic ().m_sauna;
        for (auto action :
             m_company.share_sauna (room.heat, m_places.sauna->at, period))
          room.cue (action);
      }
      if (wildfire.take_extinguished_notice ())
        m_fire_notice_age = 0.0f * u::s;
      for (const std::uint32_t tid : felled) {
        m_forest.mark_felled (tid);
        if (m_renderer)
          m_renderer->remove_forest_tree (tid);
      }
      if (!met.empty ())
        make_room (met);
      for (const PeerChatEvent& ev : m_company.take_chats ()) {
        m_phone.receive_peer_message (outfit_name (ev.outfit),
                                      figure::jacket_colour (ev.outfit),
                                      ev.text,
                                      m_sky.sky ().clock);
      }
      m_company.follow (session (),
                        world,
                        world_ground (),
                        m_sky.day ().turning,
                        interval,
                        &wildfire,
                        m_places.sauna ? &*m_places.sauna : nullptr);
      for (auto& peer : m_company.peers)
        if (peer.snapshot && peer.snapshot->hung)
          riga::recognise_bed (*peer.snapshot, m_places.riga, period);
      if (m_company.link && !m_company.active.empty ())
        riga::yield_seat (session (),
                          m_places.riga,
                          period,
                          m_company.snapshots (),
                          m_company.link->player ());
    }

    void MoppeGame::connect_multiplayer (const std::string& target) {
      m_phone.clear_dispatch ();
      if (m_session)
        Companionship::leave_ride (session ());
      m_company.seek (target);
      if (m_company.link && m_ready)
        m_company.link->set_world (this_world_summary ());
    }

    void MoppeGame::disconnect_multiplayer () {
      m_phone.clear_dispatch ();
      if (m_session)
        Companionship::leave_ride (session ());
      m_company.disconnect ();
    }

    void MoppeGame::step_multiplayer (int delta) {
      const auto row =
        m_heads_up.multiplayer_selection.row (m_company.snapshots ());
      m_heads_up.multiplayer_selection.select (m_company.snapshots (),
                                               row < 0 ? 0 : row + delta);
    }

    void MoppeGame::multiplayer_point (points_t x, points_t y, bool click) {
      if (!m_renderer || m_heads_up.multiplayer_editing)
        return;
      const auto inset = platform::safe_insets ();
      const auto view = m_heads_up.multiplayer_view (hud_world ());
      const auto panel = view.layout (
        m_renderer->width_pts () * u::pt - (inset.left + inset.right),
        m_renderer->height_pts () * u::pt - (inset.top + inset.bottom));
      const int row = panel.hit (x - inset.left, y - inset.top);
      if (row < 0)
        return;
      m_heads_up.multiplayer_selection.select (m_company.snapshots (), row);
      if (!click)
        return;
      const int i = row - Hud::MultiplayerView::connections;
      const bool ride = i >= 0 && view.peers[i].ride &&
                        x - inset.left > panel.x + 113.f * panel.unit;
      handle_key (
        ride ? platform::Key::Mount : platform::Key::Enter, true, false);
    }

    void MoppeGame::multiplayer_action (platform::Key key) {
      using platform::Key;
      const auto friends = m_company.snapshots ();
      const auto found =
        std::ranges::find (friends,
                           m_heads_up.multiplayer_selection.player,
                           &CompanionSnapshot::player);
      if (found == friends.end ())
        return;
      const auto& peer = *found;
      const auto where = m_company.locate (session (), peer);
      if (!where)
        return;
      if (key == Key::Tab) {
        m_heads_up.map.set_waypoint (plan (where->position));
        close_multiplayer_menu ();
        m_company.notice ("Marked your friend's location");
        return;
      }
      if (logic ().m_doing != Doing::on_foot () || logic ().m_on_moon)
        return;

      // Travel on foot. Never bring a whole vehicle down on a friend.
      const bool ride = key == Key::Mount;
      const auto vehicle = driven_machine (peer.mode);
      if (ride && (!vehicle || !seat_available (peer, *vehicle, friends)))
        return;
      const auto& forward = direction_value (where->heading);
      const auto level = Vec3 (forward[0], 0, forward[2]);
      const auto f =
        length2 (level) > 1e-6f ? normalized (level) : Vec3 (0, 0, 1);
      const auto ahead = unit_direction (f);
      const auto across = unit_direction (cross (Vec3 (0, 1, 0), f));
      const bool large =
        vehicle || passenger_in (peer.mode) || peer.mode.on_transit ();
      const bool gliding = peer.walker && peer.walker->runners.equipped ();
      const auto offset =
        large ? along (across, 4.8f * u::m) - along (ahead, 2.f * u::m)
              : along (across, 2.45f * u::m) +
                  along (ahead, (gliding ? -2.15f : 2.15f) * u::m);
      const auto next =
        where->position + quantity_cast<isq::position_vector> (offset);
      close_multiplayer_menu ();
      auto& state = logic ();
      state.m_look_yaw = {};
      state.m_look_pitch = {};
      // Map travel releases the line, hose and rope, and finds open ground.
      travel_to (plan (next));
      if (ride) {
        take_seat (session (), peer, *vehicle);
      } else {
        const auto feet = session ().walker ().position ();
        // Frame them just off our shoulder. Aiming exactly at the
        // friend hides them behind our backpack in the chase camera.
        // On ice, start alongside, moving in the same direction.
        const position_t target =
          where->position + quantity_cast<isq::position_vector> (
                              along (ahead, (large ? 3.f : 2.1f) * u::m));
        session ().walker ().spawn (
          feet,
          gliding
            ? ahead
            : unit_direction (position_value (target) - position_value (feet)));
      }
      m_live_input.clear ();
      session ().clear_controls ();
      session ().settle_camera (surface ());
      m_teleport_cut = true;
    }

    void MoppeGame::open_multiplayer_menu () {
      m_heads_up.multiplayer_from_menu = m_heads_up.wheel.menu_open ();
      dismiss_wheel ();
      m_heads_up.map.show (MapSheet::View::Closed);
      m_heads_up.multiplayer_open = true;
      m_heads_up.multiplayer_selection.select (
        m_company.snapshots (),
        m_company.active.empty () ? 0 : Hud::MultiplayerView::connections);
      sync_pointer_capture ();
      session ().clear_controls ();
      if (m_heads_up.multiplayer_input.empty () &&
          !m_company.target_address.empty ())
        m_heads_up.multiplayer_input = m_company.target_address;
      m_live_input.clear ();
    }

    void MoppeGame::close_multiplayer_menu () {
      if (m_heads_up.multiplayer_editing) {
        m_heads_up.multiplayer_editing = false;
        platform::set_text_input (false);
      }
      m_heads_up.multiplayer_open = false;
      sync_pointer_capture ();
    }

    void MoppeGame::close_phone () {
      if (!m_phone.open ())
        return;
      m_phone.set_open (false, phone_context ());
      if (!m_heads_up.multiplayer_editing)
        platform::set_text_input (false);
      sync_pointer_capture ();
    }
  }
}
