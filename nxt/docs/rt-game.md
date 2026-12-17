# A game of behavioral threads {#rt_game}

A game is a task that makes one decision at a time with a group of
coroutines. Each coroutine is a small rule. It runs up to a `co_yield`,
states its requests, interests and vetoes, and gets the chosen event back.
A rule that needs time can run an ordinary NXT task while it waits.

Here a preview is usable right away. A second rule gives the full image
two milliseconds to arrive. If it arrives in time we cancel the timer.
If time runs out the preview wins and we stop the read.

```cpp
#include <nxtrt/game.hpp>
using namespace std::chrono_literals;

enum class event { preview, full, deadline };
using point = nxtrt::sync_spec<event>;
using rule = nxtrt::bthread<event>;

nxtrt::task<event> deadline()
{
    co_await nxtrt::op::timeout::after(2ms);
    co_return event::deadline;
}

rule grace_period()
{
    co_yield point{
        .wait = nxtrt::one_of(event::full),
        .halt = nxtrt::one_of(event::preview),
        .exec = deadline(),
    };
}

rule choose(nxtrt::task<event> read, event & shown)
{
    shown = co_yield point{
        .post = {event::preview},
        .exec = std::move(read),
    };
}

nxtrt::task<event> show(nxtrt::task<event> read)
{
    auto shown = event::preview;
    nxtrt::game<event> g;
    g.add(choose(std::move(read), shown));
    g.add(grace_period());
    co_await g.run();
    co_return shown;
}
```

The read returns `event::full` on success. Run `show` on a deck whose wand
supports timers. The deck continues to run other tasks while the game is
parked. For a game with only synchronous rules, `deck::sync_wait` suffices.
`nxtrt::one_of` states a set of events as data. More on that below.

## A turn

* `run()` takes the current roster. On the first turn every rule runs to
  its first declaration or finishes. Later only the participants in the
  last decision run again. A plain `co_yield e` requests one event.
* `post` lists requests in preference order. `wait` accepts a decision
  without requesting it. Any participant can veto a candidate through
  `halt`. Both are sets of events, described below.
* The game reads a declaration in place, in the rule's own frame. Pass
  `co_yield` a temporary or a moved local. A moved local comes back
  empty once the rule runs again.
* `exec` is a fresh, lazy `task<Event>`. The game starts it on the current
  deck and gives it an initial turn even if an immediate post can win.
* `input` borrows a deck-local inbox. It needs no task slot or initial
  round. Each point can have one delayed source, either input or exec.
  The game collects pending inputs and finished execs before selection.
  Success appends a request at that same point. It stays there through
  vetoes and unrelated turns. Failure abandons the declaration and throws
  through its `co_yield`. The rule can catch it and declare again.
* When nothing can be selected the game sleeps if an input or exec is
  outstanding. Otherwise it finishes. Synchronous elections follow one
  another on the game task's stack. After `game<Event>::elections_per_round`
  elections in a row (1024) the game yields one round anyway. A game
  that never rests still lets other tasks run and sees a stop request.
* The highest priority with an eligible request wins. Larger integers
  come first, ties follow registration order, and earlier posts at a
  point precede its delayed result. Priority orders available choices.
  Use an explicit veto to wait for a future result. For a strict preference
  for quality when both are eligible, put the full result on a separate
  higher-priority rule and let each producer wait for the other choice.
* A running exec failure already observed at the start of a turn is
  delivered before selecting an interrupting event in that turn.
* Everyone who requested an equal event or whose `wait` accepted it gets
  the same decision. Use copyable events with value equality. The game
  fixes this audience before any participant runs again.

## Observing selection

`add` returns the registration index of a rule. Pass a function to
`run` to see each `game<Event>::attempt` in election order. It names
the requester and lends the event for the duration of the call. A
`blocked` attempt also names a sufficient blocker. Whole kinds settle
the question before any refinements. Within each group the first veto
in registration order suffices. After the `selected` post, remaining
posts are `skipped`. No predicate runs to explain a skipped post.

The observer runs inside selection. Only read the game here. An observer
that throws fails the game. A selected request can advance several equal
requesters and waiters, and teardown can still fail before delivery.
Record any resulting effect where the rule actually performs it.

## Sets of events

`wait` and `halt` each state a set of events. State it as data wherever
you can. The game then settles an election by comparing bit masks and
calls no code of yours.

```cpp
co_yield point{.wait = nxtrt::one_of(event::full, event::deadline)};
co_yield point{.wait = nxtrt::any_event, .halt = nxtrt::one_of(event::preview)};
```

The game sorts events into kinds and keeps one bit per kind. An enumerator
or a small integer is its own kind. A variant's kind is its alternative.
For a struct, name the field that tells its events apart:

```cpp
struct event
{
    enum kind_type { tick, speed, quit } kind;
    float value = 0;
    bool operator==(const event &) const = default;
    friend constexpr kind_type event_kind(const event & e) { return e.kind; }
};
```

| Set | Holds |
| --- | --- |
| `one_of(a, b)` | the events equal to `a` or `b` |
| `kinds(event::tick, event::quit)` | every event of those kinds |
| `alternative<T>` | every event of a variant that holds a `T` |
| `any_event` | every event |
| `set.where(test)` | the events of `set` that pass `test` |
| a predicate | the events that pass it |

A speed limit is a set of kinds narrowed by a test. The game asks the test
only about speeds, and never about a tick:

