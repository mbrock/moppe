# Adventure view

The adventure view runs [NXT’s behavioral game](../nxt/docs/rt-game.md)
inside Moppe, so the existing renderer, simulation, controls,
equipment and multiplayer all participate. The [flight atelier](flight-atelier.md)
still has a much smaller link for experiments with the GPU and scheduler.

## An object can offer a conversation

Aim at a mushroom or click its name after a scan. Both paths give
`MoppeGame` a `Subject` (in this case a `Specimen` with a site index and
species) and an approach point. At display time Q keeps the actual object
alongside its painted bounds, including the diamond and name. The first
unpicked member of a group answers for it. Looking at a label does not
require passing another ray through the tree behind the letters.

* `Interaction::Play::consult` presents an immutable sheet for the lifetime
  of one sync point. It knows the legal choices and what they mean. Its
  local variables remember the page, the specimen and which item in the
  basket we're looking at. The renderer knows the object and the icons,
  and answers **that sheet** with a row or sector index. An answer to a
  previous page cannot be applied, even to a visually identical one.
* In the same game, `watch` subscribes to the subject going away. If a
  companion picks the specimen during inspection the question closes.
  On normal completion the decision retires the watcher. Neither requires
  a worker thread or a polling loop in the widget.
* Accepting **Pick** arranges a walk. On arrival, the simulation consults
  the current affordances and matches the exact site again. Opening the
  menu confers no right to take someone else's mushroom.
* The backpack uses the same protocol. The basket and creel contain
  actual species and the actions page comes from what is possible here.
  The existing action dispatcher remains responsible for effects.

## One gesture, one steering owner

A tap in the grass is a finite destination. After 190 ms, or seven
display points of motion, a held pointer pulls a moving destination
along under the camera. Releasing pins it. A click on a road acquires
the actual segment chosen by the road surface and stays attached even
if the button remains down. Drag to leave, tap off the road or take
over with a stick or WASD. Right-click hands back the bars and coasts.

* `RoadSurface::link` recovers the original road and edge from the
  winning rendered segment. `RoadRide` moves a local cursor on that
  polyline through crossings, wrapped coordinates and bridge decks.
  It keeps right on wide paved roads and estimates the safe speed
  from chords ahead. A dead end is a stop. A loop continues.
* A short sweep checks the ground, water and resident collision shapes.
  When it fails, `LocalRoute` can spend 16 expansions or six shortcut
  checks per tick. New input can retire this work. A result is a short
  stack of chords with the next bend on top. Difficult ground may
  require a closer click. This is a local guide with a 55 m pick ray,
  not a town-to-town route planner.
* `RideSteering` writes one ordinary input frame. `following_path`
  keeps the manual lane assist from adding another steering command.
  At walking speed the bike's reverse and brake share a control, so
  arrival uses its separate rear brake. Cars hold their brake instead.
  Positions, slips, skids and collisions still come from simulation.

Use `tools/record /tmp/sweep.mp4 sweep` to try the transfer from tarmac
to heath, or `MOPPE_CRUISE_MACHINE=jeep tools/record /tmp/bend.mp4 cruise`.
Both accept `MOPPE_DEMO_ROAD` in metres along the bus loop. The
`cruise` trace reports seconds, mode, m/s, signed offset from the road
in metres (99 beyond sampling range), steering, remaining waypoints
and the pointer coordinates. `MOPPE_HITCH_MS=1` also reports any
slow `point.route`, `point.detour` and `point.ride` work.

## Project at the end of the frame

`close_up` rotates the lens and changes focal length around the same eye.
It solves for a subject beside the dial or, on a tall screen, below it.
Scene blur follows that subject. The glow of a scan belongs in scene
lighting. The name, menu and cursor belong in the HUD after the temporal
resolve and tonemap. They follow projected world points without inheriting
scene jitter, exposure, depth of field or internal render resolution.

The dial's surface, bevel and glint are evaluated in the display pass.
The projected rim, Slug glyphs, controller angles and inverse mouse hit
test share `render::Dial`. NXT lays out the notes in `notebook.cc`,
using the actual Slug metrics. Its painted rows define the pointer hit
regions. Use display points for layout and physical pixels for coverage.
A useful regression check on a 2× display is

```sh
MOPPE_VIDEO_HEIGHT=1080 tools/record /tmp/point.mp4 point \
  --size 960x540 --seconds 14 -- --render-scale 0.33
```

Look at the marks on the rim, the small focus leader and the stems of
the lettering. Then try `Q` in the clearing and open a named find.
The labels should stay inside the frame and go away behind other menus.

Remote controls `point X Y`, `click X Y`, `press X Y` and `release X Y`
use absolute display points. For example, on the default desktop start

```sh
tools/record /tmp/scan.mp4 play --size 960x540 --seconds 8 \
  --control 'wait .6' 'tap Q' 'wait 2.9' 'click 436 41' \
            'wait 1.4' 'click 668 223'
```

This checks input, layout and the actual camera. For a world-independent
test of interruption and stale choices see
[interaction_test.cc](../tests/game/interaction_test.cc).
