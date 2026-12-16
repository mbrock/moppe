#pragma once

#include <nxtrt/game.hpp>

#include <memory>
#include <optional>
#include <stop_token>
#include <utility>

namespace nxtui {

/// A question on one deck. A coroutine owns the offer while a painter
/// holds an immutable snapshot. The snapshot is also the address for the
/// answer. An old click cannot answer a new question, even with the same
/// text, location and choices.
///
///     auto menu = choices.present(view);
///     auto reply = co_yield point{.exec = menu.accept()};
///
/// Keep the offer in the coroutine until the decision. A veto can keep
/// the answer pending after the input task has returned. Leaving the
/// scope withdraws the offer. Readers may keep painting their snapshots.
///
/// Present, answer and withdraw on the deck's thread. No OS waits, input
/// loop or drawing backend are required. The host pumps the deck after
/// delivering input. Never pump it recursively inside a rule.
template<typename View, typename Reply>
class presentation
{
public:
    using snapshot = std::shared_ptr<const View>;

    presentation() = default;
    presentation(const presentation &) = delete;
    presentation & operator=(const presentation &) = delete;

private:
    struct question
    {
        explicit question(View view)
            : content(std::make_shared<const View>(std::move(view)))
        {
        }

        snapshot content;
        std::optional<Reply> reply;
        std::optional<nxtrt::detail::game_wake> wake;
    };

    static nxtrt::task<Reply> receive(std::shared_ptr<question> q)
    {
        if (q->wake)
            throw nxtrt::runtime_error{"presentation already has a reader"};
        auto & wake = q->wake.emplace(*nxtrt::current_deck());
        auto stop = std::stop_callback{
            nxtrt::current_task_stop_token(),
            [&wake]() noexcept { wake.notify(); }};
        nxtrt::throw_if_stop_requested();
        if (!q->reply)
            co_await wake;
        nxtrt::throw_if_stop_requested();
        co_return std::move(*q->reply);
    }

public:
    class offer
    {
    public:
        offer(const offer &) = delete;
        offer & operator=(const offer &) = delete;

        [[nodiscard]] nxtrt::task<Reply> accept() &
        {
            return receive(question_);
        }

    private:
        friend class presentation;

        explicit offer(std::shared_ptr<question> q)
            : question_(std::move(q))
        {
        }

        std::shared_ptr<question> question_;
    };

    /// One offer at a time per slot. Use separate slots for independent
    /// presentations, for example an action menu and a conversation.
    [[nodiscard]] offer present(View view)
    {
        if (!current_.expired())
            throw nxtrt::runtime_error{"presentation already active"};
        auto q = std::make_shared<question>(std::move(view));
        current_ = q;
        return offer{std::move(q)};
    }

    [[nodiscard]] snapshot current() const noexcept
    {
        auto q = current_.lock();
        return q ? q->content : nullptr;
    }

    /// Accept at most one answer for this exact snapshot. Queue the
    /// suspended reader if there is one. Selection is up to the game.
    [[nodiscard]] bool answer(const snapshot & view, Reply reply)
    {
        auto q = current_.lock();
        if (!q || q->content != view || q->reply)
            return false;
        q->reply.emplace(std::move(reply));
        if (q->wake)
            q->wake->notify();
        return true;
    }

private:
    std::weak_ptr<question> current_;
};

} // namespace nxtui
