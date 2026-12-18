// Try the engine first. A complete A* chain is required before a failed smooth can enter the detour solver.
// Preserve the distinction between complete input and a partial result from the native graph.
bool HookSmooth(void *context, const void *start, const void *goal, void *badNodes, const void *triangles,
                void *exclusions, bool partialInput)
{
    const auto pending = FindSearch(context);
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
                       (deltaZ <= .20F || crossVerified) && Read(pending.request + 0x148, cornerRadius) &&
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
        auto output = Ptr(reinterpret_cast<std::uintptr_t>(context) + 0x40);
        unsigned size = 0;
        if (output && Read(output + 0x90, size) && !size)
            initial = output;
    }
    const bool sameDeckVerified =
        sameDeckEnabled && frontierEnabled && shipLocal && pending.retry.cabin && !crossDeck &&
        DirectRoute::sameLevel(g_segmentState.sameDeckProof, pending.start.z, pending.goal.z);
    const bool directVerified = crossVerified || sameDeckVerified;
    DirectRoute::Reach frontier;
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
#ifdef CREW_TRACE
    bool smoothedBeforeDetour = found;
#endif
    if (!found && directEnabled && initial && align && directVerified && !partialInput && known &&
        g_segmentState.fullChain && g_segmentState.serial == pending.serial && pending.retry.cabin)
    {
        found = NativeSections::direct(pending, context, start, goal, badNodes, triangles, exclusions, originalBad,
                                       initial, cornerRadius, frontier);
    }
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
