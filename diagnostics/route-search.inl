// Included inside the plugin namespace only for ReleaseProbe. No additional engine hooks.
namespace RouteProbe
{
/**
 * @brief Link a diagnostic event to the same actor and request as the installed waypoints.
 * @param p Request binding captured by the existing navigation hook.
 * @param tag Pipeline stage.
 * @param format Payload format.
 * @param args Scalar payload values copied on the caller's thread.
 */
template <class... Args> void log(const Pending &p, const char *tag, const char *format, Args... args) noexcept
{
    if (!p.serial || !p.retry.ship)
        return;
    Autonomy::ErrorScope preserve;
    char payload[360]{};
    snprintf(payload, sizeof(payload), format, args...);
    ReleaseProbe::record("%s actor=%08X seq=%llu req=%llX %s", tag, p.actorID,
                         static_cast<unsigned long long>(p.serial), p.request, payload);
}

/** @brief Accumulate clearance outcomes without emitting an event per native arc. */
struct Clearance
{
    unsigned builds{}, calls{}, failed{}, retries{}, rescued{}, mask{};
    float radius{}, volume{};
};
thread_local Clearance *active = nullptr;

/**
 * @brief Read a bounded sample of actual exclusions. A failed lookup alone is not a rejection.
 * @param p Current request.
 * @param address Native rejection array.
 * @param before Initial size, or UINT32_MAX if unavailable.
 * @param stage Stage that updated the list.
 */
void edges(const Pending &p, const void *address, unsigned before, const char *stage) noexcept
{
    if (!address || !p.serial || !p.retry.ship)
        return;
    Autonomy::ErrorScope preserve;
    TrialInput::Array bad{};
    if (!Read(uintptr_t(address), bad) || !bad.data || bad.size > bad.capacity || bad.size > 16384)
        return;
    for (unsigned i = 0; i < bad.size && i < 24; ++i)
    {
        TrialInput::Key k{};
        if (!Read(bad.data + i * sizeof(k), k))
            break;
        log(p, "EXCLUDED", "stage=%s index=%u total=%u added=%d mesh=%llX face=%u side=%u", stage, i, bad.size,
            before == UINT32_MAX ? -1 : int(i >= before), k.mesh, unsigned(k.face), unsigned(k.side));
    }
}

/**
 * @brief Inspect the graph output without changing the native list or rerunning search.
 * @param p Current movement request.
 * @param start Requested start descriptor.
 * @param goal Requested end descriptor.
 * @param triangles Native face array returned by this call.
 * @param exclusions Native bad edges, distinct from temporary gates.
 * @param gates Temporary directed gates applied only for this trial.
 * @param before Number of exclusions before the graph call.
 * @param result Raw graph return value.
 * @param rejects Native filter failures observed during this call.
 */
void graph(const Pending &p, const void *start, const void *goal, const void *triangles, const void *exclusions,
           std::span<const TrialInput::Key> gates, unsigned before, bool result, unsigned rejects) noexcept
{
    if (!p.serial || !p.retry.ship)
        return;
    Autonomy::ErrorScope preserve;
    TrialInput::Array list{}, bad{};
    uint16_t from = UINT16_MAX, to = UINT16_MAX, first = UINT16_MAX, last = UINT16_MAX;
    if (start)
        Read(uintptr_t(start) + 0x20, from);
    if (goal)
        Read(uintptr_t(goal) + 0x20, to);
    const bool readable =
        triangles && Read(uintptr_t(triangles), list) && list.size <= list.capacity && list.size <= 16384;
    if (result && readable && list.size && list.data)
    {
        Read(list.data + 8, first);
        Read(list.data + 8 + (list.size - 1) * 0x20, last);
    }
    const bool known = exclusions && Read(uintptr_t(exclusions), bad) && bad.size <= bad.capacity;
    const bool width = (uintptr_t(TlsGetValue(g_cornerRadiusTls)) & kShipSegment) != 0;
    log(p, "ASTAR",
        "attempt=%u ok=%d requested=%u:%u count=%u actual=%u:%u bad=%u->%u gates=%zu rejects=%u tls=%d stock=%.3f "
        "cap=%.3f filter1=%.3f filter2=%.3f",
        unsigned(g_segmentState.attempt), int(result), unsigned(from), unsigned(to),
        readable ? list.size : UINT32_MAX, unsigned(first), unsigned(last), before, known ? bad.size : UINT32_MAX,
        gates.size(), rejects, int(width), g_segmentState.stockWidth, g_edgeWidthCap, g_requestFilterWidthCap,
        FilterWidth::cap2);
    for (auto &k : gates.first(std::min(gates.size(), size_t(12))))
        log(p, "GATE", "mesh=%llX face=%u side=%u", k.mesh, unsigned(k.face), unsigned(k.side));
    edges(p, exclusions, before, "graph");
}
} // namespace RouteProbe
