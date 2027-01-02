// The live watcher sends one module at a time. Keep both libraries loaded
// between saves, but never reuse a previous module's reflection state.
#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include <spirv-tools/libspirv.hpp>
#include <spirv_cross/spirv_reflect.hpp>

int main () {
  std::ios::sync_with_stdio (false);
  spvtools::SpirvTools validator (SPV_ENV_VULKAN_1_2);
  validator.SetMessageConsumer ([] (auto, auto, const auto& pos, auto message) {
    std::cerr << "SPIR-V: " << pos.index << ": " << message << '\n';
  });
  // Both the binary request and the JSON reply start with a byte count
  // on a line of its own. A zero-length reply rejects just this request.
  std::size_t size;
  while (std::cin >> size) {
    if (std::cin.get () != '\n' || size % sizeof (uint32_t))
      return 1;
    std::vector<uint32_t> words (size / sizeof (uint32_t));
    if (!std::cin.read (reinterpret_cast<char*> (words.data ()), size))
      return 1;
    std::string json;
    try {
      if (validator.Validate (words))
        json = spirv_cross::CompilerReflection (std::move (words)).compile ();
    } catch (const std::exception& error) {
      std::cerr << error.what () << '\n';
    }
    std::cout << json.size () << '\n' << json << std::flush;
  }
}
