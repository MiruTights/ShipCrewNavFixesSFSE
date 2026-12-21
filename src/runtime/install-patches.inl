// Check instruction layouts and build the trampolines for width and radius changes.
/** @brief Signature of a native replacement callback. */
using LocalReplaceFn = bool (*)(void *, const void *, const void *, float, void *, void *);

/**
 * @brief Check the destination of a relative call instruction.
 *
 * @param site Call site and expected native target.
 */
bool Matches(CallSite site) noexcept
{
    std::array<std::uint8_t, 5> bytes{};
    if (!Read(g_base + site.at, bytes) || bytes[0] != 0xE8)
    {
        return false;
    }
    std::int32_t relative = 0;
    std::memcpy(&relative, bytes.data() + 1, sizeof(relative));
    return static_cast<std::int64_t>(site.at + bytes.size()) + relative ==
           static_cast<std::int64_t>(site.original);
}

/**
 * @brief Verify the expected bytes at a patch site.
 *
 * @param rva Instruction offset from the game image base.
 * @param expected Expected instruction bytes.
 */
template <std::size_t N> bool Matches(std::uintptr_t rva, const std::array<std::uint8_t, N> &expected) noexcept
{
    std::array<std::uint8_t, N> bytes{};
    return Read(g_base + rva, bytes) && bytes == expected;
}

/** @brief Check a mandatory call before installing any navigation hooks.
 * @param site Address Library location and expected original target.
 */
bool RequireSite(CallSite site)
{
    if (!site.at && site.at.key != AL::Key::Entry)
    {
        const auto index = static_cast<unsigned>(site.at.key);
        return LoadError::fail("Unable to resolve %s in ID %u (%u matching contexts).", AL::labels[index],
                               AL::ids[site.at.slot], AL::registry[index].candidates);
    }
    return Matches(site) ||
           LoadError::fail("Unexpected call at ID %u + 0x%X (RVA 0x%llX), expected target ID %u. Check for "
                           "conflicting SFSE plugins.",
                           AL::ids[site.at.slot], unsigned(std::uintptr_t(site.at) - AL::offsets[site.at.slot]),
                           static_cast<unsigned long long>(std::uintptr_t(site.at)), AL::ids[site.original.slot]);
}

/** @brief Identify the first mandatory instruction sequence that failed verification.
 * @param rva Location in the game executable.
 * @param expected Bytes required by this build.
 */
template <std::size_t N> bool RequireSite(std::uintptr_t rva, const std::array<std::uint8_t, N> &expected)
{
    std::array<std::uint8_t, N> actual{};
    if (!Read(g_base + rva, actual))
        return LoadError::fail("Cannot read required instruction at RVA 0x%llX.",
                               static_cast<unsigned long long>(rva));
    for (std::size_t i = 0; i < N; ++i)
        if (actual[i] != expected[i])
            return LoadError::fail("Instruction mismatch at RVA 0x%llX + %zu. Expected %02X, found %02X. Check "
                                   "for conflicting SFSE plugins.",
                                   static_cast<unsigned long long>(rva), i, unsigned(expected[i]),
                                   unsigned(actual[i]));
    return true;
}

/**
 * @brief Encode a relative branch only if its displacement fits.
 *
 * @param[out] field Four-byte displacement field.
 * @param nextInstruction Address immediately following the instruction.
 * @param target Branch destination address.
 */
bool WriteRelativeDisplacement(std::uint8_t *field, std::uintptr_t nextInstruction, std::uintptr_t target) noexcept
{
    const auto distance = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(nextInstruction);
    if (distance < (std::numeric_limits<std::int32_t>::min)() ||
        distance > (std::numeric_limits<std::int32_t>::max)())
    {
        return false;
    }
    const auto relative = static_cast<std::int32_t>(distance);
    std::memcpy(field, &relative, sizeof(relative));
    return true;
}

/**
 * @brief Install the callback that forwards native traversal checks.
 *
 * @param trampoline SFSE trampoline used to allocate the patch.
 * @param rva Instruction offset from the game image base.
 * @param callback Address of the replacement callback.
 * @param slot Byte offset of the virtual method slot.
 */
bool InstallForwardCallback(Startup::Plan &trampoline, std::uintptr_t rva,
                            std::uintptr_t callback = reinterpret_cast<std::uintptr_t>(&HookForwardCallback),
                            std::uint8_t slot = 0x10)
{
    const std::array<std::uint8_t, 5> original{0xFF, 0x50, slot, 0x84, 0xC0};
    if (!Matches(rva, original) || trampoline.free_size() < 21)
        return false;
    std::array<std::uint8_t, 21> code{0x48, 0xB8, 0,    0,    0, 0, 0, 0, 0, 0, 0xFF,
                                      0xD0, 0x84, 0xC0, 0xE9, 0, 0, 0, 0, 0, 0};
    std::memcpy(code.data() + 2, &callback, sizeof(callback));
    const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.size()));
    std::array<std::uint8_t, 5> entry{0xE9, 0, 0, 0, 0};
    if (!WriteRelativeDisplacement(entry.data() + 1, g_base + rva + 5, stub) ||
        !WriteRelativeDisplacement(code.data() + 15, stub + 19, g_base + rva + 5))
        return false;
    std::memcpy(reinterpret_cast<void *>(stub), code.data(), code.size());
    if (!FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(stub), code.size()))
        return false;
    trampoline.batch.stage(g_base + rva, original, entry);
    return true;
}

/**
 * @brief Install the stub that aligns the radius used to create smoothing nodes.
 *
 * @param trampoline SFSE trampoline used to allocate the patch.
 */
