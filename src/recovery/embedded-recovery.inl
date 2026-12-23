// Shared recovery policy inside LocalRecovery. Only Dev observes controller outcomes.
namespace Escape
{
using namespace Rescue;
inline bool enabled = false;
/** @brief Keep local-only approvals separate from the regular off-mesh slot table. */
struct Session
{
    Embedded::Sample last{};
    uint64_t cooldown{};
    Record pending{};
#ifdef CREW_DEV
    Record audit{};
    unsigned phase{}, copies{}, status{};
    bool arrived{};
    P arrival{};
#endif
};
inline std::array<Session, 128> sessions{};
inline std::mutex gate;

/**
 * @brief Return a stable slot, never evicting another live approval.
 * @param actor Actor address.
 * @param now Monotonic time in milliseconds.
 */
Session *findSession(Addr actor, uint64_t now)
{
    Session *empty = nullptr;
    for (auto &s : sessions)
    {
        if (s.last.actor == actor)
            return &s;
        if (!empty && (!s.last.actor || (now > s.last.tick + 30000 && now > s.cooldown)))
            empty = &s;
    }
    return empty;
}

/**
 * @brief Inspect supported, blocked warps only. No game object is changed here.
 * @param p Request already checked by Warp::scope.
 * @param agent Native warp controller.
 * @param cell Player ship interior.
 * @param xyz Actor coordinates captured at the failure gate.
 * @param failures Live native failure count.
 */
bool prepare(const Pending &p, Addr agent, Addr cell, const std::array<float, 3> &xyz, unsigned failures) noexcept
{
    auto report = [&]([[maybe_unused]] const char *why) {
#ifdef CREW_DEV
        Flight::log(p.actorID, p.serial, "EMBED_SKIP", "reason=%s failures=%u", why, failures);
#endif
        return false;
    };
    try
    {
        auto now = GetTickCount64();
        {
            std::lock_guard lock(gate);
            auto *s = findSession(p.actor, now);
            if (!s || (s->last.actor == p.actor &&
                       (now < s->cooldown || (s->last.failures == failures && s->last.tick == now))))
                return report("busy_or_cooldown");
        }
        P pos{xyz[0], xyz[1], xyz[2]};
        Location goal{};
        if (!Read(p.request + AL::abi.OffsetRequestGoal, goal) || !Valid(goal) || goal.origin != UINT32_MAX ||
            !(dist(point(goal), pos) > .35f))
            return report("goal");
        ShipFloor::Mesh m;
        {
            std::lock_guard lock(ShipFloor::guard);
            m = ShipFloor::latest;
        }
        if (m.cell != cell || now < m.tick || now - m.tick > 30000 || !m.live())
            return report("mesh");
        std::vector<V> vertices(m.nv);
        std::vector<T> faces(m.nt);
        auto copy = [](Addr address, auto &out) {
            SIZE_T n{};
            auto size = out.size() * sizeof(out[0]);
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(address), out.data(), size,
                                     &n) &&
                   n == size;
        };
        if (!copy(m.vp, vertices) || !copy(m.tp, faces) || !m.live())
            return report("copy");
        bool reused = false;
        auto map = analyze(m.mesh, vertices, faces, g_edgeWidthCap, reused);
        auto island = Embedded::islandAt(*map, pos);
        auto world = RescueWorld::capture(cell, pos);
        if (!world.valid || world.skipped || world.unstable || world.nearUnknown || world.cutoff < 6.f ||
            world.shapes.empty())
            return report("coverage");
        unsigned body = 0;
        for (auto &shape : world.shapes)
            if (shape.body && (!body || shape.body < body) && Embedded::deep(shape, pos))
                body = shape.body;
        Embedded::Sample current{p.actor,  agent, cell,   m.mesh, p.actorID, p.retry.ship,
                                 failures, body,  island, now,    pos};
        bool confirmed = false;
        {
            std::lock_guard lock(gate);
            auto *s = findSession(p.actor, now);
            if (!s || (s->last.actor == p.actor && (s->last.tick >= now || now < s->cooldown)))
                return report("superseded");
            confirmed = Embedded::repeated(s->last, current);
            s->last = current;
            s->pending = {};
        }
#ifdef CREW_DEV
        Flight::log(p.actorID, p.serial, "EMBED_CHECK",
                    "failures=%u static=%08X island=%u repeated=%d pos=%.3f,%.3f,%.3f", failures, body, island,
                    int(confirmed), pos.x, pos.y, pos.z);
#endif
        if (!confirmed)
            return false;
        Hit best{};
        int tier = 99;
        auto options = candidates(*map, pos);
        for (auto &c : options.choices)
        {
            if (GetTickCount64() - now > 175)
                break;
            if (!Embedded::nearby(pos, c.point, radiusMeters))
                continue;
            auto result = check(world.shapes, pos, c.point);
            if (result.viable() && !result.boundBlock &&
                (result.rank() < tier || (result.rank() == tier && c.dist < best.dist)))
            {
                tier = result.rank();
                best = {c.face, c.point, c.dist, c.gap, c.normal};
            }
        }
        if (best.face >= faces.size())
            return report("no_landing");
        Record r{p.actor, agent, cell, p.serial, GetTickCount64(), p.actorID, pos, point(goal), best.q};
        r.request = p.request;
        r.armed = true;
        r.mesh = m;
        r.face = best.face;
        r.faceData = faces[r.face];
        for (int i = 0; i < 3; ++i)
            r.vertices[i] = vertices[r.faceData.vertices[i]];
        P live{};
        uint8_t forced{};
        unsigned counter{};
        Location liveGoal{};
        if (!unchanged(r) || !Read(p.actor + AL::abi.OffsetReferencePosition, live) ||
            !(dist(live, pos) <= .05f) || !Read(agent + AL::abi.OffsetWarpAgentForced, forced) || forced ||
            Ptr(agent + AL::abi.OffsetWarpAgentActor) != p.actor ||
            Ptr(p.actor + AL::abi.OffsetReferenceParentCell) != cell ||
            !Read(agent + AL::abi.OffsetWarpAgentFailures, counter) || counter != failures ||
            !Read(p.request + AL::abi.OffsetRequestGoal, liveGoal) || liveGoal.origin != UINT32_MAX ||
            !(dist(point(liveGoal), r.goal) < .05f) || GetTickCount64() - now > 250)
            return report("changed");
        {
            std::lock_guard lock(gate);
            auto *s = findSession(p.actor, r.tick);
            if (!s || s->last.actor != p.actor || s->last.tick != now || s->last.failures != failures)
                return report("race");
            s->pending = r;
#ifdef CREW_DEV
            s->audit = r;
            s->phase = s->copies = s->status = 0;
            s->arrived = false;
#endif
            s->cooldown = r.tick + 10000;
        }
#ifdef CREW_DEV
        Flight::log(p.actorID, p.serial, "EMBED_ARM",
                    "face=%u tier=%d distance=%.3f candidate=%.3f,%.3f,%.3f ms=%llu", best.face, tier, best.dist,
                    best.q.x, best.q.y, best.q.z, GetTickCount64() - now);
#endif
        return true;
    }
    catch (...)
    {
        return report("exception");
    }
}

