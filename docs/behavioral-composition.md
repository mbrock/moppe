# Rules that can say no: the case for behavioral threads

> **18 December 2026.** The [frame study](2026-12-18-frame-study.md)
> tests one of these proposals on the road to Aspkrog. A sign can hold
> the brake after the rider has given up guidance. Movement, gaze and
> buttons can each come from a different source on the same step.

Moppe should define more of its game logic as small rules that request
things and forbid things, and let one election compose them. The world
already speaks that way. A hand on the tether means the bike does not
back up. An open sign means the throttle rests. One person climbs the
ladder at a time. Today each of those sentences is a flag read in the
right branch of someone else's function. This essay argues for giving
each sentence its own rule, numbers included. It says what that costs
today, what the runtime would need to make it cheap and legible, and how
a paused rule could be saved.

It is a companion to the [tier survey](behavioral-threads.md), which
ranks what exists. Here the question is what we want. The code was read
at `cd589066` (17 December 2026). Every code block marked illustrative is
a sketch. Blocks said to have run were scratch programs against NXT.
Neither kind is in the tree.

## A rule is a sentence with a veto

A behavioral thread is a coroutine that stops at a sync point and
declares three things: what it requests, what it only wants to hear
about, and what it forbids while it waits. The runtime picks one event
that somebody requested and nobody forbade, tells everyone who cared,
and repeats. In [NXT](../nxt/docs/rt-game.md) those are `post`, `wait`
and `halt`, plus `exec`, which runs an ordinary task (a timer, an inbox
read, a sheet waiting for an answer) and posts its result.

The trip planner is the smallest real example in the game. This is the
[code as it stands](../moppe/game/trip_planner.cc):

```cpp
Thread watch () {
  co_yield Point { .wait = [] (Event e) { return e != replaced; },
                   .exec = changes.receive () };
}

Thread offer (Destination trip) {
  auto card = question.present (std::move (trip));
  result = co_yield Point {
    .wait = [] (Event e) { return e == replaced; },
    .exec = card.accept () };
}
```

One rule shows a card and waits for the rider. The other listens for the
world changing under the card. Whichever happens first ends both, and
the runtime cancels the loser's task and waits for its cleanup. Neither
rule mentions the other.

The value is in what a change costs. To add a requirement you add a
rule. To drop one you delete a rule. Nobody edits the function that
used to hold all of them, because there is no such function. The
[RFC](../planning/rfcs/0007-behavioral-scenarios.md) puts the test this
way: remove one rule, and exactly one requirement should disappear.

Blocking is what makes this more than an event bus. Listeners can only
add behavior. A rule that can say no lets a late requirement restrain
code that was written before it and does not know it exists.

## Riding by pointer is seven sentences in one struct

[Point play](../moppe/game/point/point_play.cc) is the click and click-drag
control: tap a place and the machine goes there, tap again to hurry,
hold and drag to lead it on a tether. Its comments already state the
rules in plain words:

- A second tap within 0.42 s and 16 pt changes the pace, even if the
  moving camera now puts a different place under the pointer.
- An action replaces the destination, not the pace.
- Never switch into reverse while a hand is pulling the tether.
- Traffic and animals lower the pace without dropping the route.
- Examining a sign holds the machine.
- Rejoining a road after a drag takes a deliberate tap.
- Taking the controls by hand cancels the route.

The state that carries them is `PointPlay`, about forty fields wide.
The flags `braking`, `waiting`, `stopping`, `fast`, `onward`,
`pull.held` and `pull.dragging` are written across nine functions.
`braking` is assigned at fifteen sites. `cancel_route ()`, the
hand-written "withdraw everything", is called from twenty places in four
files. To learn when the bike may reverse you read every branch that
touches `pull.held`.

Here are five of them as rules, in the table notation the RFC proposed
(illustrative):

```text
destination
  wait tap(place)
  request route(place)
    until arrived, a new tap,
    or takeover

second_tap
  wait tap(a), then tap(b)
    within 0.42 s and 16 pt
  request pace(fast)
  block route(b)

tether
  wait press
  block reverse until release

reading
  while a sign is open
  request hold; block throttle

takeover
  wait manual input
  request cancel
```

And the tether rule against NXT's real interface. This one ran, in the
replay test described later:

