#ifndef MOPPE_FLIGHT_SCENE_HH
#define MOPPE_FLIGHT_SCENE_HH

#include <atelier/flight/tiles.hh>
#include <moppe/renderer/core/frames.hh>

#include <moppe/nhal/nhal.hh>

#include <memory>

namespace moppe::flight {
  class Trail;
  class Hikers;

  struct View {
    position_t eye;
    heading_t yaw;
    inclination_t pitch;
    seconds_t time;
    meters_t sea;
    bool synchronous = false;
  };

  struct Drawing {
    std::uint32_t patches = 0;
    std::uint64_t uploads = 0;
    std::uint64_t scrolls = 0;
  };

  class Scene {
  public:
    Scene (nhal::Device& device, terrain::ElevationField field);
    ~Scene ();
    Scene (const Scene&) = delete;
    Scene& operator= (const Scene&) = delete;

    void install (Tiles&& tiles);
    void prepare_walk ();
    void retire (nhal::timeline::Frame frame);
    void draw (nhal::timeline::Frame frame,
               const View& view,
               nhal::Texture chart = {},
               proportion_t opacity = 0.0f * proportion[one],
               const Trail* trail = nullptr);
    Drawing stats () const {
      return m_stats;
    }

  private:
    void resize ();

    nhal::Device& m_device;
    Tiles m_tiles;
    struct DrawLists;
    std::unique_ptr<DrawLists> m_lists;
    std::unique_ptr<Hikers> m_hikers;
    Drawing m_stats;
    nhal::Pipeline m_ground, m_light, m_lake, m_sky, m_reveal;
    nhal::Buffer m_atlas, m_indices;
    nhal::Texture m_weather, m_shadows, m_depth, m_mirror, m_mirror_depth;
    std::uint32_t m_width = 0, m_height = 0;
  };
}

#endif
