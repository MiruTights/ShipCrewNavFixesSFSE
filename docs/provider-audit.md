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

## Startup contract

The factory selects one provider before allocating the trampoline. A missing INI key selects mode 0. Invalid values stop initialization. Mode 0 requires a registered profile, exact library entries and validated instruction windows. Mode 1 always decodes the live image using the matching library. The installer rejects a missing required site and can skip an optional group with a warning. A failed lookup never selects another provider.

The X-macro catalog in src/runtime/runtime-fields.inc drives pure virtual getters, snapshot population and report names. Add each new entry to the catalog and implement the getter in every provider. Keep the concrete-class assertions. The startup provider and decoder can be destroyed after population. Hook preparation and gameplay use the same snapshot.

Both providers check four mesh fields against native instructions in ID 133990. They cover vertices, triangle count, triangles and the spatial grid. Other native layouts remain unverified on other builds. A successful compatibility report describes startup only.

## Adding and testing a profile

1. Verify the executable, V5 library, native structures and calling conventions. Use a separate concrete provider and register its exact four-part version in Approved and Create. Preserve the 244 fixture for regression tests.
2. Run test.ps1 and tests/runtime/compare.ps1 from a VS x64 developer shell. Compare the two providers on the same image and offsets export.
3. Build the crew-dry-run target with the release configuration. Pass the game executable, V5 file or offsets export, scenario and mode (static or dynamic). Run clean, conflict, optional, layout, trampoline and report. The harness stages the hooks in a private image without committing patches.
4. Use ReleaseProbe on the same save in both modes with a full restart. Board from outside, target the glass center, check the corner in both directions and repeat the ascent and descent. Retain the first descent separately because the baseline sometimes fails it. Check sfse.log and the mode 1 report before comparing navigation.
