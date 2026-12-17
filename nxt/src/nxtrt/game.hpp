#pragma once

#include "nxtrt/events.hpp"
#include "nxtrt/inbox.hpp"

#include <algorithm>
#include <concepts>
#include <coroutine>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <utility>
#include <vector>

namespace nxtrt {

/// One declaration, valid until the thread advances. It can borrow an
/// inbox or start an exec. Either appends one delayed request to post,
/// with the same priority and vetoes as the immediate requests.
///
/// `wait` and `halt` are sets of events. State them as data where you
/// can, with `one_of`, `kinds`, `alternative` or `any_event`, and narrow
/// one with `where`. A predicate alone also converts to a set.
template<typename Event>
struct sync_spec
{
    using predicate = std::function<bool(const Event &)>;
    using set = event_set<Event>;

    event_list<Event> post{};
    set wait{};
    set halt{};
    task<Event> exec{};
    inbox<Event> * input = nullptr;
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
            spec.wait.clear();
            spec.halt.clear();
            spec.exec = {};
            spec.input = nullptr;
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

    // The declaration in force. It is never null. A thread that has not
    // started, or has finished, shows the empty one in its promise.
    sync_spec<Event> * point() const noexcept
    {
        return frame_.promise().point;
    }

    handle frame_;
};

/// A fixed roster of behavioral threads. run() transfers the roster to
/// one ordinary task. Each turn selects the highest-priority unblocked
/// request, breaking ties in registration and then declaration order.
/// Every requester and waiter for that event advances together, after
/// interrupted operations have finished cleanup. With no selectable event
/// and no outstanding exec, the game finishes and closes the generators.
///
/// A turn stays on the game task's stack. The game goes to the deck when
/// a rule declared an exec, which gets its first turn there, and when
/// nothing can be selected and an exec is still out. Elections in between
/// follow one another without a deck round, so a game of synchronous
/// rules settles in the round that started it.
template<typename Event>
class game
{
    static_assert(
        std::copy_constructible<Event> && std::equality_comparable<Event>,
        "game events must be copyable and comparable for broadcast");

    using set = event_set<Event>;
    using mask = typename set::mask;

    // A set as an election reads it: the kinds it holds outright, and
    // the kinds whose events it has to be asked about.
    struct reading
    {
        mask sure = 0;
        mask maybe = 0;

        reading() = default;

        explicit reading(const set & events) noexcept
            : sure(events.exact() ? events.kinds() : 0)
            , maybe(events.exact() ? 0 : events.kinds())
        {}
    };

    struct player
    {
        std::shared_ptr<void> factory;
        bthread<Event> body;
        // The declaration in force and a reading of its sets. Both are
        // taken again whenever the body has run. A finished thread shows
        // an empty declaration, so the election needs no test for it.
        sync_spec<Event> * at;
        reading wait;
        reading halt;
        int priority;
        bool advancing = false;
        // A new input or exec has yet to start.
        bool declared = false;
        // A delayed request is outstanding.
        bool busy = false;
        typename inbox<Event>::reader input;

        player(bthread<Event> thread, int rank)
            : body(std::move(thread))
            , at(body.point())
            , priority(rank)
        {}

        // Deliver the decision. A failure set by the body is rethrown.
        void step(const Event * event = nullptr)
        {
            auto & promise = body.frame_.promise();
            promise.selected = event;
            body.frame_.resume();
            at = promise.point;
            wait = reading{at->wait};
            halt = reading{at->halt};
            declared = at->input || at->exec.handle();
            if (promise.failure)
                rethrow(promise.failure);
        }

        // Throw an exec failure through the thread's co_yield.
        void fail(std::exception_ptr error)
        {
            body.frame_.promise().failure = std::move(error);
            step();
        }
    };

    using roster = std::vector<player>;
    using ranking = std::vector<std::uint32_t>;

public:
    /// Elections a game holds in a row before it gives the deck a round
    /// anyway. A game that never rests then cannot starve the deck's
    /// other tasks or miss a stop request.
    static constexpr std::size_t elections_per_round = 1024;

