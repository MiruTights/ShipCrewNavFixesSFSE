#pragma once
#include "runtime/addresses.h"
#include "mesh/seam-weld.h"
#include "smoothing/frontier-stream.h"
#include "smoothing/corridor-feedback.h"
#include <unordered_map>
#include <unordered_set>
namespace Smoothing
{
/** @brief Position of a node in the smoothing graph. */
struct Point
{
    float x = 0, y = 0, z = 0;
};

/**
 * @brief Read a complete typed value from a native address.
 *
 * @param address Source address in game memory.
 * @param[out] value Storage for the complete value.
 */
template <class T> bool Read(std::uintptr_t address, T &value)
{
    SIZE_T n = 0;
    return address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), &value, sizeof(value),
                             &n) &&
           n == sizeof(value);
}

/**
 * @brief Copy a bounded native range into owned storage.
 *
 * @param address First address in the native array.
 * @param[out] values Owned copy of the requested entries.
 * @param count Number of elements to copy.
 */
template <class T> bool Copy(std::uintptr_t address, std::vector<T> &values, unsigned count)
{
    values.resize(count);
    SIZE_T n = 0;
    const auto size = values.size() * sizeof(T);
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), values.data(), size,
                             &n) &&
           n == size;
}

/** @brief Copied geometry used to interpret graph node references. */
struct Mesh
{
    bool valid = false;
    unsigned id = 0;
    std::uint8_t flags = 0;
    std::uint16_t format = 0;
    std::vector<SeamWeld::Vertex> vertices;
    std::vector<SeamWeld::Triangle> faces;
};

/** @brief Snapshot of one smoothing node and its predecessor. */
struct State
{
    std::uintptr_t node = 0, parent = 0, source = 0, target = 0;
    unsigned sourceIndex = UINT32_MAX, index = UINT32_MAX;
    std::array<float, 4> directions{};
    Point from{}, to{};
    unsigned fromTri = UINT16_MAX, toTri = UINT16_MAX;
    float result = -1;
    unsigned checks = 0, failed = 0, mask = 0;
    std::uintptr_t callback = 0;
    unsigned rayFails53{}, volumeFails53{}, rayFace53 = 65535;
    float volumeR53{};
};

/** @brief Corner geometry associated with a smoothing constraint. */
struct Shape
{
    std::uintptr_t address = 0, mesh = 0, next = 0, owner = 0;
    unsigned type = UINT32_MAX, triangle = UINT16_MAX, side = UINT32_MAX, vertex = UINT16_MAX, vertexFlags = 0;
    Point position{};
    float radius = 0;
};

/**
 * @brief Read native node fields needed for reachability analysis.
 *
 * @param node Address of the native smoothing node.
 */
State ReadState(std::uintptr_t node)
{
    State s;
    s.node = node;
    Read(node + AL::abi.OffsetSmoothStateParent, s.parent);
    Read(node + AL::abi.OffsetSmoothStateTarget, s.target);
    Read(node + AL::abi.OffsetSmoothStateIndex, s.index);
    if (s.parent)
    {
        Read(s.parent + AL::abi.OffsetSmoothStateTarget, s.source);
        Read(s.parent + AL::abi.OffsetSmoothStateIndex, s.sourceIndex);
    }
    Read(node + AL::abi.OffsetSmoothStateDirections, s.directions);
    return s;
}

/** @brief Per-run graph evidence and cached mesh views. */
struct Session
{
    FrontierStream::Collector stream;
    bool compact = false;
    std::uintptr_t builder;
    unsigned current = UINT32_MAX;
    bool truncated = false;
    std::vector<State> states;
    std::vector<Shape> shapes;
    std::vector<CorridorFeedback::Pair> rejected;
    std::vector<CorridorFeedback::RayFailure> rays;
    std::unordered_map<std::uintptr_t, Mesh> meshes;

