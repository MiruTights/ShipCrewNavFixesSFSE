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

    /** @brief Keep profile assumptions distinct from observations and installation decisions.
     * @param out Destination for aggregate coverage and per-source evidence.
     */
    void writeCoverage(std::ostream &out) const
    {
        auto audit = CrewABI::summarize(AL::runtime.findings);
        size_t profile = 0, multi = 0, single = 0, missing = 0, rejected = 0;
        for (unsigned i = 0; i < CrewABI::count; ++i)
        {
            auto &item = audit[i];
            std::string_view state = item.status(CrewABI::fields[i].expected);
            if (state == "ProfileOnly")
                ++profile;
            else if (state == "DynamicVerified")
                ++multi;
            else if (state == "OperandMatched")
                ++single;
            else if (state == "Rejected")
                ++rejected;
            else
                ++missing;
        }
        out << "[StructureCoverage]\nTotal=" << CrewABI::count << "\nDynamicVerified=" << multi
            << "\nOperandMatched=" << single << "\nProfileOnly=" << profile << "\nUnverified=" << missing
            << "\nRejected=" << rejected << "\n[MemorySafety]\nNativeExtents=Unverified\nOwnership=Unverified\n";
        // A field access proves a minimum extent, never the complete native allocation size.
        auto extent = [&](const char *label, CrewABI::Key key, unsigned capacity) {
            auto &sample = audit[static_cast<unsigned>(key)];
            out << label << "Capacity=" << capacity << "\n" << label << "ObservedMinimum=";
            if (sample.matched == 1 && !sample.ambiguous)
                out << sample.value + 4;
            else
                out << "Unknown";
            out << '\n';
        };
        extent("SearchController", CrewABI::Key::OffsetSearchControllerLastObservedFloat,
               CrewABI::profile.SizeSearchController);
        extent("SmoothingContext", CrewABI::Key::OffsetSmoothingLastObservedWord,
               CrewABI::profile.SizeSmoothingContext);
        extent("ArcDescriptor", CrewABI::Key::OffsetArcDescriptorRadius, CrewABI::profile.SizeArcDescriptor);
        out << "[GroupChecks]\n";
        for (std::string_view group :
             {"Mesh", "Search", "Routes", "Smoothing", "Physics", "Recovery", "Runtime", "Sandbox", "Requests"})
        {
            unsigned total = 0, checked = 0, errors = 0;
            for (unsigned i = 0; i < CrewABI::count; ++i)
            {
                const auto &f = CrewABI::fields[i];
                if (f.group != group)
                    continue;
                ++total;
                const auto &a = audit[i];
                if (!a.rules)
                    continue;
                if (a.conflict || a.matched != a.rules || a.value != f.expected)
                    ++errors;
                else
                    ++checked;
            }
            if (total)
                out << group << "=" << checked << "/" << total << " verified, " << errors << " failed\n";
        }
        out << "[Fields]\nKind Name Group Expected Observed Sources Status\n";
        for (unsigned i = 0; i < CrewABI::count; ++i)
        {
            auto &item = audit[i];
            auto &f = CrewABI::fields[i];
            out << f.kind << ' ' << f.name << ' ' << f.group << ' ' << f.expected << ' ';
            if (item.conflict || !item.matched)
                out << "-";
            else
                out << item.value;
            out << ' ' << item.matched << '/' << item.rules << ' ' << item.status(f.expected) << '\n';
        }
        out << "[Witnesses]\nID Field Matches Value\n";
        for (auto &f : AL::runtime.findings)
            if (f.id)
                out << f.id << ' ' << CrewABI::fields[static_cast<unsigned>(f.key)].name << ' ' << f.matches << ' '
                    << (f.matches == 1 ? std::to_string(f.value) : "-") << '\n';
    }

    /** @brief Write relative addresses only. Missing matches are classified before optional groups are skipped.
     * @param dir Directory for this diagnostic run.
     * @return False on any file error. Reporting never changes the load outcome.
     */
    bool write(const std::filesystem::path &dir) const noexcept
    {
        try
        {
            std::filesystem::create_directories(dir);
#ifdef CREW_COMPAT
            constexpr auto file = L"Mosher_ShipCrewNavFixes_CompatibilityProbe.log";
#else
            constexpr auto file = L"Mosher_ShipCrewNavFixes_Compatibility.log";
#endif
            std::ofstream out(dir / file, std::ios::trunc);
            if (!out)
                return false;
            out << "[Environment]\nPluginVersion=" << CrewVersion::release << "\nGameVersion=" << game[0] << '.'
                << game[1] << '.' << game[2] << '.' << game[3] << "\nSFSEVersion=" << (sfse >> 24) << '.'
                << ((sfse >> 16) & 255) << '.' << ((sfse >> 4) & 4095)
                << "\nCrossVersionMode=1\nDatabase=" << std::filesystem::path(CrewVersion::database(game)).string()
                << "\nBuild="
#ifdef CREW_COMPAT
                << "CompatibilityProbe\nHooks=NotInstalled\nGameplayCompatibility=NotCertified"
#elif defined(CREW_PROBE)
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
#ifdef CREW_COMPAT
            out << "ScanOutcome=" << (success ? "AllChecksMatched" : "Incomplete") << '\n';
#endif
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
#define CREW_LAYOUT(name, field, expected)                                                                        \
    out << #name << "=" << AL::runtime.layout.field                                                               \
        << (AL::runtime.layout.field == expected ? " Validated\n" : " Unverified\n");
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
                writeCoverage(out);
                out << "[Relocations]\nRequired=" << AL::ids.size()
                    << "\nUnavailable=" << std::count(AL::offsets.begin(), AL::offsets.end(), 0) << "\n";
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
// Offline comparisons write only to their explicit test directory.
#ifndef CREW_OFFLINE_TEST
        if (!enabled)
            return;
        try
        {
            wchar_t path[MAX_PATH]{};
            if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, path)) &&
                write(std::filesystem::path(path) / L"My Games/Starfield/SFSE/Logs"))
                return;
#ifdef CREW_COMPAT
            (void)write(std::filesystem::temp_directory_path());
#else
            if (!write(std::filesystem::temp_directory_path()))
                LoadError::warning("Cannot write compatibility report.", false);
#endif
        }
        catch (...)
        {
        }
#endif
    }
};
} // namespace CrewRuntime