    /// Return the registration index used in election observations.
    std::uint32_t add(bthread<Event> thread, int priority = 0)
    {
        if (!thread.frame_)
            throw runtime_error{"nxtrt game received an empty b-thread"};
        players_.emplace_back(std::move(thread), priority);
        return static_cast<std::uint32_t>(players_.size() - 1);
    }

    /// Retain the factory until after its generator is destroyed. This
    /// form also accepts a capturing coroutine lambda safely.
    template<typename Fn>
        requires std::same_as<std::invoke_result_t<Fn &>, bthread<Event>>
    std::uint32_t add(Fn fn, int priority = 0)
    {
        auto factory = std::make_shared<Fn>(std::move(fn));
        auto index = add(std::invoke(*factory), priority);
        players_.back().factory = std::move(factory);
        return index;
    }

    /// Read-only, valid during this call. Skipped posts follow the
    /// winner and have not been tested. A blocker is one sufficient
    /// veto, with whole kinds taking precedence over refinements.
    struct attempt
    {
        enum outcome { blocked, selected, skipped };

        const Event & event;
        std::uint32_t requester;
        outcome result;
        std::optional<std::uint32_t> blocker{};
    };

    using observer = std::function<void(const attempt &)>;

    [[nodiscard]] task<void> run(observer observe = {})
    {
        return play(std::exchange(players_, {}), std::move(observe));
    }

private:
    // Roster positions with the highest priority first and registration
    // order within one priority. The first eligible request in this order
    // is the one to select.
    static ranking rank(const roster & players)
    {
        auto order = ranking(players.size());
        for (std::uint32_t i = 0; i < order.size(); ++i)
            order[i] = i;
        auto before = [&](auto a, auto b) {
            return players[a].priority > players[b].priority;
        };
        // A roster of one priority, the usual case, is in order already.
        if (!std::ranges::is_sorted(order, before))
            std::ranges::stable_sort(order, before);
        return order;
    }

    static std::optional<std::uint32_t> blocker(
        const roster & players, const Event & event, mask bit, bool whole)
    {
        for (std::uint32_t i = 0; i < players.size(); ++i) {
            const auto & p = players[i];
            if (whole ? (p.halt.sure & bit)
                      : (p.halt.maybe & bit) && p.at->halt.refines(event))
                return i;
        }
        return std::nullopt;
    }

    // Most elections are settled by the masks alone. A set is asked about
    // an event only when its kind is one the set holds in part.
    static const Event * select(
        const roster & players,
        const ranking & order,
        const observer & observe)
    {
        mask sure = 0;
        mask maybe = 0;
        for (const auto & p : players) {
            sure |= p.halt.sure;
            maybe |= p.halt.maybe;
        }
        const Event * choice = nullptr;
        for (auto i : order) {
            for (const auto & event : players[i].at->post) {
                if (choice) {
                    observe({event, i, attempt::skipped});
                    continue;
                }
                auto bit = set::bit(event);
                if (bit & (sure | maybe)) {
                    if ((bit & sure) && !observe)
                        continue;
                    if (auto veto =
                            blocker(players, event, bit, bit & sure)) {
                        if (observe)
                            observe({event, i, attempt::blocked, veto});
                        continue;
                    }
                }
                if (!observe)
                    return &event;
                choice = &event;
                observe({event, i, attempt::selected});
            }
        }
        return choice;
    }

    // Freeze the entire audience before running any user code that
    // resumes a thread. Predicates see a single snapshot of the points.
    static void match(roster & players, const Event & event)
    {
        auto bit = set::bit(event);
        for (auto & p : players) {
            const auto & s = *p.at;
            p.advancing =
                (p.wait.sure & bit) != 0
                || std::ranges::find(s.post, event) != s.post.end()
                || ((p.wait.maybe & bit) && s.wait.refines(event));
        }
    }

