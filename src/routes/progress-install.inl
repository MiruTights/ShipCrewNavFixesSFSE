#include "runtime/addresses.h"
/**
 * @brief Remember progress from the route actually accepted by the controller.
 *
 * @param p Captured request and actor context.
 * @param x Request and solution read back from the follower.
 */
void ObserveInstalled(const Pending &p, const SwapSnapshot &x) noexcept
{
    auto decision = [&]([[maybe_unused]] const char *reason, [[maybe_unused]] bool saved = false) {
#if defined(CREW_PROBE) || defined(CREW_DEV)
        if (p.recoveredFrom)
            TravelBinding::report("cache", p, x.request, reason, saved);
#endif
    };
#if defined(CREW_PROBE) || defined(CREW_DEV)
    if (p.recoveredFrom && !TravelBinding::protectRecovered)
        return decision("disabled");
#endif
    if (!p.serial || !x.pathKnown || !x.requestKnown || !x.solution || x.request != p.request || x.count < 2 ||
        !RequestIdentity::Same(x.goal, p.goal))
        return decision("descriptor");
    Autonomy::ErrorScope scope;
    try
    {
        const bool partial = x.flag == 1;
        if (x.vtable != g_base + AL::at<429184> || x.vtable != p.vtable)
            return decision("type");
        auto liveTask = CurrentTask(p);
#if defined(CREW_PROBE) || defined(CREW_TRACE)
        TraceTaskDifference(p, "cache", liveTask);
#endif
        if (!p.task.permitsRetention(liveTask, relaxedTaskIdentity) ||
            (partial ? (!partialEnabled || x.count < 6 || std::abs(x.last.z - p.goal.z) > .45f)
                     : (!taskEnabled || x.flag != 0 || RouteGuard::Distance(XYZ(x.last), XYZ(p.goal)) > .24f)))
            return decision("eligibility");
        CheckedRoute r{};
        r.serial = p.serial;
        r.request = p.request;
        r.solution = x.solution;
        r.created = GetTickCount64();
        r.task = p.task;
        r.goal = XYZ(p.goal);
        r.progress.tick = r.created;
        if (!(partial ? ReadPartialPath : ReadRoute)(x.solution, r.path) || r.path.size() != x.count ||
            r.path.back() != XYZ(x.last))
            return decision("path");
        ProgressMesh source{};
        {
            std::lock_guard lock(g_guardLock);
            for (auto &s : progressMeshes.For(p.actorID))
                if (s.tick > source.tick && r.created >= s.tick && r.created - s.tick <= 120000 &&
                    s.key.permitsRetention(p.task, relaxedTaskIdentity))
                    source = s;
        }
        r.mesh = source.mesh;
        auto stamp = source.serial ? AreaStamp(r, r.area) : std::nullopt;
        bool valid = stamp && *stamp == source.mesh.stamp;
        if (!valid)
            return decision("mesh");
#if defined(CREW_PROBE) || defined(CREW_DEV)
        if (p.recoveredFrom)
        {
            const auto check = FollowerSnapshot(p.follower);
            const auto owner = RequestOwnership(p);
            if (!owner.actor || !owner.cell || !owner.held || !owner.shipLocal || check.request != p.request ||
                check.solution != x.solution || !check.pathKnown || !check.requestKnown ||
                check.count != x.count || check.flag != x.flag || !RequestIdentity::Same(check.goal, p.goal) ||
                !RequestIdentity::Same(check.last, x.last) || !liveTask.matches(CurrentTask(p)) ||
                r.area.size() + 1 != r.path.size())
                return decision("changed_or_missing_area");
        }
#endif
        {
            std::lock_guard lock(g_guardLock);
            (partial ? progressPaths : installedFull).Push(p.actorID, std::move(r));
        }
        decision(partial ? "partial" : "full", true);
    }
    catch (...)
    {
        decision("exception");
    }
}

/**
 * @brief Sample movement against the saved route before deciding whether to retain it.
 *
 * @param form Actor form identifier.
 * @param actor Actor reference address.
 * @param agent Movement controller associated with the actor.
 * @param now Current monotonic tick count in milliseconds.
 */
void SampleProgress(unsigned form, std::uintptr_t actor, std::uintptr_t agent, std::uint64_t now)
{
    if (!partialEnabled || !agent)
        return;
    auto request = Ptr(agent + AL::abi.OffsetFollowerActive),
         solution = Ptr(agent + AL::abi.OffsetFollowerSolution);
    Point here{};
    if (!request || !solution || !Read(actor + AL::abi.OffsetReferencePosition, here))
        return;
    std::lock_guard lock(g_guardLock);
    for (auto &r : progressPaths.For(form))
    {
        if (r.task.actor != actor || r.request != request || r.solution != solution || now < r.created ||
            now - r.created > 30000 || r.path.empty())
            continue;
        auto end = r.path.back();
        auto progress = r.progress;
        auto d = RouteGuard::Check(r.path, here, end, end, r.goal, progress, now);
        if (d.keep)
            r.progress = progress;
    }
}
