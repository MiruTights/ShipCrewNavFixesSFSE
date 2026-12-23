// Track the checks for one candidate arc. Only repeat the clearance test when earlier checks passed.
#include "smoothing/boundary-check.h"
/**
 * @brief Forward the five-argument clearance test with the current navigation context.
 *
 * @param a Native argument 1 forwarded to the five-argument check.
 * @param b Read-only native argument 2 forwarded unchanged.
 * @param c Read-only native argument 3 forwarded unchanged.
 * @param d Native argument 4 passed by address.
 * @param e Read-only native argument 5 forwarded unchanged.
 */
template <AL::Location Original, unsigned Bit>
bool HookForwardFive(void *a, const void *b, const void *c, void *d, const void *e)
{
    const bool ok = reinterpret_cast<bool (*)(void *, const void *, const void *, void *, const void *)>(
        g_base + Original)(a, b, c, d, e);
    CheckForward<Bit>(ok);
    return ok;
}

/**
 * @brief Observe a navigation ray and retain evidence about failed traversal.
 *
 * @param from Ray origin descriptor.
 * @param target Ray destination descriptor.
 * @param output Native ray result storage.
 * @param parameters Engine ray query parameters.
 * @param auxiliary Additional native query context.
 * @param cost Pointer to the native traversal cost.
 */
bool HookNavRay(void *from, void *target, void *output, void *parameters, void *auxiliary, float *cost)
{
    const bool ok = reinterpret_cast<bool (*)(void *, void *, void *, void *, void *, float *)>(
        g_base + AL::at<135705>)(from, target, output, parameters, auxiliary, cost);
    Smoothing::RayProbe(from, target, output, ok);
    return ok;
}

/**
 * @brief Run the native volume check for a candidate segment.
 *
 * @param input Native segment volume descriptor.
 * @param rules Engine rules for validating the swept volume.
 */
bool HookSegmentVolume(void *input, void *rules)
{
    const auto address = reinterpret_cast<std::uintptr_t>(input);
    float fullWidth = 0;
    Read(address + AL::abi.OffsetWidthInputWidth, fullWidth);
    const bool result = reinterpret_cast<bool (*)(void *, void *)>(g_base + AL::at<135707>)(input, rules);
    if (g_forwardChecks)
    {
        ++g_forwardChecks->volumeCalls;
        g_forwardChecks->volumeRadius = fullWidth * .5F;
    }
    return result;
}

/**
 * @brief Apply the active clearance policy to a geometry check.
 *
 * @param a Native geometry argument 1 passed by address.
 * @param b Read-only geometry argument 2.
 * @param c Read-only geometry argument 3.
 * @param d Native geometry argument 4 passed by address.
 * @param e Read-only geometry argument 5.
 * @param f Read-only geometry argument 6.
 * @param g Native geometry argument 7 passed by address.
 * @param h First engine geometry flag.
 * @param i Second engine geometry flag.
 * @param j Final native geometry argument forwarded unchanged.
 */
bool HookForwardGeometry(void *a, const void *b, const void *c, void *d, const void *e, const void *f, void *g,
                         bool h, bool i, void *j)
{
    /** @brief Signature of the native forward geometry test. */
    using Fn = bool (*)(void *, const void *, const void *, void *, const void *, const void *, void *, bool, bool,
                        void *);
    const bool ok = reinterpret_cast<Fn>(g_base + AL::at<135702>)(a, b, c, d, e, f, g, h, i, j);
    CheckForward<2>(ok);
    return ok;
}

/**
 * @brief Forward the four-argument clearance test.
 *
 * @param a Arc descriptor copied for a possible radius-adjusted retry.
 * @param b Read-only second input shared by both calls.
 * @param c Read-only third input shared by both calls.
 * @param d Native fourth argument reused for the retry.
 */
