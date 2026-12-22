// ReleaseProbe only. Never bind a request or edit a native solution from this observer.
namespace Lifecycle
{
using Address = std::uintptr_t;
using Id = std::uint64_t;
inline std::atomic<Id> events{0};

/** @brief Identify one submission even when several threads reuse the same solution address. */
struct Transition
{
    Id id{};
    Address agent{}, caller{};
    SwapSnapshot prior{}, offered{};
};

/**
 * @brief Look up registration without applying gameplay eligibility filters.
 * @param request Address observed in a controller slot.
 * @return A copied correlation hint. A raw match does not prove ownership.
 */
Pending lookup(Address request) noexcept
{
    if (request)
    {
        std::lock_guard hold(g_pendingLock);
        if (auto *p = g_pending.Find(request))
            return *p;
    }
    return {};
}

/**
 * @brief Trace the engine input separately from the request after setup.
 * @param p Registered ship request or inherited child.
 * @param input Original setup location. A child has only its own request goal.
 */
void registered(const Pending &p, Location input) noexcept
{
    Autonomy::ErrorScope save;
    ReleaseProbe::record("REQUEST_GOAL actor=%08X seq=%llu req=%llX parent=%llu source=%s input=%.4f,%.4f,%.4f "
                         "origin=%X goal=%.4f,%.4f,%.4f start=%.4f,%.4f,%.4f package=%08X procedure=%d",
                         p.actorID, p.serial, p.request, p.parentSerial, p.parentSerial ? "child" : "setup",
                         input.x, input.y, input.z, input.origin, p.goal.x, p.goal.y, p.goal.z, p.start.x,
                         p.start.y, p.start.z, p.task.packageId, p.task.procedure);
}

/**
 * @brief Read the actual descriptors passed into smoothing, including partial chains.
 * @param p Request captured by the search.
 * @param start Native segment start.
 * @param goal Native segment endpoint.
 * @param partial True for an incomplete input chain.
 */
void projected(const Pending &p, const void *start, const void *goal, bool partial) noexcept
{
    if (!p.serial || !p.retry.ship)
        return;
    Autonomy::ErrorScope save;
    Location a{}, b{};
    const bool valid = Read(Address(start), a) && Read(Address(goal), b) && Valid(a) && Valid(b);
    ReleaseProbe::record("PROJECTED_GOAL actor=%08X seq=%llu req=%llX attempt=%u partial=%d valid=%d "
                         "start=%.4f,%.4f,%.4f end=%.4f,%.4f,%.4f origin=%X,%X goal=%.4f,%.4f,%.4f",
                         p.actorID, p.serial, p.request, unsigned(g_segmentState.attempt), int(partial),
                         int(valid), a.x, a.y, a.z, b.x, b.y, b.z, a.origin, b.origin, p.goal.x, p.goal.y,
                         p.goal.z);
}

/**
 * @brief Sample at most 256 waypoints. Ignore different origins and incomplete reads.
 * @param id Correlation identifier of the build or transition.
 * @param stage Origin of the snapshot.
 * @param path Native solution observed synchronously.
 * @param p Registration hint for comparing the original requested elevations.
 */
void shape(Id id, const char *stage, const SwapSnapshot &path, const Pending &p) noexcept
{
    const bool local = p.serial && p.request == path.request && path.requestKnown &&
                       path.start.origin == UINT32_MAX && path.goal.origin == UINT32_MAX;
    float low = 0, high = 0, length = 0;
    Location prev{};
    unsigned n = 0;
    const auto stride = AL::abi.StridePathPoint;
    const auto data = path.pathKnown ? Ptr(path.solution + AL::abi.OffsetSolutionPoints) : 0;
    for (; data && n < std::min(256u, path.count); ++n)
    {
        Location pt{};
        if (!Read(data + n * stride, pt) || !Valid(pt) || pt.origin != UINT32_MAX)
            break;
        if (n)
            length += std::hypot(pt.x - prev.x, pt.y - prev.y, pt.z - prev.z);
        low = n ? std::min(low, pt.z) : pt.z;
        high = n ? std::max(high, pt.z) : pt.z;
        prev = pt;
    }
    // A height excursion is a diagnostic clue only. Some valid corridors require stairs.
    const bool complete = n && n == path.count && data == Ptr(path.solution + AL::abi.OffsetSolutionPoints) &&
                          prev.x == path.last.x && prev.y == path.last.y && prev.z == path.last.z;
    const bool same = local && std::abs(p.start.z - p.goal.z) <= .25f;
    const bool excursion =
        same && complete &&
        (high > std::max(p.start.z, p.goal.z) + 1.5f || low < std::min(p.start.z, p.goal.z) - 1.5f);
    ReleaseProbe::record(
        "ROUTE_SHAPE id=%llu stage=%s actor=%08X seq=%llu req=%llX solution=%llX read=%u count=%u complete=%d "
        "local=%d sameDeck=%d excursion=%d low=%.3f high=%.3f length=%.3f end=%.3f,%.3f,%.3f",
        id, stage, p.actorID, p.serial, path.request, path.solution, n, path.count, int(complete), int(local),
        int(same), int(excursion), low, high, length, path.last.x, path.last.y, path.last.z);
}

/**
 * @brief Capture a finished segment before native code can recycle the output.
 * @param p Original search registration.
 * @param solution Native output pointer.
 * @param ok Final segment result.
 * @param first Start index of the requested range.
 * @param last End index of the requested range.
 */
void built(const Pending &p, Address solution, bool ok, unsigned first, unsigned last) noexcept
{
    const auto id = ++events;
    auto x = Snapshot(p.request, solution);
    ReleaseProbe::record("ROUTE_BUILT id=%llu actor=%08X seq=%llu req=%llX solution=%llX range=%u..%u ok=%d "
                         "known=%d count=%u flag=%u liveGoal=%.3f,%.3f,%.3f",
                         id, p.actorID, p.serial, p.request, solution, first, last, int(ok), int(x.pathKnown),
                         x.count, unsigned(x.flag), x.goal.x, x.goal.y, x.goal.z);
    if (ok && x.pathKnown)
        shape(id, "built", x, p);
}

/**
 * @brief Record each install call before guard evaluation, even without a registered request.
 * @param agent Native follower.
 * @param caller Call site RVA.
 * @param request Incoming request slot.
 * @param solution Incoming solution slot.
 * @return Scalar snapshot for the post-call observation.
 */
Transition begin(Address agent, Address caller, const void *request, const void *solution) noexcept
{
    Autonomy::ErrorScope save;
    Transition t{++events, agent, caller, FollowerSnapshot(agent), SlotSnapshot(request, solution)};
    const auto &x = t.offered;
    const auto p = lookup(x.request);
    const char *site = caller == AL::Sites::InstallSecondary ? "replan"
                       : caller == AL::Sites::InstallPrimary ? "primary"
                                                             : "third";
    ReleaseProbe::record(
        "ROUTE_OFFER id=%llu actor=%08X seq=%llu agent=%llX caller=%llX site=%s oldReq=%llX oldSolution=%llX "
        "oldFlag=%u oldCount=%u req=%llX solution=%llX known=%d count=%u flag=%u goalKnown=%d goal=%.3f,%.3f,%.3f",
        t.id, p.actorID, p.serial, agent, caller, site, t.prior.request, t.prior.solution, unsigned(t.prior.flag),
        t.prior.count, x.request, x.solution, int(x.pathKnown), x.count, unsigned(x.flag), int(x.requestKnown),
        x.goal.x, x.goal.y, x.goal.z);
    if (p.serial && x.pathKnown)
        shape(t.id, "offered", x, p);
    return t;
}

/**
 * @brief Distinguish guard retention from the native controller accepting or replacing a path.
 * @param t Pre-call snapshot.
 * @param x Slots read back from the controller.
 * @param kept True if forwarding was suppressed.
 */
void finish(const Transition &t, const SwapSnapshot &x, bool kept) noexcept
{
    Autonomy::ErrorScope save;
    const auto p = lookup(x.request);
    const bool incoming = x.request == t.offered.request && x.solution == t.offered.solution;
    const bool prior = x.request == t.prior.request && x.solution == t.prior.solution;
    const char *outcome = !x.solution     ? "empty"
                          : !x.pathKnown  ? "unreadable"
                          : kept && prior ? "kept"
                          : incoming      ? "accepted"
                          : prior         ? "unchanged"
                                          : "different";
    ReleaseProbe::record(
        "ROUTE_RESULT id=%llu actor=%08X seq=%llu agent=%llX req=%llX solution=%llX suppressed=%d outcome=%s "
        "count=%u flag=%u goalKnown=%d goal=%.3f,%.3f,%.3f end=%.3f,%.3f,%.3f",
        t.id, p.actorID, p.serial, t.agent, x.request, x.solution, int(kept), outcome, x.count, unsigned(x.flag),
        int(x.requestKnown), x.goal.x, x.goal.y, x.goal.z, x.last.x, x.last.y, x.last.z);
    if (p.serial && x.pathKnown)
        shape(t.id, "active", x, p);
}

/** @brief Timestamp of the last sampled travel callback for each actor. */
struct Poll
{
    Id tick{};
};
inline ActorHistory<Poll, 1> polls;
inline std::mutex pollLock;

/**
 * @brief Inspect active slots independently of the three native installation calls.
 * @param actor Travel actor currently owned by the engine.
 * @param travel Current movement state address.
 * @param same Result returned by the original movement check.
 */
void sample(Address actor, Address travel, bool same) noexcept
{
    if (!actor || !travel)
        return;
    Autonomy::ErrorScope save;
    const auto form = Autonomy::Form(actor);
    if (!form || form == 0x14)
        return;
    const auto now = GetTickCount64();
    {
        std::lock_guard lock(pollLock);
        auto bank = polls.For(form);
        if (!bank.empty() && now - bank.front().tick < 250)
            return;
        polls.Push(form, {now});
    }
    Pending recent{}, bound{};
    {
        std::lock_guard lock(g_pendingLock);
        for (const auto &p : g_pending.For(form))
        {
            if (p.actor != actor || !p.retry.ship || now - p.submitted > 180000)
                continue;
            if (p.serial > recent.serial)
                recent = p;
            if (p.follower && p.serial > bound.serial)
                bound = p;
        }
    }
    if (!recent.serial)
        return;
    const bool valid = bound.serial && bound.actorCell == recent.actorCell &&
                       Ptr(actor + AL::abi.OffsetReferenceParentCell) == recent.actorCell &&
                       BoundActor(bound, bound.follower, bound.binding);
    const auto x = valid ? FollowerSnapshot(bound.follower) : SwapSnapshot{};
    std::array<float, 3> pos{};
    const bool located = Read(actor + AL::abi.OffsetReferencePosition, pos);
    ReleaseProbe::record("ROUTE_POLL actor=%08X latest=%llu bound=%llu valid=%d same=%d agent=%llX req=%llX "
                         "solution=%llX known=%d count=%u flag=%u located=%d pos=%.3f,%.3f,%.3f "
                         "requested=%.3f,%.3f,%.3f goalKnown=%d goal=%.3f,%.3f,%.3f end=%.3f,%.3f,%.3f",
                         form, recent.serial, bound.serial, int(valid), int(same), bound.follower, x.request,
                         x.solution, int(x.pathKnown), x.count, unsigned(x.flag), int(located), pos[0], pos[1],
                         pos[2], recent.goal.x, recent.goal.y, recent.goal.z, int(x.requestKnown), x.goal.x,
                         x.goal.y, x.goal.z, x.last.x, x.last.y, x.last.z);
}
} // namespace Lifecycle
