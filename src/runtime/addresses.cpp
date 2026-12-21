// Validate each relocation against the loaded image before any hook can use the address table.
#include "SFSE/SFSE.h"
#include "runtime/addresses.h"
#include <REL/ID.h>
#include <Windows.h>
#include "runtime/load-error.h"
namespace AL
{
/** @brief Resolve Address Library IDs and reject offsets outside the loaded game image. */
bool initialize() noexcept
{
    auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base)
        return LoadError::fail("Cannot locate the game image (Win32 %lu).", GetLastError());
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    for (size_t i = 0; i < ids.size(); ++i)
    {
        auto rva = REL::ID(ids[i]).offset();
        if (!rva || rva >= nt->OptionalHeader.SizeOfImage)
            return LoadError::fail("Invalid Address Library ID %u, RVA 0x%llX.", ids[i],
                                   static_cast<unsigned long long>(rva));
        offsets[i] = rva;
    }
    try
    {
        if (resolve(reinterpret_cast<const std::uint8_t *>(base), nt->OptionalHeader.SizeOfImage, registry))
            return true;
    }
    catch (...)
    {
        return LoadError::fail("Runtime site resolution failed during decoding.");
    }
    return LoadError::fail("Invalid executable layout or overlapping runtime sites.");
}
} // namespace AL
