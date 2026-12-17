#pragma once

#include <cstddef>
#include <cstdlib>
#include <cstdio>
#if !defined(_WIN32)
#include <unistd.h>
#endif

/**
 * @namespace nxtrt::alloc_trace
 * Opt-in allocation logging to stderr, enabled by `NXT_ALLOC_TRACE`.
 *
 * Set `NXT_ALLOC_TRACE` to a value not starting with '0' to log one line
 * per event: global `operator new`/`delete` (replaced in alloc_trace.cpp)
 * and runtime allocators that call `event`. Lines go straight to stderr
 * with write(2), unbuffered and without allocating.
 */
namespace nxtrt::alloc_trace {

/// Successful C++ heap requests on this thread, independent of the text
/// log. Link alloc_trace.cpp to install the replacement operators.
struct heap_counts
{
    std::size_t calls;
    std::size_t bytes;

    heap_counts operator-(heap_counts before) const noexcept
    {
        return {calls - before.calls, bytes - before.bytes};
    }
};

[[nodiscard]] heap_counts snapshot() noexcept;

/// Read once: tracing is chosen at process start, and events fire on hot
/// allocation paths where a getenv call per event dominated the cost.
inline bool enabled() noexcept
{
#if defined(_WIN32)
    // UWP's CRT has no process environment API.
    return false;
#else
    static const bool on = [] {
        auto const * value = std::getenv("NXT_ALLOC_TRACE");
        return value != nullptr && value[0] != '\0' && value[0] != '0';
    }();
    return on;
#endif
}

/// Logs one allocation event if tracing is enabled: ACTION ("new", "del"
/// and so on), SOURCE (which allocator), size, alignment, address, and the
/// allocator's used/capacity counts. Events raised while one is being
/// logged on the same thread are dropped. The pointer is logged as an
/// address; its storage need not be initialized.
#if defined(__GNUC__) && !defined(__clang__)
[[gnu::access(none, 3)]]
#endif
inline void event(
    const char * source,
    const char * action,
    const void * ptr,
    std::size_t size = 0,
    std::size_t alignment = 0,
    std::size_t used = 0,
    std::size_t capacity = 0) noexcept
{
    if (!enabled())
        return;

    static thread_local bool tracing = false;
    if (tracing)
        return;

    tracing = true;
    char line[256];
    auto n = std::snprintf(
        line,
        sizeof(line),
        "%-3s %-12s %10zu %4zu %p %10zu/%-10zu\n",
        action,
        source,
        size,
        alignment,
        ptr,
        used,
        capacity);
    if (n > 0) {
        auto len = static_cast<std::size_t>(n);
        if (len >= sizeof(line))
            len = sizeof(line) - 1;
        // Tracing is best effort: do not retry or allocate on this hot path.
#if defined(_WIN32)
        const auto written = std::fwrite(line, 1, len, stderr);
#else
        const auto written = ::write(STDERR_FILENO, line, len);
#endif
        (void)written;
    }
    tracing = false;
}

} // namespace nxtrt::alloc_trace
