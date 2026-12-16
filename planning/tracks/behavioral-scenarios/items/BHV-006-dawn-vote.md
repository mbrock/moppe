+++
id = "BHV-006"
title = "Find the commit boundary for a two-camper dawn vote"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = []
order = 60
+++
# Local dawn vote

One host can decide when to skip the night. Two peers cannot infer the
same decision independently, even with the same eventual set of messages.
The [executable scenario](../../../../tests/game/dawn_vote_test.cc) runs in
`moppe-runtime-tests` only as a model. It never changes the game clock.

One rule requests dawn. Each camper blocks it until ready and remembers
their latest revision, starting at 1. A lower-priority wait lets the host
return to receiving votes. All six orders of two ready messages delivered
twice produce one dawn. The host closes the ballot before returning dawn.
It rejects votes from another world, round or player. Cancellation closes
the whole round, so losing a camper cannot remove the last veto.

| Arrival order at the host | Result |
| --- | --- |
| A ready, A wakes, B ready | Wait for A to consent again. |
| A wakes, A ready (older), B ready | Wait. A's newer revision wins. |
| A ready, B ready, A wakes | Dawn. The wake came after the decision. |

That last row is the design choice to revisit before networking. If a
player must still be able to withdraw while the last vote travels, add a
confirmation step with an explicit cutoff. A revision only orders messages
the host has seen. A real host must also detect roster changes and host
loss, call cancellation, and deliver a single authoritative result.
