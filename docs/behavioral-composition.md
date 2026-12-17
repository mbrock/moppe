# Rules that can say no: the case for behavioral threads

Moppe should define more of its game logic as small rules that request
things and forbid things, and let one election compose them. The world
already speaks that way. A hand on the tether means the bike does not
back up. An open sign means the throttle rests. One person climbs the
ladder at a time. Today each of those sentences is a flag read in the
right branch of someone else's function. This essay argues for giving
each sentence its own rule, and is honest about what that costs, what
the runtime cannot do yet, and why a paused coroutine is the hard part.

It is a companion to the [tier survey](behavioral-threads.md), which
ranks what exists. Here the question is what we want. The code was read
at `cd589066` (17 December 2026). Every code block marked illustrative is
a sketch, and nothing like it is in the tree.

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

[Point play](../moppe/game/point_play.cc) is the click and click-drag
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

And the tether rule against NXT's real interface (illustrative):

```cpp
Rule tether () {
  for (;;) {
    co_yield Point {
      .wait = is<Press> };
    co_yield Point {
      .wait = is<Release>,
      .halt = is<Reverse> };
  }
}
```

The parking logic requests `Reverse` whenever the target ends up behind
the bike, and knows nothing about hands. While a hand is down the
request stays pending. When the hand lifts, the veto ends and the same
request wins. Today that is `if (!p.pull.held)` around the parking call,
which is shorter. The rule pays off with the next requirement. If a
passenger stepping aboard or a deer behind the wheel should also stop
the bike backing up, each adds its own veto and nobody opens the parking
code.

One of the seven sentences does not fit, and it is worth saying which.
Giving way is a speed limit: `give_way` takes the lowest of the pace and
the safe headway. Limits on a continuous quantity already compose
perfectly with `min`. Turning "no faster than 3.1 m/s" into events means
inventing a discrete alphabet of speeds, and that is worse than the
arithmetic. The survey found the same for the wildlife crossing, where
the lowest safe speed wins by calculation. Events can do numeric
control, and the quadrotor described further down shows how, at a
thousand events per sample. For one limit on one quantity it is not
worth it.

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

Two things do not fall out. Rules do not make two machines agree. The
keeper protocol (numbered wishes, receipts, prediction rebased on each
checkpoint, takeover after twice the patience) exists because one
authority must decide, and an election on each laptop would decide
twice. Rules would run at the keeper, where wishes are accepted today,
with the protocol around them unchanged. The founders of the paradigm
reached the same split in 2011, as a later section shows. And the
sauna's film
script, a `Beat` enum of 21 values where each cue waits on the last,
has no second party. It is a sequence, and it sits in the checkpoint as
one byte. That byte is the subject of the persistence section below.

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
stays a calculation, as it should. The rules decide only whether the
journey may begin, pause or end.

## NXT has a priority number and no scheduling intelligence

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

Three of the gaps are right for a game. Determinism is something Moppe
needs for replays and for two machines reaching one answer, so random
selection would be a defect. Priority is a weak tool in any case: a
number is a global ranking every author must know, while a veto is
local. NXT's own guide says priority only orders the available choices,
and to use a veto when something must wait. And `exec` gives NXT
time, cancellation and joined cleanup, which BPjs lacked when its paper
was written.

The other gaps are real. Lookahead needs a thread that can be copied
and run ahead, and a C++ coroutine frame cannot be copied. No
explanation means a blocked request is silent. A fixed roster means a
rule per deer or per visitor has to be one rule over a saved set. No
must-finish state means nothing detects a request that stays blocked
forever.

## Why the code is not written this way

**Rules arrive one decision at a time.** The RFC was accepted on 16
December over working direct code, and its unit of migration is one
decision. The track has taken ten. Point play and the sauna are not
among them. Both work, and the sauna has ten test files of its own.

**Most features have one owner.** Five of the ten scenarios on the
[track](../planning/tracks/behavioral-scenarios/README.md) stayed
direct code after someone tried, and that was the right call each time.
Cooking has one pan. A rule family with one member is a function with
extra steps.

**Much of a game is continuous.** Speeds, forces and blends compose with
`min`, sums and easing. Events suit decisions: who, whether, when.

**An alphabet has to be designed.** `PointPlay`'s flags have no events
behind them. Choosing them (is a drag one event or a stream?) is real
design work, and a poor alphabet gives rules that only make sense
together, which is the tangle again in a new notation.

**The host steps in frames.** A waiting rule needs a live source, so
every fact the host knows must be sent in as an event or the rule reads
a stale reference. Predicates must stay pure. A synchronous `Decision`
with no winner is an error, not a pause.

**It costs something.** A one-turn election measured about 0.8 µs and
13 allocations. That is small beside a frame and wrong inside a 120 Hz
physics substep unless the facts are discrete enough to cache.

