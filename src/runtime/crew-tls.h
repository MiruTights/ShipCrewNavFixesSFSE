#pragma once
#include <cstdint>
#include <cstring>
#include <vector>

namespace CrewTls
{
// Windows x64 TEB fields. The native test verifies both offsets against the Windows SDK.
inline constexpr unsigned fixedCount = 64;
inline constexpr std::uint32_t slots = 0x1480, expansion = 0x1780;
using Bytes = std::vector<std::uint8_t>;

/** @brief Load this thread's slot into RAX. A thread without an expansion array has no override.
 * @param code Output for a caller that has already saved RAX and any live flags.
 * @param slot Index reserved by TlsAlloc for the lifetime of the hooks.
 */
inline void load(Bytes &code, unsigned slot)
{
    auto append = [&](std::uint32_t value) {
        const auto *p = reinterpret_cast<const std::uint8_t *>(&value);
        code.insert(code.end(), p, p + sizeof(value));
    };
    code.insert(code.end(), {0x65, 0x48, 0x8b, 0x04, 0x25});
    if (slot < fixedCount)
    {
        append(slots + slot * 8);
        return;
    }
    append(expansion);
    // test rax,rax / jz +7 / mov rax,[rax+disp32]. Null already means inactive.
    code.insert(code.end(), {0x48, 0x85, 0xc0, 0x74, 7, 0x48, 0x8b, 0x80});
    append((slot - fixedCount) * 8);
}

/** @brief Guard a width clamp with the high half of the per-thread segment marker.
 * @param slot Reserved TLS index.
 * @param skip Size of the clamp to skip before the common POPFQ.
 * @return Gate ending immediately before the clamp. The caller appends POPFQ after it.
 */
inline Bytes widthGate(unsigned slot, std::uint8_t skip)
{
    Bytes code{0x9c};
    if (slot < fixedCount)
    {
        // Keep the original direct comparison for the common case.
        code.insert(code.end(), {0x65, 0x40, 0x83, 0x3c, 0x25, 0, 0, 0, 0, 0});
        const std::uint32_t displacement = slots + 4 + 8 * slot;
        std::memcpy(code.data() + 6, &displacement, 4);
    }
    else
    {
        code.push_back(0x50);
        load(code, slot);
        // SHR sets ZF from the ship marker. POP RAX leaves ZF intact.
        code.insert(code.end(), {0x48, 0xc1, 0xe8, 0x20, 0x58});
    }
    code.insert(code.end(), {0x74, skip});
    return code;
}
} // namespace CrewTls
