// Read-only SFSE entry point. No gameplay translation units, trampoline, INI or REL lookup.
#include <SFSE/SFSE.h>
#include "runtime/compatibility-report.h"
#include "runtime/inspection.h"

namespace
{
AL::RuntimeAddresses observed{};
}

const AL::RuntimeAddresses &AL::snapshot() noexcept
{
    return observed;
}

SFSE_PLUGIN_VERSION = []() noexcept {
    SFSE::PluginVersionData v{};
    v.PluginVersion({0, 6, CREW_BUILD_PATCH, 3});
    v.PluginName("Mosher_ShipCrewNavFixes_CompatibilityProbe");
    v.AuthorName("Mosher");
    // Only PE data and the public SFSE load interface are read. No engine objects are accessed.
    v.HasNoStructUse(true);
    v.UsesSigScanning(true);
    // Open the V5 file ourselves so even database errors can be reported.
    v.UsesAddressLibrary(false);
    return v;
}();

/** @brief Inspect the host once. A completed scan is not authorization to install gameplay hooks.
 * @param sfse Borrowed interface with the running game's version.
 */
SFSE_PLUGIN_LOAD(const SFSE::LoadInterface *sfse)
{
    if (!sfse)
        return false;
    const auto v = sfse->RuntimeVersion();
    const CrewVersion::Version game{v[0], v[1], v[2], v[3]};
    std::string warnings;
    CrewRuntime::CompatibilityReport report{true, false, false, game, sfse->SFSEVersion(), "database", warnings};
    try
    {
        HMODULE self{};
        wchar_t path[32768]{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                reinterpret_cast<LPCWSTR>(&observed), &self))
            return false;
        const auto n = GetModuleFileNameW(self, path, 32768);
        if (!n || n >= 32768)
            return false;
        const auto db = std::filesystem::path(path).parent_path() / CrewVersion::database(game);
        AL::Offsets entries{};
        unsigned missing{};
        if (auto error = CrewRuntime::ReadLibrary(db, game, entries, missing))
        {
            warnings = error;
            if (!missing)
            {
                std::snprintf(LoadError::lastFailure, sizeof(LoadError::lastFailure), "%s", error);
                return true;
            }
        }
        report.stage = "image inspection";
        const auto base = reinterpret_cast<const uint8_t *>(GetModuleHandleW(nullptr));
        if (!base)
            return false;
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
        report.success = CrewRuntime::Inspect({game, base, nt->OptionalHeader.SizeOfImage, entries}, observed);
        report.resolved = true;
        if (!report.success)
            std::snprintf(LoadError::lastFailure, sizeof(LoadError::lastFailure),
                          "See unavailable IDs, sites and field evidence below.");
        report.stage = "complete";
        return true;
    }
    catch (...)
    {
        std::snprintf(LoadError::lastFailure, sizeof(LoadError::lastFailure), "Inspection interrupted.");
        return false;
    }
}
