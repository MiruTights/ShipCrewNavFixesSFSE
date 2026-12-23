// Slope restrictions apply to the final wander destination. Intermediate stairs must remain available to
// the planner.
namespace WalkSurface
{
/** @brief Mesh vertex used to inspect floor slope. */
using V = SeamWeld::Vertex;

/** @brief Slope and support information at a proposed endpoint. */
struct Result
{
    float angle = -1, dz = 1e9f;
    unsigned face = UINT32_MAX;
};

/**
 * @brief Find the walkable face under the endpoint and measure its grade.
 *
 * @param vertices Mesh vertices indexed by the faces.
 * @param faces Mesh triangles and their neighbor links.
 * @param p Final Wander position after native shortening.
 */
inline Result Inspect(std::span<const V> vertices, std::span<const SeamWeld::Triangle> faces, Location p) noexcept
{
    Result best;
    for (unsigned i = 0; i < faces.size(); ++i)
    {
        auto ix = faces[i].vertices;
        if (ix[0] >= vertices.size() || ix[1] >= vertices.size() || ix[2] >= vertices.size())
            continue;
        auto a = vertices[ix[0]], b = vertices[ix[1]], c = vertices[ix[2]];
        if (p.x < std::min({a.x, b.x, c.x}) - .001f || p.x > std::max({a.x, b.x, c.x}) + .001f ||
            p.y < std::min({a.y, b.y, c.y}) - .001f || p.y > std::max({a.y, b.y, c.y}) + .001f)
            continue;
        float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z, u = c.x - a.x, w = c.y - a.y, h = c.z - a.z;
        float det = x * w - y * u;
        if (!(std::abs(det) > 1e-6f))
            continue;
        float s = ((p.x - a.x) * w - (p.y - a.y) * u) / det, t = ((p.y - a.y) * x - (p.x - a.x) * y) / det;
        if (!(s >= -.001f && t >= -.001f && s + t <= 1.001f))
            continue;
        float dz = std::abs(p.z - (a.z + s * z + t * h));
        if (!(dz <= .12f))
            continue;
        float angle = std::atan2(std::hypot(y * h - z * w, z * u - x * h), std::abs(det)) * 57.2957795f;
        // Prefer the flatter surface at a shared edge.
        if (std::isfinite(angle) &&
            (dz + .005f < best.dz || (std::abs(dz - best.dz) <= .005f && angle < best.angle)))
            best = {angle, dz, i};
    }
    return best;
}

/**
 * @brief Reject destinations at or above the configured slope threshold.
 *
 * @param r Measured support and slope at the endpoint.
 * @param limit Minimum excluded slope in degrees.
 */
inline bool Exclude(Result r, float limit) noexcept
{
    return limit > 0.f && limit <= 90.f && r.angle >= 0 && r.angle + .0001f >= limit;
}

/** @brief Per-request allowance for repeated endpoint rejection. */
struct Budget
{
    std::uintptr_t actor{};
    std::uint64_t since{};
    unsigned draws{};

