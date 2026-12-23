// Expanded input lives only during the probe. The detailed path is engine-owned,
// just like NativeSections::direct. Do not expose private vector storage to the caller.
namespace ExpandedSearch
{
/** @brief Proposed search result awaiting validation before publication. */
struct Prepared
{
    NativeSections::Scratch scratch;
    uintptr_t output{}, mesh{}, vertices{}, faces{};
    uint64_t serial{};
    unsigned attempt{}, before{}, extra{};
    Location start{}, goal{};
    std::array<TrialInput::Key, 8> rejected{};
    const void *triangles{};
    const void *bad{};

    /**
     * @brief Initialize storage for an expanded search result.
     *
     * @param initial Original solution address used to initialize scratch state.
     */
    explicit Prepared(uintptr_t initial) : scratch(initial), output(initial) {}
};

/**
 * @brief Explore alternatives when the local eligibility pass needs additional capacity.
 *
 * @param p Captured request and actor context.
 * @param ctx Native navigation search context.
 * @param from Native search start descriptor.
 * @param to Native search destination descriptor.
 * @param triangles Native graph face storage.
 * @param links Native graph transition storage.
 * @param bad Native list of rejected transitions.
 * @param before Rejection count before this attempt.
 * @param[in,out] nodes Working copy of the graph nodes.
 * @param[in,out] keys Working copy of the directed edge keys.
 * @param[out] reason Reason for the decision.
 */
inline bool expanded(const Pending &p, void *ctx, const void *from, const void *to, void *triangles, void *links,
                     const void *bad, unsigned before, std::vector<EdgeEligibility::Node> &nodes,
                     std::vector<TrialInput::Key> &keys, const char *&reason)
{
    using namespace NativeSections;
    auto &seg = g_segmentState;
    const auto output = Ptr(reinterpret_cast<uintptr_t>(ctx) + AL::abi.OffsetSearchContextOutput);
    auto mesh = nodes.front().mesh;
    unsigned existing = 0;
    float radius{};
    Location a{}, b{};
    reason = "scratch_scope";
    if (!EdgeEligibility::overflow || !directEnabled || !g_smooth || !output || seg.serial != p.serial ||
        !seg.attempt || !Read(output + AL::abi.OffsetSolutionCount, existing) || existing ||
        !Read(p.request + AL::abi.OffsetRequestRadius, radius) || !(radius >= .15f && radius <= .65f) ||
        !Read(reinterpret_cast<uintptr_t>(from), a) || !Read(reinterpret_cast<uintptr_t>(to), b) || !Valid(a) ||
        !Valid(b) || a.origin != UINT32_MAX || b.origin != UINT32_MAX ||
        !(RouteGuard::Distance(XYZ(a), XYZ(p.start)) <= .25f &&
          RouteGuard::Distance(XYZ(b), XYZ(p.goal)) <= .25f) ||
        !p.task.matches(CurrentTask(p)))
        return false;
    auto pending = std::make_shared<Prepared>(output);
    pending->serial = p.serial;
    pending->attempt = seg.attempt;
    pending->mesh = mesh;
    pending->vertices = Ptr(mesh + AL::abi.OffsetViewVertices);
    pending->faces = Ptr(mesh + AL::abi.OffsetViewFaces);
    pending->triangles = triangles;
    pending->bad = bad;
    pending->start = a;
    pending->goal = b;
    pending->before = before;
    auto &original = *static_cast<const TrialInput::Array *>(bad);
    pending->extra = original.size - before;
    if (!pending->extra || pending->extra > 8 || !pending->vertices || !pending->faces)
        return false;
    auto *list = reinterpret_cast<TrialInput::Key *>(original.data);
    std::copy_n(list + before, pending->extra, pending->rejected.begin());
    constexpr unsigned cap = 8192;
    std::vector<TrialInput::Key> failures(cap);
    std::copy_n(list, before, failures.begin());
    unsigned count = unsigned(nodes.size());
    keys.resize(cap);
    Array path{count, count, static_cast<TrialInput::Array *>(triangles)->arena,
               reinterpret_cast<uintptr_t>(nodes.data())};
    Array edges{count - 1, cap, static_cast<TrialInput::Array *>(links)->arena,
                reinterpret_cast<uintptr_t>(keys.data())};
    Array rejected{before, cap, original.arena, reinterpret_cast<uintptr_t>(failures.data())};

    /** @brief State confined to this expanded graph attempt. */
    struct Local
    {
        std::byte pad[0x38];
        uintptr_t request;
        void *out;
    } local{{}, p.request, pending->scratch.data.data()};
    SmoothReasons checks{.list = reinterpret_cast<uintptr_t>(&rejected)};
    reason = "scratch_smooth";
    {
        Scope scope(radius);
        g_smoothReasons = &checks;
        DirectRoute::Observe watch(nullptr);
        if (!g_smooth(&local, &a, &b, &rejected, &path, &edges, false) || rejected.size != before ||
            rejected.data != reinterpret_cast<uintptr_t>(failures.data()))
            return false;
    }
    std::vector<Point> points;
    auto addr = reinterpret_cast<uintptr_t>(local.out);
    reason = "scratch_output";
    if (!ReadRoute(addr, points) ||
        !(RouteGuard::Distance(points.front(), XYZ(a)) <= .25f &&
          RouteGuard::Distance(points.back(), XYZ(b)) <= .24f) ||
        original.size != before + pending->extra || Ptr(mesh + AL::abi.OffsetViewVertices) != pending->vertices ||
        Ptr(mesh + AL::abi.OffsetViewFaces) != pending->faces || FindPending(p.request).serial != p.serial ||
        !EdgeEligibility::mode1(p, ctx))
        return false;
    seg.preparedSearch = std::move(pending);
    static_cast<TrialInput::Array *>(const_cast<void *>(bad))->size = before;
    reason = "scratch_ready";
    return true;
}

/**
 * @brief Commit a prepared alternative only while its request and mesh remain valid.
 *
 * @param plan Prepared alternative awaiting publication.
 * @param p Captured request and actor context.
 * @param ctx Native navigation search context.
 * @param start Native search start descriptor.
 * @param goal Native search destination descriptor.
 * @param triangles Original triangle chain for comparison.
 * @param bad Native rejection list.
 * @param partial Whether the input corridor is incomplete.
 */
inline bool publish(const Prepared &plan, const Pending &p, void *ctx, const void *start, const void *goal,
                    const void *triangles, void *bad, bool partial) noexcept
{
    using namespace NativeSections;
    auto fresh = reinterpret_cast<uintptr_t>(plan.scratch.data.data());
    Detailed a{}, b{};
    Location from{}, to{};
    uint8_t flag = 1;
    auto &list = *static_cast<TrialInput::Array *>(bad);
    bool ok = !partial && plan.serial == p.serial && plan.attempt == g_segmentState.attempt &&
              plan.triangles == triangles && plan.bad == bad && list.size == plan.before &&
              g_segmentState.fullChain &&
              Ptr(reinterpret_cast<uintptr_t>(ctx) + AL::abi.OffsetSearchContextOutput) == plan.output &&
              Ptr(plan.mesh + AL::abi.OffsetViewVertices) == plan.vertices &&
              Ptr(plan.mesh + AL::abi.OffsetViewFaces) == plan.faces &&
              Read(reinterpret_cast<uintptr_t>(start), from) && Read(reinterpret_cast<uintptr_t>(goal), to) &&
              RequestIdentity::Same(from, plan.start) && RequestIdentity::Same(to, plan.goal) &&
              p.task.matches(CurrentTask(p)) && Read(plan.output + AL::abi.OffsetSolutionPartial, flag) && !flag &&
              Read(plan.output + AL::abi.OffsetSolutionCount, a) && Read(fresh + AL::abi.OffsetSolutionCount, b) &&
              !a.size && a.capacity <= 65536 && (!a.capacity || a.data) && b.size >= 2 && b.size <= b.capacity &&
              b.capacity <= 65536 && b.data && b.data != a.data;
    if (ok)
        std::swap(*reinterpret_cast<Detailed *>(plan.output + AL::abi.OffsetSolutionCount),
                  *reinterpret_cast<Detailed *>(fresh + AL::abi.OffsetSolutionCount));
    else if (plan.bad == bad && list.size == plan.before && list.data && list.capacity >= list.size + plan.extra)
    {
        std::copy_n(plan.rejected.begin(), plan.extra, reinterpret_cast<TrialInput::Key *>(list.data) + list.size);
        list.size += plan.extra;
    }
    return ok;
}
} // namespace ExpandedSearch
