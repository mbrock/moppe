# Who gets the next note?

Two voices each want to sing six notes. Gold wants the high note, mint
wants the low one. Each **solid circle** is a note that got picked.
Try giving gold the highest priority. Can it sing twice in a row?

```demo
{
  "name": "elections", "title": "Twelve NXT elections between high and low notes",
  "controls": {
    "x": {"label": "Election", "min": 1, "max": 12, "value": 12, "play": 6},
    "y": {"label": "Gold priority", "min": -1, "max": 1, "value": 0},
    "z": {"label": "Block repeats", "value": true}
  }
}
```

Press **Play** to read the score one column at a time. A ring is a request
that lost, a red cross is a request someone blocked, and a small dot means
the voice has finished. The [two voices](../moppe/site/wiki/demos/elections.cc)
follow the same instruction: keep asking for your note until you’ve sung
it six times. Neither voice knows the other exists.

## A third rule can change the tune

Press **Reset** and look at the first two columns. Mint wins the first.
The second has a red cross where its next note would go. A third rule heard
the low note and forbade another one. It never asks for a note of its own.

Each rule is a **behavioral thread**: a little story that pauses to say
what should happen next. At each pause it can do three things together:

- Request (`post`): “I’d like this event to happen.”
- Wait (`wait`): “Tell me if this happens, even if I didn’t ask for it.”
- Block (`halt`): “Don’t let this happen while I’m here.”

NXT holds an **election**. It skips blocked requests and takes the first
remaining request in priority order, highest first. Mint has priority zero
and registered first, so it wins ties. A veto counts even if the rule
making it has lower priority than the singer. There’s no majority vote.

The winner goes to everyone who requested it or waited for it. So mint
advances to its next request, the listening rule changes its veto, and
gold’s original request stays put. Nobody has to resubmit it. Now turn
off **Block repeats**. At equal priority, mint gets all six notes before
gold gets one. Taking turns came entirely from the listening rule.

## Twelve elections can fit in one turn

The [deck](deck.md) decides which task runs. Inside one task,
[NXT’s game](../nxt/src/nxtrt/game.hpp#L270-L330) decides which event
happens. The [event sets](../nxt/src/nxtrt/events.hpp) here are data:
`any_event` means listen to both notes and `one_of(winner)` names the
note to block. NXT can check those sets by inspecting bits. A narrower
rule can add a condition, such as “only for my frame slot.”

All twelve elections here run in one deck round. Playback slows down the
result. A rule that needs outside work can hand a task to `exec`, and a
[long run of elections](../nxt/src/nxtrt/game.hpp#L410-L456) yields after
1,024 so other tasks get a turn. See the [runtime guide](../nxt/docs/rt-game.md)
for the full protocol. For a veto you can feel in play, try
[opening the menu with a friend](director.md).
