#pragma once
#include "runtime/runtime-provider.h"
#include <filesystem>
#include <optional>
#include <Windows.h>
namespace CrewRuntime
{
/** @brief Read the startup strategy once. An absent key preserves approved-only loading.
 * @param ini Configuration file alongside the plugin.
 * @return Empty for any explicit value other than 0 or 1.
 */
inline std::optional<Mode> ReadMode(const std::filesystem::path &ini)
{
    wchar_t value[16]{};
    const auto length =
        GetPrivateProfileStringW(L"Compatibility", L"CrossVersionMode", L"0", value, 16, ini.c_str());
    if (length == 1 && value[0] == L'0')
        return Mode::Static;
    if (length == 1 && value[0] == L'1')
        return Mode::Dynamic;
    return {};
}

/** @brief Read only the V5 IDs used by this build before any lazy REL lookup.
 * @param file Database for the actual SFSE runtime.
 * @param version Expected four-part version.
 * @param[out] entries Validated nonzero RVAs, never absolute pointers.
 * @param[out] failedId First missing entry, or zero for a file-level error.
 * @return Null on success or an actionable diagnostic.
 */
const char *ReadLibrary(const std::filesystem::path &file, CrewVersion::Version version, AL::Offsets &entries,
                        unsigned &failedId) noexcept;

/** @brief Resolve, verify and publish the one startup snapshot.
 * @param mode Explicit provider selection.
 * @param game Version obtained from the live SFSE interface.
 * @param[out] stage Last attempted initialization step for the compatibility report.
 * @param ini Absolute INI path for selecting the sibling database.
 */
bool Initialize(Mode mode, CrewVersion::Version game, const std::filesystem::path &ini, const char *&stage);
} // namespace CrewRuntime
