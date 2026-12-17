#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>

#include "task-test.hpp"

#include <memory>
#include <vector>

namespace nxt::test {
namespace {

using namespace boost::ut;
using point = nxtrt::sync_spec<int>;
using rule = nxtrt::bthread<int>;

point listen(nxtrt::inbox<int> & box, bool direct)
{
    if (direct)
        return {.input = &box};
    return {.exec = box.receive()};
}

static suite inbox_tests{
    "Deck inbox", [] {
        "refused sends retain ownership and early data waits"_test =
            []() -> nxtrt::task<void> {
            nxtrt::inbox<std::unique_ptr<int>> input;
            auto next = std::make_unique<int>(2);
            expect(input.try_send(std::make_unique<int>(1)));
            expect(!input.try_send(std::move(next)));
            expect(input.pending() && next && *next == 2);
            expect(*(co_await input.receive()) == 1);
            expect(!input.pending() && input.try_send(std::move(next)));
            expect(*(co_await input.receive()) == 2);
        };

        "only a deck turn delivers a pending message"_test = [] {
            nxtrt::deck d;
            nxtrt::inbox<int> input;
            nxtrt::root_task first{d, [&] { return input.receive(); }};
            nxtrt::root_task other{d, [&] { return input.receive(); }};
            first.start();
            other.start();
            d.run_until_idle();
            expect(!first.inner().done() && other.inner().done());
            try {
                (void) other.inner().result();
                expect(false);
            } catch (const nxtrt::runtime_error &) {
            }
            expect(input.try_send(7));
            expect(!first.inner().done());
            d.run_until_idle();
            expect(first.inner().result() == 7);
        };

        "a cancelled reader releases its place without taking data"_test =
            [] {
                for (bool after_stop : {false, true}) {
                    nxtrt::deck d;
                    nxtrt::inbox<int> input;
                    nxtrt::root_task first{
                        d, [&] { return input.receive(); }};
                    first.start();
                    d.run_until_idle();
                    if (!after_stop)
                        expect(input.try_send(8));
                    first.inner().request_stop();
                    if (after_stop)
                        expect(input.try_send(8));
                    d.run_until_idle();
                    try {
                        (void) first.inner().result();
                        expect(false);
                    } catch (const nxtrt::operation_cancelled &) {
                    }
                    expect(input.pending());
                    expect(
                        d.sync_wait([&] { return input.receive(); }) == 8);
                }
            };

        "a veto holds one request while the host offers the next"_test =
            [] {
                for (bool direct : {false, true}) {
                    nxtrt::deck d;
                    nxtrt::inbox<int> input, permit;
                    nxtrt::game<int> game;
                    std::vector<int> seen;
                    game.add([&]() -> rule {
                        for (int i = 0; i != 2; ++i)
                            seen.push_back(co_yield listen(input, direct));
                    });
                    game.add([&]() -> rule {
                        auto gate = listen(permit, direct);
                        gate.halt = [](int e) { return e > 0; };
                        co_yield std::move(gate);
                    });
                    nxtrt::root_task root{d, [&] { return game.run(); }};
                    root.start();
                    d.run_until_idle();
                    expect(input.try_send(11));
                    d.run_until_idle();
                    expect(!input.pending() && seen.empty());
                    expect(input.try_send(12));
                    expect(!input.try_send(13));
                    expect(permit.try_send(0));
                    d.run_until_idle();
                    root.inner().result();
                    expect(seen == std::vector<int>{11, 12});
                }
            };

        "several inputs share the game's one deck slot"_test = [] {
            nxtrt::static_deck_task_storage<1> room;
            nxtrt::deck d{room};
            nxtrt::inbox<int> first, second;
            nxtrt::game<int> game;
            game.add([&]() -> rule {
                auto result = co_yield point{
                    .wait = nxtrt::one_of(7), .input = &first};
                expect(result == 7);
                // Interrupting the reader detached it before delivery.
                expect(first.try_send(8));
                expect((co_yield point{.input = &first}) == 8);
            });
            game.add([&]() -> rule { co_yield point{.input = &second}; });
            nxtrt::root_task root{d, [&] { return game.run(); }};
            root.start();
            d.run_until_idle();
            expect(second.try_send(7));
            expect(!root.inner().done());
            d.run_until_idle();
            root.inner().result();
        };

        "stopping a game before harvest leaves a queued value"_test = [] {
            nxtrt::deck d;
            nxtrt::inbox<int> input;
            nxtrt::game<int> game;
            game.add([&]() -> rule { co_yield point{.input = &input}; });
            nxtrt::root_task reader{d, [&] { return game.run(); }};
            reader.start();
            d.run_until_idle();
            nxtrt::root_task other{d, [&] { return input.receive(); }};
            other.start();
            d.run_until_idle();
            expect(other.inner().done());
            try {
                (void) other.inner().result();
                expect(false);
            } catch (const nxtrt::runtime_error &) {
            }
            expect(input.try_send(9));
            reader.inner().request_stop();
            d.run_until_idle();
            try {
                reader.inner().result();
                expect(false);
            } catch (const nxtrt::operation_cancelled &) {
            }
            expect(d.sync_wait([&] { return input.receive(); }) == 9);
        };

        "a declaration has one source of delayed requests"_test = [] {
            nxtrt::deck d;
            nxtrt::inbox<int> input;
            nxtrt::game<int> game;
            game.add([&]() -> rule {
                co_yield point{.exec = input.receive(), .input = &input};
            });
            expect(input.try_send(3));
            try {
                d.sync_wait([&] { return game.run(); });
                expect(false);
            } catch (const nxtrt::runtime_error &) {
            }
            expect(d.sync_wait([&] { return input.receive(); }) == 3);
        };
    }};

} // namespace
} // namespace nxt::test
