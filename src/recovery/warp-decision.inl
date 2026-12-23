// A zero limit suppresses ordinary failures for recognized requests. Uncertain floor support and forced
// moves retain the native escape path.
// MovementPlannerAgentWarp, Starfield 1.16.244. Only replace the final
// unsigned comparison + bypass test. The engine owns its counter and cleanup.
namespace Warp
{
/** @brief Native address used to correlate requests and controllers. */
using Addr = std::uintptr_t;
inline int limit = -1;
inline Addr homeLookup{}, releaseRef{}, threshold{}, table{};
inline bool ready = false;

/** @brief Request evidence used to scope a warp decision. */
struct Entry
{
    Pending request{};
    Addr cell{}, player{}, controller{};
    unsigned home{};
    bool wander{};
};
inline SRWLOCK guard = SRWLOCK_INIT;

/** @brief Recent request history for a controller lookup. */
struct Bucket
{
    Entry last{};
    std::array<Entry, 8> recent{};
    unsigned used{};
};
inline std::array<Bucket, 128> entries{};
inline unsigned cursor = 0;

// Use the same owning reference lookup and release as Game.GetPlayerHomeSpaceShip.
// Resolve outside the movement planner lock, during verified ship request setup.
/**
 * @brief Retain the actor and request association for later failure handling.
 *
 * @param p Captured request and actor context.
 * @param cell Address of the current interior cell.
 * @param player Player reference used to verify home ship ownership.
 */
void remember(const Pending &p, Addr cell, Addr player) noexcept
{
    if (!ready || !player || !p.actorID)
        return;
    Autonomy::ErrorScope save;
    Addr home = 0;

    /** @brief Native home ship lookup signature. */
    using GetHome = Addr *(*)(Addr, Addr *);

    /** @brief Native reference release signature. */
    using Release = void (*)(Addr);
    reinterpret_cast<GetHome>(homeLookup)(player, &home);
    const auto id = Autonomy::Form(home);
    if (home)
        reinterpret_cast<Release>(releaseRef)(home);
    Entry e{p, cell, player, Ptr(p.actor + AL::abi.OffsetActorController), id};
    auto it = ShipWander::current;
    e.wander = it && it->actor == p.actor && p.vtable == g_base + AL::at<428716> &&
               WanderCenter::Supported(p.task.packageId);
    AcquireSRWLockExclusive(&guard);
    auto slot = std::find_if(entries.begin(), entries.end(),
                             [&](const Bucket &v) { return v.last.request.actor == p.actor; });
    if (slot == entries.end())
    {
        slot = entries.begin() + cursor++ % entries.size();
        *slot = {};
    }
    if (slot->last.request.serial < p.serial)
    {
        const auto &prev = slot->last;
        if (e.wander && prev.wander && e.home && e.home == prev.home && e.cell == prev.cell &&
            e.controller == prev.controller && p.actorID == prev.request.actorID &&
            p.task.packageId == prev.request.task.packageId && p.retry.ship == prev.request.retry.ship)
        {
            slot->recent[slot->used++ % slot->recent.size()] = prev;
        }
        else
        {
            slot->used = 0;
        }
        slot->last = e;
    }
    ReleaseSRWLockExclusive(&guard);
}

/**
 * @brief Return a rejection reason when the warp is outside the home ship policy.
 *
 * @param agent Movement controller associated with the actor.
 * @param actor Actor reference address.
 * @param form Actor form identifier.
 * @param request Native movement request address.
 * @param[out] e Matching request history when available.
 */
const char *scope(Addr agent, Addr actor, unsigned form, Addr request, Entry &e) noexcept
{
    if (!actor || !form || form == 0x14 || Ptr(agent) != table)
        return "owner";
    if (!TryAcquireSRWLockShared(&guard))
        return "busy";
    bool historical = false;
    for (const auto &v : entries)
        if (v.last.request.actor == actor)
        {
            e = v.last;
            if (request && e.request.request != request && e.wander)
            {
                for (unsigned n = 0; n < v.recent.size() && n < v.used; ++n)
                {
                    const auto &prev = v.recent[(v.used - 1 - n) % v.recent.size()];
                    if (prev.request.request == request)
                    {
                        e = prev;
                        historical = true;
                        break;
                    }
                }
            }
            break;
        }
    ReleaseSRWLockShared(&guard);
    const auto &p = e.request;
    if (!p.serial || p.actorID != form)
        return "unregistered";
    if (!e.home || e.home != p.retry.ship)
        return "other_ship";
    if (GetTickCount64() - p.submitted > 180000)
        return "stale";
    if (!e.controller || Ptr(actor + AL::abi.OffsetActorController) != e.controller ||
        MovementActor(actor + AL::abi.OffsetActorMovement) != actor)
        return "controller";
    if (!e.cell || Ptr(actor + AL::abi.OffsetReferenceParentCell) != e.cell ||
        Ptr(e.player + AL::abi.OffsetReferenceParentCell) != e.cell || Autonomy::Form(e.cell) != p.retry.cabin ||
        reinterpret_cast<Addr>(RE::PlayerCharacter::GetSingleton()) != e.player)
        return "cell";
    Location goal{};
    const bool sameRequest = request && request == p.request;
    const Addr type = sameRequest ? Ptr(request) : 0;
    const bool goalOK = sameRequest && Read(request + AL::abi.OffsetRequestGoal, goal) &&
                        goal.origin == p.goal.origin && RequestIdentity::Finite(goal);
    const auto delta = goalOK ? std::hypot(goal.x - p.goal.x, goal.y - p.goal.y, goal.z - p.goal.z) : -1.f;
    const bool sameGoal = goalOK && delta <= .015f;
    Location start{};
    auto age = GetTickCount64() - p.submitted;
    const RecoveryPolicy::Evidence ev{e.wander,
                                      RequestIdentity::Same(p.start, p.goal),
                                      sameRequest && Read(request + AL::abi.OffsetRequestStart, start) &&
                                          RequestIdentity::Same(p.start, start),
                                      goal.origin == p.goal.origin,
                                      goalOK,
                                      age,
                                      historical};
    const auto live = CurrentTask(p);
    Location pos{};
    bool shifted = e.wander && sameRequest && type == p.vtable && goalOK && !ev.sameStart &&
                   Read(request + AL::abi.OffsetRequestStart, start) && Valid(start) &&
                   Read(actor + AL::abi.OffsetReferencePosition, pos) && Valid(pos) &&
                   RecoveryPolicy::shifted(p.task.matches(live) && !live.once && !live.target, ev.seeded,
                                           start.origin == UINT32_MAX && goal.origin == UINT32_MAX, age,
                                           std::sqrt(ShipWander::Restart::D2(p.start, start)),
                                           std::sqrt(ShipWander::Restart::D2(start, pos)),
                                           std::sqrt(ShipWander::Restart::D2(goal, pos)));

    const bool flexible = ev.mutableGoal() || shifted;
    auto result = WarpPolicy::rejectRequest(request, p.request, type, p.vtable, sameGoal || flexible);
    if (!result && historical && !flexible)
        result = "stale_history";

#ifdef CREW_TRACE
    if (result)
        Flight::log(form, p.serial, "SCOPE",
                    "reason=%s req=%llX expected=%llX delta=%.4f age=%llu historical=%d wander=%d", result,
                    Flight::U(request), Flight::U(p.request), delta, age, int(historical), int(e.wander));
#endif
    return result;
}

/**
 * @brief Apply the failure threshold while preserving forced moves and off-mesh recovery.
 *
 * @param agent Movement controller associated with the actor.
 * @param input Address of the native request slot.
 */
bool decide(Addr agent, Addr input) noexcept
{
    Autonomy::ErrorScope save;
    // These are the same live fields the replaced instructions read.
    const auto n = *reinterpret_cast<const unsigned *>(agent + AL::abi.OffsetWarpAgentFailures);
    const auto stock = *reinterpret_cast<const unsigned *>(threshold);
    const bool forced = *reinterpret_cast<const unsigned char *>(agent + AL::abi.OffsetWarpAgentForced) != 0;
    auto actor = Ptr(agent + AL::abi.OffsetWarpAgentActor);
    unsigned form = Autonomy::Form(actor);
    Entry e{};
    const Addr request = Ptr(input);

    auto reason = scope(agent, actor, form, request, e);
    bool native = WarpPolicy::allow(-1, false, n, stock, forced);
    bool pass = WarpPolicy::allow(limit, !reason, n, stock, forced);
    const auto &p = e.request;
    std::array<float, 3> xyz{};
    const bool checkFloor = !reason && !forced && (native != pass || (native && Rescue::localEnabled));
#ifdef CREW_TRACE
    // The recorder also samples requests that keep the native warp decision.
    const bool valid = actor && Read(actor + AL::abi.OffsetReferencePosition, xyz);
#else
    const bool valid = checkFloor && actor && Read(actor + AL::abi.OffsetReferencePosition, xyz);
#endif
    ShipFloor::SupportCheck floorCheck;
    if (checkFloor)
    {
        bool supported = valid && ShipFloor::supported(e.cell, {xyz[0], xyz[1], xyz[2], UINT32_MAX}, floorCheck);
        if (!supported)
        {
            pass = native;
            if (native && valid && Rescue::localEnabled)
                LocalRecovery::prepare(p, agent, e.cell, xyz);
        }
        else if (native && !pass && LocalRecovery::Escape::enabled && n >= stock && n > 0)
        {
            pass = LocalRecovery::Escape::prepare(p, agent, e.cell, xyz, n);
        }
    }
#ifdef CREW_TRACE
    Flight::log(form, p.serial, "WARP",
                "agent=%llX req=%llX scope=%s failures=%u stock=%u forced=%d native=%d allow=%d floor=%s "
                "meshAge=%llu valid=%d pos=%.3f,%.3f,%.3f",
                Flight::U(agent), Flight::U(request), reason ? reason : "ok", n, stock, int(forced), int(native),
                int(forced ? native : pass), floorCheck.reason, floorCheck.age, int(valid), xyz[0], xyz[1],
                xyz[2]);
#endif
#ifdef CREW_PROBE
    if (actor && (native || pass != native || n > 0))
    {
        ReleaseProbe::record(
            "SCOPE_WARP actor=%08X req=%llX reason=%s failures=%u stock=%u forced=%d native=%d final=%d floor=%d",
            form, request, reason ? reason : "eligible", n, stock, int(forced), int(native),
            int(forced ? native : pass), int(checkFloor));
        ScopeAudit::trace(actor, "warp", request, reason ? reason : "eligible", p.retry.ship);
    }
#endif
    if (forced)
        return native;
    return pass;
}

/**
 * @brief Validate the native branch and install the warp decision callback.
 *
 * @param tramp SFSE trampoline used to allocate the patch.
 * @param failureLimit Configured failure count, zero to block ordinary warps or negative for native
 *     behavior.
 */
bool install(Startup::Plan &tramp, int failureLimit)
{
    limit = failureLimit;
    if (limit < 0)
        return false;
    auto fn = (g_base + AL::at<103712>);
    table = (g_base + AL::at<452816>);
    threshold = (g_base + AL::at<829766>);
    homeLookup = (g_base + AL::at<102957>);
    releaseRef = (g_base + AL::at<38742>);
    // Keep both original exits. The relative threshold address varies between game builds.
    if (!AL::Sites::WarpDecision)
        return false;
    const auto site = g_base + AL::Sites::WarpDecision;
    WarpPolicy::Block original{};
    if (!Read(site, original) || !AL::verified(site - g_base, original.data(), original.size()))
        return false;
    // The relay reproduces this exact pair of local branches. Refuse a changed exit layout.
    constexpr std::array<uint8_t, 11> exits{0x73, 9, 0x80, 0xbb, 0xa8, 0, 0, 0, 0, 0x74, 0x54};
    if (!std::equal(exits.begin(), exits.end(), original.begin() + 6))
        return false;
    unsigned stock{};
    unsigned char enabled{};
    int disp{};
    if (!Read(site + 2, disp) || site + 6 + disp != threshold || !Read(threshold, stock) ||
        !Read((g_base + AL::at<829762>), enabled) || Ptr(table + AL::abi.VtableSlotWarpVtableFunction) != fn ||
        Ptr(table + AL::abi.VtableSlotWarpVtableCallback) != (g_base + AL::at<103716>) ||
        !Matches(site - g_base - 12,
                 std::array<uint8_t, 12>{0xff, 0x83, 0x9c, 0, 0, 0, 0x8b, 0x83, 0x9c, 0, 0, 0}) ||
        !Matches(site - g_base, original) ||
        !Matches(site - g_base + 17, std::array<uint8_t, 4>{0xc5, 0xf8, 0x10, 0x0d}) ||
        !Matches(site - g_base + 0x61, std::array<uint8_t, 8>{0xff, 0x50, 0x38, 0x90, 0x48, 0x8b, 0x4d, 0xe8}) ||
        !Matches(homeLookup - g_base,
                 std::array<uint8_t, 10>{0x48, 0x89, 0x5c, 0x24, 0x20, 0x48, 0x89, 0x54, 0x24, 0x10}) ||
        !Matches(releaseRef - g_base,
                 std::array<uint8_t, 10>{0x48, 0x89, 0x5c, 0x24, 8, 0x48, 0x89, 0x74, 0x24, 0x10}) ||
        tramp.free_size() < 16)
        return false;
    auto cell = reinterpret_cast<Addr>(tramp.allocate(16));
    if (!cell)
        return false;
    cell = (cell + 7) & ~Addr(7);
    WarpPolicy::Block patch{};
    if (!WarpPolicy::encode(patch, site, cell))
        return false;
    auto callback = &decide;
    std::memcpy(reinterpret_cast<void *>(cell), &callback, sizeof(callback));
    tramp.batch.stage(site, original, patch);
    ready = true;
    return ready;
}
} // namespace Warp
