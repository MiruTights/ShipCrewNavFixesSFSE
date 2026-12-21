# Runtime compatibility audit and migration plan

Baseline v0.5.3 (6df37f3), Steam x64 1.16.244.0. Candidate 1.16.236.0 has only been checked against its offsets table. No game code was executed. This document does not grant compatibility.

## Experimental implementation on 1.16.244.0

The shipping DLL still authorizes only Steam 1.16.244.0. The comparison tool accepts an older 1.16.236.0 executable in read-only mode. Neither an offsets export nor a clean scan establishes ABI compatibility.

### How resolution works

* [addresses.h](../src/runtime/addresses.h) maps Address Library entries and named instruction sites. A missing match has RVA zero. Consumers use the same named keys for staging and for caller identity during movement.
* [resolver.cpp](../src/runtime/resolver.cpp) decodes each relevant PE function once at startup. The exception directory supplies bounds. A nine-byte leaf adapter is checked separately. Trailing switch tables must follow a return and contain only decoded instruction starts. Unsupported parents remain unresolved.
* [site-catalog.inc](../src/runtime/site-catalog.inc) stores normalized instruction windows. Each instruction starts with a length byte. Register encodings, field offsets and literals remain exact. Relative fields are masked. For designated calls and data loads, the resolver also requires the exact Address Library target. Local branch destinations are checked by instruction boundary and first normalized instruction. This is a conservative identifier, not a proof of equivalent control flow.
* The resolver snapshots original bytes. Before publication the installer checks that every staged original matches its snapshot. The existing byte checks, layout guards, group policy and rollback still apply. In particular the warp exits require the supported local branch layout.
* The build links x86 Capstone 5.0.9 statically. Only build machines need the source archive. The first build fetches a SHA-256 pinned archive into build/deps. Both license texts are packaged with the DLL. No runtime network access or additional DLL is needed.

### Reproduce the checks

Use a Visual Studio x64 developer PowerShell in the project root. Supply your own game and matching text offsets. The executable stays on disk unchanged.

```powershell
./build.ps1 -Mode Release
./test.ps1
$game = 'C:\Program Files (x86)\Steam\steamapps\common\Starfield\Starfield.exe'
$offsets = '../../Tools/offsets-1-16-244-0.txt'
./tests/runtime/compare.ps1 -Game $game -Offsets $offsets
./tests/runtime/compare.ps1 -Game $game -Offsets $offsets -Inspect
# Use the same XMake executable and CommonLibSF environment as build.ps1.
xmake build crew-dry-run
$test = './build/windows/x64/release/crew-dry-run.exe'
& $test $game $offsets
& $test $game $offsets conflict
& $test $game $offsets optional
```

With -Inspect, an offsets directory selects the file for the detected game version. Use only this mode on 236. It reads a mapped non-executable image and reports matches for each group. It does not load SFSE or attempt to install hooks. The dry run is for 244 only. It prepares the actual release batch on a private read-only snapshot and never commits. The conflict test intentionally prints a synthetic error to stderr. It does not overwrite the player's load report.

The baseline TSV is test data. Regenerate the catalog only after reviewing a new baseline, using Python with capstone 5.0.9 and pefile, then run `python tools/site-catalog.py <exe> <offsets>` from the root. The DLL never reads the TSV, offsets text, Python packages or reports.

### Recorded offline results

* 244 matched 63 release sites, 3 Dev observers, 4 ReleaseProbe observers and 30 supporting checks. Version 0.5.5 adds IndexRange and IndexBounds to the previous 98 checks.

### Late floor repairs

The component builder (133988) delegates an inclusive face range to 133989, which calls 133990 for bounds. Both call sites must resolve uniquely. Only a late append to a single component qualifies. The plugin checks grid storage and bounds, rejects previously indexed batches and asks the engine to insert the new range once. Coverage is measured by face ID across all buckets. It does not prove that every spatial query will choose that face.

The 0.5.6 test profile keeps repair and indexing enabled and disables both endpoint retries. Use the packaged INI. Missing keys retain the previous enabled defaults for older installations. ReleaseProbe reports GLASS_CONFIG at startup and GLASS_INDEX during assembly. GLASS_START only runs inside the optional start retry. To isolate the fallback, disable IndexRepairedSurfaces and leave CorrectSurfaceStart enabled. Restart and re-enter the ship from outside between comparisons.
* The release installer staged 63 patches without warnings. The required-site conflict stopped before staging. An optional early retry conflict left 62 staged patches and a warning.
* These tests exercise address selection and preparation, not live SFSE initialization, execution of callbacks, interactions with other mods or movement. Those still require an in-game regression run.