```cpp
Rule tether () {
  for (;;) {
    co_yield Point {
      .wait = is (press) };
    co_yield Point {
      .wait = is (release),
      .halt = is (reverse) };
  }
}
```

The parking logic requests `reverse` whenever the target ends up behind
the bike, and knows nothing about hands. While a hand is down the
request stays pending. When the hand lifts, the veto ends and the same
request wins. Today that is `if (!p.pull.held)` around the parking call,
which is shorter. The rule pays off with the next requirement. If a
passenger stepping aboard or a deer behind the wheel should also stop
the bike backing up, each adds its own veto and nobody opens the parking
code.

The sentence about giving way concerns a number, and it gets the next
section.

## A speed limit is a rule, and `min` is its election

Nothing in the paradigm says an event is a bare name. In NXT an event
is any copyable value with equality, and `wait` and `halt` are sets of
such values, which a test can narrow. An event can be "ride at 3.1
m/s". A veto can be "anything faster than 3.1".

Giving way then needs no alphabet of speeds. Each limit requests its
own value and forbids anything faster. This rule ran against NXT as it
stands, with a shutdown check left out here:

```cpp
Rule limit (const float& bound) {
  for (;;) {
    co_yield Point {
      .wait = kinds (tick) };
    const float most = bound;
    co_yield Point {
      .post = { { speed, most } },
      .wait = kinds (speed),
      .halt = kinds (speed).where (
        [most] (Event e) {
          return e.v > most; }) };
  }
}
```

The rider's pace is one such rule. The headway behind a deer is another
and a road sign is a third. Every request except the lowest is forbidden
by the rule beneath it, so one election picks the minimum. With three
limits it agreed with `std::min` on all 200,000 random turns.

So `give_way` was a behavioral election all along, written as
arithmetic inside the route follower. Written as rules it gains four
things:

- **A limit can last.** "Nothing above 2 m/s until the deer has
  crossed" is one wait. Today the caller recomputes the headway every
  step and keeps `waiting` in a flag.
- **The winner names itself.** The elected request belongs to the rule
  that set the pace, so a trace can say the deer did it.
- **Floors work the same way.** A ferry to catch requests its speed and
  forbids anything slower. A floor above a ceiling leaves nothing
  eligible, and a trace could name the two rules that disagree. With
  `min` and `max` the last line to run wins silently.
- **Hidden sentences surface.** `give_way` has one in its body: "A bike
  rocking at a standstill must not feather the throttle." The bike
  waits once the safe speed falls below 0.82 m/s and does not start
  again until it reaches 2. That is a rule of its own, with its own
  memory.

The survey filed the wildlife crossing under "leave" because the lowest
safe speed already wins by calculation. With events that carry values
that entry is worth reopening.

