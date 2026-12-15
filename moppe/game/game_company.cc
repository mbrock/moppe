// The other players (companionship.hh) as this game meets them: each
// frame's exchange, and making room beside senior peers when first met.

#include <moppe/game/figure.hh>
#include <moppe/game/game.hh>
#include <moppe/game/land.hh>
#include <moppe/game/world_cache.hh>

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

    void MoppeGame::make_room (std::span<const CompanionSnapshot> newly_met) {
      if (!m_company.link)
        return;

      const play_time_t my_play = logic ().m_total_time;
      const std::uint64_t my_id = m_company.link->player ();
      constexpr duration_t seniority_margin = 5.0 * si::second;

      // Symmetric seniority: a player who has been in the world clearly
      // longer keeps their spot; simultaneous launches tie-break by player ID
      // so simultaneous newcomers prefer different spaces.
      int senior_count = 0;
      std::vector<Parking::Neighbour> neighbours;
      const auto consider_peer = [&] (const CompanionSnapshot& peer) {
        const bool they_are_senior =
          peer.play_time > my_play + seniority_margin ||
          (abs (peer.play_time - my_play) <= seniority_margin &&
           peer.player < my_id);
        if (they_are_senior)
          ++senior_count;
        for_each_machine (peer.fleet, [&] (Machine m, const auto& pose) {
          if (m != Machine::jeep || !peer.jeep_in_pickup)
            neighbours.push_back ({ m, pose.position, they_are_senior });
        });
      };

      for (const RemotePeer& peer : m_company.peers)
        if (peer.snapshot)
          consider_peer (*peer.snapshot);
      for (const CompanionSnapshot& arrived : newly_met) {
        const bool already_counted =
          std::ranges::any_of (m_company.peers, [&] (const RemotePeer& p) {
            return p.player == arrived.player && p.snapshot.has_value ();
          });
        if (!already_counted)
          consider_peer (arrived);
      }

      if (!senior_count)
        return;
      const position_t before = session ().bike ().position ();
      m_parking.make_room (parking_lot (), neighbours, senior_count);
      const position_t place = session ().bike ().position ();
      if (place == before)
        return;
      m_spawn_position = place;
      if (logic ().m_doing != Doing::on_foot () ||
          from_spawn (before, session ().walker ().position ()) > 6.0f * u::m)
        return;
      const direction_t heading = session ().bike ().forward ();
      const direction_t side =
        unit_direction (cross (Vec3 (0, 1, 0), direction_value (heading)));
      const auto at = plan (place + quantity_cast<isq::position_vector> (
                                      along (side, 1.8f * u::m)));
      session ().walker ().spawn (world_ground ().on_ground (at), heading);
      logic ().m_fp_eye = session ().walker ().eye_position ();
      m_opening.reaim (session (), surface ());
    }

    void MoppeGame::keep_company (seconds_t interval) {
      if (!m_company.link)
        return;
      const WorldSummary world = this_world_summary ();
      const plan_extent_t period = world_ground ().period ();
      std::vector<std::uint32_t> felled;
      const std::vector<CompanionSnapshot> met = m_company.hear (
        m_mushrooms, world, &m_trunk_field, &felled, &m_wildfire, &period);
      if (m_wildfire.take_extinguished_notice ())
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
                        &m_wildfire);
    }

    void MoppeGame::connect_multiplayer (const std::string& target) {
      m_phone.clear_dispatch ();
      if (m_session && passenger_in (logic ().m_doing)) {
        session ().set_mode (Doing::on_foot ());
        logic ().m_ride_peer = 0;
      }
      m_company.seek (target);
      if (m_company.link && m_ready)
        m_company.link->set_world (this_world_summary ());
    }

    void MoppeGame::disconnect_multiplayer () {
      m_phone.clear_dispatch ();
      if (m_session && passenger_in (logic ().m_doing)) {
        session ().set_mode (Doing::on_foot ());
        logic ().m_ride_peer = 0;
      }
      m_company.disconnect ();
    }

    void MoppeGame::close_multiplayer_menu () {
      if (m_heads_up.multiplayer_editing) {
        m_heads_up.multiplayer_editing = false;
        platform::set_text_input (false);
      }
      m_heads_up.multiplayer_open = false;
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
