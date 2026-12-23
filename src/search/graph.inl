// Run A* with the native controls or an isolated retry. Verify the endpoints again before treating a
// returned chain as complete.
/**
 * @brief Run native graph search and validate any alternative corridor before accepting it.
 *
 * @param context Native navigation search context.
 * @param start Native search start descriptor.
 * @param goal Native search destination descriptor.
 * @param badNodes Native list of rejected transitions.
 * @param triangles Native output array for the selected faces.
 * @param exclusions Native transition array for the selected chain.
 * @param controls Engine graph search controls.
 *
 * @note A complete triangle chain establishes connectivity only. Smoothing must still produce a usable
 *     path.
 */
bool HookGraph(void *context, const void *start, const void *goal, const void *badNodes, void *triangles,
               void *exclusions, const void *controls)
{
    const auto pending = FindSearch(context);
    const auto badNodeArray = reinterpret_cast<std::uintptr_t>(badNodes);
    std::uint32_t badBefore = 0;
    bool readBadBefore = false;
    const auto attempt = pending.serial && pending.serial == g_segmentState.serial ? ++g_segmentState.attempt : 0;
    if (attempt)
    {
        g_segmentState.stockWidth = -1.0F;
    }
    if (pending.serial)
    {
        readBadBefore = Read(badNodeArray, badBefore);
        float agentRadius = 0.0F;
        if (Read(pending.request + AL::abi.OffsetRequestRadius, agentRadius) && std::isfinite(agentRadius) &&
            agentRadius >= 0.0F)
        {
            const float originalWidth = 2.0F * agentRadius;
            if (attempt)
            {
                g_segmentState.stockWidth = originalWidth;
            }
        }
    }
    // Only use the existing second attempt after the engine itself skipped smoothing.
    // The skip already gave this segment its own mutable exclusion list.
    auto &segment = g_segmentState;
    const auto height = pending.goal.z - pending.start.z;
    if ((approachEnabled && std::abs(height) <= .20f) && attempt == 2 && segment.nativeRetry && segment.local &&
        segment.routeMesh && readBadBefore && badBefore > 0 && badBefore <= 32 &&
        pending.request == segment.retryRequest && pending.retry.cabin && pending.retry.ship &&
        pending.start.origin == UINT32_MAX && pending.goal.origin == UINT32_MAX)
    {
        try
        {
            const auto &snap = *segment.local;
            auto pick = Approach::Select(segment.routeMesh->stamp.mesh, snap.path, snap.faces, snap.vertices,
                                         segment.stockWidth * .5f, pending.start.z);
            auto live = pick.avoid.mesh ? CaptureFeedbackMesh(pick.avoid) : std::optional<CorridorMemory::Stamp>{};
            std::uintptr_t fromInfo = 0, toInfo = 0;
            const bool stable =
                live && *live == segment.routeMesh->stamp &&
                Read(reinterpret_cast<std::uintptr_t>(start) + AL::abi.OffsetSearchEndpointInfo, fromInfo) &&
                fromInfo == live->info &&
                Read(reinterpret_cast<std::uintptr_t>(goal) + AL::abi.OffsetSearchEndpointInfo, toInfo) &&
                toInfo == live->info;

            if (stable)
            {
                for (bool reverse : {false, true})
                {
                    const auto key = pick.avoid.Key(reverse);
                    const auto lookup =
                        reinterpret_cast<int (*)(const void *, const void *)>(g_base + AL::at<71608>);
                    if (lookup(badNodes, key.data()) != -1)
                        continue;
                    unsigned n = 0;
                    reinterpret_cast<AddBadEdgeFn>(g_base + AL::at<36511>)(reinterpret_cast<void *>(badNodeArray),
                                                                           key.data());
                    if (!Read(badNodeArray, n) || n != badBefore + 1)
                    {
                        break;
                    }
                    badBefore = n;
                }
            }
        }
        catch (...)
        {
        }
    }

    // An observed boundary may also trigger on the first cross-deck failure.
    const bool hadPortalEvidence = std::exchange(segment.hasPortalEvidence, false);
    auto baseline53 = std::exchange(segment.previousChain, {});
    segment.preparedSearch.reset();
    auto portalTicket = std::exchange(segment.queuedPortal, std::nullopt);
    bool usePortal = false;
    if (globalPortalRetry && portalTicket && (attempt == 3 || (attempt == 2 && hadPortalEvidence)) &&
        pending.serial && pending.retry.ship && pending.retry.cabin && pending.request == segment.retryRequest &&
        pending.serial == portalTicket->source && pending.start.origin == UINT32_MAX &&
        pending.goal.origin == UINT32_MAX)
    {
        const auto live = CaptureFeedbackMesh(portalTicket->portal);
        auto endpoint = [&](const void *loc, unsigned expected) {
            std::uintptr_t info = 0;
            std::uint16_t face = UINT16_MAX;
            auto addr = reinterpret_cast<std::uintptr_t>(loc);
            return Read(addr + AL::abi.OffsetSearchEndpointInfo, info) && info == portalTicket->stamp.info &&
                   Read(addr + AL::abi.OffsetSearchEndpointFace, face) && face == expected;
        };
        Location liveGoal{};
        usePortal = live && *live == portalTicket->stamp && endpoint(start, segment.startFace) &&
                    endpoint(goal, segment.endFace) &&
                    Read(pending.request + AL::abi.OffsetRequestGoal, liveGoal) &&
                    RequestIdentity::Same(liveGoal, pending.goal);
    }
    unsigned retryRound = 0;
    segment.retryGateCount = 0;
    auto runGraph = [&](const void *settings, std::span<const TrialInput::Key> gates = {}) {
        EdgeEligibility::GateScope scoped(gates);
        const bool trace = pending.serial && pending.retry.ship;
        unsigned before = UINT32_MAX;
        if (trace)
            Read(badNodeArray, before);
        Filter::Audit audit{};
        bool result;
        {
            /** @brief Scope guard for temporary graph search state. */
            struct Restore
            {
                Filter::Audit *saved;

                /** @brief Restore the original state after the graph attempt. */
                ~Restore()
                {
                    Filter::active = saved;
                }
            } guard{std::exchange(Filter::active, trace ? &audit : nullptr)};
            segment.preparedSearch.reset();
            result = g_graph(context, start, goal, badNodes, triangles, exclusions, settings);
        }
#ifdef CREW_PROBE
        RouteProbe::graph(pending, start, goal, triangles, badNodes, gates, before, result, audit.nativeRejects);
#endif
#ifdef CREW_TRACE
        if (pending.serial)
            Flight::log(pending.actorID, pending.serial, "ASTAR", "attempt=%u ok=%d audit=%d filterRejects=%u",
                        unsigned(attempt), int(result), int(trace), unsigned(audit.nativeRejects));
#endif
        if (trace && result && audit.nativeRejects && EdgeEligibility::local && attempt && before != UINT32_MAX &&
            pending.request == segment.retryRequest && pending.retry.cabin &&
            (reinterpret_cast<uintptr_t>(TlsGetValue(g_cornerRadiusTls)) >> 32))
            EdgeEligibility::repair(pending, context, start, goal, triangles, exclusions, badNodes, before);
        return result;
    };
#include "search/global-retry.inl"

    if (!pending.serial)
    {
        return found;
    }
    std::uint32_t count = 0;
    std::uintptr_t data = 0;
    const auto array = reinterpret_cast<std::uintptr_t>(triangles);
    Read(array, count);
    Read(array + AL::abi.OffsetGraphArrayData, data);
    if (Warp::ready && pending.actorCell && data && count && count <= 16384 && start)
        ShipFloor::witness(pending.actorCell, Ptr(data),
                           Ptr(reinterpret_cast<uintptr_t>(start) + AL::abi.OffsetSearchEndpointInfo));
    g_segmentState.fullChain = false;
    std::uintptr_t fromInfo = 0, toInfo = 0;
    if (g_segmentState.serial == pending.serial && g_segmentState.retryRequest == pending.request && found &&
        data && count >= 2 && count <= 16384 &&
        Read(reinterpret_cast<std::uintptr_t>(start) + AL::abi.OffsetSearchEndpointInfo, fromInfo) && fromInfo &&
        Read(reinterpret_cast<std::uintptr_t>(goal) + AL::abi.OffsetSearchEndpointInfo, toInfo) &&
        fromInfo == toInfo)
    {
        const auto matchesEnd = [&](std::uintptr_t item, const void *descriptor) {
            std::uintptr_t mesh = 0, info = 0;
            std::uint16_t actual = UINT16_MAX, expected = UINT16_MAX;
            return Read(item, mesh) && mesh && Read(mesh + AL::abi.OffsetViewInfo, info) && info == fromInfo &&
                   Read(item + AL::abi.OffsetGraphNodeFace, actual) && actual != UINT16_MAX &&
                   Read(reinterpret_cast<std::uintptr_t>(descriptor) + AL::abi.OffsetSearchEndpointFace,
                        expected) &&
                   actual == expected;
        };
        g_segmentState.fullChain =
            matchesEnd(data, start) && matchesEnd(data + (count - 1) * AL::abi.StrideGraphNode, goal);
    }

    g_segmentState.local.reset();
    g_segmentState.routeMesh.reset();
    g_segmentState.routeSmoothed = false;
    g_segmentState.crossDeckProof = {};
    g_segmentState.sameDeckProof = {};
    if (pending.serial && g_segmentState.retryRequest == pending.request && pending.retry.ship &&
        pending.retry.cabin && found && g_segmentState.fullChain &&
        !(std::abs(pending.start.z - pending.goal.z) > .25F))
        g_segmentState.sameDeckProof = AuditShipCorridor(data, count, start, goal);
    if (std::abs(pending.start.z - pending.goal.z) > .25F)
    {
        auto &proof = g_segmentState.crossDeckProof;
        if (g_segmentState.serial != pending.serial || g_segmentState.retryRequest != pending.request ||
            !pending.retry.ship || !pending.retry.cabin)
            proof.status = ShipCorridor::Status::context_mismatch;
        else if (!found)
            proof.status = ShipCorridor::Status::search_failed;
        else
            proof = AuditShipCorridor(data, count, start, goal);
        g_segmentState.fullChain = bool(proof);
    }
    if (portalTicket)
    {
        const auto &port = portalTicket->portal;
        bool present = false, readable = data && count && count <= 16384;
        unsigned previousFace = UINT32_MAX;
        for (unsigned i = 0; readable && i < count; ++i)
        {
            std::uintptr_t owner = 0;
            std::uint16_t t = UINT16_MAX;
            readable = Read(data + i * AL::abi.StrideGraphNode, owner) && owner == port.mesh &&
                       Read(data + i * AL::abi.StrideGraphNode + AL::abi.OffsetGraphNodeFace, t);
            if ((previousFace == port.triangle && t == port.reverseTriangle) ||
                (previousFace == port.reverseTriangle && t == port.triangle))
                present = true;
            previousFace = t;
        }
        if (!segment.acceptedPortal || !segment.fullChain || !readable || present)
            segment.retryGateCount = 0;
    }
#ifdef CREW_TRACE
    {
        Autonomy::ErrorScope save;
        if (Flight::widthOn && !found && attempt == 2 && data && count && count <= 16384 && start && goal)
        {
            try
            {
                auto firstPassMesh = Ptr(data);
                uint16_t retryStartFace{}, retryGoalFace{};
                Smoothing::Session traceSnapshot{};
                auto *m = firstPassMesh ? traceSnapshot.GetMesh(firstPassMesh) : nullptr;
                if (m && m->valid &&
                    Ptr(firstPassMesh + AL::abi.OffsetViewInfo) ==
                        Ptr(uintptr_t(start) + AL::abi.OffsetSearchEndpointInfo) &&
                    Ptr(uintptr_t(start) + AL::abi.OffsetSearchEndpointInfo) ==
                        Ptr(uintptr_t(goal) + AL::abi.OffsetSearchEndpointInfo) &&
                    Read(uintptr_t(start) + AL::abi.OffsetSearchEndpointFace, retryStartFace) &&
                    Read(uintptr_t(goal) + AL::abi.OffsetSearchEndpointFace, retryGoalFace) &&
                    retryStartFace < m->faces.size() && retryGoalFace < m->faces.size())
                {
                    auto raw = Connectivity::flood(m->vertices, m->faces, retryStartFace, 0);
                    auto limited = Connectivity::flood(m->vertices, m->faces, retryStartFace, g_edgeWidthCap);
                    auto suggestedWidth = raw.seen[retryGoalFace] && !limited.seen[retryGoalFace]
                                              ? WidthPreview::limit(m->vertices, m->faces, retryStartFace,
                                                                    retryGoalFace, g_edgeWidthCap)
                                              : 0.f;
                    Flight::log(
                        pending.actorID, pending.serial, "WIDTH_RETRY",
                        "raw=%d capped=%d narrow=%u mismatch=%u suggested=%.3f applied=0 ignoresExclusions=1",
                        int(raw.seen[retryGoalFace]), int(limited.seen[retryGoalFace]), limited.narrow,
                        raw.mismatch, suggestedWidth);
                }
            }
            catch (...)
            {
            }
        }
        uint16_t firstFace = 65535, lastFace = 65535;
        if (data && count && count <= 16384)
        {
            Read(data + AL::abi.OffsetGraphNodeFace, firstFace);
            Read(data + AL::abi.OffsetGraphNodeFace + (count - 1) * AL::abi.StrideGraphNode, lastFace);
        }
        Flight::log(pending.actorID, pending.serial, "GRAPH",
                    "attempt=%u ok=%d count=%u first=%u last=%u full=%d bad=%u retry=%d width=%.3f",
                    unsigned(attempt), int(found), count, unsigned(firstFace), unsigned(lastFace),
                    int(segment.fullChain), badBefore, int(segment.acceptedPortal), segment.stockWidth);
    }
#endif
#ifdef CREW_PROBE
    RouteProbe::log(pending, "GRAPH", "attempt=%u ok=%d count=%u full=%d portal=%d prepared=%d", unsigned(attempt),
                    int(found), count, int(segment.fullChain), int(segment.acceptedPortal),
                    int(bool(segment.preparedSearch)));
#endif
    return found;
}
