#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <ranges>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>

namespace nxtrt {

/// A short list of events with room for the first few inside itself. A
/// sync point's requests live in one, so declaring them allocates nothing
/// until the list outgrows that room.
template<typename Event>
class event_list
{
public:
    using value_type = Event;
    using iterator = Event *;
    using const_iterator = const Event *;

    /// Events held without allocation: up to 64 bytes' worth, at least
    /// one and at most eight.
    static constexpr std::size_t inline_capacity =
        std::clamp<std::size_t>(64 / sizeof(Event), 1, 8);

    event_list() noexcept {}

    event_list(std::initializer_list<Event> events)
    {
        assign(events.begin(), events.end(), events.size());
    }

    template<std::ranges::forward_range Range>
        requires(!std::same_as<std::remove_cvref_t<Range>, event_list>)
                && std::constructible_from<
                    Event,
                    std::ranges::range_reference_t<Range>>
    event_list(Range && events)
    {
        assign(
            std::ranges::begin(events),
            std::ranges::end(events),
            static_cast<std::size_t>(std::ranges::distance(events)));
    }

    event_list(const event_list & other)
    {
        assign(other.begin(), other.end(), other.size());
    }

    event_list(event_list && other) noexcept
    {
        take(other);
    }

    event_list & operator=(const event_list & other)
    {
        if (this != &other) {
            clear();
            assign(other.begin(), other.end(), other.size());
        }
        return *this;
    }

    event_list & operator=(event_list && other) noexcept
    {
        if (this != &other) {
            release();
            take(other);
        }
        return *this;
    }

    ~event_list()
    {
        std::destroy_n(data_, size_);
        free_storage();
    }

    [[nodiscard]] iterator begin() noexcept
    {
        return data_;
    }

    [[nodiscard]] iterator end() noexcept
    {
        return data_ + size_;
    }

    [[nodiscard]] const_iterator begin() const noexcept
    {
        return data_;
    }

    [[nodiscard]] const_iterator end() const noexcept
    {
        return data_ + size_;
    }

    [[nodiscard]] std::size_t size() const noexcept
    {
        return size_;
    }

    [[nodiscard]] bool empty() const noexcept
    {
        return size_ == 0;
    }

    [[nodiscard]] Event & operator[](std::size_t index) noexcept
    {
        return data_[index];
    }

    [[nodiscard]] const Event & operator[](std::size_t index) const noexcept
    {
        return data_[index];
    }

    [[nodiscard]] Event & back() noexcept
    {
        return data_[size_ - 1];
    }

    [[nodiscard]] const Event & back() const noexcept
    {
        return data_[size_ - 1];
    }

    void push_back(const Event & event)
    {
        emplace_back(event);
    }

    void push_back(Event && event)
    {
        emplace_back(std::move(event));
    }

    template<typename... Args>
    Event & emplace_back(Args &&... args)
    {
        if (size_ == capacity_)
            return grow_with(std::forward<Args>(args)...);
        auto * slot = std::construct_at(
            data_ + size_,
            std::forward<Args>(args)...);
        ++size_;
        return *slot;
    }

    /// Forget the events and keep the room.
    void clear() noexcept
    {
        std::destroy_n(data_, size_);
        size_ = 0;
    }

    [[nodiscard]] friend bool
    operator==(const event_list & a, const event_list & b)
    {
        return std::ranges::equal(a, b);
    }

private:
    [[nodiscard]] Event * local() noexcept
    {
        return reinterpret_cast<Event *>(room_);
    }

    [[nodiscard]] bool on_heap() const noexcept
    {
        return capacity_ > inline_capacity;
    }

    template<typename Iterator, typename Sentinel>
    void assign(Iterator first, Sentinel last, std::size_t count)
    {
        if (count > capacity_)
            reserve(count);
        for (; first != last; ++first)
            emplace_back(*first);
    }

