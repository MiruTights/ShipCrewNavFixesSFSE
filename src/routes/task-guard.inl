#if defined(CREW_PROBE) || defined(CREW_TRACE)
/**
 * @brief Emit both identities so simultaneous changes remain visible.
 * @param p Request whose solution is being protected.
 * @param stage Comparison site in the controller update.
 * @param other Live or incoming key compared with the registered task.
 */
void TraceTaskDifference(const Pending &p, const char *stage, const TaskRoute::Key &other)
{
    if (p.task.matches(other))
        return;
    auto emit = [&](const char *side, const TaskRoute::Key &k) {
        constexpr auto format = "stage=%s side=%s capture=%s relaxed=%d eligible=%d ref=%llX form=%08X "
                                "cell=%08X ship=%08X type=%llX package=%llX id=%08X target=%08X "
                                "procedure=%d once=%d goal=%.5f,%.5f,%.5f";
        const int eligible = p.task.permitsRetention(other, relaxedTaskIdentity);
#ifdef CREW_PROBE
        RouteProbe::log(p, "TASK_IDENTITY", format,
#else
        Flight::log(p.actorID, p.serial, "TASK_IDENTITY", format,
#endif
                        stage, side, k.capture, int(relaxedTaskIdentity), eligible, k.actor, k.form, k.cell,
                        k.ship, k.type, k.package, k.packageId, k.target, k.procedure, int(k.once), k.goal[0],
                        k.goal[1], k.goal[2]);
    };
    emit("registered", p.task);
    emit("observed", other);
}
#endif

// Only the replan call site invokes this guard. Other install sites still forward directly to the
// controller.
// Runs only before the native install. Never replace a solution or revive a stale path.
/**
 * @brief Check task identity, mesh validity and remaining progress before suppressing a replacement.
 *
 * @param agent Movement controller associated with the actor.
 * @param requestSlot Address of the incoming request pointer.
 * @param solutionSlot Address of the incoming solution pointer.
 *
 * @return True when the caller should skip the replacement and retain the installed solution.
 */
bool PreserveTask(std::uintptr_t agent, const void *requestSlot, const void *solutionSlot)
{
    auto next = SlotSnapshot(requestSlot, solutionSlot);
    // These exits precede the normal GUARD event. Attribute them to the incoming
    // binding when the controller has already released its previous request.
    auto skip = [&]([[maybe_unused]] const char *why, [[maybe_unused]] const SwapSnapshot &prior) {
#if defined(CREW_PROBE) || defined(CREW_TRACE)
        auto context = FindPending(next.request);
        if (!context.serial && prior.request)
            context = FindPending(prior.request);
        if (context.serial && context.retry.ship)
        {
            constexpr auto format = "reason=%s old=%llX oldSolution=%llX oldCount=%u oldFlag=%u "
                                    "next=%llX nextSolution=%llX nextCount=%u nextFlag=%u";
#ifdef CREW_PROBE
            RouteProbe::log(context, "GUARD_SKIP", format,
#else
            Flight::log(context.actorID, context.serial, "GUARD_SKIP", format,
#endif
                            why, prior.request, prior.solution, prior.count, unsigned(prior.flag), next.request,
                            next.solution, next.count, unsigned(next.flag));
        }
#endif
        return false;
    };
    if (!next.pathKnown || next.flag != 1)
        return skip(!next.pathKnown  ? "incoming_unreadable"
                    : next.flag == 0 ? "incoming_full"
                                     : "incoming_flag",
                    {});
    auto old = FollowerSnapshot(agent);
    const bool partial = old.flag == 1;
    if (!old.pathKnown)
        return skip(!old.solution ? "old_empty" : "old_unreadable", old);
    if (!(partial ? partialEnabled : taskEnabled && old.flag == 0))
        return skip(old.flag > 1 ? "old_flag" : "disabled", old);
    if (old.solution == next.solution)
        return skip("same_solution", old);
    const auto p = FindPending(old.request);
    if (!p.serial)
        return skip("old_unbound", old);
#if defined(CREW_PROBE) || defined(CREW_DEV)
    if (p.recoveredFrom && !TravelBinding::protectRecovered)
        return skip("recovered_disabled", old);
#endif
    TaskRoute::Key observed{};
    bool relaxed = false;
    CheckedRoute saved{};
    unsigned tail = 0;
    bool installed = false, inheritedSuffix = false, recentSuffix = false;
    RouteGuard::Decision result{};

    auto identityFailure = [&]() -> const char * {
        if (p.follower != agent)
            return "follower";
        if (!old.requestKnown)
            return "old_unknown";
        if (!next.requestKnown)
            return "next_unknown";
        if (old.vtable != p.vtable)
            return "old_type";
        if (next.vtable != p.vtable)
            return "next_type";
        if (!next.request)
            return "request";
        if (!next.solution)
            return "solution";
        if (!RequestIdentity::Same(old.goal, next.goal))
            return "incoming_goal";
        if (!RequestIdentity::Same(p.goal, old.goal))
            return "registered_goal";
        if (next.start.origin != UINT32_MAX)
            return "start_space";
        if (next.first.origin != UINT32_MAX)
            return "first_space";
        if (next.last.origin != UINT32_MAX)
            return "last_space";
        observed = CurrentTask(p);
#if defined(CREW_PROBE) || defined(CREW_TRACE)
        TraceTaskDifference(p, "live", observed);
#endif
        relaxed = !p.task.matches(observed);
        if (!p.task.permitsRetention(observed, relaxedTaskIdentity))
            return "task";
        return nullptr;
    };
    auto reportDecision = [&](bool keep, [[maybe_unused]] const char *reason) {
#if defined(CREW_PROBE) || defined(CREW_DEV)
        if (p.recoveredFrom)
            TravelBinding::report("guard", p, old.request, reason ? reason : "unknown", keep);
#endif
#ifdef CREW_TRACE
        Flight::log(p.actorID, p.serial, "GUARD", "keep=%d old=%llX next=%llX partial=%d relaxed=%d reason=%s",
                    int(keep), old.request, next.request, int(partial), int(relaxed), reason ? reason : "unknown");
#endif
#ifdef CREW_PROBE
        RouteProbe::log(p, "GUARD", "keep=%d old=%llX next=%llX partial=%d relaxed=%d reason=%s", int(keep),
                        old.request, next.request, int(partial), int(relaxed), reason ? reason : "unknown");
#endif
        return keep;
    };
    if (auto why = identityFailure())
    {
        return reportDecision(false, why);
    }
    const auto incoming = FindPending(next.request);
    if (incoming.serial)
    {
#if defined(CREW_PROBE) || defined(CREW_TRACE)
        TraceTaskDifference(p, "incoming", incoming.task);
#endif
        if (!p.task.permitsRetention(incoming.task, relaxedTaskIdentity))
            return reportDecision(false, "task_changed");
        relaxed |= !p.task.matches(incoming.task);
    }
    auto owned = RequestOwnership(p);
    Point here{};
    if (!owned.held || !owned.actor || !owned.cell || !owned.shipLocal ||
        !Read(p.actor + AL::abi.OffsetReferencePosition, here))
        return reportDecision(false, "owner");
    std::vector<Point> active;
    auto readPath = partial ? ReadPartialPath : ReadRoute;
    if (!readPath(old.solution, active))
        return reportDecision(false, "live_path");
    auto now = GetTickCount64();

    {
        std::lock_guard lock(g_guardLock);
        // Prefer the exact controller solution. Never match a different task by geometry alone.
        for (auto &r : (partial ? progressPaths : installedFull).For(p.actorID))
        {
            if (!r.serial || !p.task.permitsRetention(r.task, relaxedTaskIdentity) || now < r.created ||
                (now - r.created > 30000 && (partial || !RouteOptions::renew)) || r.created < saved.created ||
                r.serial != p.serial || r.request != old.request || r.solution != old.solution || r.path != active)
                continue;
            saved = r;
            tail = static_cast<unsigned>(active.size());
            installed = true;
        }
        // A related request can keep a verified tail while replacing its first two knots.
        // Use only the original installation as the reference, never a chain of approximate matches.
        if (!partial && !installed && RouteOptions::revalidate)
            for (auto &r : installedFull.For(p.actorID))
            {
                if (!r.serial || !p.task.permitsRetention(r.task, relaxedTaskIdentity) || now < r.created ||
                    r.created < saved.created || now - r.created > 120000 || r.area.size() + 1 != r.path.size() ||
                    (now - r.created > 30000 && !RouteOptions::renew))
                    continue;
                if (auto n = RetryHistory::suffix(r.path, active))
                {
                    saved = r;
                    tail = n;
                    installed = true;
                    inheritedSuffix = true;
                }
            }
        // Retain the v26 verified suffix fallback when no exact full installation exists.
        if (!partial && !installed)
            for (auto &r : g_checked.For(p.actorID))
            {
                if (!r.serial || !p.task.permitsRetention(r.task, relaxedTaskIdentity) || now < r.created ||
                    now - r.created > 30000 || r.created < saved.created)
                    continue;

                if (auto n = TaskRoute::Match(r.path, active))
                {
                    saved = r;
                    tail = n;
                }
            }
    }
    if (!tail)
        return reportDecision(false, "no_tail");
    relaxed |= !p.task.matches(saved.task);
    result = partial ? PartialProgress::evaluate(active, here, saved.goal, XYZ(next.last), saved.progress, now,
                                                 taskEnabled)
                     : TaskRoute::evaluate(saved.path, active, here, saved.goal, XYZ(next.last), saved.progress,
                                           now, installed && RouteOptions::rejoin ? .9f : .48f);
    if (partial && result.keep && std::string_view(result.reason) == "cross_deck_progress")
    {
        if (!installed || saved.area.size() + 1 != active.size())
            return reportDecision(false, "cross_no_baseline");
    }
    if (!result.keep)
        return reportDecision(false, result.reason);
    const char *why = "mesh";
    const RouteArea::Keys empty;
    const auto baselineMesh = saved.mesh.stamp;
    bool reboundToMesh = false;
    bool refreshedMesh = RouteArea::Refresh(
        saved.mesh.stamp, saved.path, result.offset <= .32f ? saved.area : empty, result.edge,
        [](std::uintptr_t addr, void *dst, std::size_t bytes) {
            SIZE_T n = 0;
            return addr &&
                   ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(addr), dst, bytes, &n) &&
                   n == bytes;
        },
        why);
#include "routes/revalidate-tail.inl"
    if (!partial && installed && (now - saved.created > 30000 || result.offset > .48f))
    {
        bool connector = result.offset <= .48f;
        if (!connector)
        {
            CorridorWalk::Walk w;
            std::array<Point, 2> join{here, result.nearest};
            auto snap = CorridorMemory::Capture<false>(
                CorridorFeedback::Portal{saved.mesh.stamp.mesh},
                [](uintptr_t a, void *dst, size_t bytes) {
                    SIZE_T n = 0;
                    return a &&
                           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(a), dst, bytes,
                                             &n) &&
                           n == bytes;
                },
                [&](const auto &v, const auto &f) {
                    connector = w.trace(f, v, join, UINT32_MAX, UINT32_MAX, .24f);
                });
            connector = connector && snap && *snap == saved.mesh.stamp;
        }
        if (!connector)
            return reportDecision(false, "unsafe_connector");
        if (now - saved.created > 30000 && !(saved.progress.along >= .18f && now - saved.progress.tick <= 3000))
            return reportDecision(false, "expired");
    }
    const auto check = FollowerSnapshot(agent), queued = SlotSnapshot(requestSlot, solutionSlot);
    std::vector<Point> live;
    // A second transition during validation is a race, even in relaxed mode.
    const auto finalTask = CurrentTask(p);
#if defined(CREW_PROBE) || defined(CREW_TRACE)
    if (!observed.matches(finalTask))
        TraceTaskDifference(p, "commit", finalTask);
#endif
    auto owner = RequestOwnership(p);
    if (!owner.held || !owner.actor || !owner.cell || !observed.matches(finalTask) || !check.requestKnown ||
        check.request != old.request || check.solution != old.solution || !check.pathKnown ||
        check.flag != old.flag || !RequestIdentity::Same(check.goal, old.goal) || !queued.requestKnown ||
        !queued.pathKnown || queued.flag != 1 || queued.request != next.request ||
        queued.solution != next.solution || !RequestIdentity::Same(queued.goal, next.goal) ||
        !RequestIdentity::Same(queued.last, next.last) || !readPath(check.solution, live) || live != active)
        return reportDecision(false, "race");
    bool committed = false;
    {
        std::lock_guard lock(g_guardLock);
        for (auto &r : (partial ? progressPaths : installed ? installedFull : g_checked).For(p.actorID))
        {
            if (r.serial == saved.serial && r.created == saved.created && r.solution == saved.solution &&
                r.progress.tick <= saved.progress.tick && r.progress.along <= saved.progress.along)
            {
                if (reboundToMesh)
                {
                    if (r.mesh.stamp != baselineMesh)
                        break;
                    r.mesh = saved.mesh;
                }
                if (!recentSuffix && !partial && installed)
                {
                    r.verifiedAt = now;
                    r.verifiedDistance = result.along;
                }
                r.progress = saved.progress;
                committed = true;
                break;
            }
        }
    }
    return reportDecision(committed, committed ? (partial ? result.reason : why) : "superseded");
}