bool HookForwardFour(void *a, const void *b, const void *c, void *d)
{
    const auto original =
        reinterpret_cast<bool (*)(void *, const void *, const void *, void *)>(g_base + AL::at<135701>);
#ifdef CREW_PROBE
    const auto previousSweep =
        std::exchange(ArcProbe::sweep, ArcProbe::current ? &ArcProbe::current->stock : nullptr);
#endif
    const bool stock = original(a, b, c, d);
    bool ok = stock;
    auto *checks = g_forwardChecks;
    if (!stock && g_alignArcClearance && g_arcClearanceEligible && checks && !checks->failures &&
        checks->volumeCalls)
    {
        ArcClearance::Descriptor descriptor{};
        float cornerRadius = 0;
        if (Read(reinterpret_cast<std::uintptr_t>(a), descriptor) &&
            Read(reinterpret_cast<std::uintptr_t>(c) + AL::abi.OffsetArcInputsCornerRadius, cornerRadius) &&
            std::isfinite(cornerRadius) && cornerRadius >= .15F)
        {
            if (auto edit = ArcClearance::Prepare(descriptor, checks->volumeRadius))
            {
#ifdef CREW_PROBE
                if (ArcProbe::current)
                {
                    ArcProbe::current->retried = true;
                    ArcProbe::sweep = &ArcProbe::current->aligned;
                }
#endif
                ok = original(edit->descriptor.data(), b, c, d);
#ifdef CREW_PROBE
                if (RouteProbe::active)
                    ++RouteProbe::active->retries;
#endif
            }
        }
    }
    CheckForward<4>(ok);
#ifdef CREW_PROBE
    ArcProbe::sweep = previousSweep;
    if (!ok)
        ArcProbe::sample(a, b, c, d, original);
#endif
#ifdef CREW_PROBE
    if (auto *stats = RouteProbe::active)
    {
        ++stats->calls;
        stats->failed += !stock;
        stats->rescued += !stock && ok;
        if (checks)
            stats->volume = checks->volumeRadius;
    }
#endif
    return ok;
}

/**
 * @brief Route a native forward callback through the active clearance context.
 *
 * @param a Native receiver supplying the callback table.
 * @param b Read-only callback input.
 * @param c Third argument forwarded to the selected virtual method.
 */
bool HookForwardCallback(void *a, const void *b, void *c)
{
    const auto table = *reinterpret_cast<const std::uintptr_t *>(a);
    const auto fn = *reinterpret_cast<const std::uintptr_t *>(table + AL::abi.VtableSlotArcVtableCall);
    const bool ok = reinterpret_cast<bool (*)(void *, const void *, void *)>(fn)(a, b, c);
    CheckForward<8>(ok);
    return ok;
}

/**
 * @brief Align corner shape construction with the effective path radius.
 *
 * @param builder Native smoothing graph builder.
 */
void HookCornerShapeBuild(void *builder)
{
    if (g_cornerRadiusAtSource)
    {
        const bool eligible = g_cornerRadiusStock >= .15F && g_cornerRadiusStock <= .65F;
        const float radius =
            eligible ? std::min(g_cornerRadiusStock,
                                std::max(g_cornerRadiusStock - .01F, std::min(g_cornerRadiusStock, .01F)) +
                                    g_cornerRadiusMargin)
                     : 0;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &radius, sizeof(bits));
        const auto savedError = GetLastError();
        const auto previous = TlsGetValue(g_cornerRadiusTls);
        if (TlsSetValue(g_cornerRadiusTls,
                        reinterpret_cast<void *>((reinterpret_cast<std::uintptr_t>(previous) & kShipSegment) |
                                                 std::uintptr_t(bits))))
        {
            /** @brief Lifetime guard for thread-local clearance overrides. */
            struct RestoreTls
            {
                DWORD slot;
                void *previous;

                /** @brief Restore the previous clearance state after shape construction. */
                ~RestoreTls()
                {
                    const auto error = GetLastError();
                    TlsSetValue(slot, previous);
                    SetLastError(error);
                }
            };
            {
                RestoreTls restore{g_cornerRadiusTls, previous};
#ifdef CREW_PROBE
                if (auto *stats = RouteProbe::active)
                {
                    ++stats->builds;
                    stats->radius = radius;
                }
#endif
                SetLastError(savedError);
                reinterpret_cast<void (*)(void *)>(g_base + AL::at<134291>)(builder);
            }
            Smoothing::Shapes(builder);
            return;
        }
        SetLastError(savedError);
    }
    reinterpret_cast<void (*)(void *)>(g_base + AL::at<134291>)(builder);
    Smoothing::Shapes(builder);
}
