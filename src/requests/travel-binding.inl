// Recover ownership in plugin history without modifying native requests or solutions.
namespace TravelBinding
{
using Address = std::uintptr_t;

#if defined(CREW_PROBE) || defined(CREW_DEV)

/**
 * @brief Report registration evidence without calling the logger while holding the history lock.
 * @param stage Phase that accepted or rejected the association.
 * @param p Registration or candidate providing the actor and generation.
 * @param request Native request under inspection.
 * @param reason Specific decision.
 * @param ok True when the phase succeeded.
 */
void report(const char *stage, const Pending &p, Address request, const char *reason, bool ok = false) noexcept
{
    Autonomy::ErrorScope save;
#ifdef CREW_PROBE
    ReleaseProbe::record("TASK_BIND actor=%08X seq=%llu req=%llX source=%llu stage=%s ok=%d reason=%s", p.actorID,
                         p.serial, request, p.recoveredFrom, stage, int(ok), reason);
#else
    Flight::log(p.actorID, p.serial, "TASK_BIND", "req=%llX source=%llu stage=%s ok=%d reason=%s", request,
                p.recoveredFrom, stage, int(ok), reason);
#endif
}

#endif

/**
 * @brief Check a ship Travel registration against the current actor, cell, controller and package.
 * @param p Original setup registration.
 * @param start Start after native projection or copying.
 * @param now Monotonic time of the observation.
 * @return A failure label or nullptr for a verified current registration.
 */
const char *verify(const Pending &p, const Location &start, std::uint64_t now) noexcept
{
    if (!p.serial || p.parentSerial || !p.actor || !p.actorID || !p.retry.ship || !p.retry.cabin ||
        p.vtable != g_base + AL::at<429184>)
        return "scope";
    if (now < p.submitted || now - p.submitted > TravelPolicy::windowMs)
        return "expired";
    if (Autonomy::Form(p.actor) != p.actorID || !p.moveController ||
        Ptr(p.actor + AL::abi.OffsetActorController) != p.moveController ||
        MovementActor(p.actor + AL::abi.OffsetActorMovement) != p.actor)
        return "actor_controller";
    if (!p.actorCell || Ptr(p.actor + AL::abi.OffsetReferenceParentCell) != p.actorCell ||
        Autonomy::Form(p.actorCell) != p.retry.cabin)
        return "cabin";
    if (!p.task.matches(CurrentTask(p)))
        return "task";
    std::array<float, 3> xyz{};
    if (!Read(p.actor + AL::abi.OffsetReferencePosition, xyz))
        return "position";
    Location here{xyz[0], xyz[1], xyz[2], UINT32_MAX};
    if (!TravelPolicy::nearStart(p.start, start, here, now - p.submitted))
        return "start_range";
    return nullptr;
}

/**
 * @brief Require one recent original with the exact goal. Reject superseded setups.
 * @param actor Form ID proven by the caller.
 * @param goal Ship-local destination read from a live Travel request.
 * @param now Monotonic observation time.
 * @param[out] root Selected original. Use only on success.
 * @note Caller holds g_pendingLock. This routine performs no engine reads.
 */
const char *selectRoot(unsigned actor, const Location &goal, std::uint64_t now, Pending &root)
{
    TravelPolicy::Selection selection{};
    for (const auto &p : g_pending.For(actor))
    {
        const bool match = p.vtable == g_base + AL::at<429184> && now >= p.submitted &&
                           now - p.submitted <= TravelPolicy::windowMs && RequestIdentity::Same(p.goal, goal);
        selection.observe(p.serial, p.parentSerial, match);
        if (match && p.serial && !p.parentSerial)
            root = p;
    }
    if (!selection.count)
        return "no_recent_goal";
    if (selection.count > 1)
        return "ambiguous";
    return selection.accepted() ? nullptr : "superseded";
}

/**
 * @brief Allow a small start adjustment only before the original request is bound.
 * @param p Copied registration, with unmodified start anchor.
 * @param start Live start. RequestIdentity already verified goal, origin and type.
 */
bool drift(const Pending &p, const Location &start)
{
    const auto now = GetTickCount64();
    const char *reason = p.follower ? "already_bound" : verify(p, start, now);
    if (!reason)
    {
        Pending root{};
        std::lock_guard lock(g_pendingLock);
        reason = selectRoot(p.actorID, p.goal, now, root);
        if (!reason && (root.serial != p.serial || root.request != p.request || root.follower))
            reason = "generation";
    }
#if defined(CREW_PROBE) || defined(CREW_DEV)
    report("drift", p, p.request, reason ? reason : "current_setup", !reason);
#endif
    return !reason;
}

/**
 * @brief Recover a copy only after the follower has accepted it. The previous task supplies
 *        at most a checked controller binding, never the new task or destination.
 * @param agent Follower whose native call just returned.
 * @param oldRequest Previously active slot used only to look up ownership evidence.
 * @param x Snapshot of the accepted request and solution.
 * @return A registered copy or an empty registration on any doubt.
 */
Pending recover(Address agent, Address oldRequest, const SwapSnapshot &x)
{
    Autonomy::ErrorScope save;
    Pending root{}, prior{};
    auto fail = [&]([[maybe_unused]] const char *reason) {
#if defined(CREW_PROBE) || defined(CREW_DEV)
        report("current", root, x.request, reason);
#endif
        return Pending{};
    };
    if (!x.requestKnown || !x.pathKnown || x.vtable != g_base + AL::at<429184> || x.goal.origin != UINT32_MAX ||
        x.start.origin != UINT32_MAX)
        return fail("descriptor");
    const auto direct = MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner));
    const auto now = GetTickCount64();
    {
        std::lock_guard lock(g_pendingLock);
        if (auto *p = g_pending.Find(oldRequest))
            prior = *p;
    }
    const bool indirect = !direct && prior.follower == agent && BoundActor(prior, agent, prior.binding);
    const auto actor = direct ? direct : indirect ? prior.actor : 0;
    const auto form = Autonomy::Form(actor);
    if (!form)
        return fail("unverified_owner");
    root.actorID = form;
    const char *reason = nullptr;
    {
        std::lock_guard lock(g_pendingLock);
        reason = selectRoot(form, x.goal, now, root);
        if (g_pending.Find(x.request))
            reason = "address_registered";
    }
    if (reason)
        return fail(reason);
    if (root.actor != actor || (root.follower && root.follower != agent))
        return fail("different_owner");
    if (auto why = verify(root, x.start, now))
        return fail(why);
    Pending child{};
    child.actorID = form;
    child.actor = actor;
    child.actorCell = root.actorCell;
    child.moveController = root.moveController;
    child.retry = root.retry;
    child.task = root.task;
    child.vtable = x.vtable;
    child.start = x.start;
    child.goal = x.goal;
    child.request = x.request;
    child.follower = agent;
    child.parentSerial = child.recoveredFrom = root.serial;
    child.submitted = now;
    child.binding = {Ptr(agent), Ptr(agent + AL::abi.OffsetFollowerInterface), root.moveController};
    // A direct movement owner needs no cached interface. Never invent an indirect binding.
    if (indirect)
        child.binding = prior.binding;
    else if (!GameType(child.binding.type) || !GameType(child.binding.interfaceType))
        child.binding = {};
    if (indirect && (!BoundActor(child, agent, prior.binding) || prior.retry.ship != root.retry.ship ||
                     prior.retry.cabin != root.retry.cabin))
        return fail("binding_changed");
    const auto proof = RequestOwnership(child);
    const auto live = FollowerSnapshot(agent);
    if (!proof.actor || !proof.cell || !proof.held || !proof.shipLocal || live.request != x.request ||
        live.solution != x.solution || !live.requestKnown || !live.pathKnown || live.vtable != x.vtable ||
        !RequestIdentity::Same(live.goal, x.goal) || !RequestIdentity::Same(live.start, x.start) ||
        !root.task.matches(CurrentTask(root)))
        return fail("ownership_race");
    {
        Pending check{};
        std::lock_guard lock(g_pendingLock);
        reason = selectRoot(form, x.goal, GetTickCount64(), check);
        if (!reason && (check.serial != root.serial || g_pending.Find(x.request)))
            reason = "generation";
        if (!reason)
        {
            child.serial = ++g_serial;
            g_pending.Register(child);
        }
    }
    if (reason)
        return fail(reason);
#if defined(CREW_PROBE) || defined(CREW_DEV)
    report("current", child, x.request, direct ? "direct" : "verified_binding", true);
#endif
#ifdef CREW_PROBE
    Lifecycle::registered(child, child.goal);
#endif
    return child;
}
} // namespace TravelBinding
