// Separate candidate selection from target replacement. The actor, request and mesh can change between the
// two engine callbacks.
namespace LocalRecovery
{
/** @brief Native address used by the recovery hooks. */
using Addr = uintptr_t;
using RescuePoint::P;

/** @brief Pending landing tied to an actor, controller and request. */
struct Record
{
    Addr actor{}, agent{}, cell{};
    uint64_t id{}, tick{};
    unsigned form{};
    P start{}, goal{}, candidate{};

    bool armed{};
    Addr request{};
    ShipFloor::Mesh mesh{};
    unsigned face = UINT32_MAX;
    SeamWeld::Triangle faceData{};
    SeamWeld::Vertex vertices[3]{};
};
inline std::mutex guard;
inline Record entries[128]{};

/**
 * @brief Select the pending recovery slot for a form identifier.
 *
 * @param form Actor form ID selecting the recovery record.
 */
inline Record &slot(unsigned form)
{
    return entries[(form ^ (form >> 8)) % 128];
}

/**
 * @brief Measure separation between landing positions.
 *
 * @param a First landing position.
 * @param b Second landing position.
 */
inline float dist(P a, P b)
{
    return std::sqrt((a - b).sq());
}

/**
 * @brief Convert a game location into a recovery vector.
 *
 * @param p Engine location to convert.
 */
inline P point(Location p)
{
    return {p.x, p.y, p.z};
}

/**
 * @brief Search for a nearby supported landing and retain it for the matching warp.
 *
 * @param p Captured request and actor context.
 * @param agent Movement controller associated with the actor.
 * @param cell Address of the current interior cell.
 * @param xyz Actor position at the failure decision.
 */
void prepare(const Pending &p, Addr agent, Addr cell, const std::array<float, 3> &xyz) noexcept
{
    try
    {
        auto now = GetTickCount64();
        {
            std::lock_guard lock(guard);
            slot(p.actorID) = {};
        }
        Location goal{};
        if (!Read(p.request + AL::abi.OffsetRequestGoal, goal) || !Valid(goal) || goal.origin != UINT32_MAX)
            return;
        P pos{xyz[0], xyz[1], xyz[2]};
        ShipFloor::Mesh m;
        {
            std::lock_guard lock(ShipFloor::guard);
            m = ShipFloor::latest;
        }
        if (m.cell != cell || now < m.tick || now - m.tick > 30000 || !m.live())
        {

            return;
        }
        std::vector<SeamWeld::Vertex> v(m.nv);
        std::vector<SeamWeld::Triangle> t(m.nt);
        auto copy = [](Addr ptr, auto &out) {
            SIZE_T n{};
            auto sz = out.size() * sizeof(out[0]);
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(ptr), out.data(), sz, &n) &&
                   n == sz;
        };
        if (!copy(m.vp, v) || !copy(m.tp, t) || !m.live())
        {

            return;
        }

        auto hit = RescueWorld::run(m, v, t, pos);
        if (hit.face >= t.size() || !m.live() || GetTickCount64() - now > 1000)
        {
#ifdef CREW_TRACE
            Flight::log(p.actorID, p.serial, "RESCUE_FAIL", "face=%u count=%u ms=%llu", unsigned(hit.face),
                        unsigned(t.size()), GetTickCount64() - now);
#endif
            return;
        }
#ifdef CREW_TRACE
        Flight::log(p.actorID, p.serial, "RESCUE", "face=%u candidate=%.3f,%.3f,%.3f", unsigned(hit.face), hit.q.x,
                    hit.q.y, hit.q.z);
#endif
        Record value{p.actor, agent, cell, p.serial, now, p.actorID, pos, point(goal), hit.q};
        value.armed = true;
        value.request = p.request;
        value.mesh = m;
        value.face = hit.face;
        value.faceData = t[hit.face];
        for (int i = 0; i < 3; ++i)
            value.vertices[i] = v[value.faceData.vertices[i]];
        std::lock_guard lock(guard);
        auto &current = slot(p.actorID);
        if (current.tick <= now)
            current = value;
    }
    catch (...)
    {
        return;
    }
}

/**
 * @brief Validate that the actor and recovery context have not changed.
 *
 * @param s Saved recovery candidate and ownership information.
 */
bool unchanged(const Record &s) noexcept
{
    if (!s.mesh.live() || s.face >= s.mesh.nt)
        return false;
    SeamWeld::Triangle f{};
    if (!Read(s.mesh.tp + s.face * sizeof(f), f) || std::memcmp(&f, &s.faceData, sizeof(f)))
        return false;
    for (int i = 0; i < 3; i++)
    {
        SeamWeld::Vertex v{};
        if (f.vertices[i] >= s.mesh.nv || !Read(s.mesh.vp + f.vertices[i] * sizeof(v), v) ||
            std::memcmp(&v, &s.vertices[i], sizeof(v)))
            return false;
    }
    return true;
}
// Only the private, just-copied, unprojected destination is writable.
// Leave the AI request, world origin, mesh handles and refcounts to the engine.
/**
 * @brief Substitute a verified landing for the native destination.
 *
 * @param[in,out] out Native destination storage.
 * @param s Verified local recovery record.
 * @param state Native destination state.
 * @param face Native destination face index.
 * @param native Position selected by the engine.
 */
