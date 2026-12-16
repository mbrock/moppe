+++
id = "BHV-004"
title = "Preserve supper ownership across a restored session"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = []
order = 40
+++
# Supper across restore

`a_pan_left_behind_still_owns_supper_across_restore` walks to another
cook's fire with food left in the basket. That fire cannot steal the pan.
The original meal burns, heals once at the reduced rate, and the last egg
starts a new meal. Repeat from the checkpoint with the same surroundings.

Keep cooking direct. The session has one pan. `fire_at_hand` already
filters candidate fires and an occupied pan excludes frying another meal.
There is no second eligible request for a new scheduler to resolve.
