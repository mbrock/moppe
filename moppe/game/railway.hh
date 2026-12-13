#ifndef MOPPE_GAME_RAILWAY_HH
#define MOPPE_GAME_RAILWAY_HH

#include <moppe/game/input_frame.hh>
#include <moppe/render/renderer.hh>

namespace moppe::game {
  struct FrameCameraReading;
  class Hud;

  class Railway {
  public:
    // True when boarding, alighting or changing seats cuts the camera.
    bool step (seconds_t dt, const InputFrame& input);
    bool at_platform () const;
    bool riding () const {
      return m_riding;
    }
    FrameCameraReading camera () const;
    void prepare (render::Renderer& r);
    void draw (render::Renderer& r) const;
    void prompt (render::Renderer& r, const Hud& hud) const;

  private:
    static constexpr seconds_t run = 24.0f * u::s;
    static constexpr seconds_t interval = run + 7.0f * u::s;
    seconds_t m_elapsed = run - 5.0f * u::s;
    int m_destination = 0;
    int m_station = 0;
    bool m_riding = false;
    int m_view = 0;
    radians_t angle () const;
    render::MeshPtr m_city, m_engine, m_coach;
  };
}
#endif