    // Only called on an empty list.
    void reserve(std::size_t count)
    {
        auto * fresh = std::allocator<Event>{}.allocate(count);
        free_storage();
        data_ = fresh;
        capacity_ = static_cast<std::uint32_t>(count);
    }

    // The new event may refer into this list, so it is built first.
    template<typename... Args>
    Event & grow_with(Args &&... args)
    {
        auto count = std::size_t{capacity_} * 2;
        auto * fresh = std::allocator<Event>{}.allocate(count);
        try {
            std::construct_at(fresh + size_, std::forward<Args>(args)...);
            try {
                std::uninitialized_move_n(data_, size_, fresh);
            } catch (...) {
                std::destroy_at(fresh + size_);
                throw;
            }
        } catch (...) {
            std::allocator<Event>{}.deallocate(fresh, count);
            throw;
        }
        std::destroy_n(data_, size_);
        free_storage();
        data_ = fresh;
        capacity_ = static_cast<std::uint32_t>(count);
        return data_[size_++];
    }

    void free_storage() noexcept
    {
        if (on_heap())
            std::allocator<Event>{}.deallocate(data_, capacity_);
    }

    void release() noexcept
    {
        clear();
        free_storage();
        data_ = local();
        capacity_ = inline_capacity;
    }

    // Only called on a list with no events and no heap storage.
    void take(event_list & other) noexcept
    {
        if (other.on_heap()) {
            data_ = std::exchange(other.data_, other.local());
            size_ = std::exchange(other.size_, 0);
            capacity_ = std::exchange(other.capacity_, inline_capacity);
            return;
        }
        std::uninitialized_move_n(other.data_, other.size_, data_);
        size_ = other.size_;
        other.clear();
    }

    Event * data_ = local();
    std::uint32_t size_ = 0;
    std::uint32_t capacity_ = inline_capacity;
    alignas(Event) std::byte room_[inline_capacity * sizeof(Event)];
};

namespace detail {

template<typename Event>
concept has_event_kind = requires(const Event & event) {
    { event_kind(event) };
};

template<typename T>
inline constexpr bool is_variant = false;

template<typename... Ts>
inline constexpr bool is_variant<std::variant<Ts...>> = true;

template<typename T, typename Variant>
struct variant_index;

template<typename T, typename... Ts>
struct variant_index<T, std::variant<Ts...>>
{
    static constexpr std::size_t value = [] {
        std::size_t found = sizeof...(Ts);
        std::size_t index = 0;
        ((std::same_as<T, Ts> ? void(found = index) : void(), ++index), ...);
        return found;
    }();
};

// A kind as written, which may be an enumerator or an integer. A negative
// one lands far past the mask and so in its last bit.
template<typename Kind>
[[nodiscard]] constexpr std::size_t kind_index(Kind kind) noexcept
{
    if constexpr (std::is_enum_v<Kind>)
        return static_cast<std::size_t>(std::to_underlying(kind));
    else
        return static_cast<std::size_t>(kind);
}

} // namespace detail

/// How a game sorts events of one type into kinds, so that a set of events
/// can be a bit mask. An enumerator or an integer is its own kind, a
/// variant's kind is its alternative, and a type with an `event_kind(e)`
/// found by argument-dependent lookup uses that. Anything else has one
/// kind. Specialize this for a type that needs its own rule.
template<typename Event>
struct event_alphabet
{
    /// True when two events of one kind are always equal.
    static constexpr bool exact =
        std::is_enum_v<Event> || std::integral<Event>;