    static bool harvest(roster & players, std::size_t & running)
    {
        bool recovered = false;
        for (auto & p : players) {
            if (!p.busy)
                continue;
            auto * box = p.input.source;
            if (box ? !box->pending() : !p.at->exec.done())
                continue;

            p.busy = false;
            --running;
            auto failure = std::exception_ptr{};
            try {
                if (box)
                    p.at->post.push_back(p.input.take());
                else {
                    auto child = std::move(p.at->exec);
                    p.at->post.push_back(std::move(child).result());
                }
            } catch (...) {
                failure = std::current_exception();
            }
            if (failure) {
                // The resumed rule may itself own the inbox.
                p.input.reset();
                p.fail(failure);
                recovered = true;
            }
        }
        return recovered;
    }

    static bool draining(const roster & players)
    {
        return std::ranges::any_of(players, [](const player & p) {
            const auto & child = p.at->exec;
            return p.advancing && child.id() && !child.done();
        });
    }

    static void retire(
        roster & players,
        std::vector<std::exception_ptr> & failures,
        std::size_t & running)
    {
        for (auto & p : players) {
            if (!p.advancing)
                continue;
            p.input.reset();
            if (std::exchange(p.busy, false))
                --running;
            if (!p.at->exec.id())
                continue;
            auto child = std::move(p.at->exec);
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

    static task<void> play(roster players, observer observe)
    {
        auto & executor = *current_deck();
        auto wake = detail::local_wake{executor};
        auto notify = [&wake]() noexcept { wake.notify(); };
        auto stop = std::stop_callback{current_task_stop_token(), notify};
        auto links = std::vector<completion_link<decltype(notify)>>{};
        links.reserve(players.size());
        for (std::size_t i = 0; i < players.size(); ++i)
            links.emplace_back(notify);
        const auto order = rank(players);

        auto failures = std::vector<std::exception_ptr>{};
        failures.reserve(players.size() + 1);
        // Inputs and execs started and not yet collected. While there
        // are none, a turn skips every pass that only concerns them.
        std::size_t running = 0;
        try {
            throw_if_stop_requested();
            for (auto & p : players)
                p.step();

            bool fresh = true;
            std::size_t elections = 0;
            for (;;) {
                throw_if_stop_requested();
                if (fresh) {
                    bool started = false;
                    for (std::size_t i = 0; i < players.size(); ++i) {
                        auto & p = players[i];
                        if (!std::exchange(p.declared, false))
                            continue;
                        auto & job = p.at->exec;
                        p.busy = true;
                        ++running;
                        if (p.at->input) {
                            if (job.handle())
                                throw runtime_error{
                                    "game point has input and exec"};
                            p.input.listen(*p.at->input, wake);
                            continue;
                        }
                        if (job.id())
                            continue;
                        links[i].connect(job);
                        executor.start(job);
                        started = true;
                    }
                    // Let every new exec start, including when a post is
                    // already eligible. Without one the turn goes on.
                    if (started || elections >= elections_per_round) {
                        elections = 0;
                        co_await yield();
                        throw_if_stop_requested();
                    }
                }
                fresh = running != 0 && harvest(players, running);
                if (fresh)
                    continue;

                auto * choice = select(players, order, observe);
                if (!choice) {
                    if (running == 0)
                        break;
                    elections = 0;
                    co_await wake;
                    continue;
                }

                // The selected post can belong to the first generator
                // resumed. Keep the broadcast value alive independently.
                auto event = *choice;
                ++elections;
                match(players, event);
                if (running != 0) {
                    for (auto & p : players)
                        if (p.advancing)
                            p.at->exec.request_stop();
                    while (draining(players)) {
                        co_await wake;
                        throw_if_stop_requested();
                    }
                    retire(players, failures, running);
                    if (!failures.empty())
                        break;
                }
                for (auto & p : players)
                    if (p.advancing)
                        p.step(&event);
                fresh = true;
            }
        } catch (...) {
            failures.push_back(std::current_exception());
        }

        // Close in two passes: ask every sibling to stop before waiting
        // for any one of them. A teardown failure cannot skip this join.
        for (auto & p : players) {
            p.advancing = true;
            auto & job = p.at->exec;
            if (job.id() && !job.done())
                job.request_stop();
        }
        while (draining(players))
            co_await wake;
        retire(players, failures, running);
        players.clear();
        if (!failures.empty())
            throw_exceptions("nxtrt game failed", std::move(failures));
    }

    roster players_;
};

} // namespace nxtrt
