#include <nxtrt/game.hpp>

#include "task-test.hpp"

#include <stdexcept>
#include <string>
#include <variant>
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

enum class key { up, down, fire, quit };
using key_thread = nxtrt::bthread<key>;
using key_point = nxtrt::sync_spec<key>;

// An event with a kind and a number. The game sorts it by its kind.
struct reading
{
    enum kind_type { tick, speed } kind;
    int value = 0;

    bool operator==(const reading &) const = default;

    friend constexpr kind_type event_kind(const reading & r)
    {
        return r.kind;
    }
};

using reading_thread = nxtrt::bthread<reading>;
using reading_point = nxtrt::sync_spec<reading>;

struct facts
{
    int depth = 0;

    bool operator==(const facts &) const = default;
};

using turn = std::variant<facts, key>;
using turn_thread = nxtrt::bthread<turn>;
using turn_point = nxtrt::sync_spec<turn>;

// Counts the calls to a predicate that must not be needed.
struct counted
{
    int & calls;

    template<typename Event>
    bool operator()(const Event &) const
    {
        ++calls;
        return true;
    }
};

thread post_until(int stop, int & posted)
{
    for (;;) {
        auto got =
            co_yield point{.post = {1}, .wait = nxtrt::one_of(stop)};
        if (got == stop)
            co_return;
        ++posted;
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
            "observing an election never retries a predicate"_test =
                []() -> task<void> {
                using game = nxtrt::game<key>;
                using attempt = game::attempt;
                int tested = 0;
                game g;
                const auto refined = g.add([&]() -> key_thread {
                    co_yield key_point{.halt = [&](key k) {
                        ++tested;
                        return k != key::fire;
                    }};
                });
                const auto exact = g.add([]() -> key_thread {
                    co_yield key_point{.halt = nxtrt::one_of(key::up)};
                });
                const auto offers = g.add([]() -> key_thread {
                    co_yield key_point{
                        .post = {key::up, key::down, key::fire, key::quit}};
                });
                int seen = 0;
                co_await g.run([&](const attempt & a) {
                    expect(a.requester == offers);
                    expect(static_cast<int>(a.event) == seen++);
                    switch (a.event) {
                    case key::up:
                        expect(a.result == attempt::blocked);
                        expect(a.blocker == exact);
                        break;
                    case key::down:
                        expect(a.result == attempt::blocked);
                        expect(a.blocker == refined);
                        break;
                    case key::fire:
                        expect(a.result == attempt::selected);
                        expect(!a.blocker);
                        break;
                    case key::quit:
                        expect(a.result == attempt::skipped);
                        expect(!a.blocker);
                        break;
                    }
                });
                expect(seen == 4 && tested == 2);
            };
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
        "event sets"_group = [] {
            "sets of kinds are masks and need no call"_test =
                []() -> task<void> {
                using nxtrt::kinds, nxtrt::one_of;
                expect(key_point::set{one_of(key::up, key::fire)}.exact());
                expect(key_point::set{kinds(key::up)}.exact());
                expect(key_point::set{nxtrt::any_event}.contains(key::quit));
                expect(!key_point::set{}.contains(key::up));
                expect(!key_point::set{one_of(key::up)}.contains(key::down));

                nxtrt::game<key> game;
                std::vector<key> seen;
                game.add([]() -> key_thread {
                    co_yield key_point{.post = {key::up, key::down}};
                    co_yield key::fire;
                });
                // Fire is forbidden until down has been seen.
                game.add([]() -> key_thread {
                    co_yield key_point{
                        .wait = one_of(key::down),
                        .halt = one_of(key::up, key::fire),
                    };
                });
                game.add([&]() -> key_thread {
                    for (;;)
                        seen.push_back(
                            co_yield key_point{.wait = nxtrt::any_event});
                });
                co_await game.run();
                expect(seen == std::vector{key::down, key::fire});
            };
            "a test narrows a set to some events of its kinds"_test =
                []() -> task<void> {
                using nxtrt::kinds;
                int asked = 0;
                nxtrt::game<reading> game;
                std::vector<reading> seen;
                // Three limits. Each asks for its bound and forbids more.
                for (int most : {7, 3, 5})
                    game.add([most, &asked]() -> reading_thread {
                        co_yield reading_point{
                            .post = {{reading::speed, most}},
                            .wait = kinds(reading::speed),
                            .halt = kinds(reading::speed)
                                        .where([most, &asked](
                                                   const reading & r) {
                                            ++asked;
                                            return r.value > most;
                                        }),
                        };
                    });
                game.add([]() -> reading_thread {
                    co_yield reading{reading::tick, 1};
                });
                game.add([&]() -> reading_thread {
                    for (;;)
                        seen.push_back(
                            co_yield reading_point{.wait = nxtrt::any_event});
                });
                co_await game.run();
                expect(
                    seen
                    == std::vector<reading>{
                        {reading::speed, 3}, {reading::tick, 1}});
                // The tick is not a speed, so no limit was asked about it.
                expect(asked > 0 && asked <= 6);
            };
            "a set of values holds those values only"_test =
                []() -> task<void> {
                using nxtrt::one_of;
                auto three = reading_point::set{
                    one_of(reading{reading::speed, 3})};
                expect(!three.exact());
                expect(three.contains({reading::speed, 3}));
                expect(!three.contains({reading::speed, 4}));
                expect(!three.contains({reading::tick, 3}));

                nxtrt::game<reading> game;
                std::vector<reading> seen;
                game.add([]() -> reading_thread {
                    co_yield reading_point{
                        .post = {{reading::speed, 4}, {reading::speed, 3}},
                        .halt = one_of(reading{reading::speed, 4}),
                    };
                });
                game.add([&]() -> reading_thread {
                    seen.push_back(co_yield reading_point{
                        .wait = one_of(
                            reading{reading::speed, 4},
                            reading{reading::speed, 3})});
                });
                co_await game.run();
                expect(seen == std::vector<reading>{{reading::speed, 3}});
            };
            "an alternative is a kind and its test sees the member"_test =
                []() -> task<void> {
                using nxtrt::alternative;
                expect(turn_point::set{alternative<facts>}.exact());
                expect(turn_point::set{alternative<key>}.contains(key::up));
                expect(
                    !turn_point::set{alternative<key>}.contains(facts{1}));

                nxtrt::game<turn> game;
                std::vector<turn> seen;
                game.add([]() -> turn_thread {
                    co_yield turn{facts{2}};
                    co_yield turn_point{.post = {key::up, key::down}};
                });
                // Deep water forbids going up, by a test over the key.
                game.add([]() -> turn_thread {
                    auto now = co_yield turn_point{
                        .wait = alternative<facts>.where(
                            [](const facts & f) { return f.depth > 1; })};
                    expect(std::get<facts>(now).depth == 2);
                    co_yield turn_point{
                        .wait = alternative<key>,
                        .halt = alternative<key>.where(
                            [](key k) { return k == key::up; }),
                    };
                });
                game.add([&]() -> turn_thread {
                    for (;;)
                        seen.push_back(
                            co_yield turn_point{.wait = nxtrt::any_event});
                });
                co_await game.run();
                expect(seen == std::vector<turn>{facts{2}, key::down});
            };
            "kinds past the mask share a bit and stay apart"_test =
                []() -> task<void> {
                using nxtrt::one_of;
                auto far = point::set{one_of(100)};
                expect(!far.exact());
                expect(far.contains(100) && !far.contains(200));
                expect(!far.contains(-1) && !far.contains(63));
                expect(point::set{one_of(62)}.exact());
                try {
                    (void) nxtrt::kinds(100);
                    expect(false);
                } catch (const std::out_of_range &) {
                }

                nxtrt::game<int> game;
                events seen;
                game.add([]() -> thread {
                    co_yield point{.post = {100, 200}};
                });
                game.add([]() -> thread {
                    co_yield point{
                        .wait = one_of(200), .halt = one_of(100, 300)};
                });
                game.add(observe(seen));
                co_await game.run();
                expect(seen == events{200});
            };
            "a set settled by its mask never calls a test"_test =
                []() -> task<void> {
                int calls = 0;
                nxtrt::game<key> game;
                std::vector<key> seen;
                game.add([]() -> key_thread {
                    co_yield key::up;
                    co_yield key::down;
                });
                // Both tests concern fire, which nobody requests.
                game.add([&]() -> key_thread {
                    for (;;)
                        co_yield key_point{
                            .wait = nxtrt::kinds(key::fire)
                                        .where(counted{calls}),
                            .halt = nxtrt::kinds(key::fire)
                                        .where(counted{calls}),
                        };
                });
                game.add([&]() -> key_thread {
                    for (;;)
                        seen.push_back(
                            co_yield key_point{.wait = nxtrt::any_event});
                });
                co_await game.run();
                expect(seen == std::vector{key::up, key::down});
                expect(calls == 0);
            };
            "a list of requests outgrows its room and moves"_test = [] {
                using list = nxtrt::event_list<std::string>;
                auto text = [](int i) {
                    return std::string(40, static_cast<char>('a' + i));
                };
                list a;
                for (int i = 0; i < 20; ++i)
                    a.push_back(text(i));
                a.push_back(a[0]);
                list b = a;
                list c = std::move(a);
                expect(a.empty() && b == c && c.size() == 21);
                expect(c[20] == text(0) && c[19] == text(19));
                list small{text(1)};
                c = std::move(small);
                expect(c.size() == 1 && c[0] == text(1) && small.empty());
                b = c;
                c.clear();
                c.push_back(text(2));
                expect(b == list{text(1)} && c == list{text(2)});
                auto from = std::vector{text(3), text(4)};
                expect(list{from}.size() == 2 && list(from)[1] == text(4));
            };
        };

        "rounds"_group = [] {
            "synchronous rules settle in the round that started them"_test =
                [] {
                    nxtrt::deck d;
                    nxtrt::game<int> game;
                    events seen;
                    game.add([]() -> thread {
                        for (int i = 1; i <= 50; ++i)
                            co_yield i;
                    });
                    game.add(observe(seen));
                    nxtrt::root_task root{d, [&] { return game.run(); }};
                    root.start();
                    int rounds = 0;
                    while (!root.inner().done()) {
                        d.run_ready();
                        ++rounds;
                    }
                    root.inner().result();
                    expect(seen.size() == 50u && seen.back() == 50);
                    expect(rounds <= 3) << rounds;
                };
            "a running exec waits out the elections it did not cause"_test =
                []() -> task<void> {
                nxtrt::game<int> game;
                events seen;
                game.add(
                    []() -> thread { co_yield point{.exec = after(1, 9)}; },
                    10);
                game.add([]() -> thread {
                    for (int i = 1; i <= 3; ++i)
                        co_yield i;
                });
                game.add(observe(seen));
                co_await game.run();
                expect(seen == events{1, 2, 3, 9});
            };
            "a game that never rests still gives the deck its rounds"_test =
                []() -> task<void> {
                const int limit = nxtrt::game<int>::elections_per_round;
                nxtrt::game<int> game;
                int posted = 0;
                game.add(
                    []() -> thread { co_yield point{.exec = after(3, 7)}; },
                    10);
                game.add(post_until(7, posted));
                co_await game.run();
                expect(posted == 3 * limit) << posted;
            };
            "a stop request reaches a game that never rests"_test = [] {
                nxtrt::deck d;
                nxtrt::game<int> game;
                int posted = 0;
                game.add(post_until(7, posted));
                nxtrt::root_task root{d, [&] { return game.run(); }};
                root.start();
                d.run_ready();
                d.run_ready();
                expect(posted > 0 && !root.inner().done());
                root.inner().request_stop();
                d.run_until_idle();
                try {
                    root.inner().result();
                    expect(false);
                } catch (const nxtrt::operation_cancelled &) {
                    expect(d.empty());
                }
            };
        };
    }};

} // namespace
} // namespace nxt::test