    [[nodiscard]] static constexpr std::size_t
    kind(const Event & event) noexcept
    {
        if constexpr (exact)
            return detail::kind_index(event);
        else if constexpr (detail::has_event_kind<Event>)
            return detail::kind_index(event_kind(event));
        else if constexpr (detail::is_variant<Event>)
            return event.index();
        else
            return 0;
    }
};

/// Bits in a set's mask. Each of the first 63 kinds has its own bit, and
/// every kind past them shares the last one.
inline constexpr std::size_t event_kind_bits = 64;

namespace detail {

using kind_mask = std::uint64_t;

inline constexpr kind_mask every_kind = ~kind_mask{0};
inline constexpr kind_mask shared_kind = kind_mask{1}
                                         << (event_kind_bits - 1);

[[nodiscard]] constexpr kind_mask kind_bit(std::size_t kind) noexcept
{
    return kind_mask{1} << std::min(kind, event_kind_bits - 1);
}

[[nodiscard]] constexpr kind_mask named_kind_bit(std::size_t kind)
{
    if (kind >= event_kind_bits - 1)
        throw std::out_of_range{"nxtrt event kind is past the set mask"};
    return kind_mask{1} << kind;
}

template<typename Base, typename Test>
struct refined_events
{
    Base base;
    Test test;
};

template<typename... Ts>
struct event_values
{
    std::tuple<Ts...> values;

    template<typename Test>
    [[nodiscard]] refined_events<event_values, std::decay_t<Test>>
    where(Test && test) &&
    {
        return {std::move(*this), std::forward<Test>(test)};
    }
};

struct event_kinds
{
    kind_mask mask = 0;

    template<typename Test>
    [[nodiscard]] constexpr refined_events<event_kinds, std::decay_t<Test>>
    where(Test && test) const
    {
        return {*this, std::forward<Test>(test)};
    }
};

template<typename T>
struct event_alternative
{
    template<typename Test>
    [[nodiscard]] constexpr
        refined_events<event_alternative, std::decay_t<Test>>
        where(Test && test) const
    {
        return {*this, std::forward<Test>(test)};
    }
};

} // namespace detail

/// The events equal to one of `values`: `.wait = one_of(lost, reeled_in)`.
template<typename... Ts>
[[nodiscard]] constexpr detail::event_values<std::decay_t<Ts>...>
one_of(Ts &&... values)
{
    return {std::tuple<std::decay_t<Ts>...>(std::forward<Ts>(values)...)};
}

/// The events of the given kinds, as `event_alphabet` counts them:
/// `.wait = kinds(kind::tick, kind::resize)`.
///
/// Throws `std::out_of_range` for a kind past the mask, which shares its
/// bit with others and cannot be named alone. Use `one_of` or a predicate.
template<typename... Kinds>
[[nodiscard]] constexpr detail::event_kinds kinds(Kinds... chosen)
{
    return {(detail::kind_mask{0} | ...
             | detail::named_kind_bit(detail::kind_index(chosen)))};
}

/// The events of a variant that hold a `T`: `.wait = alternative<facts>`.
template<typename T>
inline constexpr detail::event_alternative<T> alternative{};

/// Every event: `.wait = any_event`.
inline constexpr detail::event_kinds any_event{detail::every_kind};

/// A set of events, as a sync point's `wait` and `halt` state it.
///
/// A set is data wherever it can be. It always has a mask of the kinds it
/// may hold. A set made by `kinds`, `alternative` or `any_event`, or by
/// `one_of` over enumerators or small integers, is exactly that mask, and
/// a game settles it without a call. Otherwise the set also lists its
/// values, or carries a test from `where`. A bare predicate converts to a
/// set of every kind with that test, which is how a sync point was
/// written before.
template<typename Event>
class event_set
{
public:
    using predicate = std::function<bool(const Event &)>;
    using mask = detail::kind_mask;

    /// The mask bit of an event's kind.
    [[nodiscard]] static constexpr mask bit(const Event & event) noexcept
    {
        return detail::kind_bit(event_alphabet<Event>::kind(event));
    }

    /// The empty set.
    event_set() noexcept = default;

    event_set(std::nullptr_t) noexcept {}

    /// A predicate over every kind. An empty function is the empty set.
    template<typename Test>
        requires(!std::same_as<std::remove_cvref_t<Test>, event_set>)
                && std::is_invocable_r_v<
                    bool,
                    std::remove_cvref_t<Test> &,
                    const Event &>
    event_set(Test && test)
        : test_(std::forward<Test>(test))
    {
        if (test_) {
            kinds_ = detail::every_kind;
            refined_ = true;
        }
    }

