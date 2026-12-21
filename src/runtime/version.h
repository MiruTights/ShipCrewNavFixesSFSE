#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace CrewVersion
{
// One runtime for SFSE metadata, preflight, library header and file name.
inline constexpr std::array<std::uint32_t, 4> game{1, 16, 244, 0};
inline constexpr char release[] = "0.5.6";

/** @brief Build the database file name for the supported Steam runtime. */
inline std::wstring database()
{
    std::wstring name = L"versionlib";
    for (auto part : game)
        name += L"-" + std::to_wstring(part);
    return name + L".bin";
}
} // namespace CrewVersion
