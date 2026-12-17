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
/// leaves the message available to the next reader. Once a game has
/// taken the message, it belongs to its sync point, so a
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
        auto wake = detail::local_wake{*current_deck()};
        reader hold;
        hold.listen(*this, wake);

        auto stop = std::stop_callback{
            current_task_stop_token(),
            [&wake]() noexcept { wake.notify(); }};
        throw_if_stop_requested();
        if (!pending())
            co_await wake;
        throw_if_stop_requested();
        co_return hold.take();
    }

private:
    template<typename>
    friend class game;

    // An inbox has one reader. A task may park on its own wake, or a
    // game may lend several readers the same wake for one election.
    struct reader
    {
        inbox * source = nullptr;

        reader() = default;

        reader(reader && other) noexcept
            : source(std::exchange(other.source, nullptr))
        {
        }

        ~reader()
        {
            reset();
        }

        void listen(inbox & box, detail::local_wake & wake)
        {
            if (box.reader_)
                throw runtime_error{"inbox already has a reader"};
            source = &box;
            box.reader_ = &wake;
        }

        void reset() noexcept
        {
            if (source)
                std::exchange(source, nullptr)->reader_ = nullptr;
        }

        T take()
        {
            T value = std::move(*source->value_);
            source->value_.reset();
            reset();
            return value;
        }
    };

    std::optional<T> value_;
    detail::local_wake * reader_ = nullptr;
};

} // namespace nxtrt