    /**
     * @brief Check whether another rejection is permitted.
     *
     * @param who Identity used to account for rejection attempts.
     * @param now Current monotonic tick count in milliseconds.
     */
    bool Allow(std::uintptr_t who, std::uint64_t now) noexcept
    {
        if (actor != who || now - since >= 5000)
            *this = {who, now, 0};
        if (draws >= 4)
            return false;
        ++draws;
        return true;
    }
};
} // namespace WalkSurface
// Probe-only Wander endpoints. A registration belongs to one live ship, AI
// package and Wander instance. Addresses are keys only, never owning references.
namespace WanderEndpoints
{
using Autonomy::Addr;
using ShipWander::Restart::D2;
using ShipWander::Restart::Exclusive;
using ShipWander::Restart::Package;

/** @brief Request and actor identity associated with endpoint selection. */
struct Entry
{
    Addr actor{}, cell{}, pkg{}, state{}, request{}, agent{}, controller{}, solution{};
    unsigned form{};
    std::uint64_t id{}, born{}, installed{};
    Location goal{}, candidate{};
    Addr mesh{};
    unsigned face{};
    bool declined{};
    float grade{};
    bool shortLeg{};
    RouteGuard::Progress progress{};
};
inline Entry entries[256]{};
// Caller holds the lock. Replace oldest only on registration, never on lookup.
/**
 * @brief Locate the endpoint entry for a native request address.
 *
 * @param req Native movement request address.
 */
Entry &Key(Addr req) noexcept
{
    auto *oldest = &entries[0];
    for (auto &slot : entries)
    {
        if (slot.request == req)
            return slot;
        if (slot.id < oldest->id)
            oldest = &slot;
    }
    return *oldest;
}

/**
 * @brief Retain a pending Wander request for slope checks.
 *
 * @param p Captured request and actor context.
 */
void Register(const Pending &p) noexcept
{
    Autonomy::ErrorScope save;
    auto *it = ShipWander::current;
    Entry e{};
    if (it && it->actor == p.actor && p.vtable == g_base + AL::at<428716>)
    {
        e.actor = p.actor;
        e.form = p.actorID;
        e.state = it->state;
        e.request = p.request;
        e.cell = Ptr(p.actor + AL::abi.OffsetReferenceParentCell);
        e.pkg = Package(p.actor);
        e.id = p.serial;
        e.controller = Ptr(p.actor + AL::abi.OffsetActorController);
        e.born = GetTickCount64();
    }
    Exclusive lock;
    auto &slot = Key(p.request);
    if (e.request || slot.request == p.request)
        slot = e;
}

/**
 * @brief Compare the endpoint context with a previous entry.
 *
 * @param e Saved endpoint registration.
 * @param actor Actor reference address.
 */
bool Same(const Entry &e, Addr actor) noexcept
{
    return actor && e.actor == actor && e.form == Autonomy::Form(actor) && e.pkg && Package(actor) == e.pkg &&
           e.controller && Ptr(actor + AL::abi.OffsetActorController) == e.controller &&
           MovementActor(actor + AL::abi.OffsetActorMovement) == actor && ShipWander::Ship(actor) &&
           Ptr(actor + AL::abi.OffsetReferenceParentCell) == e.cell;
}

/**
 * @brief Verify that the controller still owns the Wander request.
 *
 * @param p Captured request and actor context.
 */
bool ownsRequest(const Pending &p) noexcept
{
    Entry e;
    {
        Exclusive lock;
        e = Key(p.request);
    }
    return e.id == p.serial && e.request == p.request && e.actor == p.actor && e.form == p.actorID && e.state &&
           Ptr(e.state + 0x20) == p.request && e.cell == Ptr(p.actor + AL::abi.OffsetReferenceParentCell) &&
           e.controller && Ptr(p.actor + AL::abi.OffsetActorController) == e.controller && e.pkg &&
           Package(p.actor) == e.pkg && MovementActor(p.actor + AL::abi.OffsetActorMovement) == p.actor;
}
// Hold a private copy, never borrow engine vertex/triangle storage across callbacks.
/** @brief Captured mesh data used to evaluate a destination. */
struct Surface
{
    Addr cell, mesh, vp, tp;
    std::uint64_t sampled;
    std::vector<SeamWeld::Vertex> verts;
    std::vector<SeamWeld::Triangle> faces;
};
inline std::shared_ptr<const Surface> surface;

/**
 * @brief Read the mesh needed to inspect the proposed endpoint.
 *
 * @param e Endpoint registration associated with the mesh.
 * @param mesh Navigation mesh address.
 * @param vp Vertex array address.
 * @param tp Triangle array address.
 * @param nv Vertex count.
 * @param nt Triangle count.
 */
void Capture(const Entry &e, Addr mesh, Addr vp, Addr tp, unsigned nv, unsigned nt) noexcept
{
    if (!ShipWander::Height::avoidSlope || !nv || !nt || !e.cell)
        return;
    auto now = GetTickCount64();
    {
        Exclusive lock;
        if (surface && surface->mesh == mesh && surface->cell == e.cell && surface->vp == vp &&
            surface->tp == tp && surface->verts.size() == nv && surface->faces.size() == nt &&
            now - surface->sampled < 1000)
            return;
    }
    try
    {
        auto s = std::make_shared<Surface>();
        s->cell = e.cell;
        s->mesh = mesh;
        s->vp = vp;
        s->tp = tp;
        s->sampled = now;
        s->verts.resize(nv);
        s->faces.resize(nt);
        auto copy = [](Addr from, auto &dest) {
            SIZE_T n = 0;
            auto bytes = dest.size() * sizeof(dest[0]);
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(from), dest.data(), bytes,
                                     &n) &&
                   n == bytes;
        };
        if (!copy(vp, s->verts) || !copy(tp, s->faces) || Ptr(mesh + AL::abi.OffsetViewVertices) != vp ||
            Ptr(mesh + AL::abi.OffsetViewFaces) != tp)
            return;
        Exclusive lock;
        auto &live = Key(e.request);
        if (live.id == e.id && live.mesh == mesh)
            surface = std::move(s);
    }
    catch (...)
    {
    }
}

