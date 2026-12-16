#include <atelier/flight/surface.hh>
#include <moppe/nhal/vulkan/vulkan_device.hh>

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

namespace moppe::flight {
  std::uint64_t Surface::flags () {
    return SDL_WINDOW_VULKAN;
  }

  Surface::Surface (SDL_Window* window,
                    std::uint32_t width,
                    std::uint32_t height) {
    nhal::VulkanSurface surface;
    if (window) {
      Uint32 count = 0;
      const auto* names = SDL_Vulkan_GetInstanceExtensions (&count);
      if (!names)
        throw std::runtime_error (SDL_GetError ());
      surface.instance_extensions.assign (names, names + count);
      surface.create = [window] (VkInstance instance) {
        VkSurfaceKHR made = VK_NULL_HANDLE;
        if (!SDL_Vulkan_CreateSurface (window, instance, nullptr, &made))
          throw std::runtime_error (SDL_GetError ());
        return made;
      };
    }
    m_device = nhal::create_vulkan_device (
      surface, width, height, nhal::Format::bgra8_unorm);
  }

  Surface::~Surface () = default;

  void Surface::run (const std::function<bool ()>& tick) {
    while (tick ()) {}
  }
}
