#ifndef MOPPE_FLIGHT_HIKERS_HH
#define MOPPE_FLIGHT_HIKERS_HH

#include <moppe/nhal/nhal.hh>
#include <moppe/render/draw.hh>

#include <array>
#include <vector>

namespace moppe::flight {
  class Trail;

  // A frame's posed vertices are shared by the sun, mirror and eye.
  // Only indices and the pipelines persist between frames.
  class Hikers final : public render::DeformedRenderer {
  public:
    static constexpr int shadow_side = 1024;
    using Soles = std::array<std::array<float, 4>, 4>;

    explicit Hikers (nhal::Device& device);
    ~Hikers () override;
    Hikers (const Hikers&) = delete;
    Hikers& operator= (const Hikers&) = delete;

    Soles prepare (const Trail& trail, seconds_t time);
    void draw (bool shadow);
    nhal::Texture shadow () const {
      return m_shadow;
    }

  private:
    bool draw_deformed (const render::DeformedMesh&, std::uint64_t) override;

    struct Pose {
      nhal::Transient skin;
      std::vector<render::DrawList::Run> runs;
    };

    nhal::Device& m_device;
    nhal::Buffer m_indices;
    nhal::Texture m_shadow;
    nhal::Pipeline m_colour, m_light;
    render::DrawList m_recorder;
    std::array<Pose, 2> m_poses;
    std::size_t m_count = 0;
    position_t m_origin {};
  };
}

#endif
