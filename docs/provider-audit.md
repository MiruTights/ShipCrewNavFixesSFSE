# 0.6.0 compatibility audit

Baseline: experimental/v0.5.7 (fd4d070), main 6df37f3. The baseline has a known intermittent failure to smooth a descent. Keep navigation algorithms constant during compatibility testing.

## Loader boundary

[SFSE PluginManager](https://github.com/ianpatt/sfse/blob/master/sfse/PluginManager.cpp#L470) checks metadata before plugin code. The current loader recognizes Address Library V2 and the 1.14.70 structure family together. An explicit compatibility block, breaking layout change or absent database can still stop the load before any plugin report. The [API contract](https://github.com/ianpatt/sfse/blob/master/sfse/PluginAPI.h#L172) does not permit claiming NoStructs for this plugin. Keep the real layout flag. A loader admitting a DLL is independent of the static profile allowlist.

The installed CommonLibSF Interfaces.h maps UsesAddressLibrary to V2 and IsLayoutDependent to the 1.14.70 flag. IDDB.cpp chooses versionlib from the executable version and can invoke REX::FAIL on a missing V5 entry. Read and validate the V5 table before resolving. Prefer an explicit error on unsupported formats. SFSE::Init with hooks and logging off initializes the trampoline separately.

## Inventory

* All 93 explicit parent/displacement pairs in main are covered by tests/runtime/baseline.tsv. The other seven rows are RecoveryEarly, RecoveryLate, WarpDecision, GrowLayout, AllocatorJump, IndexRange and IndexBounds.
* The combined catalog contains 63 release writes, 3 Dev and 4 probe observations, and 30 dependent checks. Roles identify consumers. Existing preparation groups decide which are required for each feature.
* 116 library entries plus CommonLibSF PlayerCharacter::Singleton (922868) and TESObjectREFR::GetSpaceship (119881) match the exported offsets and V5 files for both 1.16.236 and 1.16.244. 93 executable, 22 read-only data and three writable data entries on 244. The 236 executable has not been inspected. Do not register a static profile from an offsets list alone.
* Fixed register, stack, instruction width and branch assumptions remain in trampoline emitters. Check the site context, expected callees, continuation bytes and patch batch before publication. Do not dynamically rewrite layouts based on a single operand.
* The mesh view, embedded arrays, spatial buckets, actor, movement request, Havok bodies, Sandbox and warp state each have layout dependencies. The source audit found 483 literal hexadecimal additions (including native fields, instruction offsets and private buffers). These are not 483 independently proven fields. Only explicitly validated layout witnesses may be reported as such. Unknown builds cannot be certified by a successful scan.
