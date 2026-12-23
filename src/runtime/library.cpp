#include "runtime/startup-config.h"
#include <algorithm>
namespace CrewRuntime
{
const char *ReadLibrary(const std::filesystem::path &file, CrewVersion::Version version, AL::Offsets &entries,
                        unsigned &failedId) noexcept
{
    entries = {};
    failedId = 0;
    const auto h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return "missing or unreadable";
    struct File
    {
        HANDLE handle;
        ~File()
        {
            CloseHandle(handle);
        }
    } guard{h};
    DWORD n{};
    LARGE_INTEGER length{};
    std::uint32_t header[24]{};
    if (!GetFileSizeEx(h, &length) || !ReadFile(h, header, sizeof(header), &n, nullptr) || n != sizeof(header))
        return "incomplete header";
    if (header[0] != 5 || header[21] != 8)
        return "expected x64 V5 Address Library";
    if (!std::equal(version.begin(), version.end(), header + 1))
        return "wrong game version";
    if (sizeof(header) + std::uint64_t(header[23]) * 4 > std::uint64_t(length.QuadPart))
        return "truncated database";
    for (size_t i = 0; i < AL::ids.size(); ++i)
    {
        const auto id = AL::ids[i];
        LARGE_INTEGER at{};
        at.QuadPart = sizeof(header) + 4LL * id;
        std::uint32_t rva{};
        if (id >= header[23] || !SetFilePointerEx(h, at, nullptr, FILE_BEGIN) ||
            !ReadFile(h, &rva, sizeof(rva), &n, nullptr) || n != sizeof(rva) || !rva)
        {
            if (!failedId)
                failedId = id;
            continue; // Collect all available entries for CompatibilityProbe.
        }
        entries[i] = rva;
    }
    return failedId ? "missing or unreadable relocation" : nullptr;
}
} // namespace CrewRuntime
