#include <atelier/flight/surface.hh>
#include <moppe/nhal/metal/metal_device.hh>

#import <QuartzCore/CAMetalLayer.h>
#include <SDL3/SDL.h>
#include <SDL3/SDL_metal.h>

namespace moppe::flight {
  std::uint64_t Surface::flags () {
    return SDL_WINDOW_METAL;
  }

  Surface::Surface (SDL_Window* window,
                    std::uint32_t width,
                    std::uint32_t height) {
    @autoreleasepool {
      CAMetalLayer* layer;
      if (window) {
        m_view = SDL_Metal_CreateView (window);
        if (!m_view)
          throw std::runtime_error (SDL_GetError ());
        layer = (__bridge CAMetalLayer*)SDL_Metal_GetLayer (m_view);
      } else {
        layer = [CAMetalLayer layer];
        layer.displaySyncEnabled = NO;
      }
      layer.drawableSize = CGSizeMake (width, height);
      m_device = nhal::create_metal_device (layer, nhal::Format::bgra8_unorm);
    }
  }

  Surface::~Surface () {
    @autoreleasepool {
      m_device.reset ();
      if (m_view)
        SDL_Metal_DestroyView (m_view);
    }
  }

  void Surface::run (const std::function<bool ()>& tick) {
    for (;;) {
      @autoreleasepool {
        if (!tick ())
          return;
      }
    }
  }
}
