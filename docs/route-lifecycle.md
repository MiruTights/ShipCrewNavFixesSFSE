# ReleaseProbe 0.6.1-alpha.3

Repeat the same ship entry and Travel commands with CrossVersionMode=0. Keep the independent
CrewAIDebug log for the actual marker and actor positions. REQUEST_GOAL records engine setup
input and request output, not the original click. Child requests have no independent input.
Compare PROJECTED_GOAL on each smoothing attempt with ROUTE_BUILT and the controller goal.

Run python tools/route-lifecycle.py LOG --actor 00005986 on one ReleaseProbe log. The tool pairs
each offer with the latest unmatched build of the same actor, sequence, request, solution, count and
flag. Copied or inherited routes, missing bindings, buffer reuse and missing log entries can prevent
a match. Inspect ROUTE_BIND, REQUEST_FILTER and the raw pointer pairs when this happens.

ROUTE_OFFER and ROUTE_RESULT share an event ID. The primary and third sites forward directly.
Only replan evaluates retention. A suppressed call can be caused by either guard. Compare GUARD
and GUARD_SKIP before attributing it. ROUTE_POLL samples existing travel checks at most four
times per second per actor. Only valid=1 identifies a verified binding. A changed pair without a
matching offer is evidence to investigate, not proof of an unhooked caller.

ROUTE_SHAPE examines up to 256 local points. For requests with start and goal within 25 cm
vertically, excursion=1 flags a complete sample extending more than 1.5 m outside that range.
Some valid paths require a change of deck. No path is rejected by these diagnostics.
