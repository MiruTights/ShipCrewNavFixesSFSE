# Ship Crew Navigation Fixes 0.6.0

- Repaired glass floors now appear in the game's spatial index. Crew can target points directly on supported glass panels.
- Crew can keep a verified route when an AI package changes procedure while the destination stays the same. ProtectRoutes controls this behavior.
- Added startup checks for engine addresses and selected data layouts.
- Added CrossVersionMode. Leave it at 0 for the supported Steam runtime 1.16.244.0. Mode 1 is experimental and does not establish support for other game versions.

Install the new INI and reapply any custom settings. Disable other builds of this plugin before starting the game through SFSE.
