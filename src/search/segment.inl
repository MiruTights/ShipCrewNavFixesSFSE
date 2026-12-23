// One segment may invoke the graph and smoother several times. Publish a fallback only after the engine
// finishes its own attempts.
/**
 * @brief Bind the current segment to nested graph and smoothing callbacks.
 *
 * @param context Native navigation search context.
 * @param first Starting index of the native segment.
 * @param last Ending index of the native segment.
 */
bool HookSegment(void *context, std::uint32_t first, std::uint32_t last)
{
    const auto pending = FindSearch(context);
    const auto previous = std::exchange(g_segmentState, SegmentState{pending.serial, 0, -1.0F});

    // The width stubs use this thread's slot only during a ship NPC segment.
    const bool scoped =
        pending.serial != 0 ||
        Furniture::preflight(Ptr(reinterpret_cast<uintptr_t>(context) + AL::abi.OffsetSearchContextRequest));
    SegmentScope scope(scoped);
    if (first == 0 && last == 1 && pending.retry.ship && pending.retry.cabin)
    {
        g_segmentState.retryRequest = pending.request;
    }
#ifdef CREW_PROBE
    RouteProbe::log(pending, "BEGIN", "range=%u..%u cabin=%d start=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f", first,
                    last, int(bool(pending.retry.cabin)), pending.start.x, pending.start.y, pending.start.z,
                    pending.goal.x, pending.goal.y, pending.goal.z);
#endif
#ifdef CREW_TRACE
    auto segmentStarted = GetTickCount64();
#endif
    bool found = g_segment(context, first, last);
    // Mirror the native partial segment contract only on this exact output.
    const auto projected = g_segmentState.projectedSolution;
    if (projected)
    {
        auto sol = Ptr(reinterpret_cast<uintptr_t>(context) + AL::abi.OffsetSearchContextOutput);
        unsigned char flag = 255;
        Location live{}, end{};
        unsigned n = 0;
        auto data = Ptr(sol + AL::abi.OffsetSolutionPoints);
        bool same =
            sol == projected && g_segmentState.serial == pending.serial &&
            Ptr(reinterpret_cast<uintptr_t>(context) + AL::abi.OffsetSearchContextRequest) == pending.request &&
            Read(pending.request + AL::abi.OffsetRequestGoal, live) && RequestIdentity::Same(live, pending.goal) &&
            Read(sol + AL::abi.OffsetSolutionPartial, flag) && flag <= 1 &&
            Read(sol + AL::abi.OffsetSolutionCount, n) && n >= 2 && n <= 256 && data &&
            Read(data + (n - 1) * kDetailedPointStride, end) && Valid(end) && end.origin == UINT32_MAX &&
            RouteGuard::Distance(XYZ(end), g_segmentState.projectedEnd) < .025f;
        bool partial = same && RouteGuard::Distance(XYZ(end), XYZ(pending.goal)) > .24f;
        if (partial)
        {
            *reinterpret_cast<unsigned char *>(sol + AL::abi.OffsetSolutionPartial) = 1;
            found = false;
            g_segmentState.routeSmoothed = false;
        }
    }
    if (g_segmentState.prefixPlan)
        ProgressiveSmoothing::finish(pending, context, found);
    TrackMesh(pending);

    if ((taskEnabled) && found && pending.serial && g_segmentState.routeMesh && g_segmentState.routeSmoothed &&
        g_segmentState.retryRequest == pending.request && first == 0 && last == 1)
    {
        try
        {
            std::uintptr_t solution = 0;
            if (Read(reinterpret_cast<std::uintptr_t>(context) + AL::abi.OffsetSearchContextOutput, solution))
                RememberRoute(pending, solution, *g_segmentState.routeMesh);
        }
        catch (...)
        {
        }
    }
#ifdef CREW_TRACE
    if (pending.serial)
    {
        Flight::log(pending.actorID, pending.serial, "SEGMENT", "range=%u..%u ok=%d attempts=%u smooth=%d ms=%llu",
                    first, last, int(found), unsigned(g_segmentState.attempt), int(g_segmentState.routeSmoothed),
                    GetTickCount64() - segmentStarted);
        Flight::path(pending, Ptr(reinterpret_cast<uintptr_t>(context) + AL::abi.OffsetSearchContextOutput),
                     "OUTPUT", pending.request);
    }
#endif
#ifdef CREW_PROBE
    if (pending.serial && pending.retry.ship)
    {
        Autonomy::ErrorScope preserve;
        const auto output = Ptr(reinterpret_cast<uintptr_t>(context) + AL::abi.OffsetSearchContextOutput);
        unsigned count = 0;
        unsigned char flag = 255;
        if (output)
        {
            Read(output + AL::abi.OffsetSolutionCount, count);
            Read(output + AL::abi.OffsetSolutionPartial, flag);
        }
        RouteProbe::log(pending, "SEGMENT",
                        "range=%u..%u ok=%d attempts=%u smooth=%d output=%llX count=%u flag=%u", first, last,
                        int(found), unsigned(g_segmentState.attempt), int(g_segmentState.routeSmoothed), output,
                        count, unsigned(flag));
        Lifecycle::built(pending, output, found, first,last);
        ReleaseProbe::flush();
    }
#endif
#ifdef CREW_PROBE
    {
        Autonomy::ErrorScope save;
        const auto ctx = reinterpret_cast<uintptr_t>(context);
        const auto output = Ptr(ctx + AL::abi.OffsetSearchContextOutput);
        unsigned count{};
        unsigned char flag = 255;
        if (output && found)
        {
            Read(output + AL::abi.OffsetSolutionCount, count);
            Read(output + AL::abi.OffsetSolutionPartial, flag);
        }
        ReleaseProbe::record("SCOPE_SEARCH req=%llX actor=%08X seq=%llu scoped=%d found=%d count=%u flag=%u",
                             Ptr(ctx + AL::abi.OffsetSearchContextRequest), pending.actorID, pending.serial,
                             int(scoped), int(found), count, unsigned(flag));
    }
#endif
    g_segmentState = previous;
    return found;
}
