#include <nxtrt/game.hpp>

#include "task-test.hpp"

#include <stdexcept>
#include <string>
#include <vector>

namespace nxt::test {
namespace {

using namespace boost::ut;
using nxtrt::task;
using thread = nxtrt::bthread<int>;
using point = nxtrt::sync_spec<int>;
using events = std::vector<int>;

task<int> after(int rounds, int value)
{
    while (rounds-- > 0) {
        co_await nxtrt::yield();
        nxtrt::throw_if_stop_requested();
    }
    co_return value;
}

task<int> fail()
{
    throw std::runtime_error{"exec failed"};
    co_return 0;
}

thread post(int value)
{
    co_yield value;
}

thread observe(events & seen)
{
    for (;;) {
        auto event = co_yield point{.wait = [](int) { return true; }};
        seen.push_back(event);
    }
}

struct close_count
{
    int & closed;

    ~close_count()
    {
        ++closed;
    }
};

struct work
{
    int starts = 0;
    int stops = 0;
    int cleanups = 0;

    task<int> run(bool bad_cleanup = false)
    {
        ++starts;
        while (!nxtrt::stop_requested())
            co_await nxtrt::yield();
        ++stops;
        co_await nxtrt::yield();
        ++cleanups;
        if (bad_cleanup)
            throw std::runtime_error{"teardown failed"};
        throw nxtrt::operation_cancelled{};
    }
};

// A real parked wish with deliberately late cancellation acknowledgment.
// The host can inspect both the ready queue and the outstanding need.
struct latch final : nxtrt::wand
{
    nxtrt::need pending{};
    std::shared_ptr<nxtrt::urge_state<void>> state;
    bool cancelled = false;

    nxtrt::coin_t prep(
        nxtrt::deck &,
        nxtrt::detail::promise_base &,
        nxtrt::detail::prepared_wish request) override
    {
        auto token = std::get<nxtrt::op::manual>(request.wish).token;
        state = std::static_pointer_cast<nxtrt::urge_state<void>>(
            request.state);
        return token;
    }

    void suspend(nxtrt::coin_t, nxtrt::need waiter) override
    {
        pending = waiter;
    }

    void cancel(nxtrt::coin_t) override
    {
        cancelled = true;
    }

    void wave(nxtrt::deck &) override {}

