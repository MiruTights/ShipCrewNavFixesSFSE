#include "runtime/runtime-provider.h"
#include <Windows.h>
#include <cstring>
namespace CrewRuntime
{
namespace
{
enum class Section
{
    Code,
    ReadOnly,
    Writable
};
/** @brief Find a readable PE section with the requested protection and sufficient bytes.
 * @param env Mapped executable.
 * @param rva Relative address.
 * @param length Contiguous bytes required.
 * @param kind Expected code or data section.
 */
bool contains(const Environment &env, size_t rva, size_t length, Section kind) noexcept
{
    if (!env.base || !rva || !length || rva >= env.size || length > env.size - rva ||
        env.size < sizeof(IMAGE_DOS_HEADER))
        return false;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(env.base);
    size_t off = dos->e_lfanew;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || off >= env.size || sizeof(IMAGE_NT_HEADERS64) > env.size - off)
        return false;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64 *>(env.base + off);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->FileHeader.SizeOfOptionalHeader != sizeof(IMAGE_OPTIONAL_HEADER64) ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC || nt->OptionalHeader.SizeOfImage != env.size ||
        nt->FileHeader.NumberOfSections > (env.size - off - sizeof(*nt)) / sizeof(IMAGE_SECTION_HEADER))
        return false;
    auto section = reinterpret_cast<const IMAGE_SECTION_HEADER *>(nt + 1);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++section)
    {
        if (rva < section->VirtualAddress || rva - section->VirtualAddress + length > section->Misc.VirtualSize)
            continue;
        const auto flags = section->Characteristics;
        return (flags & IMAGE_SCN_MEM_READ) && bool(flags & IMAGE_SCN_MEM_EXECUTE) == (kind == Section::Code) &&
               bool(flags & IMAGE_SCN_MEM_WRITE) == (kind == Section::Writable);
    }
    return false;
}
} // namespace
const char *ValidateEntries(const Environment &env) noexcept
{
#define CREW_ENTRY(name, id, section)                                                                             \
    if (!contains(env, env.entries[AL::at<id>.slot], 1, Section::section))                                        \
        return #name;
#define CREW_SITE(...)
#define CREW_LAYOUT(...)
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
    return nullptr;
}

const char *Populate(const IRuntimeProvider &provider, const Environment &env,
                     AL::RuntimeAddresses &result) noexcept
{
    result = {};
#define CREW_ENTRY(name, id, section) result.entries[AL::at<id>.slot] = provider.Get##name();
#define CREW_SITE(name, parent, target, role)                                                                     \
    result.sites[static_cast<unsigned>(AL::Key::name)] = provider.Get##name();
#define CREW_LAYOUT(name, field, expected) result.layout.field = provider.GetOffset##name();
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
    // Keep a missing site at zero until the owning install group decides whether it is optional.
#define CREW_ENTRY(name, id, section)                                                                             \
    if (!result.entries[AL::at<id>.slot] || result.entries[AL::at<id>.slot] != env.entries[AL::at<id>.slot])      \
        return #name;
#define CREW_SITE(...)
#define CREW_LAYOUT(name, field, expected)                                                                        \
    if (result.layout.field != expected)                                                                          \
        return #name;
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
    for (size_t i = 0; i < AL::count; ++i)
    {
        const auto &m = result.sites[i];
        if (!m.rva)
            continue;
        if (m.candidates != 1 || m.size > m.bytes.size() || !contains(env, m.rva, m.size, Section::Code) ||
            std::memcmp(env.base + m.rva, m.bytes.data(), m.size))
            return AL::labels[i];
        for (size_t j = 0; j < i; ++j)
            if (m.rva == result.sites[j].rva)
                return AL::labels[i];
    }
    return nullptr;
}
} // namespace CrewRuntime
