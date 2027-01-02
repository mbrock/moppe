// Local developer builds only. tools/ftlc/shaders.py checks the interface
// against the Luv modules, then renames a complete snapshot into place.
#ifndef MOPPE_NHAL_VULKAN_SHADER_EDITS_HH
#define MOPPE_NHAL_VULKAN_SHADER_EDITS_HH

#include <moppe/nhal/nhal.hh>

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::vulkan {
  // Render-thread receipt for in-process editors. Publication alone does
  // not mean the driver accepted a replacement.
  inline std::uint64_t installed_revision = 0, rejected_revision = 0;

  struct ShaderEdit {
    using Words = std::vector<std::uint32_t>;
    struct Stage {
      Words original, replacement;

      void check (const StageCode& code) const {
        if (!std::ranges::equal (original, code.spirv))
          throw std::runtime_error ("shader reference differs from executable");
      }

      StageCode code () const {
        return { {}, {}, replacement };
      }
    };
    std::uint64_t revision;
    Stage vertex, fragment, compute;
  };

  struct ShaderEdits {
    std::uint64_t revision = 0;
    std::unordered_map<std::string, ShaderEdit> programs;

    // One open file spans the whole read, including when another save
    // replaces the path. An unchanged frame reads only the revision.
    static ShaderEdits read (const char* path, std::uint64_t previous) {
      std::ifstream in (path, std::ios::binary);
      in.exceptions (std::ios::failbit | std::ios::badbit);
      ShaderEdits result;
      std::size_t count;
      in >> result.revision >> count;
      if (!result.revision || !count || count > 1024)
        throw std::runtime_error ("bad shader snapshot");
      if (result.revision == previous)
        return {};
      auto module = [&] {
        std::size_t bytes;
        in >> bytes;
        if (in.get () != '\n' || bytes % 4 || bytes < 20 || bytes > (16 << 20))
          throw std::runtime_error ("bad shader size");
        ShaderEdit::Words words (bytes / 4);
        in.read (reinterpret_cast<char*> (words.data ()), bytes);
        if (words.front () != 0x07230203)
          throw std::runtime_error ("bad shader magic");
        return words;
      };
      for (std::size_t i = 0; i < count; ++i) {
        std::string name, stages;
        std::uint64_t revision;
        in >> name >> revision >> stages;
        auto [it, added] = result.programs.try_emplace (name);
        if (!added || (stages != "v" && stages != "vf" && stages != "c"))
          throw std::runtime_error ("bad shader stages");
        ShaderEdit& edit = it->second;
        edit.revision = revision;
        for (char s : stages) {
          auto& stage = s == 'v'   ? edit.vertex
                        : s == 'f' ? edit.fragment
                                   : edit.compute;
          stage.original = module ();
          stage.replacement = module ();
        }
      }
      return result;
    }
  };
}

#endif
