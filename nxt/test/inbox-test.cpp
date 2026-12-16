#include <nxtrt/game.hpp>
#include <nxtrt/inbox.hpp>

#include "task-test.hpp"

#include <memory>
#include <vector>

namespace nxt::test {
namespace {

using namespace boost::ut;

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
                nxtrt::deck d;
                nxtrt::inbox<int> input, permit;
                nxtrt::game<int> game;
                std::vector<int> seen;
                using point = nxtrt::sync_spec<int>;
                game.add([&]() -> nxtrt::bthread<int> {
                    for (int i = 0; i != 2; ++i)
                        seen.push_back(
                            co_yield point{.exec = input.receive()});
                });
                game.add([&]() -> nxtrt::bthread<int> {
                    co_yield point{
                        .halt = [](int e) { return e > 0; },
                        .exec = permit.receive()};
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
            };
    }};

} // namespace
} // namespace nxt::test