bool InstallRadiusSource(Startup::Plan &trampoline)
{
    /** @brief Native instruction location used by the width patch. */
    struct Site
    {
        std::uintptr_t rva;
        std::array<std::uint8_t, 8> bytes;
        unsigned target;
        bool compare;
    };
    const std::array sites{Site{AL::Sites::RadiusCorner, {0xC5, 0xFA, 0x10, 0xB0, 0x48, 0x01, 0, 0}, 6, false},
                           Site{AL::Sites::RadiusSource, {0xC5, 0xFA, 0x10, 0x89, 0x48, 0x01, 0, 0}, 1, false},
                           Site{AL::Sites::RadiusTangent, {0xC5, 0xFA, 0x10, 0x89, 0x48, 0x01, 0, 0}, 1, false},
                           Site{AL::Sites::RadiusFirst, {0xC5, 0xFA, 0x10, 0x80, 0x48, 0x01, 0, 0}, 0, false},
                           Site{AL::Sites::RadiusSecond, {0xC5, 0xFA, 0x10, 0x80, 0x48, 0x01, 0, 0}, 0, false},
                           Site{AL::Sites::RadiusCompare, {0xC5, 0xF8, 0x2F, 0xB0, 0x48, 0x01, 0, 0}, 6, true}};
    if (trampoline.free_size() < 1024)
        return LoadError::fail("Insufficient trampoline for radius hooks (%zu bytes free).",
                               size_t(trampoline.free_size()));
    for (const auto &s : sites)
        if (!RequireSite(s.rva, s.bytes))
            return false;
    const auto slot = TlsAlloc();
    if (slot == TLS_OUT_OF_INDEXES)
        return LoadError::fail("TlsAlloc failed. No thread-local slot available (Win32 %lu).", GetLastError());
    trampoline.tls = slot;
    g_cornerRadiusTls = slot;
    for (const auto &s : sites)
    {
        auto code = RadiusSourceStub::Build(s.bytes, slot, s.target, s.compare, g_base + s.rva + s.bytes.size());
        const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.size()));
        std::array<std::uint8_t, 8> entry{0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        if (!WriteRelativeDisplacement(entry.data() + 1, g_base + s.rva + 5, stub))
            return LoadError::fail("Radius jump out of range at RVA 0x%llX (TLS %lu).",
                                   static_cast<unsigned long long>(s.rva), slot);
        std::memcpy(reinterpret_cast<void *>(stub), code.data(), code.size());
        if (!FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(stub), code.size()))
            return LoadError::fail("Cannot flush radius stub at RVA 0x%llX (TLS %lu).",
                                   static_cast<unsigned long long>(s.rva), slot);
        trampoline.batch.stage(g_base + s.rva, s.bytes, entry);
    }
    return true;
}

/**
 * @brief Install the width comparison stubs after validating their continuations.
 *
 * @param cap Width cap in meters.
 * @param trampoline SFSE trampoline used to allocate the patch.
 * @param rva Instruction offset from the game image base.
 * @param compare Expected comparison instructions.
 * @param afterCompare Expected bytes immediately following the comparison.
 * @param squareInstructionSize Size of the instruction that squares the width.
 * @param clamp Clamp instruction sequence for this patch site.
 */
template <std::size_t N, std::size_t M, std::size_t C>
bool InstallWidthCap(float cap, Startup::Plan &trampoline, std::uintptr_t rva,
                     const std::array<std::uint8_t, N> &compare, const std::array<std::uint8_t, M> &afterCompare,
                     std::size_t squareInstructionSize, const std::array<std::uint8_t, C> &clamp)
{
    const auto continuation = rva + N;
    if (!Matches(rva, compare) || !Matches(continuation, afterCompare))
    {
        return false;
    }
    // Reproduce the engine's VMULSS and VCOMISS with only a scalar clamp
    // between them. The continuation uses the original flags and registers.

    static_assert(C < 128);
    const auto gate = CrewTls::widthGate(g_cornerRadiusTls, static_cast<std::uint8_t>(C));
    const std::size_t jumpOffset = N + C + gate.size() + 1;
    const std::size_t constantOffset = jumpOffset + 5;
    CrewTls::Bytes code(constantOffset + sizeof(float));
    const auto afterSquare = std::copy_n(compare.begin(), squareInstructionSize, code.begin());

    auto clampAt = std::copy(gate.begin(), gate.end(), afterSquare);
    auto afterClamp = std::copy(clamp.begin(), clamp.end(), clampAt);
    *afterClamp++ = 0x9D;
    std::copy(compare.begin() + squareInstructionSize, compare.end(), afterClamp);
    code[jumpOffset] = 0xE9;
    const auto squared = cap * cap;
    std::memcpy(code.data() + constantOffset, &squared, sizeof(squared));
    const auto site = g_base + rva;
    const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.size()));
    std::array<std::uint8_t, N> entry{};
    entry.fill(0x90);
    entry[0] = 0xE9;
    if (!WriteRelativeDisplacement(code.data() + squareInstructionSize + gate.size() + C - sizeof(std::int32_t),
                                   stub + squareInstructionSize + gate.size() + C, stub + constantOffset) ||
        !WriteRelativeDisplacement(code.data() + jumpOffset + 1, stub + constantOffset, g_base + continuation) ||
        !WriteRelativeDisplacement(entry.data() + 1, site + 5, stub))
    {
        return false;
    }
    std::memcpy(reinterpret_cast<void *>(stub), code.data(), code.size());
    const auto process = GetCurrentProcess();
    if (!FlushInstructionCache(process, reinterpret_cast<const void *>(stub), code.size()))
    {
        return false;
    }
    trampoline.batch.stage(site, compare, entry);
    return true;
}
