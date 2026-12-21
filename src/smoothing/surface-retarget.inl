// A repaired floor may be walkable before the spatial lookup knows about its new triangles. Require a live
// support proof before retrying.
#include "runtime/addresses.h"
namespace SurfaceGoal
{
using namespace NativeSections;

/** @brief Alternative solution targeting a supported repaired surface. */
struct Candidate
{
    Scratch scratch;
    uintptr_t output;
    CorridorMemory::Verified witness;
    unsigned body;
    SurfacePolicy::P selected{};
    bool fromGlass{};
    float length{};

    /**
     * @brief Initialize storage for the corrected solution.
     *
     * @param out Address of the native solution used for scratch storage.
     * @param w Verified corridor evidence.
     * @param id Havok body ID supporting the repaired goal.
     */
    Candidate(uintptr_t out, const CorridorMemory::Verified &w, unsigned id)
        : scratch(out), output(out), witness(w), body(id)
    {
    }
};

/**
 * @brief Verify that the candidate still belongs to the active request.
 *
 * @param p Captured request and actor context.
 * @param ctx Native search context address.
 * @param t Prepared surface correction to revalidate.
 */
bool current(const Pending &p, uintptr_t ctx, const Candidate &t)
{
    Location live{};
    if (Ptr(ctx + 0x40) != t.output || Ptr(ctx + 0x38) != p.request || Ptr(p.request) != p.vtable ||
        !Read(p.request + 0x60, live) || !RequestIdentity::Same(live, p.goal))
        return false;
    auto other = FindPending(p.request);
    auto stamp = CaptureFeedbackMesh(t.witness.portal);
    return stamp && *stamp == t.witness.stamp && other.serial == p.serial && other.actor == p.actor &&
           other.actorID == p.actorID && other.retry.cabin == p.retry.cabin && other.retry.ship == p.retry.ship;
}
// Reuse only native-owned growable arrays. Restore contents through the current
// header, since a longer trial may have relocated the backing store.
/** @brief Saved native search state for a temporary goal substitution. */
template <class T> struct Saved
{
    TrialInput::Array &a;
    std::vector<T> copy;

    /**
     * @brief Snapshot the original state before changing the projected endpoint.
     *
     * @param[in,out] src Native array whose contents must be restored after the trial.
     */
    Saved(TrialInput::Array &src) : a(src), copy(src.size)
    {
        if (a.size)
            std::memcpy(copy.data(), (void *)a.data, copy.size() * sizeof(T));
    }

    /** @brief Restore the native state after the corrected search. */
    ~Saved()
    {
        if (!copy.empty())
            std::memcpy((void *)a.data, copy.data(), copy.size() * sizeof(T));
        a.size = unsigned(copy.size());
    }
};

/** @brief Check that the same NPC is still on the supported surface as the request start.
 * @param p Current bound request.
 * @param proof Live Havok proof for the proposed start.
 */
bool stillOnSurface(const Pending &p, const Geometry::SurfaceProof &proof) noexcept
{
    unsigned form{};
    SurfacePolicy::P pos{};
    return p.actor && p.actorID && Read(p.actor + 0x28, form) && form == p.actorID && Read(p.actor + 0x8c, pos) &&
           SurfacePolicy::covers(proof.center, proof.half, pos) && RouteGuard::Distance(pos, XYZ(p.start)) <= .35f;
}

/** @brief Sum native segments, including the trip from the actual request origin.
 * @param origin Unprojected request start.
 * @param points Native detailed waypoints.
 */
float routeLength(SurfacePolicy::P origin, const std::vector<RouteGuard::Point> &points)
{
    float length = 0;
    for (const auto &point : points)
    {
        length += RouteGuard::Distance(origin, point);
        origin = point;
    }
    return length;
}

/**
 * @brief Try a corrected endpoint without overwriting the original route.
 *
 * @param p Captured request and actor context.
 * @param context Native navigation search context.
 * @param start Native search start descriptor.
 * @param goal Native search destination descriptor.
 * @param badNodes Native list of rejected transitions.
 * @param triangles Native graph face storage.
 * @param exclusions Native transition array.
 * @param controls Original graph search controls.
 *
 * @note Keep the original arrays available for rollback even when the alternate native search fails.
 */
void trial(const Pending &p, void *context, const void *start, const void *goal, const void *badNodes,
           void *triangles, void *exclusions, const void *controls) noexcept
{
    Autonomy::ErrorScope preserve;
    auto &s = g_segmentState;

    try
    {
        Location a{}, b{};
        if (!Read(uintptr_t(goal), b) || !Valid(b) || !Valid(p.goal) || b.origin != UINT32_MAX ||
            p.goal.origin != UINT32_MAX || !Valid(p.start))
            return;
        const float goalGap = RouteGuard::Distance(XYZ(b), XYZ(p.goal));
        // Keep goal retries independent. A start correction must not silently accept a shifted goal.
        const bool fromGlass = correctStart && p.start.origin == UINT32_MAX && goalGap <= .12f;
        if (!fromGlass && (!enabled || !SurfacePolicy::eligible(goalGap, b.z - p.goal.z)))
            return;
        auto ctx = uintptr_t(context), out = Ptr(ctx + 0x40), ctl = uintptr_t(controls);
        unsigned existing{};
        if (!out || !Read(out + 0x90, existing) || existing || !s.routeMesh || !Read(uintptr_t(start), a) ||
            !Valid(a) || a.origin != UINT32_MAX || !(s.stockWidth > 0) || !triangles || !exclusions || !badNodes ||
            !ctl || !g_smooth)
            return;
        const auto startGap = RouteGuard::Distance(XYZ(a), XYZ(p.start));
        if (fromGlass ? !(startGap <= 3.f && std::abs(a.z - p.start.z) <= .12f) : !(startGap <= .25f))
            return;
        Geometry::SurfaceProof proof{};
        const auto intended = fromGlass ? p.start : p.goal;
        if (!ShipMesh::HasSurfaceSupport(p.actor, p.retry.cabin, XYZ(intended), proof) ||
            (fromGlass && !stillOnSurface(p, proof)))
            return;
        auto mesh = s.routeMesh->stamp.mesh;
        auto owner = Ptr(mesh + 0x198);
        uint16_t first = UINT16_MAX, dest = UINT16_MAX;
        if (owner != Ptr(uintptr_t(goal) + 16) || (fromGlass && owner != Ptr(uintptr_t(start) + 16)) ||
            !Read(uintptr_t(start) + 0x20, first) || !Read(uintptr_t(goal) + 0x20, dest))
            return;
        Smoothing::Session session{};
        auto *m = session.GetMesh(mesh);
        if (!m || !m->valid)
            return;
        if (fromGlass && ProjectedGoal::surface(m->faces, m->vertices, first, XYZ(p.start), .02f))
        {
#ifdef CREW_PROBE
            RouteProbe::log(p, "GLASS_START", "native=%u result=already_correct", unsigned(first));
#endif
            return;
        }
        auto col = ProjectedGoal::column(m->faces, m->vertices, XYZ(intended));
        bool matched = col.face >= 0 && col.face < 65535 && std::abs(col.dz) <= .04f &&
                       SurfacePolicy::matches(m->faces, m->vertices, unsigned(col.face), proof.center, proof.half);
#ifdef CREW_PROBE
        RouteProbe::log(p, fromGlass ? "GLASS_START" : "GLASS_COLUMN",
                        "body=%08X native=%u face=%d dz=%.3f matched=%d projectedGap=%.3f", proof.body.id,
                        unsigned(fromGlass ? first : dest), int(col.face), col.dz, int(matched),
                        fromGlass ? startGap : goalGap);
#endif
        if (!matched)
            return;
        auto trial = std::make_shared<Candidate>(out, *s.routeMesh, proof.body.id);
        trial->fromGlass = fromGlass;
        trial->selected = XYZ(b);
        auto source = Ptr(ctl + 8);
        if (!current(p, ctx, *trial) || !source || Ptr(ctl) != g_base + AL::at<479524> ||
            Ptr(ctl + 0x238) != uintptr_t(badNodes) ||
            !Matches(CallSite{AL::Sites::SearchBegin, AL::at<135671>}) ||
            !Matches(CallSite{AL::Sites::SearchEnd, AL::at<72276>}))
            return;
        auto &nodes = *static_cast<TrialInput::Array *>(triangles);
        auto &links = *static_cast<TrialInput::Array *>(exclusions);
        auto &bad = *static_cast<TrialInput::Array *>(const_cast<void *>(badNodes));
        if (bad.size || !nodes.data || !links.data || nodes.size < 2 || nodes.size > 768 ||
            nodes.size > nodes.capacity || links.size != nodes.size - 1 || links.size > links.capacity)
            return;
        // Native search and smoothing must see the same private descriptor.
        alignas(16) std::array<std::byte, 0x30> replacement{};
        auto &face = fromGlass ? first : dest;
        if (!CopySearchBytes(uintptr_t(fromGlass ? start : goal), replacement.data(), 0x2c))
            return;
        face = uint16_t(col.face);
        if (first == dest)
            return;
        std::memcpy(replacement.data(), &intended, sizeof(Location));
        std::memcpy(replacement.data() + 0x20, &face, sizeof(face));
        const void *origin = fromGlass ? replacement.data() : start;
        const void *target = fromGlass ? goal : replacement.data();
        Saved<NativeSections::Entry> restoreNodes(nodes);
        Saved<TrialInput::Key> restoreLinks(links), restoreBad(bad);
        alignas(16) std::array<std::byte, 0x340> tmp{};

        /** @brief Initializer for temporary search controls. */
        using Init = void *(*)(void *, uintptr_t, uintptr_t, const void *);
        reinterpret_cast<Init>(g_base + AL::at<135671>)(tmp.data(), p.request, source, &bad);

        /** @brief Scope guard for temporary search resources. */
        struct End
        {
            void *v;

            /** @brief Release the resources on all exit paths. */
            ~End()
            {
                reinterpret_cast<void (*)(void *)>(g_base + AL::at<72276>)(v);
            }
        } end{tmp.data()};
        std::memcpy(tmp.data() + 0x90, (void *)(ctl + 0x90), 0x11);
        if (Ptr(uintptr_t(tmp.data()) + 0x238) != uintptr_t(&bad))
            return;
        nodes.size = links.size = 0;
        bool ok = g_graph(context, origin, target, &bad, &nodes, &links, tmp.data());
        if (!ok || bad.size || !nodes.data || !links.data || nodes.size < 2 || nodes.size > 768 ||
            nodes.size > nodes.capacity || links.size != nodes.size - 1 || links.size > links.capacity)
            return;
        std::vector<unsigned> path;
        for (unsigned i = 0; i < nodes.size; i++)
        {
            auto &e = reinterpret_cast<NativeSections::Entry *>(nodes.data)[i];
            if (e.mesh != mesh)
                return;
            path.push_back(e.face);
            if (i < links.size)
            {
                auto &l = reinterpret_cast<TrialInput::Key *>(links.data)[i];
                if (l.mesh != mesh || l.face != e.face || l.side >= 3 || e.face >= m->faces.size() ||
                    m->faces[e.face].neighbors[l.side] !=
                        reinterpret_cast<NativeSections::Entry *>(nodes.data)[i + 1].face)
                    return;
            }
        }
        if (!ShipCorridor::Validate(path, m->faces, m->vertices, first, dest) || !current(p, ctx, *trial))
            return;

        /** @brief Context owned by the corrected goal attempt. */
        struct Local
        {
            std::byte pad[0x38];
            uintptr_t request;
            void *output;
        };
        Local probe{{}, p.request, trial->scratch.data.data()};
        Scope scope(s.stockWidth * .5f);
        ok = g_smooth(&probe, origin, target, &bad, &nodes, &links, false);
        std::vector<RouteGuard::Point> route;
        bool full = ok && !bad.size && ReadRoute(uintptr_t(probe.output), route) &&
                    RouteGuard::Distance(route.front(), XYZ(fromGlass ? p.start : a)) <= .25f &&
                    RouteGuard::Distance(route.back(), XYZ(p.goal)) <= .12f;
        if (full)
        {
            trial->length = routeLength(XYZ(p.start), route);
            s.surfaceCandidate = std::move(trial);
        }
#ifdef CREW_PROBE
        RouteProbe::log(p, "GLASS_TRIAL", "start=%d full=%d nodes=%u", int(fromGlass), int(full),
                        unsigned(nodes.size));
#endif
    }
    catch (...)
    {
        ;
    }
}

/**
 * @brief Commit a validated corrected solution and update the reported search result.
 *
 * @param p Captured request and actor context.
 * @param context Native navigation search context.
 * @param[in,out] found Search success flag updated if the correction is published.
 */
void finish(const Pending &p, void *context, bool &found) noexcept
{
    auto t = std::move(g_segmentState.surfaceCandidate);
    if (!t)
        return;
    try
    {
        auto out = t->output;
        Detailed old{};
        Location tail{};
        uint8_t partial = 255;
        Geometry::SurfaceProof proof{};
        bool same = current(p, uintptr_t(context), *t);
        bool readable = same && Read(out + 0xa4, partial) && Read(out + 0x90, old) && old.size >= 2 &&
                        old.size <= old.capacity && old.size <= 256 && old.data &&
                        Read(old.data + (old.size - 1) * kDetailedPointStride, tail) && Valid(tail) &&
                        tail.origin == UINT32_MAX;
        float gap = readable ? RouteGuard::Distance(XYZ(tail), XYZ(p.goal)) : -1.f;
        float offset = readable ? RouteGuard::Distance(XYZ(tail), t->selected) : -1.f;
        const char *reason =
            !same       ? "stale"
            : !readable ? "invalid_output"
                        : SurfacePolicy::reject66(partial, found, allowFull, gap, offset, tail.z - p.goal.z);
        if (t->fromGlass && readable)
        {
            // Both native results may be complete. Keep the stock route unless the verified alternative
            // actually shortens a detour and reaches the same destination.
            std::vector<RouteGuard::Point> original;
            reason = "no_improvement";
            if (found && !partial && ReadRoute(out, original) && original.size() >= 2 &&
                SurfacePolicy::improvesStart(routeLength(XYZ(p.start), original), t->length,
                                             RouteGuard::Distance(XYZ(p.start), original.front()), gap))
                reason = nullptr;
        }
        if (!reason &&
            (!ShipMesh::HasSurfaceSupport(p.actor, p.retry.cabin, XYZ(t->fromGlass ? p.start : p.goal), proof) ||
             proof.body.id != t->body || (t->fromGlass && !stillOnSurface(p, proof))))
            reason = "support_changed";
        if (!reason && !current(p, uintptr_t(context), *t))
            reason = "stale_after_support";
#ifdef CREW_PROBE
        RouteProbe::log(p, "GLASS_FINISH", "start=%d length=%.3f gap=%.3f offset=%.3f partial=%u result=%s",
                        int(t->fromGlass), t->length, gap, offset, unsigned(partial), reason ? reason : "publish");
#endif
        if (reason)
            return;
        std::swap(*reinterpret_cast<Detailed *>(out + 0x90),
                  *reinterpret_cast<Detailed *>(t->scratch.data.data() + 0x90));
        *reinterpret_cast<uint8_t *>(out + 0xa4) = 0;
        g_segmentState.routeMesh.reset();
        g_segmentState.routeSmoothed = false;
        found = true;
    }
    catch (...)
    {
    }
}
} // namespace SurfaceGoal