## First blocker in the 0.5.3 baseline

The mandatory seam check in src/ship-mesh.cpp compares two byte strings containing relative addresses. Even if every call stays in place, the expected operands change. The adapter starts at ID 36017, so a jump at the same position to the same target cannot keep the original bytes. Treat this as a startup blocker before investigating the collision collector.

| Use | Instruction ID + hex offset | Destination ID | 244 displacement | Predicted 236 if site unchanged |
|---|---|---:|---:|---:|
| Required seam allocator | 134497+172 | 392794 | 02407D8F | 024096AF |
| Required grow adapter JMP | 36017+4 | 123851 | 02005E27 | 02007E67 |
| Direct retry scratch | 133728+FE5 | 392794 | 0246C66C | 0246E0EC |
| Warp threshold | 103712+151 | 829766 | 03E4EC61 | 03E54291 |
| Candidate height | 134034+2D8 | 500084 | 0284B9D4 | 0284D3A4 |
| Plane tolerance | 134503+B3B | 500978 | 028145CD | 02815F7D |

Compute target RVA from decoded instruction end and signed displacement. Verify opcode, operand sizes, register roles, section and resolved ID. Preserve the allocator table check and the grow layout guard at 123851+13. Verify constants separately. ID 500978 is in both tables but missing from the release ID list. On 244 the floats read approximately +0.2286 and -0.107. The warp guard already resolves its threshold but then also checks a literal displacement. Bind rollback bytes to the verified live instruction.

All 109 current release IDs occur in both tables. Only ID 71807 differs in distance to the next listed address (1936 bytes on 236, 1904 on 244). This distance does not measure code equivalence. The 244 collector has one call to 71809. Its child is a recursive call in 71809. Check both on 236.

## Original migration order and gates

1. **Read-only resolver.** Split version selection from authorization in runtime/version.h, plugin-version.cpp, addresses.cpp, load-error.h and plugin.cpp. Check the actual runtime, database header, every required ID and section. Permit 236 only in an audit build initially. No trampoline writes, hooks, threads or game calls in audit mode. Report missing IDs, parent bounds, candidates, failed predicates and group status. Do not enable unknown builds.
2. **Resolve context before publication.** Decode each parent once at startup using x64 PE exception ranges and instruction boundaries. Reject incomplete or ambiguous coverage, overlapping regions, unexpected detours and unsupported layouts. Handle chained ranges and jump tables explicitly. Verify the six references above first. Check conditional branch destinations and fall-throughs rather than wildcarding offsets. Keep strict structure and ABI checks, including request fields, 0x58 point stride, Havok and vtables. Keep Address Library for function entries and data.
3. **39 single direct calls.** Require one decoded direct call to the expected ID plus argument and continuation checks. Start with assembly/finalization and route setup. Keep the release displacement table as an offline fixture only. Use semantic site IDs in callbacks, especially routes/install-route.inl, Wander Submit and mesh/track-neighbors.inl. Resolve the original caller addresses used in neighbor transfer checks as well as actual writes.
4. **9 repeated direct calls.** Match the full group for both 49591 obstacle requests, both 71041 submissions and all three 134307 geometry calls. Verify their roles before applying the group. Select one of five 134119 warning calls using the bad-node branch and surrounding calls. Distinguish the one recovery writer in 103708 from three others by destination and control flow. Never substitute the nearest or nth match. Keep the two Dev observers read-only. Resolve four Probe calls as paired projection/traversal blocks.
5. **15 instruction patches.** Validate the entire overwritten span, registers, stack slots, field offsets, flags, branch destinations and continuation. Bind the five width sites to their comparison blocks, including the later fallback compare. Resolve the six radius sites as a set, retaining TLS and register constraints. Identify two indirect arc calls by the vtable slot and result test. Require the exact neighbor store sequence and caller mapping. For Warp validate the counter, forced flag, threshold, both exits and copy destination before enabling recovery. Unsupported ABI changes require manual review.
6. **Shadow comparison.** On 244 verify exact address equality for all 63 release writes, three additional Dev and four additional ReleaseProbe writes in their respective builds. Validate all dependent checks too. Test shifted parents, moved calls, duplicate and missing candidates, altered register, wrong data ID, invalid branch and unavailable bounds. Require zero writes on mandatory failure. Keep the 0.5.3 batch recheck, reverse rollback and optional group warnings. Reuse the verified bytes at publication to avoid accepting a changed call after resolution.
7. **Volunteer test.** Review a 236 audit report first. Only allow a test build after all required groups and layout checks pass. Run a clean ship entry, Cabot and Nova in both directions, corner and furniture avoidance, medical bay, sauna, floor window, long cross-deck routes, autonomous Wander and local recovery. Compare against 244. No runtime scanning during navigation.