/** @brief Rejected destination retained for a later retry. */
struct Declined
{
    Addr agent{}, request{}, solution{};
};
inline thread_local Declined decline{};

/**
 * @brief Record an unsuitable Wander destination.
 *
 * @param agent Movement controller associated with the actor.
 * @param x Request and solution proposed for rejection.
 */
bool Reject(Addr agent, const SwapSnapshot &x) noexcept
{
    Entry e;
    std::shared_ptr<const Surface> s;
    {
        Exclusive lock;
        e = Key(x.request);
        s = surface;
    }
    auto now = GetTickCount64();
    if (!e.id || e.request != x.request || now - e.born > 30000 || e.solution)
        return false;

    if (!x.requestKnown || !x.pathKnown || x.flag || x.vtable != g_base + AL::at<428716> ||
        x.last.origin != UINT32_MAX || D2(x.last, x.goal) > .24f * .24f)
        return false;
    if (!WanderCenter::Supported(Autonomy::Form(e.pkg)) || !Same(e, e.actor))
        return false;
    if (MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner)) != e.actor)
        return false;
    if (Ptr(e.state + 0x20) != x.request)
        return false;
    if (Ptr(agent + AL::abi.OffsetFollowerActive) == x.request || Ptr(agent + AL::abi.OffsetFollowerPending))
        return false;
    WalkSurface::Result r;
    if (s && s->mesh == e.mesh && s->cell == e.cell && now - s->sampled < 2500)
        r = WalkSurface::Inspect(s->verts, s->faces, x.last);
    const char *source = "mesh";
    if (r.angle < 0 && e.mesh && !e.shortLeg && D2(x.last, e.candidate) < .0025f)
    {
        r = {std::atan(e.grade) * 57.2957795f, 0, e.face};
        source = "smooth";
    }
    bool steep = WalkSurface::Exclude(r, ShipWander::Height::slopeDegrees);
    bool block = false;
    if (steep || e.declined)
    {
        static WalkSurface::Budget limits[256]{};
        Exclusive lock;
        auto &live = Key(x.request);
        if (live.id != e.id || live.request != e.request || live.solution)
            return false;
        auto &budget = limits[(e.form ^ (e.form >> 8)) % 256];
        block = steep && budget.Allow(e.actor, now);
        live.declined = block;
    }
    return block;
}
// The native readiness check releases both temporary references. Always run
// it exactly once. The outer routine still owns and releases the original pair.
/**
 * @brief Check whether queued work can run for the current actor.
 *
 * @param agent Movement controller associated with the actor.
 * @param rs Address of the incoming request pointer.
 * @param ss Address of the incoming solution pointer.
 */
std::uint8_t Ready(Addr agent, const void *rs, const void *ss)
{
    auto err = GetLastError();
    Addr req = Ptr(reinterpret_cast<Addr>(rs)), sol = Ptr(reinterpret_cast<Addr>(ss));
    SetLastError(err);
    auto result = reinterpret_cast<std::uint8_t (*)(Addr, const void *, const void *)>(g_base + AL::at<134903>)(
        agent, rs, ss);
    Autonomy::ErrorScope save;
    decline = {};
    if (result && req && sol && Ptr(req) == g_base + AL::at<428716> && Reject(agent, Snapshot(req, sol)))
    {
#ifdef CREW_PROBE
        ScopeAudit::trace(MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner)), "slope", req, "declined");
#endif
        decline = {agent, req, sol};
        return 0;
    }
    return result;
}

/**
 * @brief Schedule another endpoint selection outside the current callback.
 *
 * @param agent Movement controller associated with the actor.
 * @param rs Address of the incoming request pointer.
 * @param ss Address of the incoming solution pointer.
 */
void Queue(Addr agent, const void *rs, const void *ss)
{
    auto err = GetLastError();
    auto skip = std::exchange(decline, Declined{});
    if (skip.agent && skip.agent == agent && Ptr(reinterpret_cast<Addr>(rs)) == skip.request &&
        Ptr(reinterpret_cast<Addr>(ss)) == skip.solution)
    {
        SetLastError(err);
        return;
    }
    SetLastError(err);
    reinterpret_cast<void (*)(Addr, const void *, const void *)>(g_base + AL::at<134936>)(agent, rs, ss);
}

/**
 * @brief Evaluate the endpoint grade against the configured angle.
 *
 * @param context Native navigation search context.
 * @param goal Proposed Wander destination.
 * @param triangles Native corridor containing the destination.
 */
