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
            p.goal.origin != UINT32_MAX ||
            !SurfacePolicy::eligible(RouteGuard::Distance(XYZ(b), XYZ(p.goal)), b.z - p.goal.z))
            return;
        auto ctx = uintptr_t(context), out = Ptr(ctx + 0x40), ctl = uintptr_t(controls);
        unsigned existing{};
        if (!out || !Read(out + 0x90, existing) || existing || !s.routeMesh || !Read(uintptr_t(start), a) ||
            !Valid(a) || a.origin != UINT32_MAX || !(RouteGuard::Distance(XYZ(a), XYZ(p.start)) <= .25f) ||
            !(s.stockWidth > 0) || !triangles || !exclusions || !badNodes || !ctl || !g_smooth)
            return;
        Geometry::SurfaceProof proof{};
#ifdef CREW_PROBE
        RouteProbe::log(p, "GLASS_PROJECT", "goal=%.3f,%.3f,%.3f selected=%.3f,%.3f,%.3f", p.goal.x, p.goal.y,
                        p.goal.z, b.x, b.y, b.z);
#endif
        if (!ShipMesh::HasSurfaceSupport(p.actor, p.retry.cabin, XYZ(p.goal), proof))
            return;
        auto mesh = s.routeMesh->stamp.mesh;
        Smoothing::Session session{};
        auto *m = session.GetMesh(mesh);
        if (!m || !m->valid || Ptr(mesh + 0x198) != Ptr(uintptr_t(goal) + 16))
            return;
        auto col = ProjectedGoal::column(m->faces, m->vertices, XYZ(p.goal));
        bool matched = col.face >= 0 && col.face < 65535 && std::abs(col.dz) <= .04f &&
                       SurfacePolicy::matches(m->faces, m->vertices, unsigned(col.face), proof.center, proof.half);
#ifdef CREW_PROBE
        RouteProbe::log(p, "GLASS_COLUMN", "body=%08X face=%d dz=%.3f matched=%d enabled=%d", proof.body.id,
                        int(col.face), col.dz, int(matched), int(enabled));
#endif
        if (!enabled || !matched)
            return;
        auto trial = std::make_shared<Candidate>(out, *s.routeMesh, proof.body.id);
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
        alignas(16) std::array<std::byte, 0x30> target{};
        uint16_t dest = uint16_t(col.face), first = 65535;
        if (!CopySearchBytes(uintptr_t(goal), target.data(), 0x2c) || !Read(uintptr_t(start) + 0x20, first) ||
            first == dest)
            return;
        static_assert(sizeof(Location) == 16);
        std::memcpy(target.data(), &p.goal, sizeof(Location));
        std::memcpy(target.data() + 0x20, &dest, 2);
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
        bool ok = g_graph(context, start, target.data(), &bad, &nodes, &links, tmp.data());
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
        ok = g_smooth(&probe, start, target.data(), &bad, &nodes, &links, false);
        std::vector<RouteGuard::Point> route;
        bool full = ok && !bad.size && ReadRoute(uintptr_t(probe.output), route) &&
                    RouteGuard::Distance(route.front(), XYZ(a)) <= .25f &&
                    RouteGuard::Distance(route.back(), XYZ(p.goal)) <= .12f;
        if (full)
            s.surfaceCandidate = std::move(trial);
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
        auto reason = !same ? "stale"
                      : !readable
                          ? "invalid_output"
                          : SurfacePolicy::reject66(partial, found, allowFull, gap, offset, tail.z - p.goal.z);
        if (!reason &&
            (!ShipMesh::HasSurfaceSupport(p.actor, p.retry.cabin, XYZ(p.goal), proof) || proof.body.id != t->body))
            reason = "support_changed";
        if (!reason && !current(p, uintptr_t(context), *t))
            reason = "stale_after_support";
#ifdef CREW_PROBE
        RouteProbe::log(p, "GLASS_FINISH", "gap=%.3f offset=%.3f partial=%u result=%s", gap, offset,
                        unsigned(partial), reason ? reason : "publish");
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
