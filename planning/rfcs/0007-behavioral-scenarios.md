# RFC-0007: Behavioral scenarios across the engine

Status: accepted for incremental experiments. Baseline: `e86186cf`,
16 December 2026. See the [work items](../tracks/behavioral-scenarios/README.md)
for subsequent migrations. Scheduler and language extensions remain proposals.

## Decision

Make **every contested decision** in Moppe expressible as a set of local
scenarios. A new requirement should usually cost a new rule and a test.
It should rarely require finding every place the old behavior could start,
continue, get interrupted or end.

Start with the lifetime of a question at a fingerpost. Keep the existing
NXT scheduler. Try a second problem in simulation before extending it.
Eventually an author should be able to add a story in the same vocabulary
that a renderer engineer uses to protect an allocator.

The unit of migration is **one decision**, not a file or a subsystem.
The walker can already decide behaviorally whether to swim. Its collision
solver should remain perfectly ordinary mathematics. The ambition is to
be able to read the engine's rules as scenarios, all the way from a key
press to a presented picture, without turning every function into an event.

## What counts as behavioral programming?

In [Harel, Marron and Weiss's tap example](https://cacm.acm.org/research/behavioral-programming/),
two programs each request three pours. A third waits for hot while blocking
cold, then waits for cold while blocking hot. Remove just that third program
and both taps still work. Only the guarantee of alternation disappears.
This is a useful review question: **which requirement disappears if I
remove this rule, and what still works?**

In [NXT](../../nxt/docs/rt-game.md), a behavioral thread (B-thread) runs
to a synchronization point. `post` requests events, `wait` listens without
asking, and `halt` vetoes candidates. A game chooses one requested event
that nobody blocks. Priority, then registration order, then the order of
requests within a bid break ties. All requesters and waiters for that value
resume. Other threads stay put. Priority cannot enforce a safety condition:
the preferred alternative might never be offered.

Three different lifetimes matter here:

- [Decision](../../moppe/runtime/decision.hh) reads facts and must return
  one action now. Even a vetoed bid expires with the winner. A held camera
  shot can inform tomorrow's bid; yesterday's button press cannot win it.
- A longer game can keep a request pending across unrelated decisions.
  An `exec` can await input or completion and offer its result. If another
  event interrupts it, cleanup joins before the selected event is delivered.
  Put irreversible effects after selection. A speculative job can lose.
- [Process](../../moppe/runtime/process.hh) lets a host pump a root task
  until idle and join it on shutdown. A task, presentation, inbox or buffer
  loan alone says nothing about who decides. Neither does a `co_await`.

## Tier list: who actually gets to say no?

This ranks the reach of scenario composition, not engineering quality or
the order in which to rewrite things. **S** composes a whole protocol over
time, **A** arbitrates one bounded choice, **B** owns a conversation but
delegates much of its policy, **C** uses runtime machinery or consumes a
decision, and **D** coordinates competing concerns directly. A simple A
can be finished. An expensive S can be the wrong design.

| Tier | Decision and evidence | Where the authority ends |
| --- | --- | --- |
| S | [Frame admission and retirement](../../moppe/renderer/core/frames.cc). Draw requests, pace and surface gate, each allocator protects itself, budget orders retirement. | [FrameQueue](../../moppe/renderer/core/frame_queue.cc) serves both programs. The device owns completion and the renderer still records passes. |
| S | [Signe's letters](../../moppe/game/letters.cc). The mailbox asks for a stamp, rest vetoes it, departure or a new address withdraws it. The staged angler can let the first fish escape. | Witnesses translate simulation facts. Only a staged actor can synthesize input. The fishing and driving simulations work without the letter. |
| S | Flight Atelier's [formation](../../atelier/flight/formation.cc) and [trail](../../atelier/flight/trail.cc). Preview rules hold final publication; the trail clock gates received poses between steps, with a rendezvous at startup. | Workshop evidence. Neither the shipping world builder nor Moppe's multiplayer protocol inherits these rules. |
| A | [Play director](../../moppe/game/play_director.cc). Separate scene, pilot and hands elections. Online play vetoes menu pause, so controls coast while the clock runs. | [The step](../../moppe/game/game_step.cc) still gathers flags, branches on the plan and orders input writers. No joint election over the three answers. |
| A | [Walker](../../moppe/shared/walker.cc). Water proposes a stroke and forbids dry strides. Winter can reject skates yet leave a jump in boots eligible. | Contact and saved movement state supply the facts. The mover performs the winning step. |
| A | [Adventure](../../moppe/game/adventure_camera.cc) and [cruise](../../moppe/game/cruise_camera.cc) cameras. Navigation, visibility and composition constrain competing shots. Cruise remembers earlier winners. | These games elect shots. They do not arbitrate all camera owners or integrate the camera. |
| B | [Interaction](../../moppe/game/interaction.cc) and [trip planner](../../moppe/game/trip_planner.cc). An answer competes with disappearance or replacement. A stale view cannot answer a new question. | `consult` still interprets a large page/command switch. The host decides when to withdraw, closes views and applies outcomes. Planning a road stays outside. |
| C | Main-game [arrival](../../moppe/game/loading/arrival.cc) presents setup stages from a task. [Survey](../../moppe/game/world_survey.cc) borrows rasters; [notebook](../../moppe/game/notebook.cc) uses NXT layout. | The [world builder](../../moppe/game/world_loading.cc) still runs a direct build sequence. Sharing NXT infrastructure does not make it Flight's formation game. |
| C | [Render dispatch](../../moppe/game/game_render.cc) consumes the selected scene. [Frame context](../../moppe/renderer/core/frame_context.cc) orders rendering work. | Getting a frame behaviorally does not schedule its individual passes behaviorally. |
| D | [Point travel](../../moppe/game/point/point_play.cc), [key handling](../../moppe/game/game.cc) and `tick_wheel` share cancellation policy. | A conversation can be B while the decision to end it remains distributed across callers. |
| D | [Company](../../moppe/game/game_company.cc), [ride-along and clock following](../../moppe/game/companionship.cc), scripted input and point steering in `tick_simulation`. | Call order still decides how several sources affect one input frame. A veto on pause does not settle who steers. |

Outside the ladder: terrain samples, Box3D integration, packet encoding,
text layout, shader arithmetic and pass dependencies. Ask *when* a world
may replace another, *whose* controls apply, or *whether* a capture may
borrow a frame. Keep the work that follows the answer direct. If removing
a proposed B-thread merely removes a function call, leave the function.

## The loop, the graph and the rules coexist

The [SDL host](../../moppe/platform/sdl/host.cc) still ticks then renders.
Ordinary play consumes fixed simulation steps; capture has its own stepping
contract. A frame graph answers a different question: which output does a
pass need? Bloom needs a scene image. An edge between passes cannot tell
us whether the window has offered another frame or a previous submission
still owns an allocator. Moppe need not adopt a graph library to keep this
distinction.

The S rating applies to the timeline path. [Metal](../../moppe/nhal/metal/metal_device.mm)
and [Vulkan](../../moppe/nhal/vulkan/vulkan_device.cc) expose `frame_progress()`.
Without it, `FrameQueue::begin` calls the device directly. A shared API
can hide two different answers to the adoption question.

Consider the [fourth-frame test](../../tests/render/frames_test.cc) with
slot numbering starting at zero and a missed drawable added at the end.
Assume three slots, limit three, a usable surface and three live submissions.

| Observation | What can happen now? |
| --- | --- |
| Draw asks for frame 4 on slot 0. | Pace has no offer. Slot 0 also vetoes reuse. |
| A tick offers a frame. | Pace permits one attempt. Slot 0 still protects frame 1. |
| Frame 1 retires. | Slot 0 releases its loan. The pending acquisition can win. |
| Acquisition misses. | The offer is spent. The serial is not. Wait for another tick. |

Now offer a limit of two instead while three frames are live. Retirement
of frame 1 frees the slot but leaves two frames live. Budget still vetoes
frame 4. That is the tap experiment in the engine. Neither draw nor the
slot protector has to learn a second latency policy. A display notification
is not GPU retirement. Keep the backend's independent safety checks.

[Flight](../../docs/flight-atelier.md) can return to polling between
`try_begin` attempts. Moppe's `begin` can wait for the allocator and retry
after simulation. Preserve both contracts.
Never advance physics an extra time to make a rendering decision progress.

## First experiment: ride away from a sign

Today the rider can browse a fingerpost with arrows and drive away with
WASD. `game.cc` withdraws the question, closes the wheel, cancels the
route and synchronizes the pointer. `tick_wheel` repeats that sequence
when the subject disappears. `finish_interaction` checks presence again
before accepting a reply. The last check matters: a click can arrive
between simulation steps. Removing a duplicate check is not the goal.

1. **Characterize the boundary.** Use the [road fixture](../../tests/game/atlas_ride_test.cc)
   and [interaction tests](../../tests/game/interaction_test.cc). Record
   the active question, route, pointer owner and next driving input for
   browse, depart, drive away, subject lost and replaced sheet. Pin the
   behavior of two callbacks in both orders before batching anything.
2. **Give the question one owner.** Keep geometry in `target_present` and
   input decoding in the host. Feed facts about this particular question
   to the existing conversation. Let a departure rule request withdrawal
   and forbid acceptance while the subject is invalid. Let a separate
   takeover rule withdraw on manual driving. Do not consume the drive key.
   A valid answer already committed on a previous turn is not reversible.
3. **Apply one outcome.** One host site handles the sign's terminal result.
   A withdrawal releases only that question's route preview and pointer
   claim. A departure starts one ride. A page change does neither. Remove
   the superseded branches in the same change. Leave other wheel modes
   alone. If a single direct owner solves this just as clearly, keep it and
   record why the extra rule bought nothing.

Prove that a stale reply cannot start a ride, a held key still steers on
the next eligible step, and opening the atlas alone does not cancel a
journey. Compare the old and new traces under the same inputs. A newly
discovered ambiguity gets a named policy and a test, not a silent change
of registration order.

## Climb by changing one requirement at a time

These are proposed experiments in dependency order, not an accepted track.
Each can stop without leaving a second engine running beside the first.

| Next decision | Smallest useful change | Evidence to move on |
| --- | --- | --- |
| Who steers this step? | After the sign experiment, shadow just the choice between a manual takeover and point steering. Compare read-only proposals before touching `InputFrame`. Keep camera look independent. | A manual turn wins once, a borrowed postcard shot does not brake the rider, menu coast stays neutral. Replay from just before takeover. Delete the shadow path. |
| Who owns supper? | Split the request to cook at a chosen fire from a rule forbidding substitution if that fire vanishes. Keep heat, pan timing and inventory in the session. | Extend [camp tests](../../tests/game/camp_test.cc): moving the camera cannot cancel supper, a second fire cannot steal it, one meal is consumed once across restore. If the existing direct check suffices, stop there. |
| Which world may become live? | Only if preview, replacement and cancellation compete, try Flight's publication rules around the completed candidate. Do not port the generation passes. | Late previews never cover a newer world. A cancelled worker joins before its last borrow dies. A missed drawable cannot strand activation. Compare the same baked world. |
| May we skip the night? | Prototype a local two-camper vote before networking. One request for dawn, one veto per unready participant, withdrawal on waking. | One ready camper cannot advance time. Both ready advance it once. Leaving cancels the round rather than accidentally making it unanimous. A late vote cannot revive it. |
| Can an author add a scenario? | Express the postcard twice, in native rules and in a small data-driven interpreter. Then try a new story without changing the host. | Identical accepted, blocked and withdrawn cases; the author can explain a missing stamp from the trace. No interpreter in the frame queue. |

The dawn vote is a **proposal**, not existing network behavior. Before
shipping it, specify who commits the clock change. For a first experiment
one designated host owns a round, freezes its roster and broadcasts a
single result. Key votes by world, round and player. Ignore duplicates and
old rounds, abort on membership change or host loss, and test reordered
delivery. Two peers running identical rules on different packet histories
do not constitute agreement. Keep transport and pose interpolation outside.

## Compose locally before changing the scheduler

Use the smallest boundary that preserves the right to veto:

| Need | Mechanism today | Limit |
| --- | --- | --- |
| Reject an individual action | Put the request and veto in the same `nxtrt::game<Event>`. Register a named family of rules together. | A family name alone creates no priority or cancellation scope. |
| Ask a private follow-up question | Run a child game inside `exec` on the same deck. Return its summary as a parent request. Interrupting joins the child and closes its presentations. | The parent cannot veto private child events. Defer the actual ride until the parent accepts the summary. |
| Connect independent clocks | Give each owner its own process. Transfer typed facts between pumps. | No recursive pumping, shared veto or implicit global order. An inbox has one slot. Coalesce a replaceable reading, never silently lose a command. |

For example, choosing a second hammock tree can be private. Losing the
first tree interrupts that whole question. A prohibition on actually
hanging the hammock must see the proposed pair before anyone ties it.
See NXT's [nested presentation tests](../../nxt/test/presentation-test.cpp).

The missing capability worth testing is **a changing family of rules that
shares an election**. [NXT's roster](../../nxt/src/nxtrt/game.hpp) moves
into `run()` at startup. First use one rule over a saved participant set,
or rebuild a bounded game between rounds. Only propose dynamic membership
if two cases need independent lifetimes *and* mutual veto while running.

An extension would need a separate NXT RFC. Admit and retire scopes only
between elections; freeze the audience for the current event. Give each
instance a stable identity and deterministic tie order. On removal, revoke
pending offers, stop and join outstanding work before releasing borrows,
and reject late completions from a prior generation. Test removal during a
veto, cancellation during cleanup and rejoining with the same player ID.
Extend NXT's executable runtime model alongside any semantics change. Do
not introduce a second scheduler in Moppe to imitate this.

## Make a blocked story legible before making it scriptable

Start with the existing passive frame observer. It sees winners, not why
something lost. For the first experiment, keep a bounded test trace of
input, scope, proposed event, rejecting rule, winner and applied effect.
Record the actual evaluation, never call a predicate twice for logging.
Distinguish a rejected candidate from one not examined because another
won. A useful explanation would read:

```text
postcard 17   enter Aspkrog    request stamp   blocked by wait_for_rest
postcard 17   leave Aspkrog    withdraw stamp  no stamp pending
postcard 17   stop elsewhere                   no stamp requested
```

This is proposed diagnostic output. The [native tests](../../tests/game/letters_test.cc)
already exercise the underlying story. Waiting for a future observation
requires a live source. If no request is eligible and no `exec` remains,
NXT closes the game. A synchronous `Decision` without a winner is an error.
Test both a long silence and a permanent conflict. Bound the number of
internal transitions an authored rule can spend before yielding to its
host. Report the offending scenario rather than freezing the frame.

Preserve the [checkpoint boundary](../../docs/game-state.md). For any rule
that changes simulation, save the facts needed to reconstruct its next
bid: identity, phase, time in simulation ticks and any pending intent.
Rebuild at a decision boundary. Never checkpoint a C++ coroutine stack,
UI handle, socket or GPU loan. A presentation-only story may instead be
explicitly dismissed on restore. Test uninterrupted play against restore
mid-veto, including the next selected action and its effect count.

The first authoring surface can be a table. Here is **illustrative notation**,
not a parser or a second definition of the live postcard:

```text
mailbox(address)
  wait enter(address)
  request stamp(address) until leave(address) or address_changed
  on withdrawal, return to waiting for the current address

rest(address)
  block stamp(address) until settled_here(address)
```

The host defines `settled_here`: near the ground, inside the destination,
not waiting in traffic, speed at most 0.4 m/s for 0.55 s. A script cannot
invent that fact. Give it typed observations, a small set of requests,
local memory and a scope. Keep effects behind native validation. Compare
the same event traces before choosing a syntax. Try [Wisp](../../nxt/docs/wisp.md)
or a dedicated language only when the table makes a second story awkward.
For that test, remember a player's wave rhythm and answer it on the next
crossing. Deleting the story must leave the ferry timetable untouched.

## How to pick this up again

Record implementation progress in the [planning track](../tracks/behavioral-scenarios/README.md).
Revisit the
baseline when ownership changes: name the decision, the old and new owners,
one removed branch, the new independent rule and a counterexample test.
Count decisions explained and duplicate policies retired, not `co_yield`s.

To refresh the inventory, start with `rg -n 'nxtrt::game|runtime::Decision|runtime::Process|co_yield' moppe atelier`.
Follow each result outward to the host and inward to the effect. Also look
for policy in callers with no NXT includes. Check [frame admission](../../tests/render/frames_test.cc),
[one-turn bids](../../tests/runtime/decision_test.cc) and the relevant
game tests. Compare fixed-input traces, allocations and turn time against
the direct implementation before moving a hot path. Reject a migration
that hides the ordering, weakens replay or adds work without making a
second requirement independently expressible.
