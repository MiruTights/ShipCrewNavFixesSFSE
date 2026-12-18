// ReleaseProbe only. Every trial operates on copies and its result stays in this recorder.
namespace ArcProbe
{
/** @brief First failed subtest in the native inner/outer arc sweep. */
struct Sweep
{
    unsigned failed{};
    uint16_t face = UINT16_MAX;
};
thread_local Sweep *sweep{};
inline bool ready = false;

/**
 * @brief Forward a radial projection and retain only its outcome.
 * @tparam Step Projection ordinal within the native sweep.
 * @param input Native segment with source mesh and endpoints.
 * @param mode Unmodified native mode register.
 * @param rules Native projection settings.
 * @param output Native projected point.
 */
template <unsigned Step> bool project(void *input, uintptr_t mode, void *rules, void *output)
{
    using Fn = bool (*)(void *, uintptr_t, void *, void *);
    const bool ok = reinterpret_cast<Fn>(g_base + AL::at<135708>)(input, mode, rules, output);
    if (sweep)
    {
        Autonomy::ErrorScope save;
        if (!ok)
            sweep->failed = Step;
        else if (output)
            Read(uintptr_t(output) + 8, sweep->face);
    }
    return ok;
}

/**
 * @brief Observe a native curve traversal without modifying the output or return value.
 * @tparam Step Traversal ordinal within the native sweep.
 * @param context Native descriptor holder.
 * @param origin Projected start location.
 * @param circle Native circle geometry.
 * @param directions Native angular bounds.
 * @param output Native terminal location.
 */
template <unsigned Step> bool traverse(void *context, void *origin, void *circle, void *directions, void *output)
{
    using Fn = bool (*)(void *, void *, void *, void *, void *);
    const bool ok = reinterpret_cast<Fn>(g_base + AL::at<135709>)(context, origin, circle, directions, output);
    if (sweep)
    {
        Autonomy::ErrorScope save;
        if (!ok)
            sweep->failed = Step;
        else if (output)
            Read(uintptr_t(output) + 8, sweep->face);
    }
    return ok;
}

/** @brief Owned summary of a single forward evaluation. */
struct Evaluation
{
    Sweep stock{}, aligned{};
    bool retried{}, failed{};
    float original{}, radius{};
    Smoothing::Point center{}, start{}, end{};
    uintptr_t mesh{};
    uint16_t face = UINT16_MAX;
    int trials[3]{-1, -1, -1};
};
thread_local Evaluation *current{};

/** @brief Per-smoothing invocation budget shared by the native attempt and its detours. */
struct Batch
{
    const Pending *request;
    unsigned seen{}, sampled{}, trial{};
};
thread_local Batch *active{};

/**
 * @brief Run three smaller radii on private native descriptors after an unresolved clearance failure.
 * @param a Original descriptor including the stock clearance.
 * @param b Position on the mesh before the turn.
 * @param c Center and radius of the corner circle.
 * @param d Start/end unit vectors and winding.
 * @param fn Original sweep implementation. Never use its trial score for navigation.
 */
template <class Fn> void sample(void *a, const void *b, const void *c, void *d, Fn fn) noexcept
{
    if (!current || !active)
        return;
    Autonomy::ErrorScope save;
    auto &e = *current;
    e.failed = true;
    alignas(16) ArcClearance::Descriptor desc{};
    alignas(16) std::array<std::byte, 0x28> point{};
    alignas(16) std::array<float, 4> circle{};
    alignas(16) std::array<float, 5> dir{};
    if (!Read(uintptr_t(a), desc) || !Read(uintptr_t(b), point) || !Read(uintptr_t(c), circle) ||
        !Read(uintptr_t(d), dir))
        return;
    memcpy(&e.original, desc.data() + 0x28, 4);
    memcpy(&e.mesh, point.data(), 8);
    memcpy(&e.face, point.data() + 8, 2);
    e.radius = circle[3];
    e.center = {circle[0], circle[1], circle[2]};
    e.start = {circle[0] + dir[0] * e.radius, circle[1] + dir[1] * e.radius, circle[2]};
    e.end = {circle[0] + dir[2] * e.radius, circle[1] + dir[3] * e.radius, circle[2]};
    if (!ready || !e.mesh || e.face == UINT16_MAX || !(e.original >= .15f && e.original <= .65f) ||
        !(e.radius >= .15f && e.radius <= .65f) || active->sampled >= 48)
        return;
    ++active->sampled;
    constexpr float radii[] = {.35f, .32f, .30f};
    for (unsigned i = 0; i < 3; ++i)
    {
        if (radii[i] >= e.original)
            continue;
        alignas(16) auto copy = desc;
        alignas(16) auto loc = point;
        alignas(16) auto shape = circle;
        alignas(16) auto bounds = dir;
        memcpy(copy.data() + 0x28, &radii[i], 4);
        Sweep probe{};
        auto *prev = std::exchange(sweep, &probe);
        const bool passed = fn(copy.data(), loc.data(), shape.data(), bounds.data());
        sweep = prev;
        e.trials[i] = passed ? 0 : (probe.failed ? int(probe.failed) : 5);
    }
}

/**
 * @brief Correlate inner failures with the final score, including successful native fallback.
 * @param e Evaluation captured on this thread.
 * @param state Native graph node with predecessor and target constraints.
 * @param score Final score from the unmodified native evaluator.
 * @param mask Failed native check groups for this node.
 */
void finish(const Evaluation &e, const void *state, float score, unsigned mask) noexcept
{
    if (!active || !mask || (!e.failed && std::isfinite(score) && score >= 0))
        return;
    Autonomy::ErrorScope save;
    auto &batch = *active;
    const auto id = ++batch.seen;
    if (id > 64 && !e.failed)
        return;
    const auto s = Smoothing::ReadState(uintptr_t(state));
    const auto &p = *batch.request;
    RouteProbe::log(p, "ARC", "attempt=%u trial=%u id=%u rejected=%d mask=%X src=%u dst=%u four=%d",
                    unsigned(g_segmentState.attempt), batch.trial, id, int(!std::isfinite(score) || score < 0),
                    mask, s.sourceIndex, s.index, int(e.failed));
    if (!e.failed)
    {
        // Shape centers identify the constraints, not tangent endpoints.
        for (unsigned i = 0; i < 2; ++i)
        {
            auto address = i ? s.target : s.source;
            Smoothing::Point pos{};
            unsigned type{};
            uint16_t face = UINT16_MAX;
            if (!address || !Read(address, type) || !Smoothing::Read(address + 4, pos))
                continue;
            if (type <= 3 || type == 6 || type == 14)
                Read(address + 0x20, face);
            RouteProbe::log(
                p, "CONSTRAINT", "attempt=%u trial=%u id=%u side=%u type=%u face=%u center=%.4f,%.4f,%.4f",
                unsigned(g_segmentState.attempt), batch.trial, id, i, type, unsigned(face), pos.x, pos.y, pos.z);
        }
        return;
    }
    RouteProbe::log(
        p, "SWEEP",
        "attempt=%u trial=%u id=%u mesh=%llX face=%u projected=%u center=%.4f,%.4f,%.4f "
        "from=%.4f,%.4f,%.4f to=%.4f,%.4f,%.4f radius=%.4f stock=%.4f fail=%u aligned=%d r35=%d r32=%d r30=%d",
        unsigned(g_segmentState.attempt), batch.trial, id, e.mesh, unsigned(e.face),
        unsigned(e.retried ? e.aligned.face : e.stock.face), e.center.x, e.center.y, e.center.z, e.start.x,
        e.start.y, e.start.z, e.end.x, e.end.y, e.end.z, e.radius, e.original, e.stock.failed,
        e.retried ? int(e.aligned.failed) : -1, e.trials[0], e.trials[1], e.trials[2]);
}
} // namespace ArcProbe
