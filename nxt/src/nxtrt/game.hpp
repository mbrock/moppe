#pragma once

#include "nxtrt/inbox.hpp"

#include <algorithm>
#include <concepts>
#include <coroutine>
#include <exception>
#include <functional>
#include <memory>
#include <stop_token>
#include <utility>
#include <vector>

namespace nxtrt {

/// One declaration, valid until the thread advances. A successful exec
/// appends a delayed request to post. It has the same priority and is
/// subject to the same vetoes as the thread's immediate requests.
template<typename Event>
struct sync_spec
{
    using predicate = std::function<bool(const Event &)>;

    std::vector<Event> post{};
    predicate wait{};
    predicate halt{};
    task<Event> exec{};
};

template<typename Event>
class game;

/// A synchronous generator of declarations. The game sends the selected
/// event back through co_yield, or throws an exec failure there. Only an
/// exec can suspend on the deck. This makes the barrier between turns
/// explicit and keeps a whole turn on the game task's stack.
template<typename Event>
class [[nodiscard]] bthread
{
public:
    struct promise_type
    {
        bthread get_return_object() noexcept
        {
            return bthread{handle::from_promise(*this)};
        }

        std::suspend_always initial_suspend() noexcept
        {
            return {};
        }

        std::suspend_always final_suspend() noexcept
        {
            return {};
        }

        void return_void() noexcept {}

        void unhandled_exception() noexcept
        {
            failure = std::current_exception();
        }

        // Every suspension is a declaration. Async work belongs in exec.
        template<typename T>
        void await_transform(T &&) = delete;

        struct receive : std::suspend_always
        {
            promise_type & self;

            Event await_resume()
            {
                self.withdraw();
                if (self.failure)
                    rethrow(std::exchange(self.failure, {}));
                return *std::exchange(self.selected, nullptr);
            }
        };

        // The operand of co_yield is a temporary or a local the thread
        // moved from. Either one stays in its frame until the co_yield
        // expression has its answer, so the game reads it in place. The
        // thread gets it back empty, as it would after a move.
        receive yield_value(sync_spec<Event> && spec) noexcept
        {
            point = &spec;
            return {{}, *this};
        }

        receive yield_value(Event event)
        {
            plain.post.push_back(std::move(event));
            return {{}, *this};
        }

        // Leave nothing declared once the thread runs again. It may end
        // without another co_yield. Keep the capacity of a plain request.
        void withdraw()
        {
            auto & spec = *std::exchange(point, &plain);
            spec.post.clear();
            if (spec.wait)
                spec.wait = nullptr;
            if (spec.halt)
                spec.halt = nullptr;
            spec.exec = {};
        }

        promise_type() = default;
        promise_type(const promise_type &) = delete;
        promise_type & operator=(const promise_type &) = delete;

        sync_spec<Event> plain;
        sync_spec<Event> * point = &plain;
        const Event * selected = nullptr;
        std::exception_ptr failure;
    };

    bthread(bthread && other) noexcept
        : frame_(std::exchange(other.frame_, {}))
    {
    }

    ~bthread()
    {
        if (frame_)
            frame_.destroy();
    }

private:
    friend class game<Event>;
    using handle = std::coroutine_handle<promise_type>;

    explicit bthread(handle frame)
        : frame_(frame)
    {
    }

    // Deliver the decision. A failure set by the body is rethrown here.
    void advance(const Event * event = nullptr)
    {
        auto & p = frame_.promise();
        p.selected = event;
        frame_.resume();
        if (p.failure)
            rethrow(p.failure);
    }

    // Throw an exec failure through the thread's co_yield.
    void fail(std::exception_ptr error)
    {
        frame_.promise().failure = std::move(error);
        advance();
    }

    handle frame_;
};

/// A fixed roster of behavioral threads. run() transfers the roster to
/// one ordinary task. Each turn selects the highest-priority unblocked
/// request, breaking ties in registration and then declaration order.
/// Every requester and waiter for that event advances together, after
/// interrupted operations have finished cleanup. With no selectable event
/// and no outstanding exec, the game finishes and closes the generators.
template<typename Event>
class game
{
    static_assert(
        std::copy_constructible<Event> && std::equality_comparable<Event>,
        "game events must be copyable and comparable for broadcast");

    struct player
    {
        std::shared_ptr<void> factory;
        bthread<Event> body;
        int priority;
        bool advancing = false;

        bool done() const
        {
            return body.frame_.done();
        }

        sync_spec<Event> & point() const
        {
            return *body.frame_.promise().point;
        }
    };

    using roster = std::vector<player>;

public:
    void add(bthread<Event> thread, int priority = 0)
    {
        if (!thread.frame_)
            throw runtime_error{"nxtrt game received an empty b-thread"};
        players_.push_back({{}, std::move(thread), priority});
    }

