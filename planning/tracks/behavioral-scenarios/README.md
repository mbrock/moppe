# Behavioral scenarios

[RFC-0007](../../rfcs/0007-behavioral-scenarios.md) ranks decisions at the
start of this track. Follow a requirement through its tests to see which
rule now owns it. Keep work-item status in the items, not in the rankings.
The [tier survey](../../../docs/behavioral-threads.md) reads the code after
these ten items and ranks what to try next.

| Player question | Experiment |
| --- | --- |
| What does the map button do when I open a route? | [BHV-001: One road decision](items/BHV-001-fingerpost.md) |
| Can a postcard keep steering after I take over? | [BHV-002: Steering authority](items/BHV-002-steering.md) |
| Who decides whether I still have a seat? | [BHV-003: Passenger arbitration](items/BHV-003-passenger.md) |
| Can a second fire claim my pan? | [BHV-004: Supper across restore](items/BHV-004-supper.md) |
| Can I start another world while walking? | [BHV-005: World handoff](items/BHV-005-world-handoff.md) |
| Can one camper skip the night for both? | [BHV-006: Local dawn vote](items/BHV-006-dawn-vote.md) |
| Does a deer cancel my ride? | [BHV-007: Wildlife crossings](items/BHV-007-wildlife.md) |
| Who waves when the ferry leaves? | [BHV-008: The farewell](items/BHV-008-farewell.md) |
| What if everyone picks the same bus seat? | [BHV-009: A crowded bus](items/BHV-009-bus.md) |
| Can an old “Stay on” make me step off? | [BHV-010: Stop requests](items/BHV-010-stops.md) |

Run `make plan` to validate the graph. In an orb, load the development
shell and Mesa with `eval "$(~/.local/bin/moppe-devenv)"` before building
`moppe-tests`. Run the named cases in each item, then the full suite.
