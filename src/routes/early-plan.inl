// Schedule a new search while the actor still has a usable partial path. Match the live request again
// before issuing a retry.
#include "runtime/addresses.h"
namespace EarlyPlan
{
/** @brief Native controller or request address. */
using Addr = std::uintptr_t;

/** @brief Timing and ownership of a route eligible for early replanning. */
struct Record
{
    Addr actor{}, agent{}, request{}, solution{};
    TaskRoute::Key key{};
    std::uint64_t id{}, installed{}, fired{}, lastPoll{}, submitted{};
    Point start{}, end{};
    Adaptive::Limit limit{};
    EarlyRetry::State retry{};
    bool risk{}, seen{};
};
inline std::mutex mutex;
inline ActorHistory<Record, 1> records;

/**
 * @brief Record the pending request before a solution is available.
 *
 * @param p Captured request and actor context.
 */
void Submitted(const Pending &p) noexcept
{
    if (!earlyEnabled || !p.actorID)
        return;
    Autonomy::ErrorScope save;
    std::uint64_t source = 0, elapsed = 0;
    {
        std::lock_guard hold(mutex);
        for (auto &r : records.For(p.actorID))
            if (r.fired && !r.submitted && r.key.matches(p.task))
            {
                elapsed = GetTickCount64() - r.fired;
                if (elapsed <= (retryEarly ? 60000u : 8000u))
                {
                    source = r.id;
                    r.submitted = p.serial;
                }
            }
    }
}

/**
 * @brief Track the installed path and remaining distance for an early retry.
 *
 * @param p Captured request and actor context.
 * @param agent Movement controller associated with the actor.
 * @param x Installed request and solution snapshot.
 * @param gap Endpoint gap supplied by the installation observer.
 */
void Installed(const Pending &p, Addr agent, const SwapSnapshot &x, double gap) noexcept
{
    if (!earlyEnabled || !p.actorID || !p.serial || !x.pathKnown || !x.requestKnown || x.request != p.request)
        return;
    Autonomy::ErrorScope error;
    const auto now = GetTickCount64();
    Record next{};
    if (x.flag == 1 && x.count >= 2 && x.vtable == g_base + AL::at<429184> && x.last.origin == UINT32_MAX &&
        x.first.origin == UINT32_MAX && p.task.matches(CurrentTask(p)) && RequestIdentity::Same(x.goal, p.goal) &&
        RouteGuard::Distance(XYZ(x.last), XYZ(p.goal)) > 1.f)
    {
        next.actor = p.actor;
        next.agent = agent;
        next.request = p.request;
        next.solution = x.solution;
        next.id = p.serial;
        next.installed = now;
        next.start = XYZ(x.first);
        next.end = XYZ(x.last);
        next.key = p.task;

        next.risk = gap >= 0 && gap < .25;
    }
    Record old{};
    {
        std::lock_guard hold(mutex);
        for (auto &r : records.For(p.actorID))
            old = r;
        if (old.key.matches(p.task))
        {
            next.limit = old.limit;
            if (retryEarly && next.id && old.id && old.actor == next.actor && old.agent == next.agent)
            {
                next.retry = old.retry;
                if (old.id != next.id)
                {
                    next.retry.repeated = old.fired && (!old.submitted || old.submitted == next.id) &&
                                          now - old.fired < 12000 &&
                                          RouteGuard::Distance(next.end, old.end) < .55f;
                }
            }
            if (next.id && (!retryEarly || old.id == next.id) && old.request == next.request &&
                old.solution == next.solution)
            {
                next.installed = old.installed;
                next.fired = old.fired;
                next.submitted = old.submitted;
                next.seen = old.seen;
            }
        }
        records.Push(p.actorID, next);
    }
}
// Travel's native comparison of its current movement token with the actor's token.
// One false result allows the existing Travel branch to submit, never edit either token.
/**
 * @brief Request an early replan by reporting a movement change near a partial endpoint.
 *
 * @param travel Native travel state being checked.
 * @param actor Actor reference address.
 */
bool SameMovement(Addr travel, Addr actor) noexcept
{
    const auto same = reinterpret_cast<bool (*)(Addr, Addr)>(g_base + AL::at<70873>)(travel, actor);
    Autonomy::ErrorScope save;
#ifdef CREW_PROBE
    Lifecycle::sample(actor,travel,same);
#endif
    if (!same || !actor || !travel || !Ptr(travel + AL::abi.OffsetTravelState))
        return same;
    try
    {
        auto form = Autonomy::Form(actor);
        const auto now = GetTickCount64();
        Record r{};
        {
            std::lock_guard hold(mutex);
            for (auto &entry : records.For(form))
            {
                if (entry.actor != actor || !entry.id ||
                    (entry.fired &&
                     (!retryEarly || !earlyEnabled || entry.submitted || now - entry.fired < 1500)) ||
                    now - entry.installed > 60000 || now - entry.lastPoll < 100)
                    return same;
                r = entry;
                entry.lastPoll = now;
                entry.seen = true;
            }
        }
        if (!r.id)
            return same;
        SampleProgress(form, actor, r.agent, now);
        Point here{};
        if (!Read(actor + AL::abi.OffsetReferencePosition, here) ||
            !Adaptive::nearEnd(here, r.start, r.end, r.key.goal, r.risk))
            return same;
        const auto p = FindPending(r.request);
        if (!p.serial || p.serial != r.id || p.follower != r.agent || p.actor != actor ||
            !r.key.matches(CurrentTask(p)))
        {
            return same;
        }
        auto live = FollowerSnapshot(r.agent);
        auto owner = RequestOwnership(p);
        if (!owner.actor || !owner.held || !owner.cell || !owner.shipLocal || !live.pathKnown ||
            !live.requestKnown || live.flag != 1 || live.request != r.request || live.solution != r.solution ||
            !RequestIdentity::Same(live.goal, p.goal) || RouteGuard::Distance(XYZ(live.last), r.end) > .02f ||
            Ptr(r.agent + AL::abi.OffsetFollowerPending))
        {
            return same;
        }
        const float remaining = RouteGuard::Distance(here, r.end);
        if (now - r.installed < 400 || (remaining > .2f && RouteGuard::Distance(here, r.start) < .4f))
            return same;
        // Last two path knots prevent acting from the wrong side of a loop.
        std::vector<Point> path;
        if (!ReadPartialPath(r.solution, path) || path.size() < 2)
            return same;
        RouteGuard::Progress progress{0, now};
        const auto projected = RouteGuard::Check(path, here, r.end, r.end, r.key.goal, progress, now);
        if (projected.offset > .48f || projected.remaining > (r.risk ? 2.8f : 2.f))
            return same;
        bool fire = false;
        auto retry = EarlyRetry::Reason::none;
        unsigned attempt = 0;
        {
            std::lock_guard hold(mutex);
            for (auto &x : records.For(form))
            {
                if (x.id != r.id || x.solution != r.solution || x.request != r.request ||
                    x.installed != r.installed || x.fired != r.fired || x.submitted != r.submitted ||
                    x.lastPoll != now)
                    continue;
                if (retryEarly && earlyEnabled)
                    retry = x.retry.check(now, x.installed, x.fired, x.submitted != 0, false, remaining);
                if (retry != EarlyRetry::Reason::none)
                {
                    fire = true;
                    attempt = x.retry.count + 1;
                }
                else if (x.fired)
                    continue;
                else if (earlyEnabled && !(retryEarly && x.retry.repeated) && x.limit.allow(now, r.end))
                    fire = true;
                if (fire)
                {
                    if (retryEarly && fire)
                    {
                        x.retry.issue(now, remaining, retry != EarlyRetry::Reason::none);
                        attempt = x.retry.count;
                    }
                    x.fired = now;
                }
            }
        }
        if (fire)
        {
#ifdef CREW_PROBE
            ScopeAudit::trace(actor, "retry", 0, "early");
#endif
            return false;
        }
    }
    catch (...)
    {
    }
    return same;
}
} // namespace EarlyPlan