The idea reaches past one number. In
[solver-based composition](https://doi.org/10.5220/0007573801410154)
each rule states a constraint over numeric fields and the runtime
builds the event that satisfies all of them. A quadrotor's four forces
are four linear equations in four rotor speeds, one per rule. NXT's
`select` can only pick an event that some rule posted. A selection step
that intersects intervals or solves a small linear system is arithmetic,
needs no general solver, and would let rules share out a throttle, a
camera or a budget of frame time.

## The sauna already talks in promises and refusals

The sauna is 9,274 lines in 27 files, and this time all of the logic
was read: the thermal model, the room, the stove gesture, the walk, the
cast and the peer protocol. It is the part of Moppe with the most
behavioral vocabulary in its comments and none of the machinery.

- [`StoveGesture`](../moppe/game/sauna_stove.hh): "A local gesture is a
  promise of contact. The authority still makes the change and can
  reject it if another visitor got there first."
- [`SaunaIntent`](../moppe/game/sauna_visit.hh): "A choice is a promise
  to reach a particular object."
- [`sauna_walk`](../moppe/game/game_sauna.cc): "Someone may have taken
  the ladder while we were walking to it." It then tells the player the
  ladder is in use and drops the intent. Chairs and pegs get the same
  recheck on arrival.
- `SaunaCast::offer`: one owner each for the dipper, the stove, the
  ladder and every peg. The previous owner keeps it, and otherwise the
  lowest player ID wins. "A real hand action can lose arbitration
  without taking the pack off its peg."
- [`SaunaPeers`](../moppe/game/sauna_peers.cc): "A simultaneous reach
  for the same latch means one click." A toggle carries the state it
  intends, so two people opening one door open it once.
- A walk to a fixture ends on manual input, after 14 s, or on resting.

A request is a promise. A recheck on arrival is a request that may be
blocked. One owner per object is a rule that blocks `take` until
`release`. As rules (illustrative):

```text
climb(player)
  wait choose(ladder)
  request walk_to(ladder)
    until manual input, 14 s,
    or resting
  wait arrive(ladder)
  request take(ladder, player)
  wait release(ladder, player)

one_on_the_ladder
  wait take(ladder, anyone)
  block take(ladder, others)
    until release(ladder)

latch(player)
  wait reach(door, open)
  request set(door, open)
```

Two things fall out that the direct code had to write by hand. The
latch needs no special case: NXT gives every rule that requested an
equal event the same decision, so two requests for `set(door, open)`
are one event. And "the ladder is in use" becomes a readable fact
instead of a string in a branch: the request was blocked by
`one_on_the_ladder`. Whether to wait or give up becomes a separate
patience rule, where today giving up is built into the walk.

Two things need more than a rule family. Rules alone do not make two
machines agree. The keeper protocol (numbered wishes, receipts,
prediction rebased on each checkpoint, takeover after twice the
patience) exists because one authority must decide, and an election on
each laptop would decide twice. Rules would run at the keeper, where
wishes are accepted today, with the protocol around them unchanged. The
founders of the paradigm reached the same split in 2011, as a later
section shows.

The other is the sauna's film script, a `Beat` enum of 21 values where
each cue waits on the last. A sequence is the thing a coroutine says
best: each cue would be a line of straight code that waits. Today it
sits in the checkpoint as one byte, and that byte is the subject of the
persistence section below.

## Wayfinding shows the shape working

The postcard in [letters](../moppe/game/letters.cc) is the best case in
the game today. `mailbox` requests a stamp on entering the addressed
place and withdraws it on leaving. `wait_for_rest` forbids the stamp
until the rider has actually settled. A rider who rolls through gets no
stamp, and no line of code says "unless they kept moving". The
fingerpost works the same way in the interaction game: a `roads_only`
rule vetoes a ride offer that would leave the road.

The pattern generalizes to most of what wayfinding wants. A destination
is a standing request. Arrival, replacement and takeover withdraw it. A
ferry timetable, a closed bridge or a sleeping passenger can each forbid
departure for its own reason and its own duration. The route planner
stays a calculation. The rules decide whether the journey may begin,
pause or end, and how fast it may go.

## NXT has a priority number and no scheduling intelligence yet

The guess that NXT has no priority at all is not quite right. Read from
[game.hpp](../nxt/src/nxtrt/game.hpp), 369 lines:

- `game.add (thread, int priority = 0)` fixes one integer per rule at
  registration.
- `select` takes the highest-priority rule that has an unblocked
  request. Ties go to registration order, then to order within `post`.
- An `exec` result joins its rule's requests at the same priority.
- Selection is deterministic. There is no randomness and no fairness.

Moppe uses a non-zero priority at six sites: frames (`protect` 2,
`listen` 1), interaction and the trip planner (`watch` 1), the Flight
trail (`collect` 1) and the walker (`stride` 1). Everywhere else
registration order is the policy, and the play director's comments say
so.

Against the literature, NXT's selection is the original scheme of the
Java and Erlang libraries (priority per thread, first eligible event)
plus what BPjs calls ordered events. Its authors chose it for
"simplicity and repeatability", which is Moppe's reason too. Their
formal model also assumes a constant set of threads, as NXT does.

| The literature has | NXT today |
| --- | --- |
| Events that carry values | Yes. Any copyable type with equality |
| Events built from constraints | No. `select` picks a posted event |
| Priority per b-thread | Yes. One `int` at `add`, ties by registration |
| Ordered requests within a rule | Yes. `post` is a preference list |
| Priority per sync statement | No |
| Random or fair choice | No. Deterministic by design |
| A pluggable selection strategy | No. `select` is one fixed function |
| Lookahead, planning, learning | No |
| Must-finish ("hot") states | No |
| Context queries over a data model | No. Facts arrive as events |
| B-threads created while running | No. The roster moves into `run ()` |
| Time and external work | Yes. `exec` runs any task and joins it |
| Why a request lost | No. Frames has an observer of winners only |

Two of these are strengths. Selection is deterministic, which Moppe
needs for replays and for two machines reaching one answer. And `exec`
gives NXT time, cancellation and joined cleanup, which BPjs lacked when
its paper was written. Priority is a weak tool in any runtime: a number
is a global ranking every author must know, while a veto is local.

The rest is room to grow. `select` is one static function of twenty
lines, and each gap names its own next step:

- **A selection strategy.** Make `select` a parameter. Any deterministic
  function of the pending requests keeps replays intact. It matters:
  in a scratch run of the quadrotor rules described below, a slack of
  one or two steps kept them chasing each other past a cap of 20,000
  events under first-eligible selection. They reached every target in
  the fewest possible steps when the runtime took the event that most
  rules asked for. A slack of four defeated both, so the strategy is a
  design question and not a detail.
- **Values and constraints.** Let a rule post a range or a constraint
  and let selection build the event, as in the speed limit section.
- **Why a request lost.** Selection already calls every veto. Recording
  which rule refused is one more field.
- **A changing roster.** A rule per deer or per visitor. The RFC already
  lists what such an extension must get right about lifetimes.
- **Must-finish.** A mark on a sync point, and a report when a marked
  request has stayed blocked too long.
- **Lookahead and checking.** These need a rule that can be copied and
  run ahead. A C++ coroutine frame cannot be copied, but a rule can be
  rebuilt by replay, and a rule held as data can be copied outright.
  The later sections take up both.

## The obstacles are work, and most name their own fix

None of these is a reason to stop.

**Rules arrive one decision at a time.** The RFC was accepted on 16
December over working direct code, and its unit of migration is one
decision. The track has taken ten. Point play and the sauna are not
among them. Both work, and the sauna has ten test files of its own.

**A rule needs someone to disagree with.** Five of the ten scenarios on
the [track](../planning/tracks/behavioral-scenarios/README.md) stayed
direct code, because each had one owner on the day it was tried. Cooking
has one pan. That describes the game so far. The question to ask again
is who else will want a say: a second cook, a fire ban in a dry week, a
companion who is hungry now.

**Numbers were filed under arithmetic.** The speed limit section shows
they need not be. What stays mathematics is integration: the collision
solver, the wheel joints, the water. What goes into them and what they
are allowed to do are decisions.

**An alphabet has to be designed.** `PointPlay`'s flags have no events
behind them. Choosing them (is a drag one event or a stream?) is real
design work. A good alphabet is also the most reusable thing the work
produces, because traces, tests, scripts and saves all speak it.

**The host steps in frames.** A waiting rule needs a live source, so
every fact the host knows must arrive as an event, and predicates must
stay pure. The 2011 paper described below has the pattern: facts enter
at the start of a frame, the rules settle, and an idle event hands the
frame back.

**An election cost more than it had to.** Measured in this orb at
`-O2`, all three columns in one session, the best of fifteen runs:

| What | First measured | After a first pass | Now |
| --- | --- | --- | --- |
| One `Decision` turn, walker | 0.64 µs, 14 allocations | 0.38 µs, 6 | 0.31 µs, 2 |
| One speed-limit turn, two events | 0.32 µs, 8 | 0.18 µs, 3 | 0.13 µs, none |
| One event of the quadrotor rules below | 0.21 µs, 8 | 0.14 µs, 6 | 0.07 µs, none |
| One event of a game with no `exec` | 0.12 µs, 3 | 0.065 µs, none | 0.036 µs, none |
| The quadrotor rules in a scratch election | 13 to 30 ns, none | | |

Even the first figure was one ten-thousandth of a 120 Hz substep, so a
rule could always sit inside the physics step. The cost was in the
plumbing, and two passes took most of it out.

The first pass changed no behavior. A deck round stopped allocating.
The game reads a sync point where the rule built it and no longer moves
it. A disabled trace costs one test. A wake takes the debug registry's
lock only for a task that parked on a wish.

The second pass changed the interface, in three ways:

- **Event sets are data.** `wait` and `halt` are sets: `one_of` some
  values, `kinds` of event, an `alternative` of a variant, `any_event`,
  and any of those narrowed by a test with `where`. Each set is a bit
  mask over kinds of event, and an election compares masks. It calls a
  test only for a candidate of a kind that the test's set covers. A
  bare predicate still converts to a set, so no rule had to change.
- **A sync point allocates nothing.** Its requests are a short list
  kept inside the declaration.
- **A pure election takes no deck turn.** The game goes to the deck
  only to start an `exec` or to wait for one. A game that never rests
  gives the deck one round in every 1,024 elections.

The last row is a scratch election written for this essay before
either pass. Its rules are C++ coroutines and a sync point is three
bitmasks over an enum alphabet, with no `exec` and no values in events.
NXT now lands within reach of it and keeps both. One millisecond of a
frame bought about 5,000 events of the quadrotor rules at first and
buys about 15,000 now.

What is left is the price of an `exec`. A host that feeds a game
through an inbox pays for a task and a deck round on every turn. That
is 0.14 µs of the `Decision` row and both of its allocations. An inbox
the game reads directly would remove it.

**Order becomes emergent.** With direct code you read the branch. With
rules, behavior is the product of every rule's current sync point, and
without a trace nobody can see why nothing happened. The user study in
the liveness paper cited below lists the typical mistakes: programs
that deadlock by blocking every move, and rules that over-specify one
legal trace. A trace and a model checker are the known answers, and
both want rules whose event sets are data.

**C++ coroutines borrow.** A rule captures references into the game. An
`exec` task must be stopped and joined before those go away. The frame
admission rules do this carefully, and it is not free to get right.

**A paused coroutine cannot be serialized.** It can be rebuilt, and
that gets its own section.

## A paused rule can be rebuilt from what it was told

A state machine's position is a value. The sauna's `Beat` is one byte in
the checkpoint, and restoring it resumes the script. A C++ coroutine's
position is a compiler-generated frame holding a resume address, locals
and pointers. It cannot be serialized, copied or inspected. A rule
written as `wait press; block reverse until release` has its state in
exactly the place a checkpoint cannot reach.

Moppe's current answers, all in the code:

- **Hold nothing between turns.** A `Decision` broadcasts facts, elects
  one action, and every bid expires. The
  [game state notes](game-state.md) say of the walker: "A restored
  session needs no coroutine stack in its checkpoint." The price is that
  such rules cannot express anything over time, which is why the survey
  found only the cruise camera remembering.
- **Keep long-lived games to presentation.** The trip planner's card and
  the interaction sheet can be withdrawn and asked again. Letters are
  reset when a world starts and find their beats again by observing
  saved state.
- **Rebuild from facts.** The RFC's rule: save identity, phase, tick and
  pending intent, and reconstruct the next bid at a decision boundary.
  This works, and it means every durable rule is written twice, once as
  a coroutine and once as the function that rebuilds it.

There is a fourth answer, and it keeps the rule as written. Selection
is deterministic. A rule that takes its input only from the events it
is told is therefore a function of those events. Save the list of
elected events. To restore, build fresh coroutines and tell them the
same events again. Each one walks back to the sync point it was saved
at, with its locals.

This ran on NXT as it stands, with no change to the runtime. There were
three rules: the tether above, a parking rule that asks to reverse, and
a rule that counts pulls in a local variable and forbids a third. A
replay rule posts the saved events in order and forbids everything else
until the list is spent. The run was stopped at each of its seven sync
points, rebuilt, and continued. All seven continued exactly as the
uninterrupted run did. Fresh rules with no history matched only for the
empty save.

```text
uninterrupted
  press want_back release
  press release reverse
saved at
  press want_back
replayed
  press want_back release
  press release reverse
not replayed
  press want_back release
  press release press
```

The request to reverse stays pending through two pulls of the tether
and wins when the hand is done, across the save. Without the history
the rules forget both the pending request and the count.

Durable workflow engines restore suspended code this way.
[Temporal's guide](https://docs.temporal.io/workflows) says it "doesn't
restore memory from a snapshot. It starts the Workflow code from the
beginning, replays the Event History step by step".

What replay asks of the rules and the runtime:

- **Rules listen and do not peek.** Input must arrive as events, the
  way a `Decision` broadcasts its facts. The long-lived games read host
  state through captured references today, and those reads would become
  events. The 2011 paper described below asks for the same discipline.
- **An `exec` result is an event.** It is recorded when it is elected.
  Replay needs a mode in which the task is not started again. The test
  here had no `exec`.
- **History is cheap to keep and to replay.** An hour of play at 120 Hz
  with two events per step is 864,000 events. At today's 0.07 µs per
  event that replays in about 60 milliseconds. A rule that is
  back at its first sync point with no memory needs none of its past,
  so a runtime could keep far less. That part is untested.
- **A changed rule may not fit an old history.** Replay can detect the
  first event the new rule would not have accepted. Workflow engines
  answer with versions. A game can fall back to rebuilding from facts,
  which the RFC already requires.

Replay makes a C++ rule durable. It does not make it legible. The
engine still cannot print what a rule expects next, compare two rules,
or copy one cheaply to look ahead. For that the rule has to be data.

## Rules as data can be saved, shown and checked

A first-order rule is one the engine can hold as a value: print it,
save it, compare it, run it ahead. Three forms are within reach, in
order of ambition.

**A table.** The notation used above, with a small interpreter. A
rule's whole state is a row index and a few typed locals, so it
checkpoints like `Beat` does. Event sets are data, not predicates, so a
trace can say which rule blocked what. The RFC proposes exactly this for
the postcard before anything grander.

**A protocol expression.** NXT's [ruletime](../nxt/docs/ruletime.md)
notes treat a rule as a temporal language built from `seq`, `many`,
`choice` and `until`. After each event, what remains of the expression
is again an expression. That remainder is the rule's state: saveable,
and readable as "what this rule still expects". It is a design note
today, not a library.

**WISP.** [The C++ port in NXT](../nxt/docs/wisp.md) keeps its control stack
and continuations in its own heap, on the same NXT deck as everything
else. A program stopped at a wait can be written to a tape, restored in
another process, or forked. Its continuations are multi-shot values.
That is the paused coroutine problem solved at the root: a WISP rule
waiting at a sync point is data.

Upstream [Zig WISP](https://github.com/mbrock/wisp/blob/7f068b0/core/lisp/game.wisp)
already runs its own elections with `sync!` and `present!`. The missing
piece is a **shared election** with C++ rules. See [WISP in a running
Moppe](wisp.md) for the signpost experiment and the boundary between
the two implementations. This sketch is for the NXT binding:

```lisp
(defrule tether ()
  (loop
    (sync :wait 'press)
    (sync :wait 'release
          :block 'reverse)))
```

`sync` would be one more host effect beside `:timer`. The host turns it
into an NXT sync point and resumes the saved continuation with the
elected event. C++ rules and WISP rules would sit in one game. Because
a WISP continuation can be resumed more than once, the host could also
run a rule ahead to see what it would do, which is how BPjs does model
checking. A C++ rule can only do that by replay.

The NXT port's `--checkpoint` saves only at timers today,
so `sync` would become a second place to save. Restoring is forking,
which is what loading a saved game means. Live resources are not saved,
and a rule holds none: its only effect is its request. A binding should
pass event sets as data, so that no Lisp runs per candidate event. The
RFC's order still holds as an order of work: a table first, then WISP
when a second story outgrows the table.

## The founders already split fast, slow and far apart

One paper is about Moppe's exact situation: rules beside a clock, a
control loop and a network. It is Harel, Marron, Wiener and Weiss,
[Behavioral programming, decentralized control, and multiple time
scales](https://doi.org/10.1145/2095050.2095079) (2011), read here in
full.

**A frame is a super-step.** External events enter only at the start of
a cycle. The internal events inside it count as one instant, in order.
A lowest-priority rule requests `idle`, which can win only when nothing
else can, and that ends the cycle. For control loops the paper suggests
padding every cycle to a constant length. A `Decision` turn is a
super-step of one event. The paper's version lets many rules settle
before the host looks again.

**Rules on one time scale form a node.** Inside a node every rule
synchronizes at every step. Between nodes there are only messages. A
message cannot veto anything directly. It can make a rule inside the
receiving node start blocking, and the paper calls that propagation "an
important feature". It also accepts the lag. A busy node may fire a few
more events before a message takes effect, like a person who says
"please just let me finish sending this email".

That is the sauna's design. Each machine is a node, the keeper is a
node, a receipt is the message, and local prediction is the inertia.

A node boundary says who must not wait for whom. Speed does not force
one. An election costs under a ten-thousandth of a 120 Hz substep, so rules
can run inside the physics step. The split belongs where waiting is
wrong, as it is between two laptops.

The paper's three examples are the three things this essay asks about.

**A game.** A rocket falls toward a moving pad. The player nudges it
sideways or fires a burst that holds it up for one tick. A dozen or so
Erlang rules run beside a ticker, one per requirement. One requests
`down` on every tick. One blocks `left` at the left wall. One allows a
single sideways move per tick. One ends the game by blocking all
movement. This is the burst, from the paper:

```erlang
go_up() ->
  bp:bSync(#rwb{wait=[up]}),
  bp:bSync(#rwb{wait=[tick]}),
  bp:bSync(#rwb{wait=[tick],
                block=[down]}),
  go_up().
```

It has the tether rule's shape: wait for a cause, then forbid one thing
until a release. The rule that falls and the rule that holds know
nothing of each other.

**Real-time control.** A quadrotor is stabilized by two nodes, tested in
a Simulink model of the aircraft. The slow node runs an ordinary PID
loop per axis, about ten events per sample. The fast node turns the four
wanted forces into rotor speeds with about a thousand small events per
sample. Each force has a rule that requests steps toward its target and
blocks steps away once it is past a slack. The authors compare it to
mixing sound by small adjustments "without attempting to solve
mathematical equations".

Four goals share four rotors and pull against each other, so no single
`min` exists, and the rules still settle it between them. The unit
steps are the authors' choice. Events in the same paper carry numbers
(`{pos, X, Y}`, `{warn, T}`).

A version of the fast node was run here in unit steps and without the
slack: six rules, targets up to 250 steps from rest, about 500 events
per sample, every target reached. On NXT a sample took about 105 µs
when first measured and takes about 35 µs now, with the rules' sets
stated as kinds. In the scratch bitmask election it took 6 µs. With the
constraint selection sketched in the speed limit section it would be
one election, because the four forces are four linear equations in the
four rotor speeds.

**Wayfinding.** Vehicles head for a goal with one rule per compass
direction. An advisor node counts vehicles past a line and sends a
warning. A rule in the vehicle then blocks `north` for ten ticks, for
whichever rule asks, "current or future". That is the closed bridge and
the full ferry, with the lag stated openly.

The paper is also frank about limits that NXT shares or answers:

- A rule that never reaches its next sync point stalls its node. The
  paper calls that "an application bug just like any other bug" and
  suggests timers. NXT's `exec` is a better answer: a rule can wait on
  slow work without holding up the election.
- Deadlock, where every request is blocked, is caught by a designated
  low-priority event. NXT has no such convention and sleeps instead.
- Rules should share nothing and keep their own state by listening. The
  lander's referee tracks the whole board from movement events alone.
  A `Decision` does this by broadcasting facts. The long-lived games
  also read host state through captured references, so they could not
  be replayed or model-checked from a trace.

## Nobody seems to have built a game engine on this

Behavioral programming comes from Harel, Marron and Weiss, growing out
of live sequence charts. Their
[2012 overview](https://cacm.acm.org/research/behavioral-programming/)
leaves event selection open on purpose: a fixed priority order in the
first libraries, then lookahead by model checking or planning, and
learning. It calls the paradigm young and relates it to Brooks's
subsumption architecture, where higher layers suppress lower ones.

What followed, as far as this search found:

- [BPjs](https://arxiv.org/abs/1806.00842) runs JavaScript b-threads on
  Rhino continuations, stores program state in a serializable form, and
  model-checks by walking the state graph between sync points. It makes
  selection pluggable and ships four strategies: random, priority per
  b-thread, priority per sync statement, and ordered events. The same
  paper describes BPC, a C++ framework with time constraints.
- [Context-oriented BP](https://doi.org/10.1016/j.infsof.2020.106504)
  binds scenarios to a data model through queries, so "for every deer
  near a road" is one rule and a query, not a fixed roster.
- [Scaling-up BP](https://doi.org/10.1145/2687357.2687359) adds
  timeouts, program-specific strategies and threads created from
  templates.
- [Liveness](https://doi.org/10.1007/s00766-025-00439-4) adds a
  must-finish mark, executed through Büchi automata or a decision
  process solved by reinforcement learning.
- [Solver-based composition](https://doi.org/10.5220/0007573801410154)
  lets each rule contribute a constraint and has an SMT solver build the
  event, so that rules can share numeric control such as a drone's
  climb and turn rates. The speed limit section builds on it.

For games, there is the rocket lander above, tic-tac-toe (the standard
teaching example), a RoboCup-style player and a
[leader and follower rover](https://ceur-ws.org/Vol-2245/mdetools_paper_8.pdf)
in BPjs, and
[satellite software](https://cris.bgu.ac.il/en/publications/a-scenario-based-on-board-software-and-testing-environment-for-sa-2).
The search found no game engine and no shipped game organized around
request, wait and block. That is a negative result from one search, not
proof, and the search had already missed the lander once.

The nearest neighbor is Céu. Sant'Anna
[rewrote the game logic of Pingus](https://fsantanna.github.io/pingus)
from C++ callbacks into structured synchronous trails that await events
in direct style, about a quarter of the code base. His double-click
example is the second-tap rule above. Céu shows that a game's control
flow reads better as waiting code. Its trails await and emit, and the
paper shows no way for one to forbid another's event, so it does not
test the half of the idea this essay cares about most. Mainstream game AI
uses behavior trees and state machines, which rank and sequence
behavior inside one owner.

So Moppe would be early. Much of what it needs is already in NXT:
deterministic selection, events that carry values, time through `exec`,
and WISP on the same deck. Nothing measured for this essay stands in
the way.

## What to try, smallest first

1. **A trace before anything else.** Give `Decision` and the long-lived
   games the observer frames already has, extended to record which rule
   blocked a losing request. Every later step is unreadable without it.
2. **Giving way as limit rules, in shadow.** Run the limit rule beside
   `give_way` and the wildlife crossing and compare the elected pace on
   every step. Then give the deer a limit that lasts until it has
   crossed.
3. **Point play as a shadow.** Derive `press`, `release`, `tap` and
   `takeover` events from the existing flags, run the tether, second tap
   and reading rules beside the real code, and compare decisions over
   the recorded walks. Change nothing until they agree.
4. **Save by replay.** Record the elected events of one long-lived game,
   rebuild it at load, and compare with uninterrupted play mid-veto, as
   the RFC asks. Letters are the natural first case.
5. **A cheap election in NXT.** Done in two passes: event sets as data,
   no allocation per sync point, no deck turn for a pure election. A
   pure event costs 36 ns against the scratch figure of 13 to 30. Next
   is an inbox the game reads without an `exec`, so that a host turn
   costs an election and no more.
6. **Selection as a parameter.** Start with intervals for one number,
   then a small linear system. The quadrotor's fast node is the test:
   one election per sample in place of five hundred.
7. **The sauna ladder as a model.** Like the dawn vote: rules for one
   ladder and two visitors in the runtime tests, checked against
   `SaunaCast::offer` for reordered wishes and a lost keeper.
8. **A table interpreter for the postcard.** Checkpoint the row and
   locals, restore mid-veto, and compare with replay.
9. **One WISP rule in an NXT game.** In `nxt/`, not in Moppe: a `sync`
   effect, a C++ rule and a WISP rule in one election, saved to a tape
   while blocked and restored.

## What was checked

`nxt/src/nxtrt/game.hpp` was read whole for the selection rules, and
every non-default priority in Moppe and Flight was listed by search.
`point_play.cc`, `PointPlay` in `point/point_play.hh`, and the sauna's logic files
were read from host call to effect; the counts above come from searches
at `cd589066`. The NXT port claims come from its guide and a search of
`nxt/src/wisp` and the demos for any game binding. The prior art was
read from the linked pages, mostly abstracts. The BPjs, CACM and
multiple time scales texts were read in full.

Three scratch programs were built with clang 21 at `-O2` against NXT at
this commit and run in this orb: the speed limit rules, the quadrotor's
fast node on NXT and on a bitmask election, and save by replay. They
are not in the tree. Timings come from a shared virtual machine and
moved by a tenth or two between runs. No game code changed for the
essay itself. The later passes on NXT moved the frame pacing, letters,
interaction, trip planner and camera rules onto data sets. The table
rules, the constraint selection and the NXT WISP binding are sketches and
have not been compiled.
