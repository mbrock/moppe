// Headless Vulkan. The optional KHR path exercises the same packed batch
// and GPU-to-GPU visibility checks as the Metal device.
#include <moppe/nhal/vulkan/vulkan_device.hh>

#include <exception>
#include <iostream>

namespace moppe::nhal {
  void test_ground_rays (Device&);
  void test_ray_query (Device&);
}

int main () {
  using namespace moppe::nhal;
  try {
    auto device = create_vulkan_device ({}, 64, 64, Format::bgra8_unorm);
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
  } catch (const std::exception& error) {
    std::cerr << "NHAL lighting tests failed: " << error.what () << '\n';
    return -1;
  }
  return 0;
}
