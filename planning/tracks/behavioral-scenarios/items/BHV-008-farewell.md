+++
id = "BHV-008"
title = "Let the local wave back to the jetty after the horn"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = []
order = 80
+++
# The farewell

Stay on the jetty. The horn sounds for two seconds. The local facing
back towards shore raises a hand, waves and lowers it over the next 2.5
seconds. Board instead and the local gives up the bench. The skipper
keeps both hands down. This works at either end of the crossing.

`BusLine::ferry_wave` reads the timetable and seat occupancy. No new
thread needs to remember a departure: a skip to the next boat, a camera
cut or a restored clock should all find the same hand position. The
gesture consumes the seat decision. It cannot claim a seat, delay a
sailing or change the railway lift.

`ferry_boards_on_shore_and_returns_under_the_lift` samples both departures
out of order, including the exact horn and wave boundaries, the occupied
bench and a sailing 10,000 round trips later. This checks random access
to the timetable, not a save-file round trip. To inspect the arm motion,
run `MOPPE_DEMO=farewell MOPPE_CLOCK=14 tools/record farewell.mp4 play
--seconds 3.5 --size 640x360 -- --world-size 10 --seed 123`.
