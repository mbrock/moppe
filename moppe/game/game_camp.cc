// What the walker does by hand, as the HUD and the scripts ask after it
// (the doing is the session's step, surroundings.hh).

#include <moppe/game/game.hh>

namespace moppe {
  namespace game {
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
