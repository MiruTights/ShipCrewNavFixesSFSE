// Check instruction layouts, load the INI and build the trampolines for width and radius changes.
using LocalReplaceFn = bool (*)(void *, const void *, const void *, float, void *, void *);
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
template <std::size_t N> bool Matches(std::uintptr_t rva, const std::array<std::uint8_t, N> &expected) noexcept
{
    std::array<std::uint8_t, N> bytes{};
    return Read(g_base + rva, bytes) && bytes == expected;
}
std::filesystem::path PluginIni()
{
    HMODULE module = nullptr;
    constexpr auto flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    std::wstring name(32768, L'\0');
    const auto length = GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(&kEdgeWidthCompare), &module)
                            ? GetModuleFileNameW(module, name.data(), static_cast<DWORD>(name.size()))
                            : 0;
    if (!length || length >= name.size())
    {
        return {};
    }
    name.resize(length);
    return std::filesystem::path(name).replace_filename(L"Mosher_ShipCrewNavFixes.ini");
}
float ReadWidthCap(const std::filesystem::path &ini)
{
    if (ini.empty())
    {
        return .20F;
    }
    std::array<wchar_t, 64> setting{};
    const auto count = GetPrivateProfileStringW(L"Navigation", L"MaxMinimumEdgeWidthMeters", L"", setting.data(),
                                                static_cast<DWORD>(setting.size()), ini.c_str());
    if (!count)
    {
        return .20F;
    }
    if (count >= setting.size() - 1 ||
        std::any_of(setting.begin(), setting.begin() + count, [](wchar_t c) { return c > 127; }))
    {
        return .20F;
    }
    std::array<char, 64> input{};
    std::transform(setting.begin(), setting.begin() + count, input.begin(),
                   [](wchar_t c) { return static_cast<char>(c); });
    float cap = 0.0F;
    const auto end = input.data() + count;
    const auto result = std::from_chars(input.data(), end, cap);
    const float squared = cap * cap;
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(cap) || cap < 0.0F ||
        !std::isfinite(squared) || (cap > 0.0F && squared == 0.0F))
    {
        return .20F;
    }
    return cap;
}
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
bool InstallForwardCallback(REL::Trampoline &trampoline, std::uintptr_t rva,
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
    REL::WriteSafe(g_base + rva, entry.data(), entry.size());
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(g_base + rva), entry.size());
    return Matches(rva, entry);
}
bool InstallRadiusSource(REL::Trampoline &trampoline)
{
    struct Site
    {
        std::uintptr_t rva;
        std::array<std::uint8_t, 8> bytes;
        unsigned target;
        bool compare;
    };
    const std::array sites{Site{AL::at<134291, 0x36D>, {0xC5, 0xFA, 0x10, 0xB0, 0x48, 0x01, 0, 0}, 6, false},
                           Site{AL::at<134294, 0x50>, {0xC5, 0xFA, 0x10, 0x89, 0x48, 0x01, 0, 0}, 1, false},
                           Site{AL::at<134293, 0x277>, {0xC5, 0xFA, 0x10, 0x89, 0x48, 0x01, 0, 0}, 1, false},
                           Site{AL::at<134295, 0x296>, {0xC5, 0xFA, 0x10, 0x80, 0x48, 0x01, 0, 0}, 0, false},
                           Site{AL::at<134295, 0x408>, {0xC5, 0xFA, 0x10, 0x80, 0x48, 0x01, 0, 0}, 0, false},
                           Site{AL::at<134295, 0xE99>, {0xC5, 0xF8, 0x2F, 0xB0, 0x48, 0x01, 0, 0}, 6, true}};
    if (trampoline.free_size() < 1024 ||
        std::ranges::any_of(sites, [](const auto &s) { return !Matches(s.rva, s.bytes); }))
        return false;
    const auto slot = TlsAlloc();
    if (slot == TLS_OUT_OF_INDEXES)
        return false;
    if (slot >= 64)
    {
        TlsFree(slot);
        return false;
    }
    g_cornerRadiusTls = slot;
    // Keep the slot reserved for this DLL even if a later patch fails. Installed
    // inactive stubs must never read a TLS slot subsequently reused by another mod.
    for (const auto &s : sites)
    {
        auto code = RadiusSourceStub::Build(s.bytes, slot, s.target, s.compare, g_base + s.rva + s.bytes.size());
        const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.size()));
        std::array<std::uint8_t, 8> entry{0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        if (!WriteRelativeDisplacement(entry.data() + 1, g_base + s.rva + 5, stub))
            return false;
        std::memcpy(reinterpret_cast<void *>(stub), code.data(), code.size());
        if (!FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(stub), code.size()))
            return false;
        REL::WriteSafe(g_base + s.rva, entry.data(), entry.size());
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(g_base + s.rva), entry.size());
        if (!Matches(s.rva, entry))
            return false;
    }
    return true;
}
template <std::size_t N, std::size_t M, std::size_t C>
bool InstallWidthCap(float cap, REL::Trampoline &trampoline, std::uintptr_t rva,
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

    // cmp dword ptr gs:[TEB.TlsSlots + slot*8 + 4],0 ; je afterClamp
    // The fallback square site has no comparison. Preserve flags there too.
    std::array<std::uint8_t, 14> gate{
        0x9C, 0x65, 0x40, 0x83, 0x3C, 0x25, 0, 0, 0, 0, 0, 0x74, static_cast<std::uint8_t>(C), 0x9D};
    const DWORD displacement = 0x1484 + 8 * g_cornerRadiusTls;
    std::memcpy(gate.data() + 6, &displacement, 4);
    constexpr std::size_t jumpOffset = N + C + 14;
    constexpr std::size_t constantOffset = jumpOffset + 5;
    std::array<std::uint8_t, constantOffset + sizeof(float)> code{};
    const auto afterSquare = std::copy_n(compare.begin(), squareInstructionSize, code.begin());

    auto clampAt = std::copy_n(gate.begin(), 13, afterSquare);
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
    if (!WriteRelativeDisplacement(code.data() + squareInstructionSize + 13 + C - sizeof(std::int32_t),
                                   stub + squareInstructionSize + 13 + C, stub + constantOffset) ||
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
    const bool protectionRestored = REL::WriteSafe(site, entry.data(), entry.size());
    if (!Matches(rva, entry))
    {
        return false;
    }

    const bool flushed = FlushInstructionCache(process, reinterpret_cast<const void *>(site), entry.size());
    return protectionRestored && flushed;
}
