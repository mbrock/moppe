// Local developer builds only. tools/ftlc/shaders.py checks the interface
// against the Luv modules, then renames a complete snapshot into place.
#ifndef MOPPE_NHAL_VULKAN_SHADER_EDITS_HH
#define MOPPE_NHAL_VULKAN_SHADER_EDITS_HH

#include <moppe/nhal/nhal.hh>

#include <algorithm>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace moppe::nhal::vulkan {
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
    std::unordered_map<std::string, std::shared_ptr<const ShaderEdit>> programs;

    // A manifest names immutable program files. Reuse installed programs,
    // even when several saves passed between frames or one was rejected.
    ShaderEdits read (const char* path, std::uint64_t previous) const {
      std::ifstream in (path, std::ios::binary);
      in.exceptions (std::ios::failbit | std::ios::badbit);
      ShaderEdits result;
      std::size_t count;
      in >> result.revision >> count;
      if (!result.revision || !count || count > 1024)
        throw std::runtime_error ("bad shader snapshot");
      if (result.revision == previous)
        return {};
      auto module = [] (std::ifstream& data) {
        std::size_t bytes;
        data >> bytes;
        if (data.get () != '\n' || bytes % 4 || bytes < 20 ||
            bytes > (16 << 20))
          throw std::runtime_error ("bad shader size");
        ShaderEdit::Words words (bytes / 4);
        data.read (reinterpret_cast<char*> (words.data ()), bytes);
        if (words.front () != 0x07230203)
          throw std::runtime_error ("bad shader magic");
        return words;
      };
      for (std::size_t i = 0; i < count; ++i) {
        std::string name, stages;
        std::uint64_t version;
        in >> name >> version >> stages;
        auto [it, added] = result.programs.try_emplace (name);
        if (!added || !version || version > result.revision ||
            (stages != "v" && stages != "vf" && stages != "c"))
          throw std::runtime_error ("bad shader stages");
        auto old = programs.find (name);
        if (old != programs.end () && old->second->revision == version) {
          it->second = old->second;
          continue;
        }
        std::ifstream data (std::string (path) + "." + std::to_string (i) +
                              "." + std::to_string (version),
                            std::ios::binary);
        if (!data) {
          // The writer can retire a file only after a newer manifest is
          // visible. No part of this superseded batch can go live.
          std::uint64_t latest;
          if (std::ifstream (path) >> latest && latest > result.revision)
            return {};
          throw std::runtime_error ("missing shader program " + name);
        }
        data.exceptions (std::ios::failbit | std::ios::badbit);
        auto edit = std::make_shared<ShaderEdit> ();
        edit->revision = version;
        for (char s : stages) {
          auto& stage = s == 'v'   ? edit->vertex
                        : s == 'f' ? edit->fragment
                                   : edit->compute;
          stage.original = module (data);
          stage.replacement = module (data);
        }
        it->second = std::move (edit);
      }
      return result;
    }
  };
}

#endif