    event_set(detail::event_kinds chosen) noexcept
        : kinds_(chosen.mask)
    {}

    template<typename T>
        requires detail::is_variant<Event>
                 && (detail::variant_index<T, Event>::value
                     < std::variant_size_v<Event>)
                 && (detail::variant_index<T, Event>::value
                     < event_kind_bits - 1)
    event_set(detail::event_alternative<T>) noexcept
        : kinds_(detail::kind_bit(detail::variant_index<T, Event>::value))
    {}

    template<typename... Ts>
        requires(
            (std::constructible_from<Event, Ts &>
             && std::constructible_from<Event, Ts>)
            && ...)
    event_set(detail::event_values<Ts...> chosen)
    {
        std::apply(
            [this](auto &... value) {
                ((kinds_ |= bit(Event(value))), ...);
                if (event_alphabet<Event>::exact
                    && !(kinds_ & detail::shared_kind))
                    return;
                (values_.emplace_back(std::move(value)), ...);
                refined_ = !values_.empty();
            },
            chosen.values);
    }

    template<typename Base, typename Test>
        requires std::constructible_from<event_set, Base>
                 && std::is_invocable_r_v<bool, Test &, const Event &>
    event_set(detail::refined_events<Base, Test> chosen)
        : event_set(std::move(chosen.base))
    {
        refine(std::move(chosen.test));
    }

    /// `alternative<T>.where(test)` with a test over the `T` itself.
    template<typename T, typename Test>
        requires std::constructible_from<
                     event_set,
                     detail::event_alternative<T>>
                 && std::is_invocable_r_v<bool, Test &, const T &>
                 && (!std::is_invocable_r_v<bool, Test &, const Event &>)
    event_set(
        detail::refined_events<detail::event_alternative<T>, Test> chosen)
        : event_set(chosen.base)
    {
        refine([test = std::move(chosen.test)](const Event & event) mutable {
            return test(std::get<T>(event));
        });
    }

    /// The events of this set that also pass `test`.
    [[nodiscard]] event_set where(predicate test) &&
    {
        refine(std::move(test));
        return std::move(*this);
    }

    /// True unless the set is empty by construction.
    explicit operator bool() const noexcept
    {
        return kinds_ != 0;
    }

    /// The kinds this set may hold.
    [[nodiscard]] mask kinds() const noexcept
    {
        return kinds_;
    }

    /// True when the set holds every event of its kinds.
    [[nodiscard]] bool exact() const noexcept
    {
        return !refined_;
    }

    /// The listed values, when membership is by equality.
    [[nodiscard]] const event_list<Event> & values() const noexcept
    {
        return values_;
    }

    /// Membership for an event whose kind is already known to be in the
    /// mask: the listed values and the test.
    [[nodiscard]] bool refines(const Event & event) const
    {
        if (!refined_)
            return true;
        if (!values_.empty()
            && std::ranges::find(values_, event) == values_.end())
            return false;
        return !test_ || test_(event);
    }

    [[nodiscard]] bool contains(const Event & event) const
    {
        return (kinds_ & bit(event)) != 0 && refines(event);
    }

    /// A set is also a predicate.
    [[nodiscard]] bool operator()(const Event & event) const
    {
        return contains(event);
    }

    /// Make this the empty set.
    void clear() noexcept
    {
        kinds_ = 0;
        if (refined_) {
            values_.clear();
            test_ = nullptr;
            refined_ = false;
        }
    }

private:
    void refine(predicate test)
    {
        if (!test)
            return;
        if (test_)
            test = [first = std::move(test_),
                    second = std::move(test)](const Event & event) {
                return first(event) && second(event);
            };
        test_ = std::move(test);
        refined_ = true;
    }

    mask kinds_ = 0;
    bool refined_ = false;
    event_list<Event> values_;
    predicate test_;
};

} // namespace nxtrt
