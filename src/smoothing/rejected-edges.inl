// Observe the request filter and the native exclusion list. A failed lookup is a candidate for exclusion,
// not evidence of a collision.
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
bool HookRequestFilter(const void *request, const void *edge)
{
    const auto original = reinterpret_cast<RequestFilterFn>(g_base + kRequestFilterSite.original);
    const bool native = original(request, edge);
    const bool accepted = native;
    if (auto *audit = Filter::active)
    {
        ++audit->calls;
        if (!native)
            ++audit->nativeRejects;
    }
    return accepted;
}
RejectedEdge SmoothKey(std::uintptr_t address)
{
    RejectedEdge key{};
    Read(address, key.mesh);
    Read(address + 8, key.triangle);
    Read(address + 0x10, key.side);
    return key;
}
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
template <AL::Location Site> int HookSmoothLookup(const void *list, const void *edge)
{
    const auto result = reinterpret_cast<int (*)(const void *, const void *)>(g_base + AL::at<71608>)(list, edge);
    if (result == -1 && g_smoothReasons && reinterpret_cast<std::uintptr_t>(list) == g_smoothReasons->list)
        RememberRejection(Site, edge);
    return result;
}
struct ForwardChecks
{
    unsigned failures = 0, mask = 0;

    unsigned rayFails{}, volumeFails{};
    uint16_t rayFace = 65535;
    uintptr_t callback{};
    unsigned volumeCalls = 0;
    float volumeRadius = 0;
};
thread_local ForwardChecks *g_forwardChecks = nullptr;
template <unsigned Bit> void CheckForward(bool passed)
{
    if (auto *checks = g_forwardChecks)
    {

        if (!passed)
        {
            ++checks->failures;
            checks->mask |= Bit;
        }
    }
}
