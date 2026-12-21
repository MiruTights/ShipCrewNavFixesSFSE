#pragma once
#include "runtime/version.h"
#include <Windows.h>
#include <ShlObj.h>
#include <cstdio>
#include <algorithm>
#include <filesystem>
#include <cstdint>
#pragma comment(lib, "Shell32.lib")

namespace LoadError
{
/** @brief Fixed startup diagnostic copied into the dynamic report on failure. */
inline char lastFailure[1024]{};
/** @brief Write the latest failure once. Never truncate a previous report on successful loads.
 * @param dir Destination directory for the report.
 * @param message Formatted startup report.
 * @param partial True for a successful load with reduced functionality.
 */
inline bool write(const std::filesystem::path &dir, const char *message, bool partial = false) noexcept
{
    try
    {
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec)
            return false;
        SYSTEMTIME now{};
        GetLocalTime(&now);
        char text[1536]{};
        auto n = std::snprintf(text, sizeof(text),
                               "%04u-%02u-%02u %02u:%02u:%02u  Mosher_ShipCrewNavFixes %s [%s]\r\n%s\r\n",
                               unsigned(now.wYear), unsigned(now.wMonth), unsigned(now.wDay), unsigned(now.wHour),
                               unsigned(now.wMinute), unsigned(now.wSecond),
#ifdef CREW_DEV
                               "Dev",
#elif defined(CREW_PROBE)
                               "ReleaseProbe",
#else
                               CrewVersion::release,
#endif
                               partial ? "loaded with warnings" : "load failed", message);
        if (n <= 0 || size_t(n) >= sizeof(text))
            return false;
        auto file =
            CreateFileW((dir / (partial ? L"Mosher_ShipCrewNavFixes-load-warning.log"
                                        : L"Mosher_ShipCrewNavFixes-load-error.log"))
                            .c_str(),
                        GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        DWORD written{};
        const bool ok = WriteFile(file, text, DWORD(n), &written, nullptr) && written == DWORD(n);
        CloseHandle(file);
        return ok;
    }
    catch (...)
    {
        return false;
    }
}

/** @brief Write a single report to Documents or the temporary directory.
 * @param message Text to record.
 * @param partial Whether the plugin still loaded.
 */
inline void report(const char *message, bool partial) noexcept
{
#ifdef CREW_OFFLINE_TEST
    // A simulated conflict must never overwrite the player's SFSE reports.
    std::fprintf(stderr, "%s: %s\n", partial ? "Warning" : "Error", message);
    return;
#endif
    try
    {
        wchar_t path[MAX_PATH]{};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, path)) &&
            write(std::filesystem::path(path) / L"My Games/Starfield/SFSE/Logs", message, partial))
            return;
        const DWORD n = GetTempPathW(MAX_PATH, path);
        if (n && n < MAX_PATH)
            write(path, message, partial);
    }
    catch (...)
    {
    }
    return;
}

/** @brief Report reduced functionality once after successful publication.
 * @param features Skipped optional features.
 * @param protection Whether page protection restoration failed.
 */
inline void warning(const char *features, bool protection) noexcept
{
    char text[1200]{};
    std::snprintf(text, sizeof(text), "%s%s",
                  protection ? "Page protection restoration failed. Restart the game.\r\n" : "", features);
    report(text, true);
}

/** @brief Report a fatal initialization check and propagate failure to SFSE.
 * @param format Short description with optional printf fields.
 * @param args Field values for this failure.
 */
template <class... Args> bool fail(const char *format, Args... args) noexcept
{
    char message[1024]{};
    std::snprintf(message, sizeof(message), format, args...);
    std::snprintf(lastFailure, sizeof(lastFailure), "%s", message);
    report(message, false);
    return false;
}

} // namespace LoadError