    /// Retain the factory until after its generator is destroyed. This
    /// form also accepts a capturing coroutine lambda safely.
    template<typename Fn>
        requires std::same_as<std::invoke_result_t<Fn &>, bthread<Event>>
    void add(Fn fn, int priority = 0)
    {
        auto factory = std::make_shared<Fn>(std::move(fn));
        add(std::invoke(*factory), priority);
        players_.back().factory = std::move(factory);
    }

    [[nodiscard]] task<void> run()
    {
        return play(std::exchange(players_, {}));
    }

private:
    static const Event * select(const roster & players)
    {
        const player * winner = nullptr;
        const Event * chosen = nullptr;
        for (auto & p : players) {
            if (p.done() || (winner && winner->priority >= p.priority))
                continue;
            for (const auto & event : p.point().post) {
                auto blocks = [&](const player & other) {
                    const auto & halt = other.point().halt;
                    return !other.done() && halt && halt(event);
                };
                if (!std::ranges::any_of(players, blocks)) {
                    winner = &p;
                    chosen = &event;
                    break;
                }
            }
        }
        return chosen;
    }

    // Freeze the entire audience before running any user code that
    // resumes a thread. Predicates see a single snapshot of the points.
    static void match(roster & players, const Event & event)
    {
        for (auto & p : players) {
            p.advancing = false;
            if (p.done())
                continue;
            const auto & s = p.point();
            p.advancing = std::ranges::find(s.post, event) != s.post.end()
                          || (s.wait && s.wait(event));
        }
    }

    static bool harvest(roster & players)
    {
        bool recovered = false;
        for (auto & p : players) {
            auto & s = p.point();
            if (!s.exec.handle() || !s.exec.done())
                continue;

            auto failure = std::exception_ptr{};
            {
                auto child = std::move(s.exec);
                try {
                    s.post.push_back(std::move(child).result());
                } catch (...) {
                    failure = std::current_exception();
                }
            }
            if (failure) {
                p.body.fail(failure);
                recovered = true;
            }
        }
        return recovered;
    }

    static bool draining(const roster & players)
    {
        return std::ranges::any_of(players, [](const player & p) {
            const auto & child = p.point().exec;
            return p.advancing && child.id() && !child.done();
        });
    }

    static void
    retire(roster & players, std::vector<std::exception_ptr> & failures)
    {
        for (auto & p : players) {
            if (!p.advancing || !p.point().exec.id())
                continue;
            auto child = std::move(p.point().exec);
            try {
                (void) child.result();
            } catch (...) {
                auto error = std::current_exception();
                if (!child.stop_requested()
                    || !is_operation_cancelled(error))
                    failures.push_back(error);
            }
        }
    }

    static task<void> play(roster players)
    {
        auto & executor = *current_deck();
        auto wake = detail::local_wake{executor};
        auto notify = [&wake]() noexcept { wake.notify(); };
        auto stop = std::stop_callback{current_task_stop_token(), notify};
        auto links = std::vector<completion_link<decltype(notify)>>{};
        links.reserve(players.size());
        for (std::size_t i = 0; i < players.size(); ++i)
            links.emplace_back(notify);

        auto failures = std::vector<std::exception_ptr>{};
        failures.reserve(players.size() + 1);
        try {
            throw_if_stop_requested();
            for (auto & p : players)
                p.body.advance();

            bool fresh = true;
            for (;;) {
                throw_if_stop_requested();
                if (fresh) {
                    for (std::size_t i = 0; i < players.size(); ++i) {
                        auto & job = players[i].point().exec;
                        if (!job.handle() || job.id())
                            continue;
                        links[i].connect(job);
                        executor.start(job);
                    }
                    // Let every new exec start, including when a post is
                    // already eligible. Pure games yield once per turn.
                    co_await yield();
                    throw_if_stop_requested();
                }
                fresh = harvest(players);
                if (fresh)
                    continue;

                auto * choice = select(players);
                if (!choice) {
                    if (std::ranges::none_of(players, [](const player & p) {
                            return !p.point().exec.done();
                        }))
                        break;
                    co_await wake;
                    continue;
                }

                // The selected post can belong to the first generator
                // resumed. Keep the broadcast value alive independently.
                auto event = *choice;
                match(players, event);
                for (auto & p : players)
                    if (p.advancing)
                        p.point().exec.request_stop();
                while (draining(players)) {
                    co_await wake;
                    throw_if_stop_requested();
                }
                retire(players, failures);
                if (!failures.empty())
                    break;
                for (auto & p : players)
                    if (p.advancing)
                        p.body.advance(&event);
                fresh = true;
            }
        } catch (...) {
            failures.push_back(std::current_exception());
        }

        // Close in two passes: ask every sibling to stop before waiting
        // for any one of them. A teardown failure cannot skip this join.
        for (auto & p : players) {
            p.advancing = true;
            auto & job = p.point().exec;
            if (job.id() && !job.done())
                job.request_stop();
        }
        while (draining(players))
            co_await wake;
        retire(players, failures);
        players.clear();
        if (!failures.empty())
            throw_exceptions("nxtrt game failed", std::move(failures));
    }

    roster players_;
};

} // namespace nxtrt
