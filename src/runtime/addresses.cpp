// Validate each relocation against the loaded image before any hook can use the address table.
#include "SFSE/SFSE.h"
#include "runtime/addresses.h"
#include <REL/ID.h>
#include <Windows.h>
namespace AL
{
/** @brief Resolve Address Library IDs and reject offsets outside the loaded game image. */
bool initialize() noexcept
{
    auto base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (!base)
        return false;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(base);
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(base + dos->e_lfanew);
    for (size_t i = 0; i < ids.size(); ++i)
    {
        auto rva = REL::ID(ids[i]).offset();
        if (!rva || rva >= nt->OptionalHeader.SizeOfImage)
            return false;
        offsets[i] = rva;
    }
    return true;
}
} // namespace AL
