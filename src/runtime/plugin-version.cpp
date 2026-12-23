#include <SFSE/SFSE.h>
#include "runtime/version.h"

namespace CrewVersion
{
inline constexpr REL::Version runtime(game[0], game[1], game[2], game[3]);
}

// Do not advertise a newer layout when CommonLib changes RUNTIME_LATEST.
SFSE_PLUGIN_VERSION = []() noexcept {
    SFSE::PluginVersionData v{};
    v.PluginVersion({0, 6, CREW_BUILD_PATCH, 4});
    v.PluginName("Mosher_ShipCrewNavFixes");
    v.AuthorName("Mosher");
    // Metadata is inspected before the INI. Both strategies require the V2 library.
    v.UsesSigScanning(true);
    v.UsesAddressLibrary(true);
    v.HasNoStructUse(false);
    v.IsLayoutDependent(true);
    v.CompatibleVersions({CrewVersion::runtime});
    v.MinimumRequiredXSEVersion({0, 0, 0, 0});
    return v;
}();
