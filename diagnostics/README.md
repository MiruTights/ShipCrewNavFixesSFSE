# Dev diagnostics

Build with `./build.ps1 -Mode Dev` from the project root. Use [dev.ini](../config/dev.ini) with the matching DLL.

The [Experimental] switches in the test INI are independent. IndependentPortalRetry changes only scratch exclusions for the second search. A candidate needs a different complete chain and still goes through smoothing. PreserveFullChainForProgressive prepares a native prefix during the first failed direct pass. It can replace only an owned partial result with matching task and mesh. WIDTH_PREVIEW and WIDTH_RETRY use the v72/v73 mesh flood, do not change width and do not model dynamic obstacles or the exclusion list.

See Documents/My Games/Starfield/SFSE/Logs/CrewNav79. Correlate actor and seq, not just adjacent records. A GRAPH retry field refers to the original global retry, check INDEPENDENT separately. STEP is a sample, not proof of a warp. A missing trace is not proof that an engine branch never ran. Check DROPPED. Per-session snapshots are capped at 96. Use SNAPSHOT index and stage. Each .bin starts with three little-endian uint32 values (version 79, vertex count and triangle count) followed by 16-byte SeamWeld::Vertex and 24-byte SeamWeld::Triangle arrays. before is before native finalize, native is before our postprocessing, final is after repairs.

## Recorder source

- [Recorder](recorder.inl) owns the bounded queue, the session file and independent position samples.
- [Mesh trace](mesh-trace.inl) writes snapshots and obstacle bounds through the [trace declarations](mesh-trace.h).
- [Width preview](width-preview.h) checks raw connectivity and connectivity with the configured width. The preview cannot change the route.

