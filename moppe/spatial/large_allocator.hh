#ifndef MOPPE_SPATIAL_LARGE_ALLOCATOR_HH
#define MOPPE_SPATIAL_LARGE_ALLOCATOR_HH

#include <cstddef>
#include <limits>
#include <new>
#include <type_traits>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// windef.h's old calling-convention and pointer words collide with ordinary
// names (mp-units' si::pascal, terrain's near and far).
#undef near
#undef far
#undef pascal
// winuser.h would rewrite render::DrawState to DrawStateA or DrawStateW.
#undef DrawState
// The Windows SDK defines FAR as far. Keep the uppercase qualifier
// empty for SDK headers and macros used later, including Winsock's FD_SET.
#undef FAR
#define FAR
#elif (defined(__APPLE__) || defined(__linux__) || defined(__unix__)) &&       \
  !defined(__EMSCRIPTEN__)
#include <sys/mman.h>
#define MOPPE_SPATIAL_USE_MMAP 1
#endif

namespace moppe::spatial {
  // Allocations at or above this threshold go straight to the OS VM allocator
  // so releasing multi-megabyte terrain/world columns returns physical memory
  // immediately instead of pooling in malloc's large-block cache.
  inline constexpr std::size_t large_allocation_threshold =
    2ULL * 1024ULL * 1024ULL;

  template <typename T>
  class LargeAllocator {
  public:
    using value_type = T;
    using is_always_equal = std::true_type;
    using propagate_on_container_move_assignment = std::true_type;

    constexpr LargeAllocator () noexcept = default;

    template <typename U>
    constexpr LargeAllocator (const LargeAllocator<U>&) noexcept {}

    [[nodiscard]] T* allocate (std::size_t count) {
      if (count == 0)
        return nullptr;
      if (count > std::numeric_limits<std::size_t>::max () / sizeof (T))
        throw std::bad_array_new_length ();
      const std::size_t bytes = count * sizeof (T);
#if defined(MOPPE_SPATIAL_USE_MMAP)
      if (bytes >= large_allocation_threshold) {
        static_assert (alignof (T) <= 4096);
        void* mapped = mmap (nullptr,
                             bytes,
                             PROT_READ | PROT_WRITE,
                             MAP_PRIVATE | MAP_ANONYMOUS,
                             -1,
                             0);
        if (mapped == MAP_FAILED)
          throw std::bad_alloc ();
        return static_cast<T*> (mapped);
      }
#elif defined(_WIN32)
      if (bytes >= large_allocation_threshold) {
        static_assert (alignof (T) <= 4096);
        void* mapped = VirtualAlloc (
          nullptr, bytes, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!mapped)
          throw std::bad_alloc ();
        return static_cast<T*> (mapped);
      }
#endif
      if constexpr (alignof (T) > __STDCPP_DEFAULT_NEW_ALIGNMENT__)
        return static_cast<T*> (
          ::operator new (bytes, std::align_val_t (alignof (T))));
      else
        return static_cast<T*> (::operator new (bytes));
    }

    void deallocate (T* pointer, std::size_t count) noexcept {
      if (!pointer)
        return;
      [[maybe_unused]] const std::size_t bytes = count * sizeof (T);
#if defined(MOPPE_SPATIAL_USE_MMAP)
      if (bytes >= large_allocation_threshold) {
        munmap (pointer, bytes);
        return;
      }
#elif defined(_WIN32)
      if (bytes >= large_allocation_threshold) {
        VirtualFree (pointer, 0, MEM_RELEASE);
        return;
      }
#endif
      if constexpr (alignof (T) > __STDCPP_DEFAULT_NEW_ALIGNMENT__)
        ::operator delete (pointer, std::align_val_t (alignof (T)));
      else
        ::operator delete (pointer);
    }

    template <typename U>
    bool operator== (const LargeAllocator<U>&) const noexcept {
      return true;
    }
  };

  template <typename T>
  using LargeVector = std::vector<T, LargeAllocator<T>>;
}

#endif