**Order becomes emergent.** With direct code you read the branch. With
rules, behavior is the product of every rule's current sync point, and
without a trace nobody can see why nothing happened. The user study in
the liveness paper cited below lists the typical mistakes: programs
that deadlock by blocking every move, and rules that over-specify one
legal trace.

**C++ coroutines borrow.** A rule captures references into the game. An
`exec` task must be stopped and joined before those go away. The frame
admission rules do this carefully, and it is not free to get right.

**A paused coroutine cannot be saved.** This one decides more than the
others, so it gets its own section.

## A paused coroutine is not a saved game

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

Three further options exist, and each has a catch.

Replaying the event trace from the start reaches the same sync points,
because selection is deterministic and predicates are pure. The trace
grows without bound, any `exec` would have to be replayed too, and a
changed rule invalidates every save.

Writing each rule as an explicit state struct with a function from
state to sync point makes it saveable. It is also a state machine again,
and the direct style that made the rule readable is gone.

The third option is to stop writing durable rules in C++.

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

**Wisp.** [Wisp](../nxt/docs/wisp.md) is a Lisp whose control stack and
continuations live in its own heap, on the same NXT deck as everything
else. A program stopped at a wait can be written to a tape, restored in
another process, or forked. Its continuations are multi-shot values.
That is the paused coroutine problem solved at the root: a Wisp rule
waiting at a sync point is data.

What a binding could look like (illustrative; Wisp has no b-thread
binding today, and a search of its sources for one finds nothing):

```lisp
(defrule tether ()
  (loop
    (sync :wait 'press)
    (sync :wait 'release
          :block 'reverse)))
```

`sync` would be one more host effect beside `:timer`. The host turns it
into an NXT sync point and resumes the saved continuation with the
elected event. C++ rules and Wisp rules would sit in one game. Because
a Wisp continuation can be resumed more than once, the host could also
run a rule ahead to see what it would do, which is how BPjs does model
checking and what C++ coroutines rule out.

The catches are real here too. Wisp checkpoints only at timers today.
Restoring is forking, with no exactly-once guarantee for effects. Live
resources are not saved. A Lisp predicate evaluated per candidate event
costs far more than a C++ one, so a binding should take event sets as
data. And a second language in the game is a standing cost that one
postcard does not justify. The RFC's ordering holds: a table first,
Wisp when a second story makes the table awkward.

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
node, a receipt is the message, and local prediction is the inertia. It
also suggests where the 120 Hz physics substep belongs: in a faster
node that takes targets from the rules and never joins their election.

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

This qualifies what was said above about `give_way`. Numeric control by
events works when several goals compete for coupled actuators and no
single `min` exists. It is not cheap. A thousand elections at NXT's
measured 0.8 µs is 0.8 ms, about a tenth of a 120 Hz substep. The
paper's own future work is to turn continuous readings into discrete
categories first, which is the survey's advice for the walker.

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
  event, precisely because numeric control such as a drone's turn rate
  does not fit a finite alphabet. That is the `give_way` problem.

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

So Moppe would be early. That is a reason for small steps with tests
around them, and it is also why the experiment is worth writing down.

## What to try, smallest first

1. **A trace before anything else.** Give `Decision` and the long-lived
   games the observer frames already has, extended to record which rule
   blocked a losing request. Every later step is unreadable without it.
2. **Point play as a shadow.** Derive `press`, `release`, `tap` and
   `takeover` events from the existing flags, run the tether, second tap
   and reading rules beside the real code, and compare decisions over
   the recorded walks. Change nothing until they agree.
3. **The sauna ladder as a model.** Like the dawn vote: rules for one
   ladder and two visitors in the runtime tests, checked against
   `SaunaCast::offer` for reordered wishes and a lost keeper.
4. **A table interpreter for the postcard.** Checkpoint the row and
   locals, restore mid-veto, and compare with uninterrupted play as the
   RFC asks.
5. **One Wisp rule in an NXT game.** In `nxt/`, not in Moppe: a `sync`
   effect, a C++ rule and a Wisp rule in one election, saved to a tape
   while blocked and restored. That would settle whether the
   persistence answer is real.

## What was checked

`nxt/src/nxtrt/game.hpp` was read whole for the selection rules, and
every non-default priority in Moppe and Flight was listed by search.
`point_play.cc`, `PointPlay` in `game.hh`, and the sauna's logic files
were read from host call to effect; the counts above come from searches
at `cd589066`. The Wisp claims come from its guide and from a search of
`nxt/src/wisp` and the demos for any game binding. The prior art was
read from the linked pages, mostly abstracts. The BPjs, CACM and
multiple time scales texts were read in full. Nothing was run, no game
code changed, and none of the illustrative rules has been compiled.
