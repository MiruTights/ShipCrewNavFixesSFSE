// Approach requests may arrive before the follower is bound. Verify ownership before enabling the ship
// width adjustment.
namespace Furniture
{
/** @brief Native address used to inspect a furniture request. */
using Addr = uintptr_t;

/**
 * @brief Check whether a furniture approach qualifies for the ship width adjustment.
 *
 * @param req Furniture movement request address.
 */
bool preflight(Addr req) noexcept
{
    if (!req)
        return 0;
    Autonomy::ErrorScope save;
    Pending p{};
    {
        std::lock_guard guard(g_pendingLock);
        if (auto q = g_pending.Find(req))
            p = *q;
    }
    if (!p.serial || p.parentSerial || p.requestFlags != 2 || !p.task.target || p.task.once ||
        p.vtable != g_base + AL::at<429184> || !WanderCenter::Supported(p.task.packageId))
        return 0;
    auto age = GetTickCount64() - p.submitted;
    if (age > 500)
        return 0;
    auto proc = Ptr(p.actor + AL::abi.OffsetActorProcess), mid = proc ? Ptr(proc + AL::abi.OffsetProcessMid) : 0;
    Location start{}, goal{}, actor{};
    unsigned cur{}, occ{};
    bool read = mid && Read(mid + AL::abi.OffsetMidCurrentFurniture, cur) &&
                Read(mid + AL::abi.OffsetMidOccupiedFurniture, occ) &&
                Read(req + AL::abi.OffsetRequestStart, start) && Read(req + AL::abi.OffsetRequestGoal, goal) &&
                Read(p.actor + AL::abi.OffsetReferencePosition, actor);
    bool slot = p.requestSlot && Ptr(p.requestSlot) == req;
    bool owned = slot && Autonomy::Form(p.actor) == p.actorID &&
                 MovementActor(p.actor + AL::abi.OffsetActorMovement) == p.actor &&
                 Ptr(p.actor + AL::abi.OffsetReferenceParentCell) == p.actorCell &&
                 Autonomy::Form(p.actorCell) == p.retry.cabin &&
                 Ptr(p.actor + AL::abi.OffsetActorController) == p.moveController && p.moveController &&
                 p.task.matches(CurrentTask(p));
    bool same = read && RequestIdentity::Check(p.start, p.goal, start, goal, p.vtable, Ptr(req), age, {}) ==
                            RequestIdentity::Match::not_owned;
    using ShipWander::Restart::D2;
    float drift = D2(start, p.start), nearby = D2(actor, p.start);
    bool ok = WanderPolicy::width(age, drift, nearby, owned, same, cur, p.task.target, occ);
    if (ok)
    {
        std::lock_guard guard(g_pendingLock);
        auto q = g_pending.Find(req);
        ok = q && q->serial == p.serial;
    }

    return ok;
}
} // namespace Furniture
