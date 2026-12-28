#include <moppe/work_cache.hh>

#include <moppe/environment.hh>
#include <moppe/file_output.hh>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string_view>
#include <system_error>

#include <third_party/box3d/src/rapidhash.h>

namespace moppe {
  namespace {
    constexpr std::uint64_t file_format = 0x6d6f7070'776b0001ULL;
    // Trying out other seasons and other piers leaves old entries behind.
    // Past this size a save keeps only what its own launch used.
    constexpr std::size_t roomy = std::size_t { 64 } << 20;
  }

  WorkKey::WorkKey (const char* name, std::uint32_t version)
      : m_name (name), m_value (version) {
    mix_bytes (name, std::strlen (name));
  }

  WorkKey& WorkKey::mix_bytes (const void* data, std::size_t size) {
    m_value = rapidhash_withSeed (data, size, m_value);
    return *this;
  }

  void WorkCache::open (std::string path) {
    m_entries.clear ();
    m_path.clear ();
    m_computed.clear ();
    m_found = m_stale = 0;
    const char* setting = environment ("MOPPE_WORK_CACHE");
    const std::string_view mode = setting ? setting : "";
    if (mode == "off")
      return;
    m_check = mode == "check";
    m_path = std::move (path);
    std::ifstream in (m_path, std::ios::binary | std::ios::ate);
    if (!in)
      return;
    // Trust nothing until the whole file has matched its checksum.
    Bytes file (static_cast<std::size_t> (in.tellg ()));
    in.seekg (0);
    std::uint64_t head[2];
    if (file.size () < sizeof head ||
        !in.read (reinterpret_cast<char*> (file.data ()), file.size ()))
      return;
    std::memcpy (head, file.data (), sizeof head);
    std::span<const std::uint8_t> rest = std::span (file).subspan (sizeof head);
    if (head[0] != file_format ||
        head[1] != rapidhash (rest.data (), rest.size ()))
      return;
    while (!rest.empty ()) {
      std::uint64_t entry[2];
      std::memcpy (entry, rest.data (), sizeof entry);
      const auto bytes = rest.subspan (sizeof entry, entry[1]);
      m_entries[entry[0]].bytes.assign (bytes.begin (), bytes.end ());
      rest = rest.subspan (sizeof entry + bytes.size ());
    }
    // The oldest files are the first to be pruned.
    std::error_code ignored;
    std::filesystem::last_write_time (
      m_path, std::filesystem::file_time_type::clock::now (), ignored);
  }

  const WorkCache::Bytes* WorkCache::find (const WorkKey& key) {
    const std::lock_guard lock (m_mutex);
    const auto it = m_entries.find (key.value ());
    if (it == m_entries.end ())
      return nullptr;
    ++m_found;
    it->second.used = true;
    return &it->second.bytes;
  }

  void WorkCache::keep (const WorkKey& key, const Bytes& bytes) {
    const std::lock_guard lock (m_mutex);
    const auto [it, added] = m_entries.try_emplace (key.value ());
    ++m_computed[key.name ()];
    it->second.used = true;
    if (!added && it->second.bytes == bytes) {
      ++m_found;
      return;
    }
    if (!added) {
      ++m_stale;
      std::cerr << "moppe: work cache: STALE " << key.name ()
                << ", its version or key must change\n";
    }
    it->second.bytes = bytes;
  }

  void WorkCache::save () {
    const std::lock_guard lock (m_mutex);
    if (m_path.empty ())
      return;
    std::cerr << "moppe: work cache: " << m_found << " found, " << m_stale
              << " stale, computed";
    for (const auto& [name, count] : m_computed)
      std::cerr << ' ' << count << " x " << name << ',';
    std::cerr << (m_computed.empty () ? " nothing\n" : " and kept\n");
    if (m_computed.empty ())
      return;
    std::size_t size = 0;
    for (const auto& [key, entry] : m_entries)
      size += entry.bytes.size ();
    if (size > roomy)
      std::erase_if (m_entries, [] (const auto& e) { return !e.second.used; });
    Bytes body;
    body.reserve (size + m_entries.size () * 16);
    const auto put = [&body] (const std::uint64_t (&words)[2]) {
      const auto* bytes = reinterpret_cast<const std::uint8_t*> (words);
      body.insert (body.end (), bytes, bytes + sizeof words);
    };
    for (const auto& [key, entry] : m_entries) {
      put ({ key, entry.bytes.size () });
      body.insert (body.end (), entry.bytes.begin (), entry.bytes.end ());
    }
    const std::uint64_t head[] { file_format,
                                 rapidhash (body.data (), body.size ()) };
    try {
      files::AtomicOutput file (m_path, std::ios::binary);
      file.stream ().write (reinterpret_cast<const char*> (head), sizeof head);
      file.stream ().write (reinterpret_cast<const char*> (body.data ()),
                            body.size ());
      file.publish ();
    } catch (const std::system_error&) {
      // A full or read-only disk only makes the next launch slower.
    }
    m_computed.clear ();
  }
}
