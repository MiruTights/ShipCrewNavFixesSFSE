// Try alternate triangle chains in scratch storage. Only a verified, current solution may replace the
// engine output.
#include "runtime/addresses.h"
namespace NativeSections
{
/**
 * @brief Try corrected chains in scratch storage and keep only acceptable smoothing results.
 *
 * @param p Captured request and actor context.
 * @param context Native navigation search context.
 * @param from Native search start descriptor.
 * @param to Native search destination descriptor.
 * @param badNodes Native list of rejected transitions.
 * @param triangles Original triangle chain.
 * @param exclusions Native transition storage.
 * @param before Rejection count before this attempt.
 * @param initial Original solution address.
 * @param radius Actor radius in meters.
 * @param[in,out] reach Reachability evidence from the detour trials.
 */
inline bool direct(const Pending &p, void *context, const void *from, const void *to, void *badNodes,
                   const void *triangles, void *exclusions, unsigned before, uintptr_t initial, float radius,
                   DirectRoute::Reach &reach) noexcept
{
    Autonomy::ErrorScope preserve;
    auto &tr = g_segmentState;
    auto stop = [&]([[maybe_unused]] const char *stopReason) {
#ifdef CREW_TRACE
        Flight::log(p.actorID, p.serial, "DIRECT_STOP", "reason=%s", stopReason);
#endif
#ifdef CREW_PROBE
        RouteProbe::log(p, "DIRECT_STOP", "reason=%s", stopReason);
#endif
        return false;
    };
    try
    {
        if (!initial || !g_smooth || !tr.routeMesh || !tr.fullChain || tr.serial != p.serial ||
            tr.retryRequest != p.request ||
            (!tr.crossDeckProof && !(sameDeckEnabled && frontierEnabled &&
                                     DirectRoute::sameLevel(tr.sameDeckProof, p.start.z, p.goal.z))) ||
            p.vtable != g_base + AL::at<429184> || !p.retry.ship || !p.retry.cabin)
            return stop("identity");
        auto ctx = reinterpret_cast<uintptr_t>(context);
        auto stamp = tr.routeMesh->stamp;
        auto mesh = stamp.mesh;
        auto stable = [&]() {
            auto live = CaptureFeedbackMesh(tr.routeMesh->portal);
            return live && *live == stamp && Ptr(ctx + AL::abi.OffsetSearchContextRequest) == p.request &&
                   Ptr(ctx + AL::abi.OffsetSearchContextOutput) == initial && Ptr(p.request) == p.vtable;
        };
        if (!stable())
            return stop("stale");
        Location a{}, b{};
        if (!Read(reinterpret_cast<uintptr_t>(from), a) || !Read(reinterpret_cast<uintptr_t>(to), b) ||
            a.origin != UINT32_MAX || b.origin != UINT32_MAX ||
            !(RouteGuard::Distance(XYZ(a), XYZ(p.start)) <= .25f))
            return stop("endpoints");
        const auto gap = RouteGuard::Distance(XYZ(b), XYZ(p.goal));
        const bool shifted = !(gap <= .25f);
        if (shifted && !projectedEnabled)
            return stop("endpoints");
        auto current = [&]() {
            Location live{};
            return Valid(b) && Valid(p.goal) && p.goal.origin == UINT32_MAX &&
                   Read(p.request + AL::abi.OffsetRequestGoal, live) && RequestIdentity::Same(live, p.goal);
        };
        Array list{}, bad{}, extra{};
        if (!Read(reinterpret_cast<uintptr_t>(triangles), list) ||
            !Read(reinterpret_cast<uintptr_t>(badNodes), bad) ||
            !Read(reinterpret_cast<uintptr_t>(exclusions), extra) || !list.data || (bad.size && !bad.data) ||
            !extra.data || list.size < 3 || list.size > 768 || list.capacity < list.size || bad.size > 128 ||
            bad.capacity < bad.size || extra.size != list.size - 1 || extra.capacity < extra.size)
            return stop("arrays");
        if (bad.size < before || (bad.size == before && !frontierEnabled))
            return stop("no_added_edges");
        Smoothing::Session session{};
        auto *m = session.GetMesh(mesh);
        if (!m || !stable())
            return stop("snapshot");
        std::vector<Entry> nodes(list.size);

        /** @brief Native connection between consecutive faces in the trial. */
        using Link = SectionInput::Link;
        std::vector<Link> links(extra.size), keys(bad.size);
        if (!CopySearchBytes(list.data, nodes.data(), nodes.size() * sizeof(Entry)) ||
            !CopySearchBytes(extra.data, links.data(), links.size() * sizeof(Link)) ||
            (bad.size && !CopySearchBytes(bad.data, keys.data(), keys.size() * sizeof(Link))))
            return stop("read");
        std::vector<unsigned> chain, index(m->faces.size(), UINT32_MAX);
        for (unsigned i = 0; i < list.size; i++)
        {
            auto &e = nodes[i];
            if (e.mesh != mesh || e.face >= index.size())
                return stop("mesh");
            if (i < links.size() && (links[i].mesh != mesh || links[i].face != e.face || links[i].side >= 3 ||
                                     DirectRoute::side(m->faces, e.face, nodes[i + 1].face) != int(links[i].side)))
                return stop("link");
            index[e.face] = i;
            chain.push_back(e.face);
        }
#ifdef CREW_TRACE
        try
        {
            if (Flight::smoothOn)
            {
                for (size_t i = 0; i < chain.size(); i += 48)
                {
                    char text[400]{};
                    size_t offset = 0;
                    for (size_t j = i; j < std::min(i + 48, chain.size()); ++j)
                        offset += snprintf(text + offset, sizeof(text) - offset, "%u,", chain[j]);
                    Flight::log(p.actorID, p.serial, "SECTION_GRAPH", "attempt=%u mesh=%llX index=%zu faces=%s",
                                unsigned(tr.attempt), mesh, i, text);
                }
                for (unsigned i = before; i < keys.size(); ++i)
                {
                    auto &k = keys[i];
                    if (k.face >= m->faces.size() || k.side >= 3)
                        continue;
                    auto &t = m->faces[k.face];
                    auto edgeStartIndex = t.vertices[k.side], edgeEndIndex = t.vertices[(k.side + 1) % 3];
                    if (edgeStartIndex >= m->vertices.size() || edgeEndIndex >= m->vertices.size())
                        continue;
                    auto &u = m->vertices[edgeStartIndex], &v = m->vertices[edgeEndIndex];
                    Flight::log(p.actorID, p.serial, "PORTAL",
                                "face=%u side=%u other=%u flags=%X width=%.4f a=%.4f,%.4f,%.4f b=%.4f,%.4f,%.4f",
                                unsigned(k.face), k.side, unsigned(t.neighbors[k.side]), unsigned(t.flags),
                                Connectivity::distance(u, v), u.x, u.y, u.z, v.x, v.y, v.z);
                }
            }
            if (Flight::widthOn && tr.attempt == 1)
            {
                auto raw = Connectivity::flood(m->vertices, m->faces, chain.front(), 0);
                auto limited = Connectivity::flood(m->vertices, m->faces, chain.front(), g_edgeWidthCap);
                auto last = chain.back();
                auto suggestedWidth =
                    raw.seen[last] && !limited.seen[last]
                        ? WidthPreview::limit(m->vertices, m->faces, chain.front(), last, g_edgeWidthCap)
                        : 0.f;
                Flight::log(p.actorID, p.serial, "WIDTH_PREVIEW",
                            "raw=%d capped=%d narrow=%u mismatch=%u suggested=%.3f applied=0", int(raw.seen[last]),
                            int(limited.seen[last]), limited.narrow, raw.mismatch, suggestedWidth);
            }
        }
        catch (...)
        {
        }

#endif
        const bool sameDeck = !tr.crossDeckProof;
        auto registered = [&]() {
            // FindPending checks the live request, actor form and current cell even before binding.
            auto live = FindPending(p.request);
            return live.serial == p.serial && live.request == p.request && live.actor == p.actor &&
                   live.actorID == p.actorID && live.retry.cabin == p.retry.cabin &&
                   live.retry.ship == p.retry.ship && live.task.matches(p.task) &&
                   RequestIdentity::Same(live.goal, p.goal) && RequestIdentity::Same(live.start, p.start);
        };
        if (sameDeck && (!registered() || !p.task.matches(CurrentTask(p))))
            return stop("same_deck_task");
        if (shifted)
        {
            unsigned short face = 65535;
            Read(reinterpret_cast<uintptr_t>(to) + 0x20, face);
            auto owner = RequestOwnership(p);
            bool prebind = !p.follower;
            bool identity = registered();
            bool task = p.task.matches(CurrentTask(p));
            bool accepted = identity && task && (prebind || (owner.actor && owner.cell));
            auto reason = ProjectedGoal::eligible(XYZ(p.goal), XYZ(b), face, chain.back(), accepted, current());
            if (!reason && !ProjectedGoal::surface(m->faces, m->vertices, face, XYZ(b), .035f))
                reason = "surface";
            auto col = ProjectedGoal::column(m->faces, m->vertices, XYZ(p.goal));
            if (reason)
                return stop(reason);
            auto tail = ProjectedGoal::measure(m->faces, m->vertices, XYZ(b), XYZ(p.goal));
        }
        std::vector<DirectRoute::Edge> prior, rejected;
        for (unsigned i = 0; i < bad.size; i++)
        {
            auto &k = keys[i];
            if (k.mesh != mesh || k.side >= 3 || k.face >= m->faces.size())
                return stop("key");
            (i < before ? prior : rejected).push_back({k.face, k.side});
        }
#ifdef CREW_DEV
        if (RetryPolicy::independent && tr.attempt == 1 && !shifted && bad.size > before &&
            keys.size() >= bad.size && tr.routeMesh && chain.size() <= 768 && registered() && current() &&
            stable())
        {
            auto ev = std::make_shared<RetryPolicy::Evidence>();
            ev->mesh = mesh;
            ev->first = chain.front();
            ev->last = chain.back();
            ev->count = unsigned(chain.size());
            ev->before = before;
            ev->total = bad.size;
            for (unsigned i = 0; i < ev->total; i++)
                std::memcpy(&ev->saved[i], &keys[i], sizeof(TrialInput::Key));
            std::copy(chain.begin(), chain.end(), ev->path.begin());
            tr.firstPassEvidence = ev;
            tr.firstPassMesh = *tr.routeMesh;
        }
#endif
        float width = std::max(EffectiveWidth(tr.stockWidth, g_edgeWidthCap),
                               EffectiveWidth(tr.stockWidth, g_requestFilterWidthCap));
        if (!(tr.stockWidth > 0 && std::isfinite(tr.stockWidth)))
            return stop("width");
        std::vector<DirectRoute::Edge> pinnedEdges;
        for (unsigned i = 0; i < tr.retryGateCount; ++i)
        {
            auto k = tr.retryGates[i];
            if (k.mesh != mesh || k.face >= m->faces.size() || k.side >= 3)
                continue;
            unsigned other = m->faces[k.face].neighbors[k.side];
            int back = DirectRoute::side(m->faces, other, k.face);
            if (back < 0)
                continue;
            pinnedEdges.push_back({k.face, k.side});
            pinnedEdges.push_back({other, unsigned(back)});
        }
        prior.insert(prior.end(), pinnedEdges.begin(), pinnedEdges.end());
        DirectRoute::Sequence sequence(chain, prior);
        sequence.adaptive = adaptiveEdges;
        bool graceUsed = false;

        const auto nativeFrontier = reach.last(chain);
#ifdef CREW_PROBE
        RouteProbe::log(p, "BOUNDARY", "attempt=%u count=%zu high=%u from=%u to=%u added=%u", unsigned(tr.attempt),
                        chain.size(), nativeFrontier,
                        nativeFrontier < chain.size() ? chain[nativeFrontier] : UINT32_MAX,
                        nativeFrontier < chain.size() - 1 ? chain[nativeFrontier + 1] : UINT32_MAX,
                        unsigned(bad.size - before));
#endif
        PortalSelection::Hits frontierStops;
        const auto firstRejections = rejected;
        const bool collectPortalEvidence =
            globalPortalRetry && frontierEnabled &&
            (tr.attempt == 2 || (EdgeEligibility::evidence && tr.attempt == 1 && !sameDeck));
        auto finishDetour = [&](const char *why) {
            bool delivered = stop(why);
            if (!delivered && collectPortalEvidence && stable() && registered() && current())
            {
                PortalSelection::Pick pick{};
                std::vector<PortalSelection::Pick> ranked;
                if (EdgeEligibility::evidence)
                    pick = PortalSelection::evidence(m->faces, m->vertices, chain, frontierStops, width, prior,
                                                     firstRejections, radius,
                                                     EdgeEligibility::rankCandidates ? &ranked : nullptr);
                bool observed = pick.length != 0;
                if (!observed && tr.attempt == 2)
                    pick = PortalSelection::choose(m->faces, m->vertices, chain, frontierStops, width, radius,
                                                   prior, firstRejections);
                if (pick.length)
                {
                    auto fromFace = chain[pick.i], toFace = chain[pick.i + 1];
                    CorridorFeedback::Portal portal{mesh,
                                                    fromFace,
                                                    unsigned(DirectRoute::side(m->faces, fromFace, toFace)),
                                                    toFace,
                                                    unsigned(DirectRoute::side(m->faces, toFace, fromFace)),
                                                    pick.i};
                    tr.hasPortalEvidence = observed;
                    if (observed)
                        tr.previousChain = std::make_shared<const std::vector<unsigned>>(chain);
                    tr.queuedPortal = CorridorMemory::Verified{portal, stamp, GetTickCount64(), p.serial};
                    tr.startFace = chain.front();
                    tr.endFace = chain.back();
                }
            }
            if (!delivered && ProgressiveSmoothing::enabled && earlyEnabled && !sameDeck && !shifted &&
                RetryPolicy::prepare(RetryPolicy::preserve, tr.attempt, bool(tr.prefixPlan)) && frontierEnabled &&
                stable() && current())
            {
                if (registered() && p.task.matches(CurrentTask(p)))
                    ProgressiveSmoothing::prepare(p, initial, a, *m, chain, nodes, links, keys, before, list,
                                                  extra, bad, radius, nativeFrontier, stable);
            }
            return delivered;
        };
        auto began = GetTickCount64();
        const unsigned limit = frontierEnabled ? frontierTrials : ((sequentialEnabled) ? 4u : 1u);
        FrontierStream::Anchor checkpoint;
        bool compare = false;
        for (unsigned trial = 1; trial <= limit; ++trial)
        {
            if (trial > 1 && GetTickCount64() - began >= 1500)
                return finishDetour("time_limit");
            auto high = reach.last(sequence.current);
            if (trial == 1)
            {
                if (collectPortalEvidence)
                    frontierStops.add(sequence.current, high);
            }

            if (compare)
            {

                bool restore = checkpoint.regressed(chain, sequence.current, high);
                if (branchProgress)
                {
                    auto old =
                        BranchProgress::locate(m->faces, m->vertices, chain, checkpoint.path, checkpoint.high);
                    auto now = BranchProgress::locate(m->faces, m->vertices, chain, sequence.current, high);
                    auto decision = BranchProgress::compare(old, now, restore, graceUsed);
                    restore = decision.restore;
                    graceUsed |= decision.grace;
                }
                if (restore)
                {
                    sequence.current = checkpoint.path;
                    high = checkpoint.high;
                    rejected.clear();
                }
                compare = false;
            }
            auto sizeBefore = sequence.current.size();
            auto face = high < sizeBefore ? sequence.current[high] : UINT32_MAX;
            auto next = high < sizeBefore && high + 1 < sizeBefore ? sequence.current[high + 1] : UINT32_MAX;
            const auto previousProgress = FrontierStream::Anchor::measure(chain, sequence.current, high);
            DirectRoute::Plan plan;
            if (!frontierEnabled || !rejected.empty())
                plan = sequence.next(m->faces, m->vertices, rejected, width, sequentialEnabled, false);
            if (frontierEnabled && plan.path.empty())
            {
                checkpoint.save(chain, sequence.current, high);
                plan = sequence.frontier(m->faces, m->vertices, width, high);
                if (plan.path.empty() && high < sizeBefore && high + 1 < sizeBefore)
                {
                    auto &faces = m->faces;
                    auto &verts = m->vertices;
                    auto j = DirectRoute::side(faces, face, next);
                    if (j >= 0 && faces[face].vertices[j] < verts.size() &&
                        faces[face].vertices[(j + 1) % 3] < verts.size())
                    {
                        if (wideApproach)
                        {
                            auto n = sequence.samples;
                            plan = sequence.frontier(faces, verts, width, high, true);
                            sequence.samples += n;
                        }
                    }
                }
                if (bridgeEnabled && plan.path.empty() && high < sizeBefore && high + 1 < sizeBefore)
                {
                    DirectRoute::Stats stats{};
                    plan = DirectRoute::bridge(sequence, m->faces, m->vertices, width, high, stats);
                }
                compare = !plan.path.empty();
            }
#ifdef CREW_TRACE
            Flight::log(p.actorID, p.serial, "FRONTIER",
                        "attempt=%u trial=%u high=%u face=%u next=%u plan=%zu reason=%s", unsigned(tr.attempt),
                        unsigned(trial), unsigned(high), unsigned(face), unsigned(next), plan.path.size(),
                        plan.reason ? plan.reason : "ok");
#endif
#ifdef CREW_PROBE
            RouteProbe::log(p, "FRONTIER", "attempt=%u trial=%u high=%u face=%u next=%u plan=%zu reason=%s",
                            unsigned(tr.attempt), unsigned(trial), unsigned(high), unsigned(face), unsigned(next),
                            plan.path.size(), plan.reason ? plan.reason : "ok");
#endif
            if (plan.path.empty())
                return finishDetour(plan.reason);
            if (!pinnedEdges.empty())
            {
                for (size_t n = 1; n < plan.path.size(); ++n)
                    for (auto e : pinnedEdges)
                        if (plan.path[n - 1] == e.face && plan.path[n] == m->faces[e.face].neighbors[e.side])
                        {
                            return finishDetour("retry_exclusion54");
                        }
            }
            if (sameDeck && !DirectRoute::sameLevel(ShipCorridor::Validate(plan.path, m->faces, m->vertices,
                                                                           chain.front(), chain.back()),
                                                    p.start.z, p.goal.z))
                return stop("same_deck_range");
            constexpr unsigned cap = 8192;
            std::vector<Link> failures(cap), edges(cap);
            std::copy_n(keys.begin(), before, failures.begin());
            unsigned n = unsigned(plan.path.size());
            std::vector<Entry> route(n);
            for (unsigned i = 0; i < n; ++i)
            {
                unsigned t = plan.path[i], k = index[t];
                auto &node = route[i];
                if (k != UINT32_MAX)
                    node = nodes[k];
                else
                {
                    node.mesh = mesh;
                    node.face = uint16_t(t);
                }
                if (i + 1 == n)
                    break;
                unsigned nextFace = plan.path[i + 1];
                int j = DirectRoute::side(m->faces, t, nextFace);
                if (j < 0)
                    return stop("reciprocal");
                if (k < links.size() && chain[k + 1] == nextFace)
                    edges[i] = links[k];
                else
                {
                    edges[i].mesh = mesh;
                    edges[i].face = uint16_t(t);
                    edges[i].side = j;
                    if (i)
                    {
                        // Entries store a mesh key followed by a 3-float point at +16.
                        auto &f = m->faces[t];
                        auto &x = m->vertices[f.vertices[j]], &y = m->vertices[f.vertices[(j + 1) % 3]];
                        float mid[3] = {(x.x + y.x) * .5f, (x.y + y.y) * .5f, (x.z + y.z) * .5f};
                        std::memcpy(reinterpret_cast<std::byte *>(&node) + 16, mid, sizeof(mid));
                    }
                }
            }
            Array sub{n, n, list.arena, reinterpret_cast<uintptr_t>(route.data())};
            Array blocked{before, cap, bad.arena, reinterpret_cast<uintptr_t>(failures.data())};
            Array special{n - 1, cap, extra.arena, reinterpret_cast<uintptr_t>(edges.data())};
            Scratch scratch(initial);

            /** @brief Temporary navigation context for a single detour attempt. */
            struct LocalContext
            {
                std::byte reserved[0x38];
                uintptr_t request;
                void *output;
            };
            LocalContext probe{{}, p.request, scratch.data.data()};
            if (!stable())
                return stop("mesh_changed");
            bool found = false;
            SmoothReasons reasons{.list = reinterpret_cast<uintptr_t>(&blocked)};
            {
                Scope scope(radius);
                g_smoothReasons = &reasons;
                reach = DirectRoute::Reach{};
                DirectRoute::Observe watch(frontierEnabled ? &reach : nullptr);
#ifdef CREW_PROBE
                if (ArcProbe::active)
                    ArcProbe::active->trial = unsigned(trial);
#endif
                found = g_smooth(&probe, &a, &b, &blocked, &sub, &special, false);
                if (blocked.data != reinterpret_cast<uintptr_t>(failures.data()) || blocked.size < before ||
                    blocked.size > cap)
                    return stop("trial_array");
            }
            auto addr = reinterpret_cast<uintptr_t>(scratch.data.data());
            std::vector<Point> points;
            bool valid = found && ReadRoute(addr, points) && points.size() >= 2 && points.size() <= 256;
#ifdef CREW_PROBE
            RouteProbe::log(p, "DETOUR", "trial=%u ok=%d valid=%d points=%zu", unsigned(trial), int(found),
                            int(valid), points.size());
#endif
            if (!found)
            {
                if (frontierEnabled)
                {
                    auto h = reach.last(sequence.current);
                    if (collectPortalEvidence)
                    {
                        frontierStops.add(sequence.current, h);
                        if (EdgeEligibility::rankCandidates)
                            frontierStops.progress(face, next, previousProgress,
                                                   FrontierStream::Anchor::measure(chain, sequence.current, h));
                    }
                }
                if (trial == limit)
                    return finishDetour(limit == 1 ? "smoothing" : "trial_limit");
                rejected.clear();
                if (blocked.size - before > 128)
                    return stop("overflow");
                for (unsigned i = before; i < blocked.size; i++)
                {
                    const auto &key = failures[i];
                    if (key.mesh != mesh || key.face >= m->faces.size() || key.side >= 3)
                        return stop("trial_key");
                    rejected.push_back({key.face, key.side});
                }
                if ((rejected.empty() || !sequentialEnabled) && !frontierEnabled)
                    return finishDetour("no_next_trial");
                continue;
            }
            if (!valid)
                return stop("output");
            for (auto &q : points)
                if (!std::isfinite(q[0]) || !std::isfinite(q[1]) || !std::isfinite(q[2]))
                    return stop("nonfinite");
            if (!(RouteGuard::Distance(points.front(), XYZ(a)) <= .25f &&
                  RouteGuard::Distance(points.back(), XYZ(b)) <= .24f))
                return stop("partial");
            Detailed old{}, fresh{};
            unsigned char x = 1, y = 1;
            if (!Read(initial + AL::abi.OffsetSolutionCount, old) ||
                !Read(addr + AL::abi.OffsetSolutionCount, fresh) ||
                !Read(initial + AL::abi.OffsetSolutionPartial, x) ||
                !Read(addr + AL::abi.OffsetSolutionPartial, y) || x || y || old.size > old.capacity ||
                old.capacity > 65536 || (old.capacity && !old.data) || fresh.size != points.size() ||
                fresh.capacity < fresh.size || !fresh.data || old.data == fresh.data)
                return stop("ownership");
            Array now{};
            if (!Read(reinterpret_cast<uintptr_t>(badNodes), now) || now.data != bad.data ||
                now.size != bad.size || !stable())
                return stop("drift");
            if ((shifted || sameDeck) && !registered())
                return stop("registration_changed");
            Point actual{};
            const bool readable = p.actor && Read(p.actor + AL::abi.OffsetReferencePosition, actual);
            const float offset = readable ? RouteGuard::Distance(actual, points.front()) : -1.f;
            const bool taskOK = readable && p.task.matches(CurrentTask(p));
            const bool goalOK = current();
            const auto startRejection =
                StartDistance::reject(readable, offset, taskOK, goalOK, StartDistance::limitCm);
            if (startRejection)
                return stop(startRejection);
            if (shifted)
            {
                if (!current() || plan.path.empty() || plan.path.back() != chain.back() ||
                    !ProjectedGoal::surface(m->faces, m->vertices, chain.back(), points.back(), .035f))
                    return stop("projected_drift");
                tr.projectedSolution = initial;
                tr.projectedEnd = points.back();
            }
            // The original output was empty before this call. Transfer only the detailed vector.
            // Scratch destroys the displaced partial vector. No temporary strip pointers escape.
            std::swap(*reinterpret_cast<Detailed *>(initial + AL::abi.OffsetSolutionCount),
                      *reinterpret_cast<Detailed *>(addr + AL::abi.OffsetSolutionCount));
            static_cast<Array *>(badNodes)->size = before;
            return true;
        }
        return finishDetour("limit");
    }
    catch (...)
    {
        return stop("exception");
    }
}
} // namespace NativeSections
