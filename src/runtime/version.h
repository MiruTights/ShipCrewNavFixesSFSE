#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace CrewVersion
{
using Version = std::array<std::uint32_t, 4>;
inline constexpr Version game{1, 16, 244, 0};
inline constexpr char release[] = "0.6.1-alpha.4";

/** @brief Select the V5 database for the actual game.
 * @param version Runtime tuple supplied by SFSE.
 */
inline std::wstring database(Version version)
{
    std::wstring name = L"versionlib";
    for (auto part : version)
        name += L"-" + std::to_wstring(part);
    return name + L".bin";
}
} // namespace CrewVersion
