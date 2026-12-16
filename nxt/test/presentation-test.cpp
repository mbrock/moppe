#include <nxtui/presentation.hpp>

#include "task-test.hpp"

#include <string>
#include <vector>

namespace nxt::test {
namespace {

using namespace boost::ut;
using slot = nxtui::presentation<std::string, int>;
using thread = nxtrt::bthread<int>;
using point = nxtrt::sync_spec<int>;

thread choose(slot & panel, std::vector<int> & seen, int rounds = 1)
{
    while (rounds-- != 0) {
        auto choice = panel.present("Go together?");
        seen.push_back(co_yield point{.exec = choice.accept()});
    }
}

thread block_until_ready(slot & gate)
{
    auto input = gate.present("Ready?");
    co_yield point{
        .halt = [](int e) { return e == 7; },
        .exec = input.accept(),
    };
}

nxtrt::task<int> nested(slot & panel)
{
    auto seen = std::vector<int>{};
    nxtrt::game<int> child;
    child.add(choose(panel, seen));
    co_await child.run();
    co_return 100 + seen.at(0);
}

static suite presentation_tests{
    "Presentations", [] {
        "snapshots paint after withdrawal but cannot answer twice"_test =
            [] {
                nxtrt::deck d;
                slot panel;
                std::vector<int> seen;
                nxtrt::game<int> game;
                game.add(choose(panel, seen, 2));
                nxtrt::root_task root{d, [&] { return game.run(); }};
                root.start();
                d.run_until_idle();
                auto first = panel.current();
                expect(first && *first == "Go together?");
                expect(panel.answer(first, 1));
                expect(!panel.answer(first, 2));
                expect(seen.empty());
                d.run_until_idle();
                auto second = panel.current();
                expect(second && first != second && *first == *second);
                expect(!panel.answer(first, 3));
                expect(panel.answer(second, 4));
                d.run_until_idle();
                root.inner().result();
                expect(seen == std::vector<int>{1, 4});
                expect(!panel.current() && *first == "Go together?");
                expect(!panel.answer(second, 5));
            };

        "a veto holds the offer beyond completion of the input task"_test =
            [] {
                nxtrt::deck d;
                slot panel, gate;
                std::vector<int> seen;
                nxtrt::game<int> game;
                game.add(choose(panel, seen));
                game.add(block_until_ready(gate));
                nxtrt::root_task root{d, [&] { return game.run(); }};
                root.start();
                d.run_until_idle();
                auto original = panel.current();
                expect(!gate.answer(original, 1));
                expect(panel.answer(original, 7));
                d.run_until_idle();
                expect(seen.empty() && original == panel.current());
                expect(!panel.answer(original, 8));
                expect(gate.answer(gate.current(), 2));
                d.run_until_idle();
                root.inner().result();
                expect(!gate.current() && !panel.current());
                expect(seen == std::vector<int>{7});
            };

        "a host may answer before the reader is parked"_test =
            []() -> nxtrt::task<void> {
            slot panel;
            auto shown = panel.present("Hello");
            expect(panel.answer(panel.current(), 0));
            expect((co_await shown.accept()) == 0);
            try {
                (void) panel.present("Overwrite");
                expect(false);
            } catch (const nxtrt::runtime_error &) {
            }
            try {
                (void) co_await shown.accept();
                expect(false);
            } catch (const nxtrt::runtime_error &) {
            }
        };

        "nested games report once and join on interruption"_test = [] {
            for (bool cancel : {false, true}) {
                nxtrt::deck d;
                slot panel, escape;
                nxtrt::game<int> game;
                int decision = 0;
                game.add([&]() -> thread {
                    decision = co_yield point{
                        .wait = [](int event) { return event == -1; },
                        .exec = nested(panel),
                    };
                    expect(!panel.current());
                });
                game.add([&]() -> thread {
                    auto back = escape.present("Go back");
                    co_yield point{
                        .wait = [](int e) { return e > 100; },
                        .exec = back.accept(),
                    };
                });
                nxtrt::root_task root{d, [&] { return game.run(); }};
                root.start();
                d.run_until_idle();
                auto child = panel.current();
                expect(child && escape.current());
                if (cancel)
                    expect(escape.answer(escape.current(), -1));
                else
                    expect(panel.answer(child, 6));
                d.run_until_idle();
                root.inner().result();
                expect(decision == (cancel ? -1 : 106));
                expect(!panel.current() && !escape.current());
                expect(!panel.answer(child, 8));
            }
        };

        "stop before or after queuing a reply withdraws the offer"_test =
            [] {
                for (bool offered : {false, true}) {
                    nxtrt::deck d;
                    slot panel;
                    std::vector<int> seen;
                    nxtrt::game<int> game;
                    game.add(choose(panel, seen));
                    nxtrt::root_task root{d, [&] { return game.run(); }};
                    root.start();
                    d.run_until_idle();
                    if (offered)
                        expect(panel.answer(panel.current(), 1));
                    root.inner().request_stop();
                    d.run_until_idle();
                    try {
                        root.inner().result();
                        expect(false);
                    } catch (const nxtrt::operation_cancelled &) {
                    }
                    expect(!panel.current() && seen.empty());
                }
            };
    }};

} // namespace
} // namespace nxt::test