/**
 * @brief Consume a supported warp approval once. Hold position on stale evidence rather than use the distant goal.
 * @param out Engine destination being copied.
 * @param agent Native controller that received the approval.
 * @param actor Current owner.
 * @param form Actor reference ID.
 * @param dest Native location before redirection.
 * @param state Native update state.
 * @param face Native destination face.
 */
bool redirect(Addr out, Addr agent, Addr actor, unsigned form, const Location &dest, unsigned state, unsigned face)
{
    Record r{};
    auto now = GetTickCount64();
    {
        std::lock_guard lock(gate);
        auto *s = findSession(actor, now);
        if (!s || !s->pending.armed || s->pending.actor != actor || s->pending.agent != agent ||
            s->pending.form != form)
            return false;
        r = s->pending;
#ifdef CREW_DEV
        s->status = 1;
#endif
        s->pending = {};
    }
    P live{};
    uint8_t forced = 1;
    const auto age = now - r.tick;
    if (age > 5000 || !Read(agent + AL::abi.OffsetWarpAgentForced, forced) || forced ||
        r.cell != Ptr(actor + AL::abi.OffsetReferenceParentCell) || dest.origin != UINT32_MAX ||
        !Read(actor + AL::abi.OffsetReferencePosition, live) || !std::isfinite(live.sq()))
    {
#ifdef CREW_DEV
        Flight::log(form, r.id, "EMBED_CANCEL", "age=%llu forced=%u origin=%08X", age, unsigned(forced),
                    dest.origin);
#endif
        return true;
    }
    Warp::Entry entry{};
    auto why = Warp::scope(agent, actor, form, r.request, entry);
    // The copy owns pointers at +10 and +18. Only the low word of +20 is a triangle.
    const auto info = Ptr(out + 0x10);
    const bool bindingOK = Embedded::binding(face, info, r.mesh.info, r.mesh.nt, r.face);
    const bool same =
        !why && entry.request.serial == r.id && entry.request.request == r.request && entry.cell == r.cell;
    const bool fresh = same && unchanged(r);
    bool use = age <= 1000 && fresh && state == 0 && bindingOK && dist(live, r.start) <= .15f &&
               Embedded::nearby(live, r.candidate, radiusMeters);
    auto q = use ? r.candidate : live;
    // On a rejected local copy, do not leave a distant triangle attached to the held position.
    const uint16_t finalFace = use && face != UINT16_MAX ? static_cast<uint16_t>(r.face) : UINT16_MAX;
    Embedded::writeTarget(reinterpret_cast<void *>(out), q, face != UINT16_MAX, finalFace);
#ifdef CREW_DEV
    {
        std::lock_guard lock(gate);
        auto *s = findSession(actor, now);
        if (s && s->audit.actor == actor && s->audit.tick == r.tick)
            s->status = use ? 2 : 1;
    }
    Flight::log(form, r.id, "EMBED_TARGET",
                "use=%d scope=%s age=%llu state=%u face=%u finalFace=%u info=%llX expected=%llX binding=%d "
                "same=%d fresh=%d nativeGap=%.3f final=%.3f,%.3f,%.3f",
                int(use), why ? why : "ok", age, state, face, unsigned(finalFace), Flight::U(info),
                Flight::U(r.mesh.info), int(bindingOK), int(same), int(fresh), dist(live, point(dest)), q.x, q.y,
                q.z);
#endif
    return true;
}

#ifdef CREW_DEV
#include <diagnostics/embedded-audit.inl>
#endif
} // namespace Escape
