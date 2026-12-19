# Game state and replay

Moppe separates the generated world and resident resources from the mutable
logical state that advances each tick. The latter is intended to become a
copyable checkpoint: restore a value, replay the same fixed-step inputs, and
observe the same sequence of game states while rendering it under different
graphics settings.

`game::GeneratedWorld` now owns the stable renderer-free terrain, surface,
water, and analysis artifacts outside that checkpoint; its construction and
borrowing rules are documented in [Generated worlds](generated-world.md).
The worker completes an owned candidate. The loading screen can borrow
immutable survey images while it works. Activation on the main thread
replaces the world and session together, releasing terrain borrows first.

`game::GameSession` is the concrete owner of running gameplay state. It owns
`game::GameLogicState` (the clock, weather and camera effects, player mode and
inputs, health/scoring values, gameplay timers, effects RNG, the basket, the
camp, the line and creel, the beacons, and the nest boxes' eggs) along with
every machine, the walker, chase camera, stars, dust, animals, hens and
firefighting systems. The customizer, sauna and renderer read the same
player customization from the session. Only that customization carries
over when the player starts a new world.
`game::GameState` is its copyable checkpoint value: it combines that logic
with snapshots of those mutable subsystems. Restoring it changes only mutable
state; immutable terrain and trunk-field references, bike physical parameters,
and renderer resources remain attached to live objects on the same completed
world.

The wildfire, fire hose, water cannon and helicopter bucket own only
values, so the checkpoint copies them together, including water in flight
and the hose's previous positions. The fire survey used for drawing stays
with the application.

`game::FrameView` is deliberately outside `GameState`: it is derived anew for
each presentation frame from a completed world, a session reading, the active
camera, and graphics settings. Its frozen visible poses and camera/light
readings make rendering independent of later simulation mutation, but they are
not replay checkpoint state.

Ordinary playable simulation has one public fixed-step operation:
`game::advance_game_session(world, surface, session, input, seconds_t,
trunks, ground, water, strangers, around)`. Its inputs supply only the
completed world's parameters, geometry, water, and optional trunk-collision
field; it does not expose `GeneratedWorld`, loading, platform, or renderer
types. `game::Surroundings` (`game/surroundings.hh`) adds what the walker
reaches for -- the planned mushrooms, places, and nest boxes, what the
animals read of the ground -- and the other player's news (their hour,
fire, beacons, and walker). Given it, the operation also passes the hour of
the day, tends the line, the pan, the camp, the beacons, and the basket,
and steps the animals and hens and lays the eggs. The operation applies the
`InputFrame`, advances actors and effects, updates score, camera, and FOV,
and reports the small set of application-side effects it cannot realize
itself.
The [play director](../moppe/game/play_director.cc) selects a scene
and a source of input from a snapshot of live conditions. The same
selection drives the shot and pointer. The walker resolves movement
with another NXT game. Every movement decision starts from the measured
contact, controls and saved walker state. A restored session needs no
coroutine stack in its checkpoint.

[`MoppeGame::tick_simulation`](../moppe/game/game_step.cc) applies the plan, continues the global clock and weather, takes the other player's
seat when riding along (`Companionship::ride_along`, from their snapshots), keeps
the buses' clock with theirs (`Companionship::keep_time`), brings the
mushrooms on the ground in line with the basket, then delegates ordinary
play through that operation. After it, the resting view and the capture
cameras (side, ride capture, animal) may place the camera for their shots;
the scan's ring (`Q`) is drawn from the application and is not checkpointed.

Ordinary play converts the platform's presentation interval into phase-locked
120 Hz steps before calling that operation. A slightly early display callback
therefore remains one simulation step rather than producing a zero-step frame
followed by two steps. Delayed callbacks can catch up by at most six steps;
excess elapsed time is discarded instead of feeding one unstable large step
into vehicles, the glider, or the chase camera. Graphics-benchmark replay and
deterministic cinematic capture retain their deliberate contract of one
logical step per rendered frame.

A completed-world handoff retires the old session before its old generated
world, then constructs a fresh session against the new world. In particular,
confirming **New world** after pressing `N` starts a fresh session with
its own player, score and effect history. A `GameState` checkpoint is
therefore portable between sessions prepared against the same world, not
between generated worlds.

Machines keep absolute body positions in double precision, including in
`RigidBodyState` checkpoints. At 79 km two adjacent floats are almost
8 mm apart. Rounding each tick or on restore can erase slow motion. Move
the whole rig between torus images in double precision and take differences
before rounding to local float vectors. Box3D keeps the solver, velocities
and shape vertices in float, so terrain patches and obstacle cells each
have a nearby origin. The map and presented poses still use `position_t`.

`GameSession` owns one single-threaded Box3D world for the Earth fleet.
Every rig applies its forces, the session steps the world once, and all
rigs read the resulting contacts. A checkpoint rebuilds bodies and joints
in fleet order. It drops visiting traffic until the next bus or peer update.
The lunar shuttle steps separately while Earth is paused.

The rigid bike's checkpoint, `Vehicle::State::rigid`, holds the three bodies'
poses and velocities about their centres of mass, the ground patch origin,
and the last step's contact readings and rider lean.
Box3D's warm-start impulses and cached contacts are not
captured, so a restored ride tracks the uninterrupted one closely but not bit
for bit. The graphics benchmark therefore restores before every epoch,
including the first. The vehicle's coarse `position`, `velocity`, and
`heading` are derived from the snapshot; a state whose coarse pose was edited
moves the whole assemblage rigidly to match on restore. The session marks the
bike `parked` whenever nobody rides it.

The jeep (`mov::Car`, as is the Caddy) is the same kind of thing with five bodies: its
checkpoint, `GameState::jeep`, holds the chassis and the four wheels, the
ground patch origin, the controls, and the last step's wheel contacts, and
`restore` leaves the jeep disabled if the pickup carries it.

This is the first replayable slice, not yet a claim of complete determinism.
Renderer history is not in `GameState`. World generation,
terrain analysis,
uploaded meshes and textures, window state, and asynchronous loading state do
not belong there. Renderer history should get its own reset boundary rather
than being copied into logical game state.

The intended experiment loop is:

1. Generate and prepare one fixed world.
2. Advance with a fixed timestep to an interesting point and copy
   `GameState`.
3. For each graphics combination, restore the state, reset renderer history,
   replay the same fixed-step input tape through `advance_game_session`,
   discard settling frames, and measure the remaining frames.
4. Tag every timing sample with the graphics-feature mask, replay epoch, and
   logical frame number.

The built-in graphics benchmark that implemented this loop (and its Gray-code
partition of the graphics features, `--graphics-benchmark`, and the analysis
tools) was removed as dead code: the NHAL renderer never wrote its results.
`GameState` restore and replay remain what a future benchmark would build on.

The checkpoint's times are moments on one of two clocks (`shared/game_clock.hh`):
`play_time_t`, seconds since play began, and `clock_time_t`, hours since the
first midnight. Each is a `quantity_point` on an origin of its own, so the two
cannot be mixed, and the time between two moments is a duration; the water,
the shaders, the almanac, and the weather take them as plain numbers at the
boundary.

Subsystem state structs should remain plain values. When another mutable
system joins the checkpoint, it should expose `state()` and `restore()` while
keeping configuration and resource ownership outside the returned value.

Dust stores bounded emission events. A counter hash of event ID, particle
index and property determines the variation within a plume. The scene
derives position, rotation, size and lifetime from event age. Rewinding
restores the event log and logical time and reconstructs the remaining
particle budget. The checkpoint needs no random stream or array of
individually integrated particles.
