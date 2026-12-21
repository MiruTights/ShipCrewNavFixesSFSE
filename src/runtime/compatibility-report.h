#pragma once
#include "runtime/startup-config.h"
#include "runtime/load-error.h"
#include <fstream>
#include <iomanip>
#include <chrono>

namespace CrewRuntime
{
/** @brief Short-lived startup report. Never open a file for normal static loads. */
struct CompatibilityReport
{
    bool enabled{}, resolved{}, success{};
    CrewVersion::Version game{};
    unsigned sfse{};
    const char *stage = "database and resolution";
    const std::string &warnings;
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

    /** @brief Write relative addresses only. Missing matches are classified before optional groups are skipped.
     * @param dir Directory for this diagnostic run.
     * @return False on any file error. Reporting never changes the load outcome.
     */
    bool write(const std::filesystem::path &dir) const noexcept
    {
        try
        {
            std::filesystem::create_directories(dir);
            std::ofstream out(dir / L"Mosher_ShipCrewNavFixes_Compatibility.log", std::ios::trunc);
            if (!out)
                return false;
            out << "[Environment]\nPluginVersion=" << CrewVersion::release << "\nGameVersion=" << game[0] << '.'
                << game[1] << '.' << game[2] << '.' << game[3] << "\nSFSEVersion=" << (sfse >> 24) << '.'
                << ((sfse >> 16) & 255) << '.' << ((sfse >> 4) & 4095)
                << "\nCrossVersionMode=1\nDatabase=" << std::filesystem::path(CrewVersion::database(game)).string()
                << "\nBuild="
#ifdef CREW_PROBE
                << "ReleaseProbe"
#elif defined(CREW_DEV)
                << "Dev"
#else
                << "Release"
#endif
                << "\n[Initialization]\nStatus=" << (success ? "SUCCESS" : "FAILED") << "\nStage=" << stage
                << "\nElapsedMs="
                << std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()
                << "\nWarnings=" << warnings << "\n";
            if (!success)
                out << "Error=" << LoadError::lastFailure << "\n";
            if (resolved)
            {
                size_t found = 0, ambiguous = 0;
                for (auto &m : AL::registry)
                {
                    found += m.rva != 0;
                    ambiguous += m.candidates > 1;
                }
                out << "[Resolution]\nTotal=" << AL::count << "\nResolved=" << found
                    << "\nMissing=" << AL::count - found - ambiguous << "\nAmbiguous=" << ambiguous
                    << "\n[Layout]\nOtherNativeStructures=Unverified\n";
#define CREW_ENTRY(...)
#define CREW_SITE(...)
#define CREW_LAYOUT(name, field, expected) out << #name << "=" << AL::runtime.layout.field << " Validated\n";
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
                out << "[Library]\nID RVA\n";
                for (size_t i = 0; i < AL::ids.size(); ++i)
                    out << AL::ids[i] << " 0x" << std::hex << AL::offsets[i] << std::dec << '\n';
                out << "[Sites]\nName Group ID ParentRVA Delta RVA TargetID ActualTargetRVA Matches Result\n";
                auto row = [&](AL::Key key, const char *group, AL::Location loc, unsigned target) {
                    auto i = static_cast<unsigned>(key);
                    auto &m = AL::registry[i];
                    auto parent = AL::offsets[loc.slot];
                    out << AL::labels[i] << ' ' << group << ' ' << AL::ids[loc.slot] << " 0x" << std::hex << parent
                        << " 0x" << (m.rva ? m.rva - parent : 0) << " 0x" << m.rva << std::dec << ' ' << target
                        << " 0x" << std::hex << (m.rva ? m.actualTarget : 0) << std::dec << ' ' << m.candidates
                        << ' '
                        << (m.rva              ? "Validated"
                            : m.candidates > 1 ? "Ambiguous"
                                               : "Unavailable")
                        << '\n';
                };
#define SITE(name, parent, target, before, window, edges, group)                                                  \
    row(AL::Key::name, #group, AL::Sites::name, target);
#include "site-catalog.inc"
#undef SITE
            }
            out.close();
            return bool(out);
        }
        catch (...)
        {
            return false;
        }
    }
    /** @brief Flush on success and early returns, with a temporary directory fallback. */
    ~CompatibilityReport() noexcept
    {
#ifndef CREW_OFFLINE_TEST
        if (!enabled)
            return;
        try
        {
            wchar_t path[MAX_PATH]{};
            if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, path)) &&
                write(std::filesystem::path(path) / L"My Games/Starfield/SFSE/Logs"))
                return;
            if (!write(std::filesystem::temp_directory_path()))
                LoadError::warning("Cannot write compatibility report.", false);
        }
        catch (...)
        {
        }
#endif
    }
};
} // namespace CrewRuntime
