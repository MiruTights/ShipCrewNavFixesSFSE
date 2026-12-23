// Observe native actors before ship admission. This file is exclusive to ReleaseProbe.
namespace ShipWander
{
extern std::atomic<Autonomy::Addr> cabin;
}
namespace ScopeAudit
{
using Address = std::uintptr_t;
// Only proven ship requests can opt in. The outpost preference is recorded for future work.
inline bool shipFixes = true;
inline bool outpostRequested = false;

/** @brief Keep only scalar samples. No cached address is dereferenced on a subsequent tick. */
struct Sample
{
    Address actor{}, cell{};
    std::uint64_t tick{};
    unsigned calls{}, submits{}, failures{}, held{}, overrides{};
};
inline Sample recent[1024]{};
inline SRWLOCK lock = SRWLOCK_INIT;

/**
 * @brief Record live actor and player cells independently of the plugin's cached cabin.
 * @param actor Native actor observed during this callback.
 * @param event Gate or effect being observed.
 * @param request Correlation address, meaningful only near this tick.
 * @param detail Gate reason or native result.
 * @param ship Ship ID already resolved by the game hook, zero when unknown.
 */
void trace(Address actor, const char *event, Address request, const char *detail, unsigned ship = 0) noexcept
{
    Autonomy::ErrorScope save;
    const auto id = Autonomy::Form(actor);
    if (!id || id == 0x14)
        return;
    const auto cell = Ptr(actor + AL::abi.OffsetReferenceParentCell);
    const auto player = reinterpret_cast<Address>(RE::PlayerCharacter::GetSingleton());
    const auto pc = player ? Ptr(player + AL::abi.OffsetReferenceParentCell) : 0;
    const auto remembered = ShipWander::cabin.load(std::memory_order_relaxed);
    unsigned flags{};
    const bool known = cell && Read(cell + AL::abi.OffsetCellFlags, flags);
    // The descriptor has a different meaning outside interior cells.
    const auto desc = known && (flags & 1) ? Ptr(cell + AL::abi.OffsetCellDescriptor) : 0;
    std::uint8_t kind = 255;
    if (desc)
        Read(desc + AL::abi.OffsetInteriorKind, kind);
    const auto proc = Ptr(actor + AL::abi.OffsetActorProcess);
    const auto mid = proc ? Ptr(proc + AL::abi.OffsetProcessMid) : 0;
    const auto once = mid ? Ptr(mid + AL::abi.OffsetMidOncePackage) : 0;
    const auto package = once ? once : proc ? Ptr(proc + AL::abi.OffsetProcessPackage) : 0;
    const auto slot = once ? mid + AL::abi.OffsetMidOnceSlot : proc ? proc + AL::abi.OffsetProcessPackageSlot : 0;
    int procedure = -1;
    unsigned target{};
    if (slot)
    {
        Read(slot + AL::abi.OffsetTaskSlotProcedure, procedure);
        Read(slot + AL::abi.OffsetTaskSlotTarget, target);
    }
    std::array<float, 3> pos{};
    const bool valid = Read(actor + AL::abi.OffsetReferencePosition, pos);
    ReleaseProbe::record(
        "SCOPE actor=%08X event=%s detail=%s req=%llX cell=%08X ptr=%llX playerCell=%08X same=%d interior=%d "
        "kind=%u "
        "cached=%llX match=%d ship=%08X package=%08X procedure=%d target=%08X valid=%d pos=%.2f,%.2f,%.2f",
        id, event, detail, request, Autonomy::Form(cell), cell, Autonomy::Form(pc), int(cell && pc == cell),
        known ? int(flags & 1) : -1, unsigned(kind), remembered, int(cell && cell == remembered), ship,
        Autonomy::Form(package), procedure, target, int(valid), pos[0], pos[1], pos[2]);
    ReleaseProbe::flush();
}

/**
 * @brief Summarize native Wander work even when no route reaches the ship registry.
 * @param actor Actor passed by the game.
 * @param step Native step before the update.
 * @param request Request at the beginning of this tick.
 * @param submits Native submissions in this tick.
 * @param failures Rejected submissions in this tick.
 * @param held Whether the plugin deferred the native update.
 * @param adjusted Whether this update temporarily changed the height band.
 */
void wander(Address actor, unsigned step, Address request, unsigned submits, unsigned failures, bool held,
            bool adjusted) noexcept
{
    Autonomy::ErrorScope save;
    if (!actor)
        return;
    const auto now = GetTickCount64();
    const auto cell = Ptr(actor + AL::abi.OffsetReferenceParentCell);
    Sample result{};
    AcquireSRWLockExclusive(&lock);
    auto &s = recent[((actor >> 6) ^ (actor >> 16)) % std::size(recent)];
    if (s.actor != actor || s.cell != cell)
        s = {actor, cell};
    const bool firstEffect = (held && !s.held) || (adjusted && !s.overrides);
    ++s.calls;
    s.submits += submits;
    s.failures += failures;
    s.held += held;
    s.overrides += adjusted;
    if (!s.tick || now - s.tick >= 2000 || (firstEffect && now - s.tick >= 500))
    {
        result = s;
        s = {actor, cell, now};
    }
    ReleaseSRWLockExclusive(&lock);
    if (!result.calls)
        return;
    const auto id = Autonomy::Form(actor);
    if (!id || id == 0x14)
        return;
    ReleaseProbe::record("SCOPE_WANDER actor=%08X step=%u calls=%u submits=%u rejected=%u deferred=%u height=%u",
                         id, step, result.calls, result.submits, result.failures, result.held, result.overrides);
    trace(actor, "wander", request, "sample");
}
} // namespace ScopeAudit
