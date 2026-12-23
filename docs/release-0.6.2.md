# Ship Crew Navigation Fixes 0.6.2

## Changes

- Ship mesh repairs now require verified ship interior sources. Conflicting cells or a lack of confirmed ownership leave the native mesh untouched. The plugin checks ownership again before finalization.
- Wall geometry is collected without altering the original obstacle list. Both sides of each doorway are applied together during verified ship finalization.
- The obstacle cache now retires old entries incrementally. Crew sandbox checks revalidate the current interior after boarding or leaving a ship.

This release does not repair outpost navigation. The public INI keeps the same settings as 0.6.1. Scope overrides remain available in diagnostic builds only.

## Installation

Install the Release ZIP with a mod manager or extract its SFSE folder into Data. Enable only one build. Restart through SFSE and board the ship from outside. Existing 0.6.1 settings can be retained.

Steam 1.16.244.0 remains the approved runtime. Use matching SFSE and V5 Address Library files. CrossVersionMode remains experimental and defaults to 0.

## Distribution

The archive contains the DLL, INI and a combined license file under SFSE/Plugins. The [source repository](https://github.com/MiruTights/ShipCrewNavFixesSFSE) includes the build instructions. Distribute the matching source revision alongside the release or provide a direct link to it on the download page.
