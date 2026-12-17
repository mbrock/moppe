# Can you pause a shared world?

Open the menu while riding alone and the world stops. What if a friend
is riding with you? Watch the clock hands and the three little menu bars
below each clock. Which part of opening a menu should still work online?

```demo
{
  "name": "director", "title": "Moppe’s play director chooses pause or coast while the menu owns input",
  "compare": {"Riding alone": {"z": 0}, "Connected": {"z": 1}},
  "controls": {
    "x": {"label": "Step", "min": 0, "max": 12, "value": 8, "play": 6},
    "y": {"label": "Open menu on steps 4–9", "value": true}
  }
}
```

Drag **Step** to zero and press **Play**. Mint means the player drives.
On step four the left hand turns red and stops at three. The right turns
gold and keeps ticking: the bike coasts. Both menus have the controls.
At step ten you get the handlebars back. The left clock stays six ticks
behind. Those six steps never happened in its world.

The [experiment](../moppe/site/wiki/demos/director.cc) feeds a short
script to Moppe’s actual `PlayDirector`. Each hand advances one mark per
unpaused step. The clocks illustrate the decisions; there’s no network
connection or bike physics running here.

## The menu asks for two things

In the [pilot election](../moppe/game/play_director.cc#L65-L84), opening
the menu requests **pause** and **coast**, in that order. A standing
request lets the player drive if nothing takes precedence. All three
have the same priority. Pause wins by coming first.

Try step eight with the menu switched off, then switch it back on. The
only extra fact on the right is `connected`. That wakes up a rule called
`shared_clock`. It blocks pause. It never asks to coast or even mentions
the menu. Coast wins because it’s the next eligible request.

The bars come from a [separate election for hands](../moppe/game/play_director.cc#L56-L64).
It gives input to the dialog on both sides. A rule about shared time has
no say over who gets your next button press.

## Why doesn’t pause happen later?

In [the singing experiment](elections.md), a blocked voice keeps asking
until it gets a turn. That would be a surprise here: close the menu,
disconnect, and an old pause request might finally win.

Moppe’s [Decision](../moppe/runtime/decision.hh#L33-L57) makes every
bidder wait for **any** winning action. Even the losers move on. The next
decision starts with fresh facts. When those facts haven’t changed,
[the director](../moppe/game/play_director.cc#L114-L132) can reuse the
whole plan for the camera, controls and display.

For more examples, the [behavioral thread survey](../docs/behavioral-threads.md)
compares these short decisions with rules that remember past events.
The [composition essay](../docs/behavioral-composition.md) asks where
independent rules earn their keep.
