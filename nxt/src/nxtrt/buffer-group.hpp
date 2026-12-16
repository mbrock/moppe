#pragma once

#include "nxtrt/farm.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <mutex>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>

namespace nxtrt {

/// Identity for tracing and matching, without permission to touch storage.
struct buffer_id
{
    std::uint64_t group;
    std::size_t slot;
    std::uint64_t generation;

    bool operator==(const buffer_id &) const = default;
};

namespace detail {
inline std::atomic_uint64_t next_buffer_group{1};
}

/// A bounded set of equal ranges in borrowed, already constructed storage.
/// One writer can seal a prefix into a copyable, immutable loan. The last
/// holder gives the range back. A device in flight counts as a holder:
/// keep a loan until its actual completion, even if an observer cancels.
///
/// Acquisition and return are safe across threads. Synchronize handoff of
/// individual handles normally. Spans are borrowed from their handle. Stop
/// using all mutable spans before sealing or giving up a writer. Drain all
/// users before destroying the group and destroy it before its backing.
template<typename T, std::size_t N>
class buffer_group
{
    static_assert(N > 0);
    static_assert(!std::is_const_v<T>);

    struct entry
    {
        std::uint64_t generation{};
        std::atomic_size_t references{};
    };

public:
    class writer;

    class loan
    {
    public:
        loan() noexcept = default;

        loan(const loan & other) noexcept
            : owner_(other.owner_)
            , entry_(other.entry_)
            , size_(other.size_)
        {
            if (owner_)
                entry_->references.fetch_add(1, std::memory_order_relaxed);
        }

        loan(loan && other) noexcept
            : owner_(std::exchange(other.owner_, nullptr))
            , entry_(other.entry_)
            , size_(other.size_)
        {
        }

        loan & operator=(loan other) noexcept
        {
            std::swap(owner_, other.owner_);
            std::swap(entry_, other.entry_);
            std::swap(size_, other.size_);
            return *this;
        }

        ~loan()
        {
            if (owner_
                && entry_->references.fetch_sub(
                       1, std::memory_order_acq_rel)
                       == 1)
                owner_->give(entry_);
        }

        explicit operator bool() const noexcept
        {
            return owner_ != nullptr;
        }

        buffer_id id() const
        {
            if (!owner_)
                throw buffer_error{"empty buffer loan"};
            return {owner_->id_, index(), entry_->generation};
        }

        std::span<const T> view() const & noexcept
        {
            return owner_ ? owner_->range(index()).first(size_)
                          : std::span<const T>{};
        }

        std::span<const T> view() const && = delete;

        bool operator==(const loan & other) const noexcept
        {
            // Live loans prevent slot reuse. An empty loan has no identity.
            return owner_ == other.owner_
                   && (!owner_ || entry_ == other.entry_);
        }

    private:
        friend class writer;
        friend class buffer_group;

        loan(buffer_group & owner, entry & e) noexcept
            : owner_(&owner)
            , entry_(&e)
        {
        }

        std::size_t index() const noexcept
        {
            return static_cast<std::size_t>(entry_ - owner_->slots_.data());
        }

        buffer_group * owner_{};
        entry * entry_{};
        std::size_t size_{};
    };

    class writer
    {
    public:
        writer(writer &&) noexcept = default;
        writer & operator=(writer &&) noexcept = default;

        buffer_id id() const
        {
            return held_.id();
        }

        std::span<T> writable() &
        {
            const auto key = id();
            return held_.owner_->range(key.slot);
        }

        [[nodiscard]] loan seal(std::size_t count) &&
        {
            if (count > writable().size())
                throw buffer_error{"buffer group prefix exceeds capacity"};
            held_.size_ = count;
            return std::move(held_);
        }

    private:
        friend class buffer_group;

        explicit writer(loan held) noexcept
            : held_(std::move(held))
        {
        }

        loan held_;
    };

    explicit buffer_group(std::span<T> backing)
        : backing_(backing)
        , free_(&slots_)
    {
        if (backing.empty() || backing.size() % N)
            throw buffer_error{
                "buffer group requires N equal nonempty ranges"};
    }

    ~buffer_group()
    {
        if (in_use_)
            std::terminate();
    }

    buffer_group(const buffer_group &) = delete;
    buffer_group & operator=(const buffer_group &) = delete;

    [[nodiscard]] std::optional<writer> try_borrow()
    {
        auto guard = std::lock_guard{lock_};
        auto * e = free_.try_alloc();
        if (!e)
            return std::nullopt;
        ++e->generation;
        e->references.store(1, std::memory_order_relaxed);
        ++in_use_;
        return writer{loan{*this, *e}};
    }

    std::size_t in_use() const
    {
        auto guard = std::lock_guard{lock_};
        return in_use_;
    }

    std::size_t slot_size() const noexcept
    {
        return backing_.size() / N;
    }

    static constexpr std::size_t capacity() noexcept
    {
        return N;
    }

private:
    void give(entry * e) noexcept
    {
        auto guard = std::lock_guard{lock_};
        free_.release(e);
        --in_use_;
    }

    std::span<T> range(std::size_t slot) const noexcept
    {
        return backing_.subspan(slot * slot_size(), slot_size());
    }

    const std::uint64_t id_ =
        detail::next_buffer_group.fetch_add(1, std::memory_order_relaxed);
    std::span<T> backing_;
    std::array<entry, N> slots_{};
    farm<entry, N> free_;
    mutable std::mutex lock_;
    std::size_t in_use_{};
};

} // namespace nxtrt
