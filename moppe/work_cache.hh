#ifndef MOPPE_WORK_CACHE_HH
#define MOPPE_WORK_CACHE_HH

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace moppe {
  // A number, or a quantity that is nothing but one.
  template <class T>
  concept PlainNumber =
    std::is_arithmetic_v<T> ||
    (requires { typename T::rep; } && std::is_arithmetic_v<typename T::rep> &&
     sizeof (T) == sizeof (typename T::rep));

  // Identifies one piece of work by its name, the version of its rules,
  // and everything it reads. Mix in the inputs themselves, not the version
  // of the code that made them. Then a planner that moves a pier makes the
  // old entry a miss by itself. Only a change to the rules of the work
  // needs a new version.
  class WorkKey {
  public:
    WorkKey (const char* name, std::uint32_t version);

    // Numbers only. A Vec3, like many a struct, has unset bytes that would
    // make a new key each time. Pass those member by member.
    template <class T>
    WorkKey& mix (const T& value) {
      return mix (std::span (&value, 1));
    }
    template <class T, std::size_t N>
    WorkKey& mix (std::span<T, N> values) {
      static_assert (PlainNumber<T>);
      return mix_bytes (values.data (), values.size_bytes ());
    }

    const char* name () const {
      return m_name;
    }
    std::uint64_t value () const {
      return m_value;
    }

  private:
    WorkKey& mix_bytes (const void* data, std::size_t size);

    const char* m_name;
    std::uint64_t m_value;
  };

  // The results of slow startup work, kept from one launch to the next.
  // Losing the file costs only time. MOPPE_WORK_CACHE=off computes
  // everything and touches no file. MOPPE_WORK_CACHE=check computes
  // everything too, reports each entry that disagrees, and replaces it.
  class WorkCache {
  public:
    using Bytes = std::vector<std::uint8_t>;

    // Forgets the last world's work and reads this file, if it is there
    // and whole. Until then nothing outlives the cache itself.
    void open (std::string path);

    // The kept result for `key`, or that of `work ()`, from any thread.
    template <class Work>
    Bytes recall_bytes (const WorkKey& key, const Work& work) {
      if (const auto* kept = m_check ? nullptr : find (key))
        return *kept;
      Bytes result = work ();
      keep (key, result);
      return result;
    }

    // The same for work that comes to a few numbers.
    template <std::size_t N>
    std::array<float, N> recall (const WorkKey& key, const auto& work) {
      std::array<float, N> result;
      const auto bytes = recall_bytes (key, [&] {
        const std::array<float, N> numbers = work ();
        Bytes out (sizeof numbers);
        std::memcpy (out.data (), numbers.data (), sizeof numbers);
        return out;
      });
      if (bytes.size () != sizeof result)
        return work ();
      std::memcpy (result.data (), bytes.data (), sizeof result);
      return result;
    }

    // Writes the file if this launch had to compute anything.
    void save ();

  private:
    struct Entry {
      Bytes bytes;
      bool used = false;
    };

    // Entries stay put, so a found one can be read without the lock.
    const Bytes* find (const WorkKey& key);
    void keep (const WorkKey& key, const Bytes& bytes);

    std::string m_path;
    std::mutex m_mutex;
    std::unordered_map<std::uint64_t, Entry> m_entries;
    std::map<std::string, int> m_computed;
    int m_found = 0, m_stale = 0;
    bool m_check = false;
  };
}

#endif
