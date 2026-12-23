// Observe the request filter and the native exclusion list. A failed lookup is a candidate for exclusion,
// not evidence of a collision.
/**
 * @brief Observe bad node reports during smoothing.
 *
 * @param logger Native logging receiver.
 * @param message Warning text supplied by the engine.
 */
void HookBadNodeWarning(void *logger, const char *message)
{
    if (g_segmentState.serial)
    {
        if (g_segmentState.attempt == 1)
            g_segmentState.nativeRetry = true;
    }
    const auto original = reinterpret_cast<PathWarningFn>(g_base + kBadNodeWarningSite.original);
    original(logger, message);
}

/**
 * @brief Evaluate a transition under the current request filter.
 *
 * @param request Native movement request address.
 * @param edge Native directed edge under evaluation.
 */
bool HookRequestFilter(const void *request, const void *edge)
{
    const auto original = reinterpret_cast<RequestFilterFn>(g_base + kRequestFilterSite.original);
    const bool native = original(request, edge);
    const bool accepted = native;
    if (auto *audit = Filter::active)
    {
        if (!native)
            ++audit->nativeRejects;
    }
    return accepted;
}

#ifdef CREW_TRACE
/**
 * @brief Resolve a native identifier for matching smoothing evidence.
 *
 * @param address Native address to convert into a smoothing key.
 */
RejectedEdge SmoothKey(std::uintptr_t address)
{
    RejectedEdge key{};
    Read(address, key.mesh);
    Read(address + AL::abi.OffsetGraphKeyFace, key.triangle);
    Read(address + AL::abi.OffsetGraphKeySide, key.side);
    return key;
}

/**
 * @brief Retain a rejected side and the check that rejected it.
 *
 * @param site Address identifying the rejection site.
 * @param edge Directed edge rejected at that site.
 */
void RememberRejection(std::uintptr_t site, const void *edge)
{
    auto *rejections = g_smoothReasons;
    if (!rejections)
        return;
    if (rejections->count >= rejections->candidates.size())
    {
        rejections->overflow = true;
        return;
    }
    auto key = SmoothKey(reinterpret_cast<std::uintptr_t>(edge));
    key.site = site;
    rejections->candidates[rejections->count++] = key;
}

/**
 * @brief Associate a native lookup with its current smoothing context.
 *
 * @param list Native collection being searched.
 * @param edge Transition key to look up.
 */
template <AL::Location Site> int HookSmoothLookup(const void *list, const void *edge)
{
    const auto result = reinterpret_cast<int (*)(const void *, const void *)>(g_base + AL::at<71608>)(list, edge);
    if (result == -1 && g_smoothReasons && reinterpret_cast<std::uintptr_t>(list) == g_smoothReasons->list)
        RememberRejection(Site, edge);
    return result;
}

#endif

/** @brief Evidence collected while checking forward traversal. */
struct ForwardChecks
{
    unsigned failures = 0, mask = 0;

    unsigned volumeCalls = 0;
    float volumeRadius = 0;
};
thread_local ForwardChecks *g_forwardChecks = nullptr;

/**
 * @brief Evaluate forward checks for the current transition.
 *
 * @param passed Success flag returned by the native forward test.
 */
template <unsigned Bit> void CheckForward(bool passed)
{
    if (auto *checks = g_forwardChecks)
    {

        if (!passed)
        {
            ++checks->failures;
            checks->mask |= Bit;
#ifdef CREW_PROBE
            if (RouteProbe::active)
                RouteProbe::active->mask |= Bit;
#endif
        }
    }
}
