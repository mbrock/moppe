#include <moppe/file_output.hh>
#include <moppe/game/snapshot_note.hh>
#include <moppe/render/png_chunk.hh>
#include <tests/test.hh>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace moppe::game {
  MOPPE_TEST (shot_notes_accept_one_utf8_line_and_escape_json) {
    SnapshotNote note { {}, "{\n  \"seed\": 126\n}\n", {} };
    note.backspace ();
    MOPPE_CHECK (note.annotated () == note.original);
    note.append ("  Björkö\t\n \"rock\" \\x🚲");
    note.backspace ();
    MOPPE_CHECK (
      note.annotated () ==
      "{\n  \"message\": \"Björkö \\\"rock\\\" \\\\x\",\n  \"seed\": 126\n}\n");
    note.message.clear ();
    note.append (std::string (SnapshotNote::limit - 1, 'a'));
    note.append ("ö");
    MOPPE_CHECK (note.message.size () == SnapshotNote::limit - 1);
    note.append ("z");
    MOPPE_CHECK (note.message.size () == SnapshotNote::limit);
  }

  MOPPE_TEST (shot_notes_preserve_the_exact_pixels_and_the_frame_metadata) {
    namespace fs = std::filesystem;
    files::StagingDirectory root (fs::temp_directory_path () / "note");
    const auto image = root.path () / "shot-007.png";
    const auto json = root.path () / "shot-007.json";
    const auto bytes = [] (const std::vector<std::uint8_t>& v) {
      return std::string (v.begin (), v.end ());
    };
    const auto load = [] (const fs::path& path) {
      std::ifstream in (path, std::ios::binary);
      return std::string (std::istreambuf_iterator<char> (in), {});
    };
    using namespace render::png;
    SnapshotNote note { image, "{\n  \"seed\": 126\n}\n", "Sleeve" };
    const auto record = [&] (std::string_view metadata) {
      return "\x89PNG\r\n\032\n" +
             bytes (chunk ("IHDR", std::vector<std::uint8_t> (13))) +
             bytes (shot_chunk (metadata)) +
             bytes (chunk ("IDAT", std::vector<std::uint8_t> (130000, 43))) +
             bytes (chunk ("IEND", {}));
    };
    std::ofstream (image, std::ios::binary) << record (note.original);
    MOPPE_CHECK (note.save ());
    MOPPE_CHECK (load (json) == note.annotated ());
    MOPPE_CHECK (load (image) == record (note.annotated ()));
    const auto partial = record (note.original).substr (0, 1000);
    std::ofstream (image, std::ios::binary) << partial;
    MOPPE_CHECK (note.save ());
    MOPPE_CHECK (load (image) == partial);
    MOPPE_CHECK (load (json) == note.annotated ());
  }
}
