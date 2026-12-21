#include "runtime/startup-config.h"
#include "runtime/load-error.h"
#include <algorithm>
namespace
{
#ifndef CREW_OFFLINE_TEST
// Only Initialize can populate this storage. Gameplay receives const references.
constinit AL::RuntimeAddresses published{};
#endif
} // namespace
#ifndef CREW_OFFLINE_TEST
const AL::RuntimeAddresses &AL::snapshot() noexcept
{
    return published;
}
#endif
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
            failedId = id;
            return "missing or unreadable relocation";
        }
        entries[i] = rva;
    }
    return nullptr;
}
bool Initialize(Mode mode, CrewVersion::Version game, const std::filesystem::path &ini)
{
    if (mode == Mode::Static && !Approved(game))
        return LoadError::fail("No approved static profile for Starfield %u.%u.%u.%u. CrossVersionMode=0.",
                               game[0], game[1], game[2], game[3]);
    const auto db = CrewVersion::database(game);
    AL::Offsets entries{};
    unsigned failed{};
    if (auto why = ReadLibrary(ini.parent_path() / db, game, entries, failed))
        return LoadError::fail("Address Library %ls: %s (ID %u). Install the matching V5 database.", db.c_str(),
                               why, failed);
    auto base = reinterpret_cast<const std::uint8_t *>(GetModuleHandleW(nullptr));
    if (!base)
        return LoadError::fail("Cannot locate game image.");
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    Environment env{game, base, nt->OptionalHeader.SizeOfImage, entries};
    if (auto why = ValidateEntries(env))
        return LoadError::fail("Relocation failed PE validation: %s", why);
    auto provider = Create(mode, env);
    if (!provider || !provider->Initialize())
        return LoadError::fail("Runtime provider rejected the executable or mesh layout.");
    AL::RuntimeAddresses result{};
    if (auto why = Populate(*provider, env, result))
        return LoadError::fail("Runtime contract failed: %s", why);
#ifdef CREW_OFFLINE_TEST
    AL::fixture = result;
#else
    published = result;
#endif
    return true;
}
} // namespace CrewRuntime
