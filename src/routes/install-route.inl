// Observe the actual controller slots after forwarding the call. A submitted solution can differ from the
// installed one.
/**
 * @brief Preserve eligible progress or forward the native install and verify the resulting slots.
 *
 * @param follower Movement controller associated with the actor.
 * @param requestSlot Address of the incoming request pointer.
 * @param solutionSlot Address of the incoming solution pointer.
 * @param caller Relative call site used to distinguish a replan from an unconditional install.
 *
 * @note Read the follower slots again after forwarding. The controller can install a different solution.
 */
void HookInstall(void *follower, const void *requestSlot, const void *solutionSlot, std::uintptr_t caller)
{
    Pending pending{};
    std::uintptr_t request = 0, incoming = 0;
    const auto agent = reinterpret_cast<std::uintptr_t>(follower);
    // Snapshot the previous slot before native code replaces it.
    std::uintptr_t previousRequest{};
    // Only the replan site is eligible to suppress an install. The two other sites still need
    // the native call even when the incoming path looks partial.
#ifdef CREW_PROBE
    const auto trace = Lifecycle::begin(agent, caller, requestSlot, solutionSlot);
#endif
    if (caller == AL::Sites::InstallSecondary)
    {
        auto error = GetLastError();
        bool keep = false;
        try
        {
            keep = WanderEndpoints::Keep(agent, requestSlot, solutionSlot) ||
                   ((taskEnabled || partialEnabled) && PreserveTask(agent, requestSlot, solutionSlot));
        }
        catch (...)
        {
        }
        SetLastError(error);
        if (keep)
        {
#ifdef CREW_PROBE
            ScopeAudit::trace(MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner)), "guard",
                              Ptr(agent + AL::abi.OffsetFollowerActive), "kept");
            Lifecycle::finish(trace, FollowerSnapshot(agent), true);
#endif
#ifdef CREW_TRACE
            Autonomy::ErrorScope preserveError;
            auto in = SlotSnapshot(requestSlot, solutionSlot), old = FollowerSnapshot(agent);
            auto match = FindPending(in.request);
            Flight::path(match, in.solution, "REJECT", in.request);
            Flight::path(FindPending(old.request), old.solution, "KEEP", old.request);
#endif
#ifdef CREW_PROBE
            // PreserveTask may have kept a request different from the incoming one.
            try
            {
                Autonomy::ErrorScope preserve;
                const auto retained = FollowerSnapshot(agent);
                ProbeInstalledRoute(FindPending(retained.request), retained, true);
            }
            catch (...)
            {
            }
#endif
            return;
        }
    }
    NativeAdapter::Forward(
        g_install,
        [&] {
            Read(reinterpret_cast<std::uintptr_t>(requestSlot), request);
            Read(reinterpret_cast<std::uintptr_t>(solutionSlot), incoming);
            if (TravelBinding::bindCurrent)
                Read(agent + AL::abi.OffsetFollowerActive, previousRequest);
            pending = FindPending(request);
            if (!pending.serial)
                pending = InheritOwnedRequest(agent, request);
#ifdef CREW_PROBE
            Autonomy::ErrorScope save;
            ReleaseProbe::record("ROUTE_BIND id=%llu actor=%08X seq=%llu req=%llX parent=%llu registered=%d",
                                 trace.id, pending.actorID, pending.serial, request, pending.parentSerial,
                                 int(pending.serial != 0));
#endif
        },
        [&] {
            auto installed = FollowerSnapshot(agent);
            if (TravelBinding::bindCurrent && !pending.serial && request && incoming &&
                installed.request == request && installed.solution == incoming)
                pending = TravelBinding::recover(agent, previousRequest, installed);
#ifdef CREW_PROBE
            Lifecycle::finish(trace, installed, false);
            if (installed.request)
                ScopeAudit::trace(MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner)), "install",
                                  installed.request, pending.serial ? "tracked" : "native", pending.retry.ship);
            RouteProbe::log(pending, "FORWARD", "caller=%llX incoming=%llX installed=%llX installedReq=%llX",
                            uintptr_t(caller), incoming, installed.solution, installed.request);
#endif
#ifdef CREW_TRACE
            Flight::path(pending, installed.solution, "INSTALL", installed.request);
#endif
#ifdef CREW_PROBE
            if (pending.request == installed.request)
                ProbeInstalledRoute(pending, installed, false);
#endif
            ShipWander::Restart::Installed(agent, installed.request, installed.solution);
            if (caller == AL::Sites::InstallSecondary)
                WanderEndpoints::Installed(agent, installed);
            if (installed.request == request && installed.solution == incoming)
            {
                double gap = -1;

                EarlyPlan::Installed(pending, agent, installed, gap);
                ObserveInstalled(pending, installed);
            }
            if (pending.serial)
            {
                std::uintptr_t activeRequest = 0, activeSolution = 0;
                const bool confirmed = Read(agent + AL::abi.OffsetFollowerActive, activeRequest) &&
                                       Read(agent + AL::abi.OffsetFollowerSolution, activeSolution) &&
                                       activeRequest == request;
                if (confirmed)
                    BindRequest(pending, agent);
            }
        },
        follower, requestSlot, solutionSlot);
}

/**
 * @brief Supply the calling site to the shared controller installation hook.
 *
 * @param follower Movement controller associated with the actor.
 * @param requestSlot Address of the incoming request pointer.
 * @param solutionSlot Address of the incoming solution pointer.
 */
template <AL::Location Site> void HookInstallAt(void *follower, const void *requestSlot, const void *solutionSlot)
{
    HookInstall(follower, requestSlot, solutionSlot, Site);
}
