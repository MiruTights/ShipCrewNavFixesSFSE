# Ship Crew Navigation Fixes 0.6.1

## Route protection

A crew member could leave the intended deck after the game replaced a complete route
with a partial one. The plugin now tracks a verified copy of the current movement
request even when the controller replaces the original. Small adjustments to the
starting position are allowed briefly while the request is pending.

Before keeping a route, the plugin checks the current task, destination, controller
and remaining path. Ambiguous or stale requests cannot establish a new binding.

## Updating

Install the Release archive and enable only one build. All changes use the existing
`[Navigation]` setting `ProtectRoutes=1`. No new gameplay settings are required.
The Release build omits the route recorder and experimental switches.

The approved runtime remains Starfield 1.16.244.0. Use matching SFSE and Address
Library files. The full in-game regression used the Release build of 0.6.1-alpha.4
in static mode. The stable build keeps its navigation code unchanged.
