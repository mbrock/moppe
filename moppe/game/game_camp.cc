// What the walker does by hand, as the HUD and the scripts ask after it
// (the doing is the session's step, surroundings.hh).

#include <moppe/game/figure.hh>
#include <moppe/game/game.hh>

namespace moppe {
  namespace game {
    namespace {
      DisplayColor phone_jacket_colour (Outfit outfit) {
        const auto names = figure::colour_names ();
        for (std::size_t c = 0; c < names.size (); ++c)
          if (std::string_view (names[c]) == "jacket")
            return figure::outfit_colour (c, outfit);
        return DisplayColor (0.24f, 0.72f, 0.44f);
      }
    }
    Surroundings MoppeGame::surroundings (const AnimalGround* animals) const {
      return {
        .world = &world (),
        .surface = &surface (),
        .water = generated_world ().water_view (),
        .trunks = &m_trunk_field,
        .mushrooms = &m_mushrooms,
        .places = &m_places.layout,
        .bus = &m_places.bus,
        .nests = m_places.nests,
        .egg_seed = m_places.egg_seed (),
        .animal_ground = animals,
        .day_pace = m_sky.day ().pace,
        .day_turning = m_sky.day ().turning,
        .daylight = m_sky.sky ().daylight,
        .companions = m_company.snapshots (),
        .companion_clock = m_company.hours >= clock_time (0.0)
                             ? std::optional (m_company.hours)
                             : std::nullopt,
      };
    }

    PhoneContext MoppeGame::phone_context () const {
      PhoneContext ctx;
      if (!m_generated_world || !m_session)
        return ctx;
      const GameLogicState& st = logic ();
      const position_t subject = session ().subject_position ();
      const plan_position_t here = plan (subject);
      const meters_t elev_asl =
        static_cast<float> (position_value (subject)[1]) * u::m;
      const meters_t ground_y =
        terrain::surface_elevation_value (world_ground ().elevation (here)) *
        u::m;
      ctx.doing = st.m_doing;
      ctx.speed = session ().subject_speed_kmh ();
      ctx.elevation_asl = elev_asl;
      ctx.altitude_agl = std::max (0.0f * u::m, elev_asl - ground_y);
      ctx.clock = m_sky.sky ().clock;
      ctx.rain =
        std::clamp (st.m_weather.rain.numerical_value_in (one), 0.0f, 1.0f) *
        proportion[one];
      ctx.cloudiness =
        st.m_cloudiness.numerical_value_in (one) * proportion[one];
      ctx.basket_mushrooms = st.m_basket.total ();
      ctx.basket_eggs = st.m_basket.eggs;
      ctx.fish_total = st.m_fishing.creel.kept ();
      ctx.wildfire_count = static_cast<int> (m_wildfire.active_count ());
      ctx.wildfire_clusters = static_cast<int> (
        m_wildfire.active_clusters (m_places.layout.period).size ());
      ctx.camping = st.m_camp.hung || hearth_laid (st.m_camp);
      ctx.multiplayer_online = m_company.link != nullptr;
      ctx.self_jacket = phone_jacket_colour (m_company.outfit);
      const plan_extent_t period = m_places.layout.period;
      ctx.dist_from_home = length (
        terrain::torus_offset (here, plan (m_home_base_position), period));

      // Nearest named place across the road network.
      const terrain::RoadNetwork& roads = generated_world ().roads ();
      meters_t best_dist = 1e6f * u::m;
      for (std::size_t i = 0;
           i < roads.places.size () && i < m_place_names.size ();
           ++i) {
        if (roads.places[i].kind == terrain::RoadPlace::Kind::Trailhead)
          continue;
        const meters_t d =
          length (terrain::torus_offset (here, roads.places[i].at, period));
        if (d < best_dist) {
          best_dist = d;
          ctx.nearest_place = m_place_names[i];
          ctx.place_distance = d;
        }
      }

      // Connected multiplayer friends.
      for (const RemotePeer& peer : m_company.peers) {
        if (!peer.snapshot)
          continue;
        const CompanionSnapshot& theirs = *peer.snapshot;
        position_t peer_pos = theirs.fleet.bike.position;
        if (theirs.mode == Doing::on_foot () && theirs.walker)
          peer_pos = theirs.walker->position;
        else if (theirs.mode == Doing::gliding () && theirs.glider)
          peer_pos = theirs.glider->position;
        else if (theirs.mode == Doing::pogoing () && theirs.pogo)
          peer_pos = theirs.pogo->position;
        else if (theirs.mode == Doing::parachuting () && theirs.parachute)
          peer_pos = theirs.parachute->position;
        else if (const std::optional<Machine> m =
                   driven_machine (theirs.mode)) {
          visit (theirs.fleet, *m, [&] (Machine, const auto& pose) {
            peer_pos = pose.position;
          });
        }
        ctx.peers.push_back (PhonePeerInfo {
          .player = peer.player,
          .name = outfit_name (peer.outfit),
          .jacket = phone_jacket_colour (peer.outfit),
          .doing = theirs.mode,
          .distance =
            length (terrain::torus_offset (here, plan (peer_pos), period)),
        });
      }
      return ctx;
    }

    HudWorld MoppeGame::hud_world () const {
      return { .session = session (),
               .world = generated_world (),
               .ground = world_ground (),
               .around = surroundings (),
               .company = m_company,
               .mushrooms = m_mushrooms,
               .places = m_places.layout,
               .bus = m_places.bus,
               .place_names = m_place_names,
               .home_base = m_home_base_position,
               .sky = m_sky.sky (),
               .wildfire = &m_wildfire,
               .fire_truck = &logic ().m_equip.fire_truck,
               .harvester = &logic ().m_equip.harvester,
               .rally_car = &logic ().m_equip.rally_car,
               .customizer = &m_customizer,
               .customization = &m_customization,
               .rescue_cutscene = &m_rescue_cutscene,
               .base = &m_places.base,
               .phone = &m_phone,
               .phone_context = phone_context (),
               .fire_notice_age = m_fire_notice_age };
    }

    ScriptStage MoppeGame::script_stage () {
      return { .session = session (),
               .ground = world_ground (),
               .around = surroundings (),
               .places = m_places,
               .mushrooms = m_mushrooms,
               .spawn = m_spawn_position,
               .cameras = m_capture_camera,
               .renderer = m_renderer };
    }

    bool MoppeGame::lying_down () const {
      const Camp& camp = logic ().m_camp;
      return camp.hung && logic ().m_doing == Doing::on_foot () &&
             hammock_load (camp, logic ().m_total_time) >
               0.5f * proportion[one];
    }
  }
}