    /**
     * @brief Find or capture the mesh used by a smoothing node.
     *
     * @param address Address identifying the navigation mesh to capture.
     */
    Mesh *GetMesh(std::uintptr_t address)
    {
        if (!address)
            return nullptr;
        if (auto it = meshes.find(address); it != meshes.end())
            return it->second.valid ? &it->second : nullptr;
        if (meshes.size() >= 8)
        {
            truncated = true;
            return nullptr;
        }
        Mesh m;
        unsigned nv = 0, nt = 0;
        std::uintptr_t vp = 0, tp = 0, info = 0;
        if (!Read(address + AL::abi.OffsetViewVertexCount, nv) || !nv || nv > 65535 ||
            !Read(address + AL::abi.OffsetViewFaceCount, nt) || !nt || nt > 65535 ||
            !Read(address + AL::abi.OffsetViewVertices, vp) || !vp ||
            !Read(address + AL::abi.OffsetViewFaces, tp) || !tp)
            return nullptr;
        if (Read(address + AL::abi.OffsetViewInfo, info) && info)
            Read(info + AL::abi.OffsetMeshInfoIdentity, m.id);
        Read(address + AL::abi.OffsetViewFlags, m.flags);
        Read(address + AL::abi.OffsetViewFormat, m.format);
        m.valid = Copy(vp, m.vertices, nv) && Copy(tp, m.faces, nt);
        if (!m.valid)
            return nullptr;
        return &meshes.emplace(address, std::move(m)).first->second;
    }
};
thread_local Session *g_session = nullptr;
thread_local std::optional<CorridorFeedback::Portal> g_retryPortal;

/** @brief Clear a retry portal left by an earlier attempt. */
void ResetRetryPortal()
{
    g_retryPortal.reset();
}

/** @brief Consume the portal selected for the next search. */
std::optional<CorridorFeedback::Portal> TakeRetryPortal()
{
    auto p = g_retryPortal;
    g_retryPortal.reset();
    return p;
}

/**
 * @brief Identify an eligible retry portal from the current session.
 *
 * @param s Smoothing session containing graph and corridor evidence.
 */
std::optional<CorridorFeedback::Portal> FindRetryPortal(Session &s)
{

    if (s.truncated)
        return {};
    std::uintptr_t chain = 0, data = 0;
    unsigned count = 0;
    if (!Read(s.builder + AL::abi.OffsetSmoothBuilderChain, chain) || !Read(chain, count) || count < 4 ||
        count > 16384 || !Read(chain + AL::abi.OffsetGraphArrayData, data) || !data)
        return {};
    std::vector<unsigned> path;
    path.reserve(count);
    std::uintptr_t mesh = 0;
    for (unsigned i = 0; i < count; ++i)
    {
        std::uintptr_t owner = 0;
        std::uint16_t t = UINT16_MAX;
        if (!Read(data + AL::abi.StrideGraphNode * i, owner) || !owner ||
            !Read(data + AL::abi.StrideGraphNode * i + AL::abi.OffsetGraphNodeFace, t) || t == UINT16_MAX)
            return {};
        if (!i)
            mesh = owner;
        else if (mesh != owner)
            return {};
        path.push_back(t);
    }
    auto *m = s.GetMesh(mesh);
    if (!m)
        return {};
    std::vector<CorridorFeedback::Circle> circles;
    circles.reserve(s.shapes.size());
    for (const auto &x : s.shapes)
        if (x.vertex != UINT16_MAX)
            circles.push_back(
                {x.address, x.mesh, x.vertex, x.type, x.position.x, x.position.y, x.position.z, x.radius});
    std::vector<CorridorFeedback::Accepted> accepted;
    for (const auto &x : s.states)
        if (std::isfinite(x.result) && x.result >= 0)
            accepted.push_back({x.target, x.index, 0});
    std::vector<CorridorFeedback::Arrival> arrivals;
    std::vector<CorridorFeedback::Turn> turns;
    turns.reserve(s.states.size());
    for (unsigned i = 0; i < s.states.size(); ++i)
    {
        const auto &x = s.states[i];
        const bool ok = std::isfinite(x.result) && x.result >= 0;
        if (ok)
            arrivals.push_back({x.target, x.index, x.toTri, x.to.x, x.to.y, x.to.z});
        turns.push_back({x.source, x.target, x.sourceIndex, x.mask, i, unsigned(ok)});
    }

    auto &rays = s.rays;
    auto &rejected = s.rejected;
    const auto furthestIndex = CorridorFeedback::Furthest(path, arrivals);
    if (auto arc =
            CorridorFeedback::SelectArcFrontier(true, true, mesh, path, m->faces, circles, arrivals, turns, rays))
        return arc;
    // Entry-arc proof uses complete evaluations/rays only; tangent feedback additionally needs the full generator
    // capture. Search from the reached frontier instead of discarding a single early candidate and thereby hiding
    // a later, still-unreached blocked portal.
    const auto proposal = CorridorFeedback::Select(true, true, mesh, path, m->faces, circles, accepted, rejected,
                                                   furthestIndex == UINT32_MAX ? 1u : furthestIndex);
    return proposal;
}

