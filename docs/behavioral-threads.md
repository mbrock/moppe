# Behavioral threads: a tier survey

> **18 December 2026.** This survey records the starting point. The
> [frame study](2026-12-18-frame-study.md) followed the rider through a
> real sign encounter. The interaction now hears presence and controls,
> the walker compares threshold facts, and a postcard can report the
> fate of its request. See the [current rules](engine-atlas.md#who-gets-the-next-turn).

Moppe runs fourteen sets of NXT rules. Four of them compose rules over
time the way behavioral programming intends: frame admission, Flight's two
games, and the vetoes inside Signe's letters. Three more arbitrate one
choice with rules that really interact. The rest are priority lists, menu
machines or plain tasks that happen to use NXT. The largest gain still
open is in the host shell, where overlays, input and sheet withdrawal are
decided by call order.

[RFC-0007](../planning/rfcs/0007-behavioral-scenarios.md) ranked decisions
by who gets to say no, and its
[track](../planning/tracks/behavioral-scenarios/README.md) records ten
scenarios. This survey reads the code at `8ade8150` (17 December 2026) and
ranks twice: how well each existing use lives up to the paradigm, and how
much each untouched area would gain. The test throughout is the RFC's own.
Remove one rule. Exactly one requirement should disappear, and everything
else should still work. A [companion essay](behavioral-composition.md)
argues for where to take this, with worked rules and the costs.

## Two idioms, and only one of them remembers

| Idiom | Where | What it can express |
| --- | --- | --- |
| A long-lived [game](../nxt/docs/rt-game.md) | Frames, letters, interaction, trip planner, Flight's formation and trail | A request stays pending across unrelated turns. A veto holds it there. An `exec` waits for input or work and joins on interruption. |
| A one-turn [Decision](../moppe/runtime/decision.hh) | Scene, pilot, hands, steering, walker, passenger, adventure camera, cruise camera | Every bid expires with the winner. With stateless rules the answer is a function of the facts. |

A stateless `Decision` is a veto table. BHV-002 showed that the steering
election equals the boolean expression it replaced on all 64 inputs. Its
value is that each requirement has its own rule and reordering claims
cannot defeat a veto. It adds no behavior over time. Only the cruise
camera keeps memory in its rules between turns.

## Existing uses, ranked by how well they live up to it

A tier describes fit with the paradigm. It is no verdict on the code, and
a C can be exactly right. A B either keeps most of its policy elsewhere or
reduces to a priority list.

### S: rules compose a protocol over time

| Use | Why, and the clearest next step |
| --- | --- |
| [Frame admission](../moppe/renderer/core/frames.cc) | `draw` requests, `pace` and `surface` gate, one `protect` rule per allocator holds its own veto through an `exec`, `budget` orders retirement. Lowering the latency limit touches only `budget`. A passive `observe` rule sees every decision. **Next:** Only Metal and Vulkan report `frame_progress`. WebGPU and Direct3D 12 skip the rules and call the device from [FrameQueue](../moppe/renderer/core/frame_queue.cc). Give one of them a timeline, or say in docs/nhal.md that the S applies to two backends. |
| Flight's [formation](../atelier/flight/formation.cc) and [trail](../atelier/flight/trail.cc) | Preview rules veto the final world until the last map is elected. The trail clock vetoes received poses between simulation steps. Both combine `halt` with `exec`, which nothing in the game proper does outside frames. **Next:** None in Flight. It is workshop evidence, and the game's world builder inherits none of it (see "Which world may become live" below). |
| [Letters](../moppe/game/letters.cc): the postcard and the first fish | `mailbox` proposes a stamp and withdraws it on leaving or a new address. `wait_for_rest` vetoes it. `leave_one` vetoes the staged strike until a fish is lost. Remove either guard and the story still runs. **Next:** The four story threads (`water`, `firelight`, `night`, `journey`) are single switch statements that wait for anything. `Letters::observe` turns saved state into beats by hand-written edge detection with its own flags. Keep the two guarded pairs as the model and stop calling the rest behavioral. |

### A: one choice, rules that interact

| Use | Why, and the clearest next step |
| --- | --- |
| [Walker](../moppe/shared/walker.cc) locomotion | `water` posts a stroke and forbids dry strides. `winter` forbids runners yet leaves the same jump in boots eligible. Three independent requirements, shared with Flight. **Next:** The facts carry continuous depth, so the cached election runs every step (measured below). Feed it the thresholds the rules read. |
| [Passenger](../moppe/game/companionship.cc) `RideRules` | Five rules with different shapes: a rider vetoes boarding, a lost seat vetoes following and posts a notice, the mount key vetoes everything except leaving. Facts are booleans, so the cache holds. **Next:** None. `resolve_seats` stays a calculation, which is right. |
| [Cruise camera](../moppe/game/cruise_camera.cc) | The one `Decision` with history. `compose` holds a shot, then vetoes side views while it rests. `admire` remembers which side it last won. The driver's input always wins. **Next:** None as an election. It does not decide who owns the camera. |

### B: real rules, policy mostly elsewhere

| Use | Why, and the clearest next step |
| --- | --- |
| [Steering authority](../moppe/game/play_director.cc) | Four takeover vetoes over two claims to keep a route. Readable and order-proof, and equal to one boolean expression. **Next:** A takeover is still decided in three places: the WASD branch in `handle_key`, a check at the top of `follow_point`, and this election. Fold the first two into facts. |
| Play director: scene and pilot | Nine scene claims with one studio veto. Five pilot claims with one veto for the shared clock. Registration order is the policy. **Next:** The answer fans out into ladders in `step_scene`, `frame_view_input` and `render`. The three answers are still elected separately. |
| [Adventure camera](../moppe/game/adventure_camera.cc) | Four offers and two vetoes over six booleans. **Next:** None. |
| [Interaction](../moppe/game/interaction.cc) | `watch` and `roads_only` are real rules. The ride offer is a real internal election that a veto can lose. `consult` is one 338-line coroutine: a page and command state machine. **Next:** The host withdraws the question from twelve call sites. Give those facts to the game (see "Ending a sheet" below). |
| [Trip planner](../moppe/game/trip_planner.cc) | Two rules per card. The work is done by the presentation, which rejects a stale reply. The host checks that the route can be ridden before it answers. **Next:** Leave it. A plain presentation would serve as well. |

### C: NXT machinery without an election

| Use | Why, and the clearest next step |
| --- | --- |
| Play director: hands | Four claims and no veto. This is an `if` chain. **Next:** Either give it a rule that can refuse (see overlays below) or fold it into the scene election. |
| [Arrival](../moppe/game/loading/arrival.cc) and the [world build](../moppe/game/world_loading.cc) | Tasks that yield between stages. The code says so: "There is no choice between events here, so just await it." **Next:** None. This is correct as it stands. |
| [Survey](../moppe/game/world_survey.cc), [notebook](../moppe/game/notebook.cc) | Buffer loans and layout. Neither is a decision. **Next:** None. |

The [dawn vote](../tests/game/dawn_vote_test.cc) is a well-formed model
with independent camper vetoes and remembered revisions. It runs only in
`moppe-runtime-tests` and changes no clock, so it has no tier.

## Five of the ten scenarios stayed direct, and that was right

| Item | What the code does now |
| --- | --- |
| BHV-001 fingerpost | New rule. `roads_only` vetoes a ride offer in the interaction game. `interrupt_sheet` is shared by four callers. |
| BHV-002 steering | New election in the play director, cached, read by `follow_point`. |
| BHV-003 passenger | New election, `RideRules`. |
| BHV-004 supper | A test. Cooking has one pan and nothing to arbitrate. |
| BHV-005 world handoff | A lifetime fix. The host swaps worlds between pumps. No rule. |
| BHV-006 dawn vote | A model in the runtime tests. |
| BHV-007 wildlife | Direct. A deer joins the bus in the crossing calculation and the lowest safe speed wins. |
| BHV-008 farewell | Direct. `ferry_wave` is a function of the timetable and seat occupancy. |
| BHV-009 crowded bus | Direct. `resolve_seats` settles eight claims in one calculation. |
| BHV-010 stop requests | Direct. `Affordance::Moment` and `same_offer` reject a stale action. |

Three items added rules to the game, one built a model, one fixed process
ownership and five kept a function. The RFC's criterion ("if a single
direct owner solves this just as clearly, keep it") refused a rule five
times. BHV-010 is the one to watch: it solves by value comparison the
stale-answer problem that a presentation already solves for sheets.

## The walker's election runs on every step of a slope

`CachedDecision` reuses an answer while the facts compare equal. The
walker's `Contact` holds water depth in metres, bare-ground time and
swim lift. In the game, depth is the water surface, waves included, minus
the height of the feet. BHV-002 recorded the advice itself: keep
continuous inputs out of a cached election.

| Flight trail, 960 steps at 120 Hz | Reused | Elected |
| --- | --- | --- |
| Standing on a 5% slope | 959 | 1 |
| Walking up the same slope | 0 | 960 |

Each election cost about 0.8 µs in this orb's RelWithDebInfo build, which
matches the 819 ns and 13 allocations that BHV-002 measured for facts
that change every step. That is small beside a frame. It still puts
allocation in the walker's step and makes the cache decorative. (Two
later passes on the runtime brought a turn to about 0.3 µs and 2
allocations; the [companion essay](behavioral-composition.md) has the
table.) The
rules read depth only against five thresholds, bare time against one and
lift against one. Pass those comparisons as the facts and the election
runs when a foot crosses a waterline. (Counted with a temporary probe in
`CachedDecision`, since removed.)

