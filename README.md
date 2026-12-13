# Ship Crew Nav Fixes

SFSE plugin for the Windows Steam build of **Starfield 1.16.244.0**. Version 0.3.0 keeps request and verified-route histories per actor, so frequent replanning by other NPCs cannot displace a crew memberвЂ™s route within the 128-actor pool. The plugin is based on navigation changes from CrewPathTrace 0.10.81.

## Install

Install the ZIP in Mod Organizer 2, or copy its `SFSE` directory into Starfield's `Data` directory. Use the matching Starfield Script Extender and Address Library for SFSE Plugins. Disable CrewPathTrace and other plugins that patch the same navigation sites before starting through SFSE. Enter the ship from outside to rebuild the interior mesh. No quest, script, hotkey or actor selection is required.

## Scope

* During ship assembly the plugin joins compatible long and short edges, checks obstacle height and repairs reciprocal links after cuts only if the surviving triangle still points back.
* Supported vertical panels and PackIn objects use collision geometry to derive individual obstacles. The code accepts yaw rotation and preserves gaps between parts.
* During local NPC queries in the player's ship interior, the solver coordinates width limits, corner radii and arc clearance. When smoothing fails it can exclude a rejected portal on a native retry, including on routes across decks.
* A verified route can survive a worse partial recalculation or a related replacement request while the goal, mesh and progress checks hold. The game remains responsible for moving the actor and any native recovery or teleportation.

The NPC filter checks the movement controller and a shared dynamic ship cell. It does not check the crew roster. Interior mesh changes affect every actor using that mesh. When the game rebuilds a mesh, the guard checks the remaining route against two fresh reads of the same mesh. A removed edge behind the actor can be ignored. A changed or unreadable section ahead releases the guard.

During free walks the plugin limits rapid restarts while a full path is still active. It can retain a recent path when a replacement ends on the wrong level and shorten idle waits on steep slopes.

## Configuration

`Mosher_ShipCrewNavFixes.ini` belongs beside the DLL. The navigation option is `MaxMinimumEdgeWidthMeters` under `[Navigation]`. The default is 0.20 m. It caps the minimum edge width used by A* and smoothing on eligible queries. Zero restores vanilla width thresholds while leaving the other fixes enabled. Restart the game after editing.

Under `[Sandbox]`, `WanderHeightMeters=10.0` sets the range above and below the package center for both destination selection and the check that can send actors back. Set it to 0 to keep native height limits. Values above 100 or invalid values also retain native limits.

`DynamicWanderCenter=1` uses the actor position when choosing a free walk. Set it to 0 for the standard center. The experiment leaves the package marker, vertical limits and furniture targets in place. These two options apply to `SQ_CrewOnShipLanded` and `SQ_Followers_Sandbox_OnShipAlways` in the player's ship. They do not guarantee an even distribution across decks.

`ExtendWanderOnProgress=1` allows up to 20 seconds of restart protection during an active walk while the NPC advances. Set it to 0 for the original four-second window.

`AvoidWanderSlopeDestinations=1` filters free-walk endpoints on slopes of at least `WanderSlopeDegrees=30` degrees from horizontal. Valid angles are 1 through 90. Routes may still cross stairs.

Under `[Routes]`, `ProtectPartialDeckProgress=1` permits the guard to keep an advancing partial path toward the destination deck when a replacement would end on another deck or lose substantial progress near the landing. Set it to 0 to disable partial-path retention. Full paths remain protected.

## Build

Use Windows x64, Xmake 3.1.2, Visual Studio 2026 with MSVC 14.44 (C++23) and the Windows SDK. The build uses [CommonLibSF](https://github.com/libxse/commonlibsf) with its recursive dependencies. The tested revision is pinned below.

```powershell
git clone https://github.com/libxse/commonlibsf.git lib/commonlibsf
git -C lib/commonlibsf checkout e1096784d5cb3263953f6e2ceeed1f12c2a14ebc
git -C lib/commonlibsf submodule update --init --recursive
.\build.ps1
```

Alternatively set `COMMONLIBSF_ROOT` and `XMAKE_EXE` to existing local installations. The optional ignored `build.local.ps1` can set those environment variables. Xmake may fetch dependencies on the first build. The packaging step writes the DLL, INI and a mod manager ZIP under `dist`. The public source tree contains no game or SDK binaries.

Run `.\test.ps1` in an x64 Visual Studio developer shell. These tests operate on synthetic inputs and recorded positions. In-game verification is still needed for native hooks. Test travel in both directions through a narrow doorway, a stair and a long route across decks, then observe idle crew with no active command.
