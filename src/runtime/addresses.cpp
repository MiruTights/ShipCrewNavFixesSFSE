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
bool Initialize(Mode mode, CrewVersion::Version game, const std::filesystem::path &ini, const char *&stage)
{
    stage = "profile selection";
    if (mode == Mode::Static && !Approved(game))
        return LoadError::fail("No approved static profile for Starfield %u.%u.%u.%u. CrossVersionMode=0.",
                               game[0], game[1], game[2], game[3]);
    stage = "Address Library preflight";
    const auto db = CrewVersion::database(game);
    AL::Offsets entries{};
    unsigned failed{};
    if (auto why = ReadLibrary(ini.parent_path() / db, game, entries, failed))
        return LoadError::fail("Address Library %ls: %s (ID %u). Install the matching V5 database.", db.c_str(),
                               why, failed);
    stage = "PE entry validation";
    auto base = reinterpret_cast<const std::uint8_t *>(GetModuleHandleW(nullptr));
    if (!base)
        return LoadError::fail("Cannot locate game image.");
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    Environment env{game, base, nt->OptionalHeader.SizeOfImage, entries};
    if (auto why = ValidateEntries(env))
        return LoadError::fail("Relocation failed PE validation: %s", why);
    stage = "instruction and layout resolution";
    auto provider = Create(mode, env);
    if (!provider || !provider->Initialize())
        return LoadError::fail("Runtime provider rejected the executable or mesh layout.");
    stage = "snapshot validation";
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
