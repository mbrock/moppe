#include <nxtrt/buffer-group.hpp>
#include <nxtrt/game.hpp>

#include "task-test.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <thread>
#include <vector>

namespace nxt::test {
namespace {

using namespace boost::ut;
using pair_group = nxtrt::buffer_group<int, 2>;
using single_group = nxtrt::buffer_group<int, 1>;
static_assert(!std::copyable<single_group::writer>);
static_assert(std::copyable<single_group::loan>);

nxtrt::task<single_group::loan> complete(single_group::writer writer)
{
    writer.writable()[0] = 87;
    co_return std::move(writer).seal(1);
}

static suite buffer_tests{
    "Buffer groups", [] {
        "partition existing storage and refuse excess demand"_test = [] {
            std::array<int, 8> values{};
            pair_group group{values};
            auto a = group.try_borrow();
            auto b = group.try_borrow();
            expect(a && b && !group.try_borrow());
            expect(a->writable().size() == 4 && group.in_use() == 2);
            expect(a->id().slot != b->id().slot);
            a->writable()[0] = 19;
            b->writable()[0] = 27;
            auto first = std::move(*a).seal(1);
            auto second = std::move(*b).seal(0);
            expect(first.view().size() == 1 && first.view()[0] == 19);
            expect(second && second.view().empty() && group.in_use() == 2);
        };
        "matching a slot requires the group as well as its generation"_test =
            [] {
                std::array<int, 2> a{}, b{};
                single_group first{a}, second{b};
                auto left = std::move(*first.try_borrow()).seal(1);
                auto right = std::move(*second.try_borrow()).seal(1);
                expect(left.id().slot == right.id().slot);
                expect(left.id().generation == right.id().generation);
                expect(left.id() != right.id() && left != right);
            };
        "invalid extents and moved borrows are rejected"_test = [] {
            std::array<int, 3> values{};
            try {
                pair_group invalid{values};
                expect(false);
            } catch (const nxtrt::buffer_error &) {
            }
            single_group group{values};
            auto a = group.try_borrow();
            try {
                (void) std::move(*a).seal(4);
                expect(false);
            } catch (const nxtrt::buffer_error &) {
            }
            auto read = std::move(*a).seal(3);
            try {
                (void) a->writable();
                expect(false);
            } catch (const nxtrt::buffer_error &) {
            }
            expect(read.view().size() == values.size());
        };
        "quarantine until the last reader, even after cancellation"_test =
            [] {
                std::array<int, 8> values{};
                single_group group{values};
                auto a = group.try_borrow();
                auto key = a->id();
                auto selected = std::move(*a).seal(8);
                auto submitted = selected;
                selected = {};
                expect(!group.try_borrow() && submitted.id() == key);
                submitted = {};
                auto recycled = group.try_borrow();
                expect(recycled && recycled->id().slot == key.slot);
                expect(recycled->id().generation != key.generation);
                recycled.reset();
                expect(group.in_use() == 0);
            };
        "a cancelled writer and a moved reader both return once"_test = [] {
            std::array<int, 2> data{};
            pair_group group{data};
            auto abandoned = group.try_borrow();
            abandoned.reset();
            auto a = std::move(*group.try_borrow()).seal(1);
            auto b = std::move(*group.try_borrow()).seal(1);
            expect(a != b && group.in_use() == 2);
            a = b;
            expect(a == b && group.in_use() == 1);
            auto c = std::move(b);
            expect(!b && b.view().empty() && c == a);
        };
        "exec and broadcast retain a sealed prefix"_test =
            []() -> nxtrt::task<void> {
            std::array<int, 2> data{};
            single_group group{data};
            using loan = single_group::loan;
            using rule = nxtrt::bthread<loan>;
            using point = nxtrt::sync_spec<loan>;
            nxtrt::game<loan> g;
            loan kept;
            g.add([&]() -> rule {
                auto selected = co_yield point{
                    .exec = complete(std::move(*group.try_borrow()))};
                expect(!group.try_borrow() && selected.view()[0] == 87);
            });
            g.add([&]() -> rule {
                kept = co_yield point{
                    .wait = [](const loan &) { return true; }};
            });
            co_await g.run();
            expect(!group.try_borrow() && kept.view()[0] == 87);
            kept = {};
            expect(group.in_use() == 0);
        };
        "independent producers and the last cross-thread reader"_test = [] {
            std::array<int, 3 * 16> data{};
            nxtrt::buffer_group<int, 3> group{data};
            std::atomic_int failures{};
            auto work = [&](int value) {
                for (int n = 0; n < 800; ++n) {
                    auto writer = group.try_borrow();
                    if (!writer) {
                        std::this_thread::yield();
                        continue;
                    }
                    std::ranges::fill(writer->writable(), value);
                    auto read = std::move(*writer).seal(16);
                    if (!std::ranges::all_of(read.view(), [value](int v) {
                            return v == value;
                        }))
                        ++failures;
                }
            };
            auto held = std::move(*group.try_borrow()).seal(0);
            {
                std::vector<std::jthread> threads;
                for (int i = 1; i < 6; ++i)
                    threads.emplace_back(work, i);
                threads.emplace_back([own = held] {});
                held = {};
            }
            expect(failures == 0 && group.in_use() == 0);
        };
    }};

} // namespace
} // namespace nxt::test
