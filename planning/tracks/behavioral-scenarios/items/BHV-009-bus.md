+++
id = "BHV-009"
title = "Settle simultaneous bus claims without a second collision"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = ["BHV-003"]
order = 90
+++
# A crowded bus

An offer to board names a bus. It does not reserve a seat or hold the
door. `by_bus_door` now checks the same facts when showing the offer and
when acting on it. `a_rider_boards_at_a_stop_and_gets_off_at_the_next_asked_for`
used to board a moving bus from the old stop. It now rejects that offer,
rejects it nine metres away, then boards at the door and completes the ride.

Suppose eight players all board before they hear from one another. All
pick seat 0. Previously the first exchange sent **seven** riders to seat 1.
`resolve_seats` now applies two rules to the same set of claims:

1. The lowest player ID at each seat keeps it. No one else can take it.
2. In ascending player ID order, displaced riders take the remaining seats
   from front to back. Each duplicate claim among lower IDs puts one more
   rider ahead of you, regardless of which seat they lost.

`a_busload_of_simultaneous_claims_settles_in_one_round` checks every rider
against the original snapshots in seven cyclic orders, then repeats the
decision. Eight claims on 0 give seats 0 through 7. Claims 4,1,4,4,1,0,7,1
give 4,1,2,3,5,0,7,6. Both answers preserve every uncontested seat.

This is a bounded calculation over eight seats. The passenger game still
owns whether to follow or leave a private vehicle. No new scheduler or
network round is involved. Peers missing different snapshots can still
disagree until they see the same claims.