void Slope(void *context, const void *goal, const void *triangles) noexcept
{
    Autonomy::ErrorScope save;
    auto req = Ptr(reinterpret_cast<Addr>(context) + 0x38);
    if (!req || Ptr(req) != g_base + AL::at<428716> || !goal || !triangles)
        return;
    Entry e;
    {
        Exclusive lock;
        e = Key(req);
    }
    if (e.request != req || GetTickCount64() - e.born > 30000)
        return;
    auto g = reinterpret_cast<Addr>(goal), list = reinterpret_cast<Addr>(triangles);
    unsigned count{}, nv{}, nt{};
    std::uint16_t face = UINT16_MAX;
    Location target{};
    if (!Read(g, target) || !Valid(target) || !Read(g + 0x20, face) || face == UINT16_MAX || !Read(list, count) ||
        !count || count > 16384)
        return;
    auto data = Ptr(list + 0x10);
    if (!data)
        return;
    auto mesh = Ptr(data), info = Ptr(g + 0x10);
    if (!mesh || !info || Ptr(mesh + AL::abi.OffsetViewInfo) != info ||
        !Read(mesh + AL::abi.OffsetViewVertexCount, nv) || nv > 65535 ||
        !Read(mesh + AL::abi.OffsetViewFaceCount, nt) || nt > 65535 || face >= nt)
        return;
    auto vp = Ptr(mesh + AL::abi.OffsetViewVertices), tp = Ptr(mesh + AL::abi.OffsetViewFaces);
    SeamWeld::Triangle tri{};
    SeamWeld::Vertex v[3]{};
    if (!vp || !tp || !Read(tp + sizeof(tri) * face, tri))
        return;
    for (unsigned i = 0; i < 3; ++i)
        if (tri.vertices[i] >= nv || !Read(vp + sizeof(v[0]) * tri.vertices[i], v[i]))
            return;
    auto a = v[0], b = v[1], c = v[2];
    float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z, u = c.x - a.x, w = c.y - a.y, h = c.z - a.z;
    float nz = std::abs(x * w - y * u);
    if (!(nz > .00001f))
        return;
    float grade = std::hypot(y * h - z * w, z * u - x * h) / nz;
    if (!std::isfinite(grade))
        return;
    {
        Exclusive lock;
        auto &live = Key(req);
        if (live.id != e.id)
            return;
        live.mesh = mesh;
        live.face = face;
        live.candidate = target;
        live.grade = grade;
        live.shortLeg = false;
    }
    if (Warp::ready)
        ShipFloor::witness(e.cell, mesh, info);
    Capture(e, mesh, vp, tp, nv, nt);
}

/**
 * @brief Inspect the destination after the controller accepts a Wander solution.
 *
 * @param agent Movement controller associated with the actor.
 * @param path Installed request and path snapshot.
 */
void Installed(Addr agent, const SwapSnapshot &path) noexcept
{
    Autonomy::ErrorScope save;
    if (!path.requestKnown || path.vtable != g_base + AL::at<428716> || !path.pathKnown)
        return;
    auto direct = MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner));
    Exclusive lock;
    auto &e = Key(path.request);
    if (!e.id || e.request != path.request || (direct && direct != e.actor))
        return;
    if (direct == e.actor)
        e.agent = agent;
    if (e.agent != agent)
        return;
    if (path.flag || D2(path.last, path.goal) > .24f * .24f)
    {
        e.solution = 0;
        return;
    }
    // The engine can trim the route to two points after smoothing, moving
    // the actual destination onto the same incline as its starting point.
    if (path.count == 2 && D2(path.last, e.candidate) > .35f * .35f)
    {
        float run = std::hypot(path.first.x - path.last.x, path.first.y - path.last.y);
        float rise = std::abs(path.last.z - path.first.z);
        if (run > .4f && run < 2.f && rise > .35f && rise / run > .35f && rise / run < 1.25f)
        {
            e.candidate = path.last;
            e.grade = rise / run;
            e.shortLeg = true;
        }
    }
    e.solution = path.solution;
    e.goal = path.goal;
    e.installed = GetTickCount64();
    e.progress = {0, e.installed};
}

/**
 * @brief Determine whether to retain the current walk instead of installing an unsuitable endpoint.
 *
 * @param agent Movement controller associated with the actor.
 * @param rs Address of the incoming request pointer.
 * @param ss Address of the incoming solution pointer.
 */
