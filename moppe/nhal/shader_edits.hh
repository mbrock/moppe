// Local developer builds only. tools/ftlc/shaders.py checks the interface
// against the embedded modules, then renames a complete snapshot into place.
#ifndef MOPPE_NHAL_SHADER_EDITS_HH
#define MOPPE_NHAL_SHADER_EDITS_HH

#include <moppe/nhal/nhal.hh>

#include <algorithm>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace moppe::nhal {
  // A watcher publication is only a candidate until the device accepts it.
  inline thread_local std::uint64_t installed_revision = 0,
                                    rejected_revision = 0;

  template <typename Module>
  struct ShaderEdit {
    struct Stage {
      Module original, replacement;

      void check (const StageCode& code) const {
        if constexpr (std::is_same_v<Module, std::string>) {
          if (original == code.msl)
            return;
        } else if (std::ranges::equal (original, code.spirv))
          return;
        throw std::runtime_error ("shader reference differs from executable");
      }

      StageCode code () const {
        if constexpr (std::is_same_v<Module, std::string>)
          return { replacement };
        else
          return { {}, {}, replacement };
      }
    };
    std::uint64_t revision;
    Stage vertex, fragment, compute;
  };

  template <typename Module>
  struct ShaderEdits {
    using Edit = ShaderEdit<Module>;
    std::uint64_t revision = 0;
    std::unordered_map<std::string, std::shared_ptr<const Edit>> programs;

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
        constexpr auto width = sizeof (typename Module::value_type);
        if (data.get () != '\n' || bytes % width || bytes < 20 ||
            bytes > (16 << 20))
          throw std::runtime_error ("bad shader size");
        Module words (bytes / width, 0);
        data.read (reinterpret_cast<char*> (words.data ()), bytes);
        if constexpr (width == 4)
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
        auto edit = std::make_shared<Edit> ();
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

    void validate (const ShaderEdits& result) const {
      if (result.programs.size () != programs.size ())
        throw std::runtime_error ("live program set changed");
      for (const auto& [name, edit] : result.programs) {
        const auto& old = programs.at (name);
        if (edit == old)
          continue;
        if (edit->vertex.original != old->vertex.original ||
            edit->fragment.original != old->fragment.original ||
            edit->compute.original != old->compute.original)
          throw std::runtime_error ("live shader reference changed");
      }
    }
  };
}

#endif