void apply(Addr out, const Record &s, unsigned state, uint16_t face, Location native) noexcept
{
    if (!s.armed || !Rescue::localEnabled)
        return;
    P pos{};
    uint8_t forced = 1;
    Warp::Entry e{};

    auto why = Warp::scope(s.agent, s.actor, s.form, s.request, e);
    auto elapsed = GetTickCount64() - s.tick;
    Location goal{};
    bool same = !why && e.request.serial == s.id && e.request.request == s.request && e.cell == s.cell &&
                Read(s.request + AL::abi.OffsetRequestGoal, goal) && Valid(goal) && goal.origin == UINT32_MAX &&
                dist(point(goal), s.goal) < .05f;
    bool valid = same && Read(s.actor + AL::abi.OffsetReferencePosition, pos) &&
                 Read(s.agent + AL::abi.OffsetWarpAgentForced, forced) && unchanged(s);
    auto distance = dist(s.start, s.candidate);
    bool use = valid &&
               Rescue::eligible(s.armed, forced != 0, true, same, state, face, elapsed, dist(pos, s.start),
                                dist(pos, point(native)), distance) &&
               dist(pos, s.candidate) <= Rescue::radiusMeters;
    {
        std::lock_guard lock(guard);
        auto &current = slot(s.form);
        if (current.tick != s.tick || current.id != s.id || !current.armed || current.actor != s.actor)
            return;
#ifdef CREW_TRACE
        Flight::log(s.form, s.id, "LOCAL", "use=%d same=%d valid=%d forced=%u age=%llu distance=%.3f", int(use),
                    int(same), int(valid), unsigned(forced), elapsed, distance);
#endif
        current.armed = false;
        if (use)
        {
            const float xyz[]{s.candidate.x, s.candidate.y, s.candidate.z};
            std::memcpy(reinterpret_cast<void *>(out), xyz, sizeof(xyz));
        }
    }
}

#include "recovery/embedded-recovery.inl"

/**
 * @brief Inspect a native landing against the pending recovery record.
 *
 * @param[in,out] out Destination record produced by the native copy.
 */
void observe(Addr out) noexcept
{
    Autonomy::ErrorScope save;
    // Update uses a this pointer eight bytes before the warp interface.
    auto agent = out - 0x38;
    if (!out || Ptr(agent) != Warp::table)
        return;
    auto actor = Ptr(agent + AL::abi.OffsetWarpAgentActor);
    auto form = Autonomy::Form(actor);
    Location dest{};
    uint16_t face = UINT16_MAX;
    unsigned state{};
    if (!actor || !form || !Read(out, dest) || !Valid(dest))
        return;
    if (!Read(out + 0x20, face) || !Read(agent + AL::abi.OffsetWarpAgentState, state))
        return;
#ifdef CREW_TRACE
    Flight::log(form, 0, "WARP_TARGET", "agent=%llX native=%.3f,%.3f,%.3f origin=%08X state=%u face=%u",
                Flight::U(agent), dest.x, dest.y, dest.z, dest.origin, state, unsigned(face));
#endif
    if (Escape::enabled && Escape::redirect(out, agent, actor, form, dest, state, face))
        return;
    auto cell = Ptr(actor + AL::abi.OffsetReferenceParentCell);
    auto now = GetTickCount64();
    Record snap;
    {
        std::lock_guard lock(guard);
        auto &e = slot(form);
        if (!e.armed || !e.id || e.agent != agent || e.actor != actor || e.cell != cell || now - e.tick > 1000)
            return;
        snap = e;
    }
    if (dest.origin == UINT32_MAX)
        apply(out, snap, state, face, dest);
}

/**
 * @brief Forward the target copy and inspect the result for local recovery.
 *
 * @param[in,out] out Destination record to inspect after the copy.
 * @param source Original engine target record.
 */
Addr copyTarget(Addr out, Addr source)
{
    auto value = reinterpret_cast<Addr (*)(Addr, Addr)>(g_base + AL::at<133604>)(out, source);
    observe(out);
    return value;
}

/**
 * @brief Install target interception only when the warp hook is active.
 *
 * @param tramp SFSE trampoline used to allocate the patch.
 * @param enabled Enable local recovery for eligible warps.
 * @param radius Maximum local search distance in meters.
 */
void install(Startup::Plan &tramp, bool enabled, float radius)
{
    if (!Warp::ready || !enabled)
        return;
    constexpr CallSite site{AL::Sites::RecoveryTarget, AL::at<133604>};
    if (tramp.free_size() < 16 || !Matches(site))
        return;
    Rescue::radiusMeters = radius;
    tramp.write_call<5>(g_base + site.at, copyTarget);
    Rescue::localEnabled = true;
}
} // namespace LocalRecovery
