#ifndef MOPPE_FLIGHT_SURFACE_HH
#define MOPPE_FLIGHT_SURFACE_HH

#include <moppe/nhal/nhal.hh>

#include <functional>
#include <memory>

struct SDL_Window;

namespace moppe::flight {
  // A null window requests an offscreen swapchain for a scripted flight.
  class Surface {
  public:
    static std::uint64_t flags ();
    Surface (SDL_Window* window, std::uint32_t width, std::uint32_t height);
    ~Surface ();
    static void run (const std::function<bool ()>& tick);
    nhal::Device& device () {
      return *m_device;
    }

  private:
#ifdef __APPLE__
    void* m_view = nullptr;
#endif
    std::unique_ptr<nhal::Device> m_device;
  };
}

#endif
