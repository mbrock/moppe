#include <moppe/file_output.hh>
#include <moppe/game/snapshot_note.hh>
#include <moppe/render/png_chunk.hh>

#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace moppe::game {
  bool save_shot_sidecar (std::filesystem::path image, std::string_view json) {
    image.replace_extension (".json");
    try {
      files::AtomicOutput file (image, std::ios::binary);
      file.stream () << json;
      file.publish ();
      return true;
    } catch (const std::exception& e) {
      std::cerr << "moppe: failed to write " << image << ": " << e.what ()
                << '\n';
      return false;
    }
  }

  std::string SnapshotNote::annotated () const {
    // Only the single-line editor supplies this string. Control characters
    // have already been filtered, so quote and backslash need escaping.
    if (message.empty () || !original.starts_with ("{\n"))
      return original;
    std::ostringstream data;
    data << "{\n  \"message\": " << std::quoted (message) << ",\n"
         << std::string_view (original).substr (2);
    return data.str ();
  }

  bool SnapshotNote::save () const {
    if (message.empty ())
      return true;
    const auto json = annotated ();
    const bool saved = save_shot_sidecar (image, json);
    try {
      // Only replace the recorder's own iTXt immediately following the
      // signature and IHDR. Copy the original IDAT losslessly, in bounded
      // space. A replaced, moved or truncated screenshot stays untouched.
      std::ifstream input (image, std::ios::binary);
      std::array<char, 8 + 12 + 13> header;
      auto expected = render::png::shot_chunk (original);
      auto found = expected;
      if (!input.read (header.data (), header.size ()) ||
          std::string_view (header.data (), 8) != "\x89PNG\r\n\032\n" ||
          std::string_view (header.data () + 12, 4) != "IHDR" ||
          !input.read (reinterpret_cast<char*> (found.data ()),
                       found.size ()) ||
          found != expected)
        throw std::runtime_error ("screenshot has changed");
      const auto pixels = input.tellg ();
      const auto end = render::png::chunk ("IEND", {});
      auto last = end;
      input.seekg (-static_cast<std::streamoff> (end.size ()), std::ios::end);
      if (input.tellg () <= pixels ||
          !input.read (reinterpret_cast<char*> (last.data ()), last.size ()) ||
          last != end)
        throw std::runtime_error ("incomplete PNG");
      input.seekg (pixels);
      files::AtomicOutput file (image, std::ios::binary);
      const auto replacement = render::png::shot_chunk (json);
      auto& output = file.stream ();
      output.write (header.data (), header.size ());
      output.write (reinterpret_cast<const char*> (replacement.data ()),
                    replacement.size ());
      std::array<char, 65536> buffer;
      while (input.read (buffer.data (), buffer.size ()) || input.gcount ())
        output.write (buffer.data (), input.gcount ());
      if (!input.eof () || input.bad () || !output)
        throw std::runtime_error ("incomplete PNG copy");
      input.close ();
      file.publish ();
      return true;
    } catch (const std::exception& e) {
      std::cerr << "moppe: failed to annotate " << image << ": " << e.what ()
                << '\n';
      return saved;
    }
  }
}
