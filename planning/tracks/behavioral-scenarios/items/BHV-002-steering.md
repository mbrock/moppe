+++
id = "BHV-002"
title = "Let the rider veto continued guidance"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = ["BHV-001"]
order = 20
+++
# Steering authority

`follow_point` supplies six observations. Point control and the postcard
can each keep a route. Manual input, changing mode, cycling the camera
and hanging a hammock on foot independently veto keeping it. Reordering
the claims cannot defeat these vetoes. Applying the result stays in play.

`point_guidance_matches_every_route_cancellation_case` compares all 64
inputs against the former expression, including repeated reads. The atlas
ride test follows a turn with the map open and then takes control.

On this Linux orb, 120,000 optimized calls with constant facts took about
3 ns each after warmup with no calls to `operator new`, versus 2 ns for
the expression. Alternating manual control every 120 steps averaged 12 ns.
Alternating every step cost 819 ns and 13 allocations per call. These are
decision costs, excluding observation and effects. Keep continuous inputs
out of this election. `cached_decisions_reuse_only_consecutive_equal_observations`
checks invalidation. The walker also supplies complete contact facts;
cruise composition remembers prior winners and must keep taking turns.