/**
 * @brief Read the corner shapes owned by the native builder.
 *
 * @param builder Native smoothing graph builder.
 */
void Shapes(void *builder)
{
    if (!g_session)
        return;
    try
    {
        std::unordered_set<std::uintptr_t> seen;
        std::vector<std::uintptr_t> addresses;
        for (auto offset : {0x390u, 0x3A8u, 0x3C0u, 0x3D8u})
        {
            const auto array = reinterpret_cast<std::uintptr_t>(builder) + offset;
            unsigned count = 0;
            std::uintptr_t data = 0;
            if (!Read(array, count) || count > 8192 || !Read(array + AL::abi.OffsetGraphArrayData, data) || !data)
                continue;
            for (unsigned i = 0; i < count; ++i)
            {
                std::uintptr_t address = 0;
                if (Read(data + 8 * i, address) && address)
                    addresses.push_back(address);
            }
        }
        for (auto offset : {0x3F0u, 0x3F8u})
        {
            std::uintptr_t address = 0;
            if (Read(reinterpret_cast<std::uintptr_t>(builder) + offset, address) && address)
                addresses.push_back(address);
        }
        for (auto address : addresses)
        {
            if (!seen.insert(address).second)
                continue;
            Shape x;
            x.address = address;
            Read(x.address, x.type);
            Read(x.address + AL::abi.OffsetSmoothNodePosition, x.position);
            Read(x.address + AL::abi.OffsetSmoothNodeRadius, x.radius);
            if (x.type <= 3 || x.type == 6 || x.type == 14)
            {
                Read(x.address + AL::abi.OffsetSmoothNodeMesh, x.mesh);
                std::uint16_t tri = UINT16_MAX;
                Read(x.address + AL::abi.OffsetSmoothNodeFace, tri);
                x.triangle = tri;
                if (auto *m = g_session->GetMesh(x.mesh); m && x.triangle < m->faces.size())
                {
                    for (auto vertex : m->faces[x.triangle].vertices)
                        if (vertex < m->vertices.size())
                        {
                            const auto &v = m->vertices[vertex];
                            if (std::abs(v.x - x.position.x) < .0001F && std::abs(v.y - x.position.y) < .0001F &&
                                std::abs(v.z - x.position.z) < .0001F)
                            {
                                x.vertex = vertex;
                                x.vertexFlags = v.flags;
                                break;
                            }
                        }
                }
            }
            g_session->shapes.push_back(x);
        }
    }
    catch (const std::bad_alloc &)
    {
        g_session->truncated = true;
    }
}

/** @brief Scoped lifetime of the active smoothing session. */
struct Run
{
    Session session{};
    Session *previous;

    /**
     * @brief Bind a session to the current builder when observation is enabled.
     *
     * @param builder Native smoothing graph builder.
     * @param enabled Enable graph observation during this run.
     */
    Run(void *builder, bool enabled) : previous(std::exchange(g_session, enabled ? &session : nullptr))
    {
        session.builder = reinterpret_cast<std::uintptr_t>(builder);
    }

    /** @brief Restore the enclosing smoothing session. */
    ~Run()
    {
        g_session = previous;
    }

    /**
     * @brief Finalize reachability evidence after the native run.
     *
     * @param result Success flag returned by native smoothing.
     */
    void Finish(bool result) noexcept
    {
        if (result || !g_session)
            return;
        try
        {
            auto candidate = FindRetryPortal(session);
            if (candidate && (!g_retryPortal || candidate->pathIndex < g_retryPortal->pathIndex))
                g_retryPortal = candidate;
        }
        catch (...)
        {
        }
    }
};

/** @brief Scoped observation of a single graph state. */
struct Evaluation
{
    Session *s = g_session;
    unsigned prev = UINT32_MAX;
    std::uintptr_t address{};
    bool first = false;

