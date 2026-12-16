+++
id = "BHV-001"
title = "Use one decision for a board and its navigator shortcut"
rfc = "RFC-0007"
track = "behavioral-scenarios"
status = "done"
depends_on = []
order = 10
+++
# One road decision

Opening a destination and taking the navigator shortcut ask the same
question. The mounted reader requests a ride; `roads_only` can veto that
request. Marking the map remains possible. `watch` still interrupts a
page, and driving away and losing the subject share `interrupt_sheet`.
The host still decodes keys and checks the world before dispatching a tap.

`the_navigator_and_the_open_board_agree_until_interrupted` crosses trail
and road with walking and riding, tries callbacks in both orders, and
reopens the same page. Invalid rows used to pass on the detail sheet.
`letters_can_be_read_pocketed_and_reopened_without_stale_answers` caught
another error: a postcard preview accepted its selected letter command
instead of marking the map. Both failures reproduced before the fix.

The headless atlas fixture exercises a running route, not a projected sign
click. Keep physical key and pointer routing as a separate host check.
