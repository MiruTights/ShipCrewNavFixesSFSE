#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <vector>

namespace RadiusSourceStub
{
// Windows x64 TEB.TlsSlots[64]. The installer refuses expansion slots.
/**
 * @brief Emit the machine instructions for applying the smoothing radius at its source.
 *
 * @param original Original instruction bytes to preserve.
 * @param tlsSlot Thread-local slot containing radius state.
 * @param destination Destination register index.
 * @param compare Whether to emit the comparison variant.
 * @param continuation Address at which native execution resumes.
 */
inline std::vector<std::uint8_t> Build(const std::array<std::uint8_t, 8> &original, unsigned tlsSlot,
                                       unsigned destination, bool compare, std::uintptr_t continuation)
{
    std::vector<std::uint8_t> c;
    const auto emit = [&](std::initializer_list<std::uint8_t> b) { c.insert(c.end(), b); };
    const auto value = [&](auto v) {
        const auto *p = reinterpret_cast<const std::uint8_t *>(&v);
        c.insert(c.end(), p, p + sizeof(v));
    };
    const auto jump = [&]() {
        emit({0xFF, 0x25, 0, 0, 0, 0});
        value(continuation);
    };
    if (compare)
        emit({0x50, 0x48, 0x83, 0xEC, 0x08}); // save RAX, reserve a scalar
    else
        emit({0x9C, 0x50}); // save flags and RAX
    emit({0x65, 0x48, 0x8B, 0x04, 0x25});
    value(std::uint32_t(0x1480 + 8 * tlsSlot));
    emit({0x85, 0xC0, 0x0F, 0x84}); // test eax,eax ignores the ship marker
    const auto branch = c.size();
    value(std::int32_t(0));
    if (compare)
    {
        emit({0x89, 0x04, 0x24, 0x48, 0x8B, 0x44, 0x24, 0x08}); // override scalar, restore RAX
        emit({0xC5, 0xF8, 0x2F, 0x34, 0x24});                   // vcomiss xmm6,[rsp]
        emit({0x48, 0x8D, 0x64, 0x24, 0x10});                   // restore RSP without changing compare flags
    }
    else
    {
        emit(
            {0xC5, std::uint8_t(destination < 8 ? 0xF9 : 0x79), 0x6E, std::uint8_t(0xC0 + 8 * (destination & 7))});
        emit({0x58, 0x9D}); // vmovd destination,eax; restore RAX and flags
    }
    jump();
    const auto inactive = c.size();
    if (compare)
        emit({0x48, 0x8B, 0x44, 0x24, 0x08});
    else
        emit({0x58, 0x9D});
    c.insert(c.end(), original.begin(), original.end());
    if (compare)
        emit({0x48, 0x8D, 0x64, 0x24, 0x10});
    jump();
    const auto relative = std::int32_t(inactive - (branch + 4));
    std::memcpy(c.data() + branch, &relative, sizeof(relative));
    return c;
}
} // namespace RadiusSourceStub