    /**
     * @brief Bind the current node to nested geometry tests.
     *
     * @param state Native graph state entering evaluation.
     */
    explicit Evaluation(const void *state)
    {
        if (!s)
            return;
        prev = std::exchange(s->current, UINT32_MAX);
        address = reinterpret_cast<std::uintptr_t>(state);
        first = s->states.empty();
        if (s->compact && s->states.size() >= 1024)
        {
            s->truncated = true;
            return;
        }
        if (s->states.size() >= 64000)
        {
            s->truncated = true;
            return;
        }
        try
        {
            s->states.push_back(ReadState(reinterpret_cast<std::uintptr_t>(state)));
            s->current = static_cast<unsigned>(s->states.size() - 1);
        }
        catch (...)
        {
            s->truncated = true;
        }
    }

    /** @brief Restore the previous node evaluation. */
    ~Evaluation()
    {
        if (s)
            s->current = prev;
    }

    /**
     * @brief Record the evaluation score and result mask.
     *
     * @param result Native evaluation score.
     * @param mask Flags recording the applicable checks.
     */
    void Finish(float result, unsigned mask)
    {
        if (s && s->stream.enabled)
        {
            s->stream.finish(result, first, [&]() {
                return s->current == UINT32_MAX ? ReadState(address) : s->states[s->current];
            });
        }
        if (!s || s->current == UINT32_MAX)
            return;
        auto &x = s->states[s->current];
        x.result = result;
        x.mask = mask;
        if (std::isfinite(result) && result >= 0)
        {
            Read(x.node + AL::abi.OffsetSmoothNodeFrom, x.from);
            Read(x.node + AL::abi.OffsetSmoothNodeTo, x.to);
            std::uint16_t a = UINT16_MAX, b = UINT16_MAX;
            Read(x.node + AL::abi.OffsetSmoothNodeLinkA, a);
            Read(x.node + AL::abi.OffsetSmoothNodeLinkB, b);
            x.fromTri = a;
            x.toTri = b;
        }
    }
};

/**
 * @brief Associate a ray test with the active node evaluation.
 *
 * @param from Ray origin descriptor.
 * @param to Ray destination descriptor.
 * @param output Result produced by the native query.
 * @param accepted Whether the ray test passed.
 */
void RayProbe(const void *from, const void *to, const void *output, bool accepted)
{
    auto *s = g_session;
    if (!s || accepted || s->current == UINT32_MAX)
        return;
    if (s->rays.size() >= 64000)
    {
        s->truncated = true;
        return;
    }
    Point a{}, b{};
    std::uint16_t tri = UINT16_MAX;
    if (Read(reinterpret_cast<std::uintptr_t>(from) + 0x18, a) && Read(reinterpret_cast<std::uintptr_t>(to), b) &&
        Read(reinterpret_cast<std::uintptr_t>(output) + 8, tri))
    {
        try
        {
            s->rays.push_back({s->current, tri, {a.x, a.y, a.z}, {b.x, b.y, b.z}});
        }
        catch (...)
        {
            s->truncated = true;
        }
    }
}
// Only a native single tangent discarded by the filter proves a blocked pair.
/** @brief Scoped observation of native tangent generation. */
struct Tangent
{
    static inline thread_local Tangent *current = nullptr;
    Tangent *previous;
    Session *session = g_session;
    CorridorFeedback::Pair pair{};
    bool single = false;

    /**
     * @brief Bind the current pair of shapes to the tangent test.
     *
     * @param descriptor Source corner descriptor.
     * @param target Target shape descriptor.
     */
    Tangent(const void *descriptor, const void *target) : previous(std::exchange(current, this))
    {
        if (!session)
            return;
        std::uintptr_t source = 0;
        unsigned index = UINT32_MAX;
        auto a = reinterpret_cast<std::uintptr_t>(descriptor);
        if (!Read(a, source) || !Read(a + 8, index))
        {
            session = nullptr;
            return;
        }
        pair = {source, reinterpret_cast<std::uintptr_t>(target), index,
                static_cast<unsigned>(session->rejected.size())};
    }

    /** @brief Restore the enclosing tangent context. */
    ~Tangent()
    {
        current = previous;
    }

    /**
     * @brief Record how many tangent candidates survived.
     *
     * @param count Number of tangent candidates returned by the engine.
     */
    void Finish(unsigned count)
    {
        if (!session || !single || count)
            return;
        if (session->rejected.size() >= 256000)
        {
            session->truncated = true;
            return;
        }
        try
        {
            session->rejected.push_back(pair);
        }
        catch (...)
        {
            session->truncated = true;
        }
    }
};
} // namespace Smoothing