```cpp
co_yield point{
    .post = {{event::speed, most}},
    .wait = nxtrt::kinds(event::speed, event::quit),
    .halt = nxtrt::kinds(event::speed).where(
        [most](const event & e) { return e.value > most; }),
};
```

After `alternative<T>` the test may take the `T` itself. A bare predicate
still converts to a set, as `.wait = [](event e) { ... }`. It covers every
kind, so the game has to call it for every candidate. Keep tests pure.
They can run any number of times in an election, or not at all.

A type with neither an `event_kind` nor a kind of its own has one kind,
and its sets work by comparing values. The mask has 64 bits. Kinds past
the first 63 share the last one, where `one_of` falls back to comparing
values and `kinds` refuses the name. Specialize `nxtrt::event_alphabet`
to sort a type you cannot change.

`post` is an `nxtrt::event_list`, which keeps its first few events inside
itself. A declaration with a short list of requests and sets stated as
data allocates nothing.

## Input from a host

An SDL frame or a UI callback can send a value between deck turns.
An [inbox](../src/nxtrt/inbox.hpp) has space for one message and accepts
one reader. Sending into a full inbox returns false and leaves the
argument untouched. The host can retry, or coalesce values before sending.

```cpp
nxtrt::bthread<int> ticks(nxtrt::inbox<int> & input)
{
    for (;;) {
        int tick = co_yield nxtrt::sync_spec<int>{.input = &input};
        // The game selected this tick. Advance the simulation once.
        if (tick < 0)
            co_return;
    }
}
```

Call `input.try_send(1)` on the deck thread, then pump the deck.
A send queues a parked reader. It never advances the rule inline.
There is no kernel operation. For background work, arrange delivery
back on the owner thread before sending. Keep the inbox alive until
the reader finishes, including cancellation.

Several inboxes can wake the same game. A stop before the game takes
the message leaves it for the next reader. Use `.exec = input.receive()`
if the reader needs its own turn on the deck. That task may already have
taken a message by the time the game sees a stop.

If another event advances the rule first, its reader is detached.
After delivery the request belongs to the sync point. A veto can
hold it there even while the next message waits in the inbox. Use a
presentation when a reply must identify one particular question.

## Giving a person a turn

A coroutine can put a question on screen while the rest of the world
keeps going. `nxtui::presentation` is a deck-local slot for one live
question. Its view can be a layout, a menu of commands or a reference
to a particular object in the world.

```cpp
#include <nxtui/presentation.hpp>

enum class action { inspect, take, leave, vanished };
using menu = nxtui::presentation<std::string, action>;

nxtrt::bthread<action> examine(menu & panel, action & result)
{
    auto offer = panel.present("Porcini");
    result = co_yield nxtrt::sync_spec<action>{
        .wait = [](action a) { return a == action::vanished; },
        .exec = offer.accept(),
    };
}
```

The drawing code takes a snapshot with `auto view = panel.current()`.
If it exists, the host can submit `panel.answer(view, action::take)`.
The call returns false for a stale snapshot or a second answer. True
means the input was accepted for consideration. The host then pumps the
deck. A rule can veto the answer or report that the object vanished.
Check the command against the current world again before acting.

The offer lives in the suspended generator. A completed input task can
leave its answer pending behind a veto. Leaving the scope withdraws the
question. An old snapshot still paints but cannot answer even an identical
replacement. Feed all input on the deck thread. A snapshot of immutable
content can be handed to another thread with ordinary synchronization.

## A game inside another game

An exec can await a child game on the same deck and return a summary as
its event. The child makes its own decisions. Only the summary becomes
a request in the parent. Interrupting the exec joins the child, including
any open presentations, before the parent advances. A menu and a policy
that must veto individual menu actions belong in the same game. A small
conversation with its own local rules and one final answer can be a child.
See the nested case in [the presentation tests](../test/presentation-test.cpp).

## Ownership

Give `add` a named generator call or a factory. In the factory form the
game retains the callable for the generator's lifetime. Use a named
function for the exec, especially when it takes parameters. A coroutine
created by invoking a temporary capturing lambda can dangle.

An interrupted exec gets a stop request. All matched execs finish cleanup
before any rule receives the event. An operation that completes successfully
during interruption has missed the decision. A cleanup error escapes the
game. Use cooperative, cancellable tasks and keep irreversible effects such
as presenting an image in a rule **after** it wins authorization.

An event can carry a @ref rt_buffer_groups loan. If a device still reads
the data after a decision, give its retirement tracker a separate copy.

With all requests vetoed or absent, the game waits on one wake shared
by its inboxes and completion links. When neither source remains it
closes the generators. A stop request or uncaught failure stops and
joins outstanding work and detaches readers before destroying the rules.
Local RAII guards do synchronous, nonthrowing cleanup. Put asynchronous
cleanup inside the exec. Multiple failures travel as an `exception_group`
with the original failure first. As with other NXT tasks, drive a stopped
game to completion before destroying its owner.

This restores the earlier NXT `game` with the delayed requests and
interruption semantics of [lessrest/bthreads](https://github.com/lessrest/bthreads).
The C++ generator can only yield declarations. All asynchronous suspension
lives in its exec task. The bounded model in `nxtrt/runtime.rkt` covers
retention of offers, the transfer from inbox to delayed post and joining
before delivery. The behavioral suites in `test/game-test.cpp` and
`test/inbox-test.cpp` exercise scheduling, failure and cancellation.
