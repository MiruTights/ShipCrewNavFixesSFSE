// Read engine-owned objects without extending their lifetime. A readable pointer alone does not establish
// ownership.
float EffectiveWidth(float stock, float cap) noexcept
{
    return cap > 0.0F ? std::min(stock, cap) : stock;
}
template <class T> bool Read(std::uintptr_t address, T &value) noexcept
{
    SIZE_T bytes = 0;
    return address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), &value, sizeof(value),
                             &bytes) &&
           bytes == sizeof(value);
}
bool Valid(const Location &location) noexcept
{
    constexpr float limit = 1.0e8f;
    return std::isfinite(location.x) && std::isfinite(location.y) && std::isfinite(location.z) &&
           std::abs(location.x) < limit && std::abs(location.y) < limit && std::abs(location.z) < limit;
}

// The upper word marks a ship segment. The low word is only nonzero
// while the engine is building circles for an eligible complete chain.
constexpr std::uintptr_t kShipSegment = std::uintptr_t{1} << 32;
struct SegmentScope
{
    void *saved;
    explicit SegmentScope(bool ship)
    {
        auto error = GetLastError();
        saved = TlsGetValue(g_cornerRadiusTls);
        TlsSetValue(g_cornerRadiusTls, reinterpret_cast<void *>(ship ? kShipSegment : 0));
        SetLastError(error);
    }
    ~SegmentScope()
    {
        auto error = GetLastError();
        TlsSetValue(g_cornerRadiusTls, saved);
        SetLastError(error);
    }
};

std::uintptr_t Ptr(std::uintptr_t address)
{
    std::uintptr_t p = 0;
    Read(address, p);
    return p;
}
constexpr AL::Location kActorMovementState = AL::at<451618>, kNpcMovementController = AL::at<452731>;
std::uintptr_t MovementActor(std::uintptr_t owner) noexcept
{
    if (owner < 0xF0 || Ptr(owner) != g_base + kActorMovementState)
    {
        return 0;
    }
    const auto actor = owner - 0xF0;
    const auto controller = Ptr(actor + 0x240);
    std::uint8_t type = 0;
    return Ptr(controller) == g_base + kNpcMovementController && Ptr(controller + 0xB8) == actor &&
                   Read(actor + 0x2E, type) && type == 0x4B
               ? actor
               : 0;
}

namespace EdgeEligibility
{
inline constexpr bool rankCandidates = true, retainExclusions = true, evidence = true, overflow = true,
                      stable = true, local = true, align = true;
}
namespace Autonomy
{
struct ErrorScope
{
    DWORD saved = GetLastError();
    ~ErrorScope()
    {
        SetLastError(saved);
    }
};
using Addr = std::uintptr_t;
Addr Rva(Addr p) noexcept
{
    return p >= g_base && p - g_base < 0x10000000 ? p - g_base : 0;
}
unsigned Form(Addr p) noexcept
{
    unsigned id = 0;
    if (p)
        Read(p + 0x28, id);
    return id;
}
} // namespace Autonomy
TaskRoute::Key CurrentTask(const Pending &p) noexcept
{
    TaskRoute::Key key{};
    if (!p.actor || !p.actorID || !p.retry.ship || !p.retry.cabin)
        return {};
    const auto process = Ptr(p.actor + 0x228);
    if (!process)
        return {};
    const auto mid = Ptr(process + 8);
    const auto once = mid ? Ptr(mid + 0x40) : 0;
    const auto slot = once ? mid + 0x38 : process + 0x18;
    key.package = once ? once : Ptr(process + 0x20);
    key.packageId = Autonomy::Form(key.package);
    if (!key.packageId || !Read(slot + 0x18, key.target) || !Read(slot + 0x1C, key.procedure))
        return {};
    key.actor = p.actor;
    key.type = p.vtable;
    key.form = p.actorID;
    key.ship = p.retry.ship;
    key.cell = p.retry.cabin;
    key.once = once != 0;
    key.goal = {p.goal.x, p.goal.y, p.goal.z};
    return key;
}
