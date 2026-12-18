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
    auto proc = Ptr(p.actor + 0x228), mid = proc ? Ptr(proc + 8) : 0;
    Location start{}, goal{}, actor{};
    unsigned cur{}, occ{};
    bool read = mid && Read(mid + 0x424, cur) && Read(mid + 0x428, occ) && Read(req + 0x18, start) &&
                Read(req + 0x60, goal) && Read(p.actor + 0x8c, actor);
    bool slot = p.requestSlot && Ptr(p.requestSlot) == req;
    bool owned = slot && Autonomy::Form(p.actor) == p.actorID && MovementActor(p.actor + 0xF0) == p.actor &&
                 Ptr(p.actor + 0xb0) == p.actorCell && Autonomy::Form(p.actorCell) == p.retry.cabin &&
                 Ptr(p.actor + 0x240) == p.moveController && p.moveController && p.task.matches(CurrentTask(p));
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
