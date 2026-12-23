#include "search/triangle-fan.h"
namespace EdgeEligibility
{
/** @brief Directed edge identity shared with trial exclusions. */
using Key = TrialInput::Key;
inline thread_local std::span<const Key> excludedGates{};

/** @brief Temporary edge restrictions for the current search. */
struct GateScope
{
    std::span<const Key> saved;

    /**
     * @brief Bind trial keys while retaining the previous gate.
     *
     * @param keys Directed exclusions active during this search.
     */
    explicit GateScope(std::span<const Key> keys) : saved(std::exchange(excludedGates, keys)) {}

    /** @brief Restore the enclosing edge restrictions. */
    ~GateScope()
    {
        excludedGates = saved;
    }
};

/** @brief Native graph array descriptor. */
using GraphArray = TrialInput::Array;

/** @brief Aligned native node representation for edge checks. */
struct alignas(16) Node
{
    uintptr_t mesh;
    uint16_t face;
    std::byte pad[6];
    float xyz[3];
    unsigned tail;
};
static_assert(sizeof(Node) == 32 && offsetof(Node, xyz) == 16);

/**
 * @brief Resolve a directed connection between neighboring faces.
 *
 * @param mesh Navigation mesh address.
 * @param a Source triangle index.
 * @param j Local side index from zero to two.
 */
inline Key link(uintptr_t mesh, unsigned a, unsigned j)
{
    return {mesh, uint16_t(a), {}, j, 0};
}

/**
 * @brief Ask the request filter whether a transition is eligible.
 *
 * @param request Native movement request address.
 * @param k Directed edge submitted to the native filter.
 */
inline bool passes(uintptr_t request, const Key &k)
{
    return reinterpret_cast<RequestFilterFn>(g_base +
                                             kRequestFilterSite.original)(reinterpret_cast<void *>(request), &k);
}

/**
 * @brief Check that this request supports the first filter mode.
 *
 * @param p Captured request and actor context.
 * @param context Native navigation search context.
 */
inline bool mode1(const Pending &p, void *context)
{
    auto ctx = reinterpret_cast<uintptr_t>(context);
    auto out = Ptr(ctx + AL::abi.OffsetSearchContextOutput);
    unsigned mode = 0;
    return out && Ptr(ctx + AL::abi.OffsetSearchContextRequest) == p.request &&
           Read(out + AL::abi.OffsetSolutionMode, mode) && mode == 1 && p.start.origin == UINT32_MAX &&
           p.goal.origin == UINT32_MAX && g_requestFilterWidthCap > 0 &&
           g_requestFilterWidthCap == g_edgeWidthCap &&
           (reinterpret_cast<uintptr_t>(TlsGetValue(g_cornerRadiusTls)) >> 32);
}

/**
 * @brief Resolve the search endpoint faces on the same mesh.
 *
 * @param mesh Navigation mesh address.
 * @param from Native search start descriptor.
 * @param to Native search destination descriptor.
 * @param[out] a Start face index.
 * @param[out] b Destination face index.
 */
inline bool ends(uintptr_t mesh, const void *from, const void *to, unsigned &a, unsigned &b)
{
    auto x = reinterpret_cast<uintptr_t>(from), y = reinterpret_cast<uintptr_t>(to);
    uint16_t first = 65535, last = 65535;
    auto info = Ptr(mesh + AL::abi.OffsetViewInfo);
    if (!info || Ptr(x + 0x10) != info || Ptr(y + 0x10) != info || !Read(x + 0x20, first) ||
        !Read(y + 0x20, last) || first == 65535 || last == 65535)
        return false;
    a = first;
    b = last;
    return true;
}
// Only pass rejected directed keys to a private controls instance. No mesh or request cache.
/**
 * @brief Prepare temporary exclusions before native graph traversal.
 *
 * @param p Captured request and actor context.
 * @param ctx Native navigation search context.
 * @param from Native search start descriptor.
 * @param to Native search destination descriptor.
 * @param[in,out] trial Scratch exclusions for the search.
 * @param mesh Navigation mesh address.
 * @param[out] first Start face index.
 * @param[out] last Destination face index.
 */
inline unsigned preflight(const Pending &p, void *ctx, const void *from, const void *to, TrialInput::Trial &trial,
                          uintptr_t mesh, unsigned &first, unsigned &last) noexcept
{
    if (!align || !mesh || !p.serial || trial.input.size > 130 || !mode1(p, ctx) ||
        !ends(mesh, from, to, first, last))
        return 0;
    auto before = trial.input.size;
    try
    {
        Smoothing::Session copy{};
        auto *m = copy.GetMesh(mesh);
        if (!m || first >= m->faces.size() || last >= m->faces.size())
            return 0;
        auto &f = m->faces;
        auto &v = m->vertices;
        unsigned checked = 0;
        float cap = EffectiveWidth(g_segmentState.stockWidth, g_requestFilterWidthCap);
        // Inspect the previous corridor and its neighbours before unrelated faces.
        std::vector<unsigned> order;
        std::vector<bool> seen(f.size());
        auto add = [&](unsigned i) {
            if (i < f.size() && !seen[i])
            {
                seen[i] = true;
                order.push_back(i);
            }
        };
        auto addNeighbors = [&](unsigned i) {
            if (i < f.size())
            {
                add(i);
                for (auto b : f[i].neighbors)
                    add(b);
            }
        };
        for (unsigned n = 0; n < before; ++n)
            if (trial.keys[n].mesh == mesh)
                addNeighbors(trial.keys[n].face);
        if (auto &old = g_segmentState.local; old && old->mesh == mesh)
            for (auto face : old->path)
                addNeighbors(face);
        for (unsigned i = 0; i < order.size() && i < 128; ++i)
            addNeighbors(order[i]);
        for (auto i : order)
        {
            if (checked >= 128 || trial.input.size >= before + 32)
                break;
            if (f[i].flags & 0x28)
                continue;
            for (unsigned j = 0; j < 3 && trial.input.size < before + 32 && checked < 128; ++j)
            {
                auto b = f[i].neighbors[j];
                if (!TriangleFan::mixed(f, v, i, j, cap) || DirectRoute::side(f, i, b) != int(j) ||
                    (f[b].flags & 0x28))
                    continue;
                auto k = link(mesh, i, j);
                if (std::any_of(trial.keys.begin(), trial.keys.begin() + trial.input.size,
                                [&](auto &q) { return q.same(k); }))
                    continue;
                ++checked;
                if (!passes(p.request, k))
                {
                    trial.keys[trial.input.size++] = k;
                }
            }
        }
        if (FindPending(p.request).serial != p.serial)
            trial.input.size = before;
    }
    catch (...)
    {
        trial.input.size = before;
    }
    return trial.input.size - before;
}

/** @brief Callback for handling a larger set of rejected transitions. */
using Expanded = bool (*)(const Pending &, void *, const void *, const void *, void *, void *, const void *,
                          unsigned, std::vector<Node> &, std::vector<Key> &, const char *&);
inline Expanded expandedHandler = nullptr;

/**
 * @brief Try to repair the chain using edges admitted by the request filter.
 *
 * @param p Captured request and actor context.
 * @param ctx Native navigation search context.
 * @param start Native search start descriptor.
 * @param goal Native search destination descriptor.
 * @param[in,out] triangles Native triangle chain.
 * @param[in,out] exclusions Native transition storage.
 * @param badNodes Native list of rejected transitions.
 * @param before Rejection count before this attempt.
 * @param[out] reason Reason for the decision.
 */
inline bool change(const Pending &p, void *ctx, const void *start, const void *goal, void *triangles,
                   void *exclusions, const void *badNodes, unsigned before, const char *&reason)
{
    if (!mode1(p, ctx) || !triangles || !exclusions || !badNodes)
        return false;
    auto &faces = *static_cast<GraphArray *>(triangles);
    auto &edges = *static_cast<GraphArray *>(exclusions);
    auto &bad = *static_cast<GraphArray *>(const_cast<void *>(badNodes));
    reason = "layout";
    if (!faces.data || !edges.data || !bad.data || faces.size < 2 || faces.size > 4096 ||
        edges.size + 1 != faces.size || faces.size > faces.capacity || edges.size > edges.capacity ||
        bad.size <= before || bad.size > bad.capacity || before > 128 || bad.size - before > 8)
        return false;
    unsigned add = bad.size - before;
    reason = "capacity";
    if (faces.capacity > 65536 || edges.capacity > 65536)
        return false;
    const bool overflowed = faces.capacity - faces.size < add || edges.capacity - edges.size < add;
    auto *raw = reinterpret_cast<Node *>(faces.data);
    auto *links = reinterpret_cast<Key *>(edges.data);
    auto *keys = reinterpret_cast<Key *>(bad.data);
    auto mesh = raw[0].mesh;
    unsigned first, last;
    reason = "endpoints";
    if (!mesh || !ends(mesh, start, goal, first, last) || raw[0].face != first || raw[faces.size - 1].face != last)
        return false;
    Smoothing::Session snapshot{};
    auto *m = snapshot.GetMesh(mesh);
    if (!m)
        return false;
    auto &f = m->faces;
    auto &v = m->vertices;
    std::vector<bool> seen(f.size());
    for (unsigned i = 0; i < faces.size; ++i)
    {
        auto a = raw[i].face;
        if (raw[i].mesh != mesh || a >= f.size() || seen[a])
            return false;
        seen[a] = true;
        if (i < edges.size && (links[i].mesh != mesh || links[i].face != a || links[i].side >= 3 ||
                               DirectRoute::side(f, a, raw[i + 1].face) != int(links[i].side)))
            return false;
    }
    auto cap = EffectiveWidth(g_segmentState.stockWidth, g_requestFilterWidthCap);
    std::vector<Node> nodes;
    std::vector<Key> out;
    std::vector<unsigned> chain;
    for (unsigned i = 0; i < edges.size; ++i)
    {
        nodes.push_back(raw[i]);
        auto key = links[i];
        auto a = key.face, b = raw[i + 1].face;
        if (!std::any_of(keys + before, keys + bad.size, [&](auto &k) { return k.same(key); }))
        {
            out.push_back(key);
            continue;
        }
        reason = "fan";
        auto c = TriangleFan::via(f, v, a, key.side, cap);
        if (c >= f.size() || seen[c])
            return false;
        seen[c] = true;
        auto ac = link(mesh, a, DirectRoute::side(f, a, c)), cb = link(mesh, c, DirectRoute::side(f, c, b));
        reason = "excluded";
        for (auto k : {ac, cb})
        {
            auto dest = f[k.face].neighbors[k.side];
            auto reverse = link(mesh, dest, DirectRoute::side(f, dest, k.face));
            if (std::any_of(excludedGates.begin(), excludedGates.end(),
                            [&](auto &r) { return k.same(r) || reverse.same(r); }))
            {
                reason = "retry_exclusion54";
                return false;
            }
            if (std::any_of(keys, keys + bad.size, [&](auto &r) { return k.same(r) || reverse.same(r); }))
                return false;
        }
        reason = "filter";
        if (!passes(p.request, ac) || !passes(p.request, cb))
            return false;
        auto midpoint = [&](Node &n, Key k) {
            auto &ids = f[k.face].vertices;
            auto &x = v[ids[k.side]];
            auto &y = v[ids[(k.side + 1) % 3]];
            n.xyz[0] = (x.x + y.x) * .5f;
            n.xyz[1] = (x.y + y.y) * .5f;
            n.xyz[2] = (x.z + y.z) * .5f;
        };
        if (i)
            midpoint(nodes.back(), ac);
        Node n{};
        n.mesh = mesh;
        n.face = uint16_t(c);
        midpoint(n, cb);
        nodes.push_back(n);
        out.push_back(ac);
        out.push_back(cb);
    }
    nodes.push_back(raw[faces.size - 1]);
    reason = "validate";
    if (nodes.size() != faces.size + add || out.size() != edges.size + add)
        return false;
    for (auto &n : nodes)
        chain.push_back(n.face);
    if (!ShipCorridor::Validate(chain, f, v, first, last) || FindPending(p.request).serial != p.serial ||
        !mode1(p, ctx))
        return false;
    if (overflowed)
    {
        reason = "capacity";
        return expandedHandler &&
               expandedHandler(p, ctx, start, goal, triangles, exclusions, badNodes, before, nodes, out, reason);
    }
    // Single commit into existing native capacity. No allocator changes or borrowed buffers escape.
    std::memcpy(raw, nodes.data(), nodes.size() * sizeof(Node));
    std::memcpy(links, out.data(), out.size() * sizeof(Key));
    faces.size = unsigned(nodes.size());
    edges.size = unsigned(out.size());
    bad.size = before;
    reason = "committed";
    return true;
}

/**
 * @brief Guard eligibility repair against failures and preserve the caller's error state.
 *
 * @param p Captured request and actor context.
 * @param ctx Native navigation search context.
 * @param start Native search start descriptor.
 * @param goal Native search destination descriptor.
 * @param[in,out] faces Native triangle chain.
 * @param[in,out] links Native transition storage.
 * @param bad Native list of rejected transitions.
 * @param before Rejection count before this attempt.
 */
inline void repair(const Pending &p, void *ctx, const void *start, const void *goal, void *faces, void *links,
                   const void *bad, unsigned before) noexcept
{
    Autonomy::ErrorScope preserve;
    const char *reason = "scope";
    bool ok = false;
    try
    {
        ok = change(p, ctx, start, goal, faces, links, bad, before, reason);
    }
    catch (...)
    {
        reason = "exception";
    }
#ifdef CREW_PROBE
    RouteProbe::log(p, "FAN", "ok=%d reason=%s", int(ok), ok ? "accepted" : (reason ? reason : "unknown"));
#endif
}
} // namespace EdgeEligibility
