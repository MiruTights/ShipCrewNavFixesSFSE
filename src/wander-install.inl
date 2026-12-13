void InstallShipWander(REL::Trampoline &trampoline)
{
    constexpr std::array wanderSites{CallSite{0xDFF3C4, 0xE185C0}, CallSite{0xE18763, 0x1925950},
                                     CallSite{0xE1878C, 0x12AB340}, CallSite{0xE18A49, 0x19229A0},
                                     CallSite{0xE1897D, 0x19229A0}};
    const bool wanderReady = std::ranges::all_of(wanderSites, [](auto s) { return Matches(s); });
    if (wanderReady)
    {
        trampoline.write_call<5>(g_base + 0xE18763, ShipWander::Check);
        trampoline.write_call<5>(g_base + 0xE1878C, ShipWander::Lookup);
        trampoline.write_call<5>(g_base + 0xE18A49, ShipWander::Submit);
        trampoline.write_call<5>(g_base + 0xE1897D, ShipWander::Submit);
        trampoline.write_call<5>(g_base + 0xDFF3C4, ShipWander::Process);
    }
    const bool boundaryReady =
        wanderReady && Matches(CallSite{0xDFE167, 0xDFBDB0}) && Matches(CallSite{0xDFF7C0, 0xDFBDB0}) &&
        Matches(0xDFBF32, std::array<std::uint8_t, 8>{0xC5, 0xFA, 0x10, 0x9D, 0xA8, 0, 0, 0}) &&
        Matches(0xDFBF40, std::array<std::uint8_t, 8>{0xC5, 0xF8, 0x2F, 0x8D, 0xAC, 0, 0, 0});
    if (boundaryReady && ShipWander::Height::meters > 0)
    {
        trampoline.write_call<5>(g_base + 0xDFE167, ShipWander::Height::CheckBoundary);
        trampoline.write_call<5>(g_base + 0xDFF7C0, ShipWander::Height::CheckBoundary);
    }
    else if (!boundaryReady)
        ShipWander::Height::meters = 0;
    const bool centerReady = wanderReady && Matches(CallSite{0xE19152, 0x26704D0}) &&
                             Matches(0xE19144, std::array<std::uint8_t, 14>{0x48, 0x8D, 0x95, 0, 2, 0, 0, 0x48,
                                                                            0x8D, 0x8D, 0xB0, 0, 0, 0});
    if (centerReady && ShipWander::Height::dynamicCenter)
        trampoline.write_call<5>(g_base + 0xE19152, ShipWander::ComposeArea);
    const bool gateReady =
        wanderReady && trampoline.free_size() >= 64 &&
        Matches(0x2711E37, std::array<std::uint8_t, 5>{0xE9, 0x8F, 0x0C, 0, 0}) &&
        Matches(CallSite{0x2711E19, 0x2711B90}) && Matches(CallSite{0x2711E32, 0x27163A0}) &&
        Matches(0x2711E1E,
                std::array<std::uint8_t, 20>{0x45, 0x33, 0xED, 0x49, 0x8D, 0x75, 0xFF, 0x84, 0xC0, 0x75,
                                             0x13, 0x4D, 0x8B, 0xC6, 0x49, 0x8B, 0xD4, 0x48, 0x8B, 0xCF});
    if (gateReady && ShipWander::Height::avoidSlope)
    {
        trampoline.write_call<5>(g_base + 0x2711E32, WanderEndpoints::Queue);
        trampoline.write_call<5>(g_base + 0x2711E19, WanderEndpoints::Ready);
    }
    else
        ShipWander::Height::avoidSlope = false;
}