bool Keep(Addr agent, const void *rs, const void *ss)
{
    auto next = SlotSnapshot(rs, ss);
    if (!next.requestKnown || !next.pathKnown || next.vtable != g_base + AL::at<428716> || next.flag > 1 ||
        std::abs(next.last.z - next.goal.z) < .8f)
        return false;
    auto old = FollowerSnapshot(agent);
    if (!old.pathKnown || !old.requestKnown || old.flag || old.request != next.request ||
        old.solution == next.solution || D2(old.last, next.goal) > .24f * .24f)
        return false;
    Entry e;
    {
        Exclusive lock;
        e = Key(old.request);
    }
    auto now = GetTickCount64();
    if (!e.id || e.request != old.request || e.agent != agent || e.solution != old.solution ||
        now - e.installed > 5000 || !Same(e, e.actor) || D2(e.goal, next.goal) > .015f * .015f)
        return false;
    auto direct = MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner));
    if (direct && direct != e.actor)
        return false;
    Point here{};
    std::vector<Point> path;
    if (!Read(e.actor + AL::abi.OffsetReferencePosition, here) || !ReadRoute(old.solution, path))
        return false;
    auto decision = RouteGuard::Check(path, here, XYZ(next.goal), XYZ(e.goal), XYZ(next.last), e.progress, now);
    if (!decision.keep || (now - e.progress.tick > 1000))
        return false;
    auto active = FollowerSnapshot(agent), queued = SlotSnapshot(rs, ss);
    if (active.solution != old.solution || active.request != e.request || !active.pathKnown || active.flag ||
        queued.solution != next.solution || queued.request != e.request || !queued.pathKnown ||
        !RequestIdentity::Same(queued.goal, next.goal) || !RequestIdentity::Same(queued.last, next.last))
        return false;
    {
        Exclusive lock;
        auto &live = Key(e.request);
        if (live.id != e.id || live.solution != e.solution)
            return false;
        live.progress = e.progress;
    }
    return true;
}
// After native arrival, only expire the idle timer. Never modify a path or
// shorten motion. Suppress repeated immediate rerolls after a second ramp.
/**
 * @brief Process queued endpoint retries when the game is idle.
 *
 * @param actor Actor reference address.
 * @param state Native idle procedure state.
 * @param req Native movement request address.
 * @param timer Native idle timer value.
 */
void OnIdle(Addr actor, Addr state, Addr req, float timer) noexcept
{
    if (!req || !state || !actor || !(timer > 0 && std::isfinite(timer)))
        return;
    Entry e;
    {
        Exclusive lock;
        e = Key(req);
    }
    if (e.declined && e.id && e.actor == actor && e.state == state && e.request == req &&
        GetTickCount64() - e.born < 30000 && Same(e, actor) && Ptr(state + 0x20) == req)
    {
        LONG bits = 0;
        std::memcpy(&bits, &timer, sizeof(bits));
        InterlockedCompareExchange(reinterpret_cast<volatile LONG *>(state + 0x10), 0, bits);
        return;
    }
    if (!e.id || e.actor != actor || e.state != state || e.request != req || !(e.grade > .25f && e.grade < 2.f) ||
        GetTickCount64() - e.born > 30000 || !Same(e, actor))
        return;
    if (ShipWander::Height::avoidSlope &&
        std::atan(e.grade) * 57.2957795f + .0001f < ShipWander::Height::slopeDegrees)
        return;
    Location pos{}, goal{};
    unsigned step = ~0u;
    if (!Read(actor + AL::abi.OffsetReferencePosition, pos) || !Valid(pos) ||
        !Read(req + AL::abi.OffsetRequestGoal, goal) || !Valid(goal) || D2(goal, e.candidate) > .35f * .35f ||
        D2(pos, goal) > .45f * .45f || Ptr(state + 0x20) != req || Ptr(req) != g_base + AL::at<428716> ||
        !Read(state + 0x30, step) || step != 0)
        return;

    /** @brief Cooldown state for repeated endpoint selection. */
    struct Cool
    {
        Addr actor;
        std::uint64_t tick;
    };
    static Cool last[128]{};
    auto now = GetTickCount64();
    {
        Exclusive lock;
        auto &prev = last[e.form % 128];
        if (Key(req).id != e.id || (prev.actor == actor && now - prev.tick < 3000))
            return;
        prev = {actor, now};
    }
    // ProcessHigh has just switched 4 -> 0. Use its own deadline field.
    LONG bits = 0;
    std::memcpy(&bits, &timer, sizeof(bits));
    InterlockedCompareExchange(reinterpret_cast<volatile LONG *>(state + 0x10), 0, bits);
}
} // namespace WanderEndpoints