## Inventory

Each row is a distinct parent ID and hexadecimal offset on 244. Release counts possible writes with features enabled. Dev and Probe show only their additional sites. The Check group lists support locations with no write. Adjacent continuations, entry checks and related operands such as the grow adapter above belong to the owning checks. The inventory covers 93 literal AL locations, two Dev template offsets and the Warp block. The source of truth for writes is runtime/prepare.inl, ship-mesh.cpp, runtime/install-patches.inl, runtime/neighbor-hook.inl, recovery/*.inl and diagnostics/embedded-audit.inl.

Capstone 5 decoded the local EXE offline. Numbers in the target column are Address Library IDs. Matches count direct calls to that target within the parent, or similar instruction operands for non-direct sites. Context is the smallest symmetric window in instructions per side that distinguished the site in the decoded sample, normalizing large hexadecimal operands and direct call targets. This is exploratory, not an acceptance rule. Linear decoding stopped short of the end of five PE ranges (70793, 71041, 103708, 103712, 134896). A separate full-range check for direct E8 references found no extra candidates to the same targets. Resolve those tails explicitly before live use.

| Parent+hex | Build/use | Method | Target or opcode | Matches | Context |
|---|---|---|---|---:|---:|
| `39609+BE4` | Release | Call | 39626 | 1 | 0 |
| `39613+86F` | Release | Call | 39627 | 1 | 0 |
| `39627+183` | Release | Call | 134503 | 1 | 0 |
| `49578+46` | Release | Call | 49589 | 1 | 0 |
| `49578+B8` | Release | Call | 49594 | 1 | 0 |
| `49589+33` | Release | Call | 49574 | 1 | 0 |
| `49589+B2` | Release | Call | 49590 | 1 | 0 |
| `49591+45E` | Release | Context | 49578 | 2 | 1 |
| `49591+4B7` | Release | Context | 49578 | 2 | 1 |
| `49594+659` | Check | Call | 49599 | 1 | 0 |
| `57089+FD2` | Release | Call | 49578 | 1 | 0 |
| `57239+79` | Release | Call | 49578 | 1 | 0 |
| `59942+2F` | Release | Call | 49578 | 1 | 0 |
| `70783+182` | Check | Check | vmovss | 1 | 0 |
| `70783+190` | Check | Check | vcomiss | 2 | 2 |
| `70793+1B7` | Release | Call | 70783 | 1 | 0 |
| `70793+1414` | Release | Call | 71041 | 1 | 0 |
| `70794+130` | Release | Call | 70783 | 1 | 0 |
| `70875+6B9` | Check | Check | mov | 5 | 1 |
| `70875+6BF` | Release | Call | 70873 | 1 | 0 |
| `70875+6C4` | Check | Check | movzx | 2 | 1 |
| `70875+1039` | Check | Context | 100917 | 2 | 2 |
| `71041+1A3` | Release | Call | 100930 | 1 | 0 |
| `71041+1CC` | Release | Call | 82033 | 1 | 0 |
| `71041+3BD` | Release | Context | 100905 | 2 | 3 |
| `71041+489` | Release | Context | 100905 | 2 | 3 |
| `71807+2C3` | Release | Call | 71809 | 1 | 0 |
| `71809+235` | Release | Call | 71809 | 1 | 0 |
| `72282+183` | Release | Width | vmulss | 1 | 0 |
| `103434+13D` | Release | Call | 103441 | 1 | 0 |
| `103440+168` | Release | Call | 103441 | 1 | 0 |
| `103441+52` | Check | Check | lea | 1 | 0 |
| `103708+9BF` | Dev | Context | 133604 | 4 | 1 |
| `103708+F80` | Release | Context | 133604 | 4 | 1 |
| `103708+1245` | Dev | Context | 133604 | 4 | 1 |
| `103712+151` | Release | Warp | cmp | 1 | 0 |
| `133728+FAB` | Release | Call | 134290 | 1 | 0 |
| `133728+FE5` | Check | Check | lea | 8 | 1 |
| `133880+F` | Check | Check | mov | 1 | 0 |
| `134034+2D8` | Check | Check | vmovss | 1 | 0 |
| `134106+CE` | Release | Call | 134112 | 1 | 0 |
| `134119+5A0` | Check | Call | 135671 | 1 | 0 |
| `134119+77D` | Release | Call | 134126 | 1 | 0 |
| `134119+C26` | Check | Call | 72276 | 1 | 0 |
| `134119+C57` | Release | Context | 134089 | 5 | 4 |
| `134119+D42` | Release | Call | 134127 | 1 | 0 |
| `134126+517` | Release | Call | 135725 | 1 | 0 |
| `134126+638` | Release | Width | vmulss | 1 | 0 |
| `134127+1A8` | Check | Context | 133727 | 2 | 2 |
| `134127+392` | Check | Context | 133727 | 2 | 2 |
| `134290+173` | Release | Call | 134291 | 1 | 0 |
| `134291+36D` | Release | Radius | vmovss | 1 | 0 |
| `134293+277` | Release | Radius | vmovss | 1 | 0 |
| `134294+50` | Release | Radius | vmovss | 1 | 0 |
| `134295+296` | Release | Radius | vmovss | 2 | 1 |
| `134295+408` | Release | Radius | vmovss | 2 | 1 |
| `134295+E99` | Release | Radius | vcomiss | 1 | 0 |
| `134305+78` | Release | Call | 134271 | 1 | 0 |
| `134306+C0` | Release | Call | 134305 | 1 | 0 |
| `134307+28D` | Release | Call | 135710 | 1 | 0 |
| `134307+31F` | Release | Context | 135702 | 3 | 4 |
| `134307+360` | Release | Arc | call | 2 | 1 |
| `134307+4CE` | Release | Context | 135702 | 3 | 3 |
| `134307+4EC` | Release | Arc | call | 2 | 1 |
| `134307+51F` | Release | Call | 135701 | 1 | 0 |
| `134307+5B1` | Release | Context | 135702 | 3 | 4 |
| `134308+1A9` | Release | Width | vmulss | 1 | 0 |
| `134308+F77` | Release | Width | vmulss | 1 | 0 |
| `134308+1069` | Check | Check | vcomiss | 1 | 0 |
| `134309+29` | Dev | Call | 71608 | 1 | 0 |
| `134321+10` | Release | Call | 134307 | 1 | 0 |
| `134497+172` | Check | Check | lea | 4 | 1 |
| `134497+192` | Check | Context | 123859 | 2 | 8 |
| `134497+4A9` | Check | Context | 134499 | 2 | 1 |
| `134497+5A0` | Check | Context | 134499 | 2 | 1 |
| `134499+14E` | Release | Neighbor | mov | 1 | 0 |
| `134503+13D` | Release | Call | 134034 | 1 | 0 |
| `134503+B3B` | Check | Check | vmovss | 1 | 0 |
| `134503+B9C` | Check | Check | lea | 1 | 0 |
| `134503+D1C` | Check | Check | mov | 2 | 1 |
| `134503+DBF` | Check | Call | 134499 | 1 | 0 |
| `134896+A7B` | Release | Call | 134935 | 1 | 0 |
| `134905+99` | Release | Call | 134903 | 1 | 0 |
| `134905+9E` | Check | Check | xor | 3 | 1 |
| `134905+B2` | Release | Call | 134936 | 1 | 0 |
| `134905+B7` | Check | Check | jmp | 20 | 1 |
| `134905+57A` | Check | Call | 134906 | 1 | 0 |
| `134905+70A` | Release | Call | 134935 | 1 | 0 |
| `134909+6C` | Release | Call | 134935 | 1 | 0 |
| `135694+30` | Release | Call | 135705 | 1 | 0 |
| `135701+158` | Probe | Context | 135708 | 2 | 1 |
| `135701+1B5` | Probe | Context | 135709 | 2 | 1 |
| `135701+2B8` | Probe | Context | 135708 | 2 | 1 |
| `135701+314` | Probe | Context | 135709 | 2 | 1 |
| `135702+5AC` | Release | Call | 135707 | 1 | 0 |
| `135725+140` | Release | Width | vmulss | 1 | 0 |
