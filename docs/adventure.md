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
