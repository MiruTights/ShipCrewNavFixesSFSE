# Outpost scope audit 6

Run ReleaseProbe on its own with ShipFixes=1 and OutpostFixes=0. Only verified
ship interiors can receive fixes. The outpost key is reserved in every profile.
ShipFixes=0 disables admission and mesh edits, while the probe still observes
native calls. Warp limits additionally require the home ship.

Check SCOPE_READY revision=6. Inspect SCOPE_CACHE alongside BUILD_SCOPE by job
and phase. Unique counts include auxiliary objects. Missing, invalid and expired sources
are diagnostic only. Require at least one verified ship source and agreement
among all verified cells, as in audit 4. A lost reference cannot establish
or contradict ownership. Concurrent changes to scanned entries still veto the
pass. Recheck the job, output views and owner at finalization.
Evictions, retirements and replacements are cumulative. Times are microseconds.
A job with no remaining verified sources keeps native behavior.

PANEL reports deferred geometry only. Collection must preserve the engine
predicate. PAIR reports proposed wall pieces and BATCH published counts the
temporary list additions, including PackIn. Both halves can now be additions,
so do not compare published counts directly to audit 4. A wall needs a live
reference and matching transform in the verified interior. Packs also need a
matching native cut in the current job. Verify the doorway and corner in both
directions, then glass, sauna, ascent and descent. Exit and re-enter within
120 seconds to exercise reuse. Check exterior jobs before and after the visit.

## Audit 4 reference

Install ReleaseProbe alone. Check for `SCOPE_READY revision=4` and `builder=ship_only`.
`[Scope] ShipFixes=1` enables verified ship fixes. `OutpostFixes=0` is reserved.
Even a nonzero request cannot authorize outpost changes.

Native obstacle sources are checked individually before panel conversion.
`BUILD_SCOPE` joins the active build to live source cells by cut pointer and bounds.
An unknown, mixed, unreadable or unbound build skips welding and finalization edits.
Before component creation, bound checks the native input slot and mesh arrays.
Afterwards it checks the returned views in the job's component records.
Finalization requires the same job and cell. Player-based floor sampling also
requires the same interior.

Compare exterior snapshots with audit 2, board from outside, then exit again.
Expect `edit=0` for exterior meshes and `edit=1` at both stages of the ship build.
Inspect `SCOPE_WRITE` and verify normal routes, corners and floor openings.

## Audit 2 reference

ReleaseProbe on this branch is a control build. The builder runs natively for
**both** ships and outposts, regardless of INI settings. Only component observation
and post-finalization snapshots are installed on the builder. The other diagnostics
and the binary snapshot layout match audit 1.

Check for `SCOPE_READY revision=2` and `builder=native`. Compare the same save and
outpost layout using the procedure below. Match components by geometry, since
addresses, snapshot indices and triangle numbers can change between runs.
Check the written byte counts, missing arrays and dropped records.

In `[Scope]`, `ShipFixes=1` keeps the ship request and Sandbox behavior for the
control. Zero disables ship request admission and height changes. `OutpostFixes=0`
is reserved. A request to enable it is logged but cannot authorize any edits.
Do not use this build to test ship mesh fixes.

## Audit 1 reference

Use ReleaseProbe from this branch by itself. The gameplay settings match the
0.6.1 Release defaults. The log under SFSE/Logs/ShipCrewNavProbe must contain
`SCOPE_READY revision=1`. No outpost-specific behavior is enabled.

Observe one worker and one follower at the same outpost, first from a save
outside, then after entering and leaving the home ship. Note actor names, times
and whether either actor was waiting or assigned a station. Repeat from the same
save without the DLL if the problem occurs. Keep all other mods unchanged.

- SCOPE_INPUT records live start and goal spaces before ship admission.
- SCOPE setup records the admission decision. A rejected setup skips plugin
  registration. It does not reject the game request. A cached cell match alone
  is not proof of a ship. A zero ship ID can mean the gate was never reached.
- SCOPE_WANDER aggregates native attempts, deferrals and temporary height edits.
  Samples are bounded and approximate. SCOPE boundary and height identify
  temporary writes or failed restoration. A negative interior value means unknown.
- SCOPE_SEARCH records the actual segment gate and result. Join by request
  address and nearby timestamps only, since the game reuses request storage.
  Actor zero indicates an unbound segment. A flag of 255 is unavailable.
- SCOPE install, guard, slope, retry and SCOPE_WARP distinguish native installs,
  retained paths, rejected slope targets, early retries and warp decisions.
- SCOPE_WRITE confirms seam or surface publication. A write during a landing
  may concern a ship being built nearby. Identify the mesh before attributing
  the write to an outpost.

The probe uses existing hooks. Actors that never enter any observed procedure
may be absent. Check dropped events before interpreting silence.
