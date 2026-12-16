+++
id = "BHV-007"
title = "Yield to a crossing animal without surrendering the route"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = ["BHV-002"]
order = 70
+++
# Wildlife crossings

Manual takeover cancels guidance. A deer only limits the speed of the
current ride. Keep the steering election in `PlayDirector` and feed
outdoor animals into the same crossing calculation as a bus. The lowest
safe speed wins. Animals never enter vehicle collision or rescue physics.

`a_deer_crossing_the_seam_holds_the_rider_until_the_lane_clears` places
a deer six metres off the trail across a world seam. It reaches the track
in 1.2 seconds. The rider would reach it in 1.25. The steering controller
brakes, but the same deer moving away on the far side imposes no limit.
A deer standing in the lane holds throttle at zero for 360 steps and the
same controller accelerates when it clears. Animals indoors, below a
bridge or behind the rider do not hold the bike.

This exercises prediction and steering with fixed observations. It does
not simulate a herd's reaction or measure stopping distance on ice.