## Where rules would add the most clarity

These areas use no rules today. They are ranked by how much a reader
would gain if they did.

### High: several owners, policy spread over callers

| Area | What decides today, and the first step |
| --- | --- |
| Overlays and focus | `open_customizer`, `open_terminal`, `open_multiplayer_menu` and `start_rescue_cutscene` each close the others by hand. The shell calls `sync_pointer_capture` 31 times and clears live input 26 times. `handle_key` returns early 38 times in 400 lines. The hands election reads the same flags and cannot close anything. **First:** One long-lived game where an overlay requests the hands and the others wait to be displaced. Start with the terminal and the phone. The proof is adding a sixth overlay without editing the other five. |
| Who writes the input frame | In `step_field` the walk script, demo pilot, `Letters::direct`, `ride_along`, `follow_point`, `step_sauna` and `press_buttons` each edit one `InputFrame` in call order. Twelve sites in six files assign `input = {}`. The steering election covers only keep or cancel. **First:** The RFC's shadow experiment, still not done: elect an author per step from read-only proposals, compare with the current order, then delete the shadow. |
| Ending a sheet | `m_interaction.withdraw ()` appears twelve times across four files. The game has one `gone` event. **First:** Finish BHV-001. Send "subject present" and "rider took the bars" as facts and let a departure rule request withdrawal. One host site applies the outcome. |

