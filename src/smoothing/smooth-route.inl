// Try the engine first. A complete A* chain is required before a failed smooth can enter the detour solver.
// Preserve the distinction between complete input and a partial result from the native graph.
/**
 * @brief Run native smoothing and evaluate eligible corrections before returning the solution.
 *
 * @param context Native navigation search context.
 * @param start Native search start descriptor.
 * @param goal Native search destination descriptor.
 * @param badNodes Native rejection list updated by smoothing.
 * @param triangles Selected triangle chain.
 * @param exclusions Native transition array for the current corridor.
 * @param partialInput Whether the engine supplied an incomplete corridor.
 *
 * @note Preserve native ownership of solution arrays when exchanging trial results.
 */
bool HookSmooth(void *context, const void *start, const void *goal, void *badNodes, const void *triangles,
                void *exclusions, bool partialInput)
{
    const auto pending = FindSearch(context);
#ifdef CREW_PROBE
    Lifecycle::projected(pending,start,goal,partialInput);
#endif
    SmoothReasons reasons{.list = reinterpret_cast<std::uintptr_t>(badNodes)};
    unsigned originalBad = 0;
    const bool known = pending.serial && Read(reasons.list, originalBad);
    const auto previous = std::exchange(g_smoothReasons, pending.serial ? &reasons : nullptr);
    float cornerRadius = 0;
    const float deltaZ = std::abs(pending.start.z - pending.goal.z);
    const bool crossDeck = deltaZ > .25F;
    const bool shipLocal = pending.serial && pending.retry.ship && pending.start.origin == UINT32_MAX &&
                           pending.goal.origin == UINT32_MAX;
    const bool crossVerified = crossDeck && bool(g_segmentState.crossDeckProof);
    const bool align = g_alignCornerRadius && pending.serial && pending.retry.ship && g_segmentState.fullChain &&
                       !partialInput && pending.start.origin == UINT32_MAX && pending.goal.origin == UINT32_MAX &&
                       (deltaZ <= .20F || crossVerified) &&
                       Read(pending.request + AL::abi.OffsetRequestRadius, cornerRadius) &&
                       std::isfinite(cornerRadius) && cornerRadius >= .15F && cornerRadius <= .65F;
    const auto previousRadius = std::exchange(g_cornerRadiusStock, align ? cornerRadius : 0);
    const bool graphEligible = shipLocal;
    const auto priorArc =
        std::exchange(g_arcClearanceEligible,
                      graphEligible && !partialInput && g_segmentState.fullChain && (!crossDeck || crossVerified));
    constexpr bool collectPortal = false;
    const auto priorCollect = std::exchange(g_collectCorridorRetry, collectPortal);
    if (collectPortal)
        Smoothing::ResetRetryPortal();
    if (!partialInput)
        WanderEndpoints::Slope(context, goal, triangles);
    std::uintptr_t initial = 0;
    if (directEnabled && shipLocal && !partialInput && known && originalBad <= 16384)
    {
        auto output = Ptr(reinterpret_cast<std::uintptr_t>(context) + AL::abi.OffsetSearchContextOutput);
        unsigned size = 0;
        if (output && Read(output + AL::abi.OffsetSolutionCount, size) && !size)
            initial = output;
    }
    const bool sameDeckVerified =
        sameDeckEnabled && frontierEnabled && shipLocal && pending.retry.cabin && !crossDeck &&
        DirectRoute::sameLevel(g_segmentState.sameDeckProof, pending.start.z, pending.goal.z);
    const bool directVerified = crossVerified || sameDeckVerified;
    DirectRoute::Reach frontier;
#ifdef CREW_PROBE
    ArcProbe::Batch arcBatch{&pending};
    auto *previousBatch =
        std::exchange(ArcProbe::active, pending.serial && pending.retry.ship ? &arcBatch : nullptr);
#endif
#ifdef CREW_PROBE
    RouteProbe::Clearance checks{};
    auto *priorProbe = std::exchange(RouteProbe::active, pending.retry.ship ? &checks : nullptr);
    const bool preparedInput = bool(g_segmentState.preparedSearch);
#endif
    bool found = false;
    {
        DirectRoute::Observe watch(
            frontierEnabled && directEnabled && initial && align && directVerified && !partialInput ? &frontier
                                                                                                    : nullptr);
        if (auto prepared = std::exchange(g_segmentState.preparedSearch, {}))
        {
            found = ExpandedSearch::publish(*prepared, pending, context, start, goal, triangles, badNodes,
                                            partialInput);
            if (!found)
                initial = 0;
        }
        else
            found = g_smooth(context, start, goal, badNodes, triangles, exclusions, partialInput);
    }
#ifdef CREW_PROBE
    RouteProbe::active = priorProbe;
    RouteProbe::log(pending, "SMOOTH",
                    "attempt=%u partial=%d full=%d prepared=%d aligned=%d stockRadius=%.3f "
                    "builds=%u radius=%.3f arcEligible=%d calls=%u stockFailures=%u retry=%u rescued=%u "
                    "volumeRadius=%.3f failedChecks=%X reachKnown=%d states=%u accepted=%u ok=%d",
                    unsigned(g_segmentState.attempt), int(partialInput), int(g_segmentState.fullChain),
                    int(preparedInput), int(align), cornerRadius, checks.builds, checks.radius,
                    int(g_arcClearanceEligible), checks.calls, checks.failed, checks.retries, checks.rescued,
                    checks.volume, checks.mask, int(frontier.complete), frontier.states, frontier.accepted,
                    int(found));
    RouteProbe::edges(pending, badNodes, known ? originalBad : UINT32_MAX, "smooth");
    bool directTried = false;
#endif
#ifdef CREW_TRACE
    bool smoothedBeforeDetour = found;
#endif
    if (!found && directEnabled && initial && align && directVerified && !partialInput && known &&
        g_segmentState.fullChain && g_segmentState.serial == pending.serial && pending.retry.cabin)
    {
#ifdef CREW_PROBE
        directTried = true;
#endif
        found = NativeSections::direct(pending, context, start, goal, badNodes, triangles, exclusions, originalBad,
                                       initial, cornerRadius, frontier);
    }
#ifdef CREW_PROBE
    ArcProbe::active = previousBatch;
    RouteProbe::log(pending, "ARC_SUMMARY", "attempt=%u seen=%u sampled=%u", unsigned(g_segmentState.attempt),
                    arcBatch.seen, arcBatch.sampled);
#endif
#ifdef CREW_PROBE
    RouteProbe::log(pending, "SMOOTH_END", "attempt=%u direct=%d verified=%d ok=%d",
                    unsigned(g_segmentState.attempt), int(directTried), int(directVerified), int(found));
#endif
    g_collectCorridorRetry = priorCollect;
    g_arcClearanceEligible = priorArc;
    g_cornerRadiusStock = previousRadius;
#ifdef CREW_TRACE
    if (pending.serial)
    {
        Autonomy::ErrorScope save;
        unsigned rejectedAfter = 0;
        Read(reasons.list, rejectedAfter);
        Flight::log(pending.actorID, pending.serial, "SMOOTH",
                    "attempt=%u partialInput=%d fullChain=%d beforeDirect=%d ok=%d bad=%u->%u candidates=%u "
                    "overflow=%d radius=%.3f",
                    unsigned(g_segmentState.attempt), int(partialInput), int(g_segmentState.fullChain),
                    int(smoothedBeforeDetour), int(found), originalBad, rejectedAfter, reasons.count,
                    int(reasons.overflow), cornerRadius);
        if (!found)
            for (unsigned i = 0; i < std::min(8u, reasons.count); i++)
            {
                const auto &r = reasons.candidates[i];
                Flight::log(pending.actorID, pending.serial, "EDGE", "face=%u side=%u site=%llX",
                            unsigned(r.triangle), r.side, Flight::U(r.site));
            }
    }
#endif
    g_smoothReasons = previous;
    g_segmentState.routeSmoothed =
        found && !partialInput && g_segmentState.fullChain && pending.serial == g_segmentState.serial;

    return found;
}
