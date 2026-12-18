// Install the neighbor write observer only when the original instructions match the expected runtime.
/**
 * @brief Write a relative displacement into the neighbor interception stub.
 *
 * @param[out] field Four-byte displacement field.
 * @param next Address just past the instruction.
 * @param destination Destination of the relative branch.
 */
bool WriteDisplacement(std::uint8_t *field, std::uintptr_t next, std::uintptr_t destination) noexcept
{
    const auto displacement = static_cast<std::int64_t>(destination) - static_cast<std::int64_t>(next);
    if (displacement < (std::numeric_limits<std::int32_t>::min)() ||
        displacement > (std::numeric_limits<std::int32_t>::max)())
    {
        return false;
    }
    const auto relative = static_cast<std::int32_t>(displacement);
    std::memcpy(field, &relative, sizeof(relative));
    return true;
}

/**
 * @brief Install the observer for native triangle neighbor stores.
 *
 * @param trampoline SFSE trampoline used to allocate the patch.
 */
bool InstallNeighborWriteHook(REL::Trampoline &trampoline)
{
    const auto resume = kNeighborWrite + kOriginalNeighborWrites.size();
    if (!Matches(kFinalCut) || !Matches(kNeighborSetter, kNeighborSetterFrame) ||
        !Matches(kNeighborWrite - kBeforeNeighborWrites.size(), kBeforeNeighborWrites) ||
        !Matches(kNeighborWrite, kOriginalNeighborWrites) || !Matches(resume, kAfterNeighborWrites) ||
        trampoline.free_size() < 64 + 14)
    {
        return false;
    }
    // The original function has an aligned stack and outgoing shadow
    // space here. Its unconditional epilogue does not read scratch registers.
    constexpr std::array<std::uint8_t, 9> captureAddressAndOld{
        0x49, 0x8D, 0x4C, 0x7F, 0x06, // lea rcx, [r15+rdi*2+6]
        0x44, 0x0F, 0xB7, 0x01        // movzx r8d, word ptr [rcx]
    };
    constexpr std::array<std::uint8_t, 16> invokeAndResume{
        0x8B, 0xD0,                // mov edx, eax
        0x4C, 0x8B, 0xCC,          // mov r9, rsp (the setter's frame)
        0xFF, 0x15, 0x05, 0, 0, 0, // call observer address after the jump
        0xE9, 0,    0,    0, 0     // jmp to the original epilogue jump
    };
    constexpr auto addressOffset =
        captureAddressAndOld.size() + kOriginalNeighborWrites.size() + invokeAndResume.size();
    std::array<std::uint8_t, addressOffset + sizeof(std::uintptr_t)> relay{};
    auto out = std::copy(captureAddressAndOld.begin(), captureAddressAndOld.end(), relay.begin());
    out = std::copy(kOriginalNeighborWrites.begin(), kOriginalNeighborWrites.end(), out);
    std::copy(invokeAndResume.begin(), invokeAndResume.end(), out);
    const auto observer = reinterpret_cast<std::uintptr_t>(&ProcessNeighborWrite);
    std::memcpy(relay.data() + addressOffset, &observer, sizeof(observer));
    const auto site = g_image + kNeighborWrite;
    const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(relay.size()));
    std::array<std::uint8_t, kOriginalNeighborWrites.size()> entry{};
    entry.fill(0x90);
    entry[0] = 0xE9;
    if (!WriteDisplacement(entry.data() + 1, site + 5, stub) ||
        !WriteDisplacement(relay.data() + addressOffset - 4, stub + addressOffset, g_image + resume))
    {
        return false;
    }
    std::memcpy(reinterpret_cast<void *>(stub), relay.data(), relay.size());
    if (!FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void *>(stub), relay.size()))
    {
        return false;
    }
    REL::WriteSafe(site, entry.data(), entry.size());
    if (!Matches(kNeighborWrite, entry))
    {
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void *>(site), entry.size());
    trampoline.write_call<5>(g_image + kFinalCut.call, HookFinalCut);
    return true;
}
