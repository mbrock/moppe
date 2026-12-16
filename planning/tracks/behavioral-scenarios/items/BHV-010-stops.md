+++
id = "BHV-010"
title = "Keep a passenger's choice tied to the stop they saw"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = ["BHV-009"]
order = 100
+++
# Stop requests

The same button means three things. On the way to B it requests B. With
B requested it cancels the request. At B it steps straight off. A fresh
press asks the world again. A previously presented action must still mean
what the rider saw.

Previously all three actions passed `same_offer` because only the HUD
looked at the stop and the pending request. `passenger_offer` now names
the service, stop and moment. The HUD reads that answer; `perform` checks
it again before calling `leave_bus`. The timetable and the existing
`m_bus_alight` flag reconstruct the offer after restore. No second clock,
saved prompt or new scheduler state is needed.

`a_rider_boards_at_a_stop_and_gets_off_at_the_next_asked_for` failed on
the old comparison. It now follows two branches from a request for B:

- Repeating the request leaves it pending. Choosing “Stay on” cancels it.
  Replaying “Stay on” at B cannot eject the rider, and replaying the old
  request on the way to A cannot request A.
- Restore the pending request. The offer is “Stay on” again. Do nothing
  and the rider steps down at B. Replaying the exit after walking away
  cannot move the walker back to the door.

The train and ferry tests use fresh mount presses. The ferry checks
request, cancel and request again before reaching the far jetty. These
are checks on action meaning, not a unique ID for every button press:
the same service, stop and moment can recur on a later lap.
