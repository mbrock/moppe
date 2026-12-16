+++
id = "BHV-005"
title = "Retire the old walk between arrival steps"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = []
order = 50
+++
# World handoff

Walking for one tick before choosing New World left a live walker. Replacing
the session inside the arrival coroutine destroyed that walker and ran its
deck while the arrival deck was still running. NXT rejected the nested pump.

Treat retirement as an effect of accepting the first loading caption. The
host swaps in the pending world between pumps. The arrival thread can then
read the new terrain. Keep NXT's reentrancy check: even destruction can
advance another process.

`new_world_retires_the_previous_walk_before_arrival` walks and chooses
N, Right, Enter twice, from seed 91 through 92 to 93. The static sky path
finishes in one turn. The survey path gets no drawable and takes several
turns. The seed changes on the first turn, simulation time stays frozen
through setup, and the next tick after each arrival advances play.
