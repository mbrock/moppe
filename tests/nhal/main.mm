// Exercise optional hardware paths against a real Metal device. A detached
// layer supplies drawables without taking focus from a running game.
#include <moppe/nhal/metal/metal_device.hh>

#include <exception>
#include <iostream>

#import <QuartzCore/CAMetalLayer.h>

namespace moppe::nhal {
  void test_ground_rays (Device&);
  void test_ray_query (Device&);
  void test_denoise (Device&);
}

int main () {
  @autoreleasepool {
    using namespace moppe::nhal;
    try {
      CAMetalLayer* layer = [CAMetalLayer layer];
      layer.drawableSize = CGSizeMake (1280, 720);
      auto device = create_metal_device (layer, Format::bgra8_unorm);
      std::cout << "Lighting tests on " << device->info ().adapter << '\n';
      test_ground_rays (*device);
      std::cout << "[pass] terrain rays\n";
      if (device->supports_ray_query ()) {
        test_ray_query (*device);
        device->wait_idle ();
        std::cout << "[pass] ray queries\n";
      } else {
        std::cout << "[skip] hardware ray queries unavailable\n";
      }
      if (device->supports_temporal_denoise ()) {
        test_denoise (*device);
        device->wait_idle ();
        std::cout << "[pass] temporal denoising\n";
      } else {
        std::cout << "[skip] MetalFX denoising unavailable\n";
      }
    } catch (const std::exception& error) {
      std::cerr << "NHAL lighting tests failed: " << error.what () << '\n';
      return -1;
    }
  }
  return 0;
}