### Medium: an election in disguise, or a protocol to model

| Area | What decides today, and the first step |
| --- | --- |
| What a button means | [`affordances`](../moppe/game/affordances.cc) builds an ordered list and `press_buttons` takes the first match. Fifteen entries bid for the mount key. Priority is insertion order (`list.insert (ferry ? list.begin () : list.end ())`). **First:** Try it on the mount key alone. A veto such as "no boarding while seated" is already written in `RideRules`. If no veto appears, the list is fine. |
| Shared sauna objects | `SaunaCast` gives each dipper, stove, ladder and peg one owner. `SaunaWish` and `SaunaReceipt` are a numbered request and receipt protocol with one keeper. The [companion essay](behavioral-composition.md) reads the sauna end to end. **First:** Model it the way the dawn vote was modelled before touching the wire: reordered wishes, a lost keeper, two hands on one dipper. |
| Which world may become live | `WorldLoading::start` throws if a build is in flight or a finished world has not activated. Flight's formation holds publication with a veto. **First:** Only when preview, replacement and cancellation really compete, as the RFC says. |
| Who owns the camera | A ladder in `frame_view_input`, then `frame_sauna`, then `m_studio.apply_view` last. Boarding adjusts the eye during render. Two cameras elect shots inside it. **First:** Name the owners. A table may be all it needs. |

### Leave: a function or a state machine already says it

| Area | Why |
| --- | --- |
| Supper, wildlife speed, farewell, bus seats, stop offers | Functions of saved state, each with a test from the track. The [companion essay](behavioral-composition.md) reopens wildlife speed: once events carry values, a speed limit is a rule. |
| Phase machines: fishing line, canteen, three-point turn, rescue acts | One sequence each, with no second party. The RFC forbids saving a coroutine stack, so any of them that changes simulation must rebuild from saved facts anyway. Revisit one only when another rule needs to veto a phase. |
| Terrain, physics, packets, shaders, pass order | Mathematics. |

## What to do next, in order

1. Give the walker threshold facts. It is a small change with a number
   to move, and it restores the rule BHV-002 wrote down.
2. Finish sheet withdrawal as one owner. It completes the RFC's first
   experiment and removes the three-way split in manual takeover.
3. Run the input-author shadow election. It is the RFC's next rung and
   the largest piece of policy still expressed as call order.
4. Prototype overlay ownership with two overlays. This is where a new
   feature most often costs edits in old code.
5. Add a passive observer to `Decision`, as frames has. The RFC's
   blocked-story trace does not exist yet, and nobody can currently ask a
   `Decision` why a bid lost.

## What was checked

Every site that includes NXT or `runtime/` was read from host call to
effect, and the ten item commits were compared with their item text.
`moppe-tests` (1269 cases), `moppe-runtime-tests` (16) and
`atelier-flight-tests` (31) pass on this baseline, including every case
the items name. The structural NXT work from 16 December (one
`Process` for host roots, the shared inbox and frame queue, locomotion
rules shared with Flight) is in this baseline. No later commit changes
that structure, so rerun the RFC's inventory command when the yawl work
lands. Nothing here was run on a GPU, a Mac or a console.
