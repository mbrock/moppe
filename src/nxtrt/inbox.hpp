#pragma once

#include "nxtrt/task.hpp"

#include <concepts>
#include <coroutine>
#include <optional>
#include <stop_token>
#include <utility>

namespace nxtrt {
namespace detail {

// The reader checks its condition before parking. Completions only wake
// a parked reader, so notifying twice never queues a task twice.
struct local_wake
{
    deck & executor;
    need parked{};

    void notify() noexcept
    {
        if (parked.handle)
            std::exchange(parked, {}).resume(executor);
    }

    bool await_ready() const noexcept
    {
        return false;
    }

    void await_suspend(std::coroutine_handle<> awaiting) noexcept
    {
        parked = need{awaiting, current_env->current_promise};
    }

    void await_resume() const noexcept {}
};

} // namespace detail

/// One pending message and one reader on a host-driven deck. Send on
/// the deck's thread, including between turns. A send queues a parked
/// reader without running it. No wand, pipe or OS thread is required.
///
/// Keep the inbox alive until the reader returns. A stop before delivery
/// leaves the message available to the next reader. Once receive() has
/// returned into a game, that result belongs to its sync point, so a
/// veto on that request can coexist with one more message in the inbox.
template<typename T>
class inbox
{
public:
    inbox() = default;
    inbox(const inbox &) = delete;
    inbox & operator=(const inbox &) = delete;

    [[nodiscard]] bool pending() const noexcept
    {
        return value_.has_value();
    }

    /// A full inbox refuses a send without moving its argument.
    template<typename U = T>
        requires std::constructible_from<T, U &&>
    [[nodiscard]] bool try_send(U && value)
    {
        if (pending())
            return false;
        value_.emplace(std::forward<U>(value));
        if (reader_)
            reader_->notify();
        return true;
    }

    [[nodiscard]] task<T> receive() &
    {
        if (reader_)
            throw runtime_error{"inbox already has a reader"};

        auto wake = detail::local_wake{*current_deck()};
        reader_ = &wake;

        struct release
        {
            detail::local_wake *& reader;

            ~release()
            {
                reader = nullptr;
            }
        } guard{reader_};

        auto stop = std::stop_callback{
            current_task_stop_token(),
            [&wake]() noexcept { wake.notify(); }};
        throw_if_stop_requested();
        if (!pending())
            co_await wake;
        throw_if_stop_requested();
        T value = std::move(*value_);
        value_.reset();
        co_return value;
    }

private:
    std::optional<T> value_;
    detail::local_wake * reader_ = nullptr;
};

} // namespace nxtrt