Use the [shared source guide](../README.md#source-guide) in a local checkout. In a control run keep the same binary and set both experimental keys to zero. Record the start point and the active task as well as the goal.

## ReleaseProbe

Run `./build.ps1 -Mode ReleaseProbe` to investigate behavior that differs between Release and Dev.
This optional profile uses the Release settings, version and optimization mode. Its only diagnostic
define is `CREW_PROBE`. The recorder adds no gameplay switches or input handlers. It can affect timing.

Start SFSE, enter the ship from outside and reproduce the route. Look under
`Documents/My Games/Starfield/SFSE/Logs/ShipCrewNavProbe` for `release-<pid>-<ticks>.log`
and matching `-<index>-final.bin` files. Keep both when comparing runs.

- Match COMPONENTS and FINALIZE by context and thread ID. An unmatched context cannot safely be dereferenced for a snapshot.
- DECODE and PANEL describe conversion. PAIR and BATCH distinguish rejected, queued and published volumes. Publication alone does not prove the cut survived.
- FINAL and SNAPSHOT describe the resulting mesh. Files use the v79 header (version, vertex count, triangle count as three little-endian uint32 values), then 16-byte vertices and 24-byte triangles.
- ROUTE and POINTS show the installed or retained solution by actor and request (first 128 points). They describe planned movement, not the actor's actual position over time.
- Geometry records wait for finalization. A pool worker writes owned copies. A session allows 32 snapshots and queues up to 2048 events. Check DROPPED, COPY_FAILED and written/expected before interpreting missing data. Pending events may be lost on exit.


### Route search events

Correlate by actor and seq, then by request, solution pointer and timestamp. A segment may include several graph attempts. Repeated attempts may use temporary gates.

| Event | Interpretation |
| --- | --- |
| SEARCH_READY, BEGIN | Installed width caps, active features and request coordinates. |
| ASTAR, GRAPH | Raw graph result and endpoints, then selected corridor after retries. The TLS bit shows eligibility for width limiting. It does not prove an individual comparison changed its result. |
| EXCLUDED, GATE | Up to 24 native exclusions per stage and 12 temporary gates per search. A recorded exclusion need not be the cause of a failed path. |
| FAN, GLOBAL_INPUT, GLOBAL_TRIAL | Local repair and global retry decisions when those branches run. |
| SMOOTH | Initial smoothing result before direct detours. The prepared flag identifies an alternative already evaluated. Radius is the last value supplied to the shape builder. Arc and forward failures are aggregate counts and a bit mask for this initial phase. |
| BOUNDARY, FRONTIER, DETOUR, DIRECT_STOP | Last reachable chain index, next face and detour attempts when the engine produced sufficient evidence. A boundary is a candidate for investigation, not proof that the portal is blocked. |
| SMOOTH_END, SEGMENT | Result after corrections and output solution before handoff. |
| GUARD, FORWARD, ROUTE, POINTS | Detailed protection decisions when available, forwarded solution and controller state. A short-circuited guard can omit GUARD. A retained route can reference an older request. |

Unknown face IDs use 65535. Unknown indices use 4294967295. A missing record can also mean that the request could not be associated with a ship. No additional native lookups or trial searches are installed for this profile.

### Arc clearance probes

ARC_READY sites=1 confirms that the two radial projections and two curve traversals matched the supported runtime.
Match records by actor, seq, thread, attempt, trial and id within the current SMOOTH invocation.
Trial 0 is the original attempt. Positive trials are detours.

- ARC rejected uses the final forward evaluator score. A failed inner sweep can still be followed by a successful native alternative. The mask combines the original check groups (1 first check, 2 geometry, 4 sweep, 8 callback).
- SWEEP records a remaining failure after normal processing. Center and tangent endpoints are reconstructed from the circle and direction inputs. Face is the input triangle. Projected is the last successful subtest output if available. The shape radius and stock clearance are distinct.
- For fail, aligned and r35/r32/r30, stages 1 and 3 are projection failures. Stages 2 and 4 are curve failures. Trial code 0 means pass, 5 means unclassified failure and -1 means skipped. A smaller clearance is tested on private input copies only. The result is never used to choose a path.
- Each smoothing invocation allows 48 sets of trials. After 64 observed failures, only sweep failures receive detailed records. ARC_SUMMARY reports observations and sampled sweeps. CONSTRAINT centers on non-sweep failures identify graph shapes, not actual tangent endpoints.
- Run `python diagnostics/arc_surface.py session.log snapshot-final.bin --actor 00005986` with the matching ship snapshot. Add `--seq 1474` to select one request. The utility reports endpoint faces and nearest open edges in XY within a 25 cm height band. This measures snapshot geometry, not physical clearance. Runtime changes to a mesh can invalidate the comparison.


### Overlapping seam diagnostics

WELD summarizes the entire combined mesh before native component labeling. Open counts live boundary sides before welding. Straight and overlaps count planned joins. Published counts joins copied to engine storage. OverlapLinks counts newly linked pairs across overlapping boundaries. Deferred conflicts are reconsidered on a later pass.
OVERLAP gives the original face, endpoint coordinates, part count and maximum deviation in meters. Confirm survival after engine cuts using the final snapshot. Release omits both records.


## Supported actors stuck in static geometry (shared recovery, Dev-only tracing)

Set [Navigation] RecoverEmbeddedActors=1 with LocalWarpRecovery=1 and WarpFailureLimit=0.
This only handles a native failed-route warp that the plugin would suppress on a supported floor.
Two increasing failure counts 1.5–30 seconds apart must match the actor, controller, cell, ship,
mesh and static body (4 cm penetration into the reference capsule) or disconnected island.
Drift is limited to 12 cm. A checked landing must be within LocalWarpRecoveryRadius and
45 cm vertically. The intervening wall may be crossed. No timer moves idle actors.

Check EMBED_START, EMBED_CHECK and EMBED_SKIP for eligibility. EMBED_ARM records a candidate.
EMBED_TARGET use=1 confirms destination substitution. Verify actual motion in subsequent samples.
EMBED_CANCEL records an abandoned interception. Set the switch to 0 and restart to disable.

### Bound targets and follow-up (Dev)

The +F80 target copy can redirect an existing face only on the verified mesh. The two
reference-counted fields stay owned by the game. EMBED_TAPS reports whether +9BF and
+1245 matched. Those sites only report EMBED_COPY and never redirect a target.

With TraceStuckActors=1 the crew worker samples at or after 150, 1500, 5500 and 8500 ms
from approval. EMBED_FOLLOW target=0 means no matching primary copy yet, 1 means
consumed without substitution and 2 means substituted. EMBED_MISSED marks a missing
primary copy at the last sample. Check otherCopies, owner, state and failures.
An arrived flag marks an observed position within 25 cm. afterLanding tracks displacement
from that sample. A fast departure can skip the arrival sample. EMBED_PHYSICS clear=1
requires a stable, covered probe with floor support and no blocking contact.
