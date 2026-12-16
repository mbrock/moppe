+++
id = "BHV-003"
title = "Resolve passenger departure before automatic boarding"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = []
order = 30
+++
# Passenger arbitration

`resolve_seats` decides seat availability from snapshots as before.
`RideRules` decides what the passenger does about it. A seated rider blocks
automatic boarding. A lost claim blocks following the driver. An explicit
dismount suppresses even the lost-seat notice. Idle play needs no deck.

`passenger_departure_beats_a_fresh_ride_and_replays` crosses host loss,
displacement and manual dismount with a pending capture. The same facts
with a moving driver must refresh the seat. A restored passenger leaves
at the same point with a fresh deck. This test uses a memory link and
does not claim distributed agreement or change the wire format.
