// Capture a usable prefix while a full chain is available. At segment exit, recheck movement since planning
// before publishing it as partial.
#include "smoothing/prefix-candidates.h"
namespace ProgressiveSmoothing
{
using namespace NativeSections;

/** @brief Prepared prefix and its ownership and geometry evidence. */
struct Plan
{
#ifdef CREW_DEV
    bool early{};
#else
    static constexpr bool early = false;
#endif
    Scratch scratch;
    uintptr_t output;
    unsigned index{}, face{};
    Point start{}, end{};
    CorridorMemory::Verified witness;

    /**
     * @brief Initialize a pending prefix without publishing it.
     *
     * @param original Address of the native solution used to initialize the prefix.
     */
    explicit Plan(uintptr_t original) : scratch(original), output(original) {}
};

/** @brief Recently proposed start and endpoint for cycle detection. */
struct Recent
{
    TaskRoute::Key key{};
    History step{};
};
inline std::mutex historyMutex;
inline std::array<Recent, 128> recent{};
inline unsigned cursor{};

/**
 * @brief Check or record a repeated prefix for this actor.
 *
 * @param p Captured request and actor context.
 * @param a Proposed start position.
 * @param b Proposed prefix endpoint.
 * @param publish Record the pair when publishing instead of only querying history.
 */
inline bool repeated(const Pending &p, Point a, Point b, bool publish = false)
{
    std::lock_guard lock(historyMutex);
    auto now = GetTickCount64();
    for (auto &r : recent)
        if (r.key.matches(p.task) && r.step.blocks(a, b, now))
            return true;
    if (publish)
        recent[cursor++ % recent.size()] = {p.task, {a, b, now}};
    return false;
}

/**
 * @brief Smooth a shorter section of the original corridor into private storage.
 *
 * @param p Captured request and actor context.
 * @param initial Original solution address.
 * @param from Start of the proposed prefix.
 * @param m Validated corridor geometry.
 * @param chain Ordered triangle indices along the corridor.
 * @param nodes Native entries for the candidate chain.
 * @param links Links between consecutive entries.
 * @param keys Copied exclusion keys.
 * @param before Rejection count before this attempt.
 * @param list Native face array descriptor.
 * @param extra Native transition array descriptor.
 * @param bad Native rejection array descriptor.
 * @param radius Actor radius in meters.
 * @param high Reachable boundary supplied by the caller.
 * @param stable Predicate that rechecks the mesh before accepting a trial.
 */
template <class Mesh, class Stable>
void prepare(const Pending &p, uintptr_t initial, Location from, const Mesh &m, const std::vector<unsigned> &chain,
             const std::vector<Entry> &nodes, const std::vector<SectionInput::Link> &links,
             const std::vector<SectionInput::Link> &keys, unsigned before, Array list, Array extra, Array bad,
             float radius, [[maybe_unused]] unsigned high, Stable stable)
{
    auto &seg = g_segmentState;
    if (!seg.routeMesh || !seg.crossDeckProof || !seg.fullChain || before > keys.size() || chain.size() < 12 ||
        !ShipCorridor::Validate(chain, m.faces, m.vertices, chain.front(), chain.back()))
        return;
    auto options = candidates(m.faces, m.vertices, chain, radius, XYZ(from), XYZ(p.goal));
#ifdef CREW_TRACE
    Flight::log(p.actorID, p.serial, "PROGRESSIVE_PLAN", "attempt=%u options=%zu high=%u", unsigned(seg.attempt),
                options.size(), high);
#endif
    auto began = GetTickCount64();
    constexpr unsigned cap = 8192;
    for (auto &q : options)
    {
        if (GetTickCount64() - began > 150 || !stable())
            break;
        auto n = q.index + 1;
        Point b{float(q.pos[0]), float(q.pos[1]), float(q.pos[2])};
        if (repeated(p, XYZ(from), b))
        {
            continue;
        }
        auto plan = std::make_shared<Plan>(initial);
        std::vector<Entry> prefix(nodes.begin(), nodes.begin() + n);
        std::vector<SectionInput::Link> edges(cap), failures(cap);
        std::copy_n(links.begin(), n - 1, edges.begin());
        std::copy_n(keys.begin(), before, failures.begin());
        Array strip{n, n, list.arena, uintptr_t(prefix.data())};
        Array gates{n - 1, cap, extra.arena, uintptr_t(edges.data())};
        Array rejected{before, cap, bad.arena, uintptr_t(failures.data())};

        /** @brief Temporary context for the native prefix attempt. */
        struct Local
        {
            std::byte pad[0x38];
            uintptr_t request;
            void *out;
        };
        Local probe{{}, p.request, plan->scratch.data.data()};
        Location first = from, last{b[0], b[1], b[2], UINT32_MAX};
        SmoothReasons reasons{.list = uintptr_t(&rejected)};
        bool ok = false;

        {
            Scope scope(radius);
            g_smoothReasons = &reasons;
            DirectRoute::Observe watch(nullptr);
            ok = g_smooth(&probe, &first, &last, &rejected, &strip, &gates, false);
        }
        std::vector<Point> points;
        auto fresh = uintptr_t(plan->scratch.data.data());
        bool valid = ok && rejected.data == uintptr_t(failures.data()) && rejected.size == before &&
                     ReadRoute(fresh, points) && Distance(points.front(), XYZ(from)) <= .25f &&
                     Distance(points.back(), b) <= .24f &&
                     ProjectedGoal::surface(m.faces, m.vertices, q.face, points.back(), .035f);
#ifdef CREW_TRACE
        Flight::log(p.actorID, p.serial, "PROGRESSIVE_TRIAL", "index=%u face=%u ok=%d valid=%d rejects=%u",
                    unsigned(q.index), unsigned(q.face), int(ok), int(valid), rejected.size);
#endif
        if (!valid)
            continue;
#ifdef CREW_DEV
        plan->early = seg.attempt == 1;
#endif
#ifdef CREW_TRACE
        Flight::log(p.actorID, p.serial, "PROGRESSIVE_READY", "attempt=%u index=%u face=%u count=%zu",
                    unsigned(seg.attempt), unsigned(q.index), unsigned(q.face), points.size());
#endif
        plan->index = q.index;
        plan->face = q.face;
        plan->start = points.front();
        plan->end = points.back();
        plan->witness = *seg.routeMesh;
        seg.prefixPlan = std::move(plan);
        break;
    }
}
// Only exchange owned detailed arrays after the engine has finalized an actual
// partial solution. Preserve its status, request, goal and normal retry lifecycle.
/**
 * @brief Publish an improved prefix only after rechecking task, position and solution ownership.
 *
 * @param p Captured request and actor context.
 * @param context Native navigation search context.
 * @param found Whether the native search succeeded.
 *
 * @note Leave the native result intact when the task changed, the actor moved away from the start or the
 *     prefix repeats a previous attempt.
 */
inline void finish(const Pending &p, void *context, bool found) noexcept
{
    Autonomy::ErrorScope preserve;
    auto &seg = g_segmentState;
    auto plan = std::exchange(seg.prefixPlan, {});
    auto why = [&]() -> const char * {
        if (found || !plan || seg.routeSmoothed || seg.serial != p.serial || seg.retryRequest != p.request ||
            !RetryPolicy::finish(plan->early, seg.attempt, seg.fullChain))
            return "native_changed";
        auto output = plan->output;
        auto fresh = uintptr_t(plan->scratch.data.data());
        auto ctx = uintptr_t(context);
        Location goal{};
        auto live = FindPending(p.request);
        if (live.serial != p.serial || live.actor != p.actor || !live.task.matches(p.task) ||
            !p.task.matches(CurrentTask(p)) || Ptr(ctx + AL::abi.OffsetSearchContextRequest) != p.request ||
            Ptr(ctx + AL::abi.OffsetSearchContextOutput) != output ||
            !Read(p.request + AL::abi.OffsetRequestGoal, goal) || !RequestIdentity::Same(goal, p.goal))
            return "identity";
        auto stamp = CaptureFeedbackMesh(plan->witness.portal);
        if (!stamp || *stamp != plan->witness.stamp)
            return "mesh";
        Detailed a{}, b{};
        uint8_t flag = 0;
        std::vector<Point> old;
        if (!Read(output + AL::abi.OffsetSolutionPartial, flag) || flag != 1 ||
            !Read(output + AL::abi.OffsetSolutionCount, a) || !Read(fresh + AL::abi.OffsetSolutionCount, b) ||
            !a.data || !b.data || a.data == b.data || a.size < 2 || a.size > a.capacity || a.capacity > 65536 ||
            b.size < 2 || b.size > b.capacity || b.capacity > 65536 || !ReadPartialPath(output, old) ||
            old.size() != a.size)
            return "ownership";
        Point actual{};
        if (!p.actor || !Read(p.actor + AL::abi.OffsetReferencePosition, actual) ||
            !(Distance(actual, plan->start) <= .85f))
            return "start_drift";
        float prior = 0;
        for (auto &pt : old)
            prior = std::max(prior, Distance(plan->start, pt));
        if (!improves(prior, Distance(plan->start, plan->end), Distance(plan->end, XYZ(goal))))
            return "native_progress";
        if (repeated(p, plan->start, plan->end, true))
            return "cycle";
        std::swap(*reinterpret_cast<Detailed *>(output + AL::abi.OffsetSolutionCount),
                  *reinterpret_cast<Detailed *>(fresh + AL::abi.OffsetSolutionCount));
        return "published";
    };
    try
    {
        const auto *publishResult = why();
#ifdef CREW_TRACE
        Flight::log(p.actorID, p.serial, "PROGRESSIVE_END", "early=%d reason=%s", int(plan && plan->early),
                    publishResult);
#else
        (void)publishResult;
#endif
    }
    catch (...)
    {
    }
}
} // namespace ProgressiveSmoothing