    void release(nxtrt::deck & d)
    {
        if (cancelled)
            state->set_exception(
                std::make_exception_ptr(nxtrt::operation_cancelled{}));
        else
            state->set_value();
        std::exchange(pending, {}).resume(d);
    }
};

task<int> parked()
{
    co_await nxtrt::op::manual{42};
    co_return 99;
}

static suite game_tests{
    "Behavioral threads", [] {
        "selection"_group = [] {
            "broadcast reaches every equal requester and waiter"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                game.add([&]() -> thread {
                    seen.push_back(co_yield point{.post = {1, 2}});
                });
                game.add([&]() -> thread { seen.push_back(co_yield 2); });
                game.add(observe(seen));
                game.add([]() -> thread {
                    co_yield point{.halt = [](int i) { return i == 1; }};
                });
                co_await game.run();
                expect(seen == events{2, 2, 2});
            };
            "ties retain registration order after re-parking"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                game.add([]() -> thread {
                    co_yield 1;
                    co_yield 2;
                });
                game.add(post(3));
                game.add(observe(seen));
                co_await game.run();
                expect(seen == events{1, 2, 3});
            };
            "priority orders simultaneous results including zero"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                for (int value : {1, 0, 2})
                    game.add(
                        [value]() -> thread {
                            co_yield point{.exec = after(0, value)};
                        },
                        value == 0 ? 10 : 1);
                game.add(observe(seen));
                co_await game.run();
                expect(seen == events{0, 1, 2});
            };
            "a result retains earlier posts through a veto"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                game.add([]() -> thread {
                    co_yield point{.post = {1}, .exec = after(0, 2)};
                });
                game.add([]() -> thread {
                    co_yield point{
                        .wait = [](int e) { return e == 3; },
                        .halt = [](int e) { return e < 3; },
                    };
                });
                game.add([]() -> thread {
                    co_yield point{.exec = after(3, 3)};
                });
                game.add(observe(seen));
                co_await game.run();
                expect(seen == events{3, 1});
            };
            "a vetoed result stays pending until released"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                game.add([]() -> thread {
                    co_yield point{.exec = after(0, 7)};
                });
                game.add([]() -> thread {
                    co_yield point{
                        .post = {8}, .halt = [](int e) { return e == 7; }};
                });
                game.add(observe(seen));
                co_await game.run();
                expect(seen == events{8, 7});
            };
            "an unrelated post wins now without cancelling work"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                game.add(
                    []() -> thread { co_yield point{.exec = after(5, 1)}; },
                    10);
                game.add(post(2));
                game.add(observe(seen));
                co_await game.run();
                expect(seen == events{2, 1});
            };
        };

        "lifetime"_group = [] {
            "a post interrupts its own exec and drains before delivery"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                work op;
                bool resumed = false;
                game.add([&]() -> thread {
                    auto got =
                        co_yield point{.post = {1}, .exec = op.run()};
                    resumed = got == 1 && op.cleanups == 1;
                });
                co_await game.run();
                expect(op.starts == 1 && op.stops == 1 && resumed);
            };
            "all matching execs finish cleanup before delivery"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                work op;
                events seen;
                for (int i = 0; i < 2; ++i)
                    game.add([&]() -> thread {
                        auto got = co_yield point{
                            .wait = [](int e) { return e == 6; },
                            .exec = op.run(),
                        };
                        if (op.cleanups == 2)
                            seen.push_back(got);
                    });
                game.add(post(6));
                co_await game.run();
                expect(seen == events{6, 6});
            };
            "quiescence destroys blocked generators"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                int closed = 0;
                game.add([&]() -> thread {
                    close_count guard{closed};
                    co_yield point{
                        .halt = [](int) { return true; },
                        .exec = after(0, 1),
                    };
                    expect(false);
                });
                co_await game.run();
                expect(closed == 1);
            };
            "no runnable work while awaiting a wand"_test = [] {
                latch w;
                nxtrt::deck d{&w};
                nxtrt::game<int> game;
                int result = 0;
                game.add([&]() -> thread {
                    result = co_yield point{.exec = parked()};
                });
                nxtrt::root_task root{d, [&] { return game.run(); }};
                root.start();
                d.run_until_idle();
                expect(!root.inner().done() && w.pending.handle);
                w.release(d);
                d.run_until_idle();
                root.inner().result();
                expect(result == 99);
            };
            "a late success after interruption cannot become a post"_test =
                [] {
                    latch w;
                    nxtrt::deck d{&w};
                    nxtrt::game<int> game;
                    events seen;
                    game.add([]() -> thread {
                        co_yield point{.post = {1}, .exec = parked()};
                        co_yield 2;
                    });
                    game.add(observe(seen));
                    nxtrt::root_task root{d, [&] { return game.run(); }};
                    root.start();
                    d.run_until_idle();
                    expect(w.cancelled && seen.empty());
                    // Simulate an OS completion beating the cancellation.
                    w.cancelled = false;
                    w.release(d);
                    d.run_until_idle();
                    root.inner().result();
                    expect(seen == events{1, 2});
                };
            "a stopped game can join during an interrupted turn"_test = [] {
                latch w;
                nxtrt::deck d{&w};
                nxtrt::game<int> game;
                game.add([]() -> thread {
                    co_yield point{.post = {1}, .exec = parked()};
                    expect(false);
                });
                nxtrt::root_task root{d, [&] { return game.run(); }};
                root.start();
                d.run_until_idle();
                expect(w.cancelled);
                root.inner().request_stop();
                d.run_until_idle();
                expect(!root.inner().done());
                w.release(d);
                d.run_until_idle();
                try {
                    root.inner().result();
                    expect(false);
                } catch (const nxtrt::operation_cancelled &) {
                    expect(d.empty());
                }
            };
            "one deck row for a thousand successive execs"_test = [] {
                nxtrt::static_deck_task_storage<2> storage;
                nxtrt::deck d{storage};
                nxtrt::game<int> game;
                int count = 0;
                game.add([&]() -> thread {
                    for (; count < 1000; ++count) {
                        auto got = co_yield point{.exec = after(0, count)};
                        expect(got == count);
                    }
                });
                d.sync_wait([&] { return game.run(); });
                expect(count == 1000 && d.empty());
            };
            "outside stop waits for the wand before closing"_test = [] {
                latch w;
                nxtrt::deck d{&w};
                nxtrt::game<int> game;
                int closed = 0;
                game.add([&]() -> thread {
                    close_count guard{closed};
                    co_yield point{.exec = parked()};
                    expect(false);
                });
                nxtrt::root_task root{d, [&] { return game.run(); }};
                root.start();
                d.run_until_idle();
                root.inner().request_stop();
                d.run_until_idle();
                expect(w.cancelled && !root.inner().done() && closed == 0);
                w.release(d);
                d.run_until_idle();
                try {
                    root.inner().result();
                    expect(false);
                } catch (const nxtrt::operation_cancelled &) {
                    expect(closed == 1);
                }
            };
        };

        "failures"_group = [] {
            "delivery discards old posts and permits another exec"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                bool recovered = false;
                game.add([&]() -> thread {
                    try {
                        co_yield point{.post = {1}, .exec = fail()};
                    } catch (const std::runtime_error & e) {
                        recovered =
                            std::string_view(e.what()) == "exec failed";
                    }
                    co_yield point{.exec = after(0, 2)};
                });
                game.add(observe(seen));
                co_await game.run();
                expect(recovered && seen == events{2});
            };
            "running failure beats a simultaneous interrupting wait"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                game.add([]() -> thread { co_yield 4; }, 10);
                game.add([&]() -> thread {
                    try {
                        co_yield point{
                            .wait = [](int v) { return v == 4; },
                            .exec = fail()};
                        expect(false);
                    } catch (const std::runtime_error &) {
                        seen.push_back(-1);
                    }
                    seen.push_back(co_yield point{.wait = [](int v) {
                        return v == 4;
                    }});
                });
                co_await game.run();
                expect(seen == events{-1, 4});
            };
            "uncaught errors close siblings"_test = []() -> task<void> {
                nxtrt::game<int> game;
                int closed = 0;
                game.add([&]() -> thread {
                    close_count guard{closed};
                    co_yield point{};
                });
                game.add(
                    []() -> thread { co_yield point{.exec = fail()}; });
                try {
                    co_await game.run();
                    expect(false);
                } catch (const std::runtime_error & e) {
                    expect(std::string_view(e.what()) == "exec failed");
                }
                expect(closed == 1);
            };
            "startup failure closes earlier generators"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                int closed = 0;
                game.add([&]() -> thread {
                    close_count guard{closed};
                    co_yield point{};
                });
                game.add([]() -> thread {
                    throw std::runtime_error{"startup"};
                    co_return;
                });
                try {
                    co_await game.run();
                    expect(false);
                } catch (const std::runtime_error &) {
                    expect(closed == 1);
                }
            };
            "deck exhaustion drains partially started work"_test = [] {
                nxtrt::static_deck_task_storage<2> storage;
                nxtrt::deck d{storage};
                nxtrt::game<int> game;
                work op;
                for (int i = 0; i < 2; ++i)
                    game.add([&]() -> thread {
                        co_yield point{.exec = op.run()};
                    });
                try {
                    d.sync_wait([&] { return game.run(); });
                    expect(false);
                } catch (const nxtrt::runtime_error & e) {
                    expect(
                        std::string_view(e.what()).find("full")
                        != std::string_view::npos);
                }
                expect(op.starts == 1 && op.cleanups == 1 && d.empty());
            };
            "a teardown error prevents advance and drains siblings"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                work op;
                bool advanced = false;
                game.add([&]() -> thread {
                    co_yield point{.post = {1}, .exec = op.run(true)};
                    advanced = true;
                });
                game.add(
                    [&]() -> thread { co_yield point{.exec = op.run()}; });
                try {
                    co_await game.run();
                    expect(false);
                } catch (const std::runtime_error & e) {
                    expect(std::string_view(e.what()) == "teardown failed");
                }
                expect(op.cleanups == 2 && !advanced);
            };
            "preserve primary and cleanup failures in order"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                work op;
                game.add([&]() -> thread {
                    co_yield point{.exec = op.run(true)};
                });
                game.add([]() -> thread {
                    co_yield 1;
                    throw std::runtime_error{"body"};
                });
                try {
                    co_await game.run();
                    expect(false);
                } catch (const nxtrt::exception_group & e) {
                    expect(e.exceptions().size() == 2);
                    expect(
                        std::string_view(e.what()).find("body")
                        < std::string_view(e.what()).find("teardown"));
                }
                expect(op.cleanups == 1);
            };
        };
    }};

} // namespace
} // namespace nxt::test
