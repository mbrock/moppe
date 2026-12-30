#ifndef MOPPE_GAME_SCENE_LIGHTS_HH
#define MOPPE_GAME_SCENE_LIGHTS_HH

#include <moppe/render/local_light.hh>
#include <moppe/shared/machine_id.hh>

#include <cstddef>
#include <span>
#include <vector>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  class BusLine;
  struct CarPose;
  struct CompanionSnapshot;
  struct FrameView;
  class GameSession;
  struct RoadSignals;
  struct WorldGround;
  namespace traffic {
    struct Driver;
  }

  // Assemble the room, road and vehicle lights after the camera settles.
  // The lens draw and the renderer borrow the same finished list through
  // the end of the frame.
  class SceneLights {
  public:
    SceneLights ();
    ~SceneLights ();
    SceneLights (const SceneLights&) = delete;
    SceneLights& operator= (const SceneLights&) = delete;

    void reset (std::size_t buses);
    void add (const render::LocalLight& lamp) {
      m_sources.push_back (lamp);
    }
    void add_fire (const FrameView& frame,
                   position_t hearth,
                   proportion_t burn,
                   scale_factor_t size = 1.f * scale_factor[one]);
    void add_city_car (Machine kind, const CarPose& car, RoadSignals signals);
    void add_traffic (const FrameView& frame,
                      const GameSession& session,
                      std::span<const CompanionSnapshot> peers,
                      const BusLine& line,
                      plan_extent_t period,
                      const WorldGround& ground,
                      bool rescue);
    std::span<const render::LocalLight> view () const& {
      return m_sources;
    }
    std::span<const render::LocalLight> view () const&& = delete;

  private:
    std::vector<traffic::Driver> m_drivers;
    std::vector<render::LocalLight> m_sources;
  };

  void draw_vehicle_lamps (render::Renderer& renderer, const FrameView& frame);
}

#endif
