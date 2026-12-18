// Track the checks for one candidate arc. Only repeat the clearance test when earlier checks passed.
#include "smoothing/boundary-check.h"
template <AL::Location Original, unsigned Bit>
bool HookForwardFive(void *a, const void *b, const void *c, void *d, const void *e)
{
    const bool ok = reinterpret_cast<bool (*)(void *, const void *, const void *, void *, const void *)>(
        g_base + Original)(a, b, c, d, e);
    CheckForward<Bit>(ok);
    return ok;
}
bool HookNavRay(void *from, void *target, void *output, void *parameters, void *auxiliary, float *cost)
{
    const bool ok = reinterpret_cast<bool (*)(void *, void *, void *, void *, void *, float *)>(
        g_base + AL::at<135705>)(from, target, output, parameters, auxiliary, cost);
    Smoothing::RayProbe(from, target, output, ok);
    return ok;
}
bool HookSegmentVolume(void *input, void *rules)
{
    const auto address = reinterpret_cast<std::uintptr_t>(input);
    float fullWidth = 0;
    Read(address + 0x2C, fullWidth);
    const bool result = reinterpret_cast<bool (*)(void *, void *)>(g_base + AL::at<135707>)(input, rules);
    if (g_forwardChecks)
    {
        ++g_forwardChecks->volumeCalls;
        if (!result)
            ++g_forwardChecks->volumeFails;
        g_forwardChecks->volumeRadius = fullWidth * .5F;
    }
    return result;
}
bool HookForwardGeometry(void *a, const void *b, const void *c, void *d, const void *e, const void *f, void *g,
                         bool h, bool i, void *j)
{
    using Fn = bool (*)(void *, const void *, const void *, void *, const void *, const void *, void *, bool, bool,
                        void *);
    const bool ok = reinterpret_cast<Fn>(g_base + AL::at<135702>)(a, b, c, d, e, f, g, h, i, j);
    CheckForward<2>(ok);
    return ok;
}
bool HookForwardFour(void *a, const void *b, const void *c, void *d)
{
    const auto original =
        reinterpret_cast<bool (*)(void *, const void *, const void *, void *)>(g_base + AL::at<135701>);
    const bool stock = original(a, b, c, d);
    bool ok = stock;
    auto *checks = g_forwardChecks;
    if (!stock && g_alignArcClearance && g_arcClearanceEligible && checks && !checks->failures &&
        checks->volumeCalls)
    {
        ArcClearance::Descriptor descriptor{};
        float cornerRadius = 0;
        if (Read(reinterpret_cast<std::uintptr_t>(a), descriptor) &&
            Read(reinterpret_cast<std::uintptr_t>(c) + 0xC, cornerRadius) && std::isfinite(cornerRadius) &&
            cornerRadius >= .15F)
        {
            if (auto edit = ArcClearance::Prepare(descriptor, checks->volumeRadius))
            {
                ok = original(edit->descriptor.data(), b, c, d);
            }
        }
    }
    CheckForward<4>(ok);
    return ok;
}
bool HookForwardCallback(void *a, const void *b, void *c)
{
    const auto table = *reinterpret_cast<const std::uintptr_t *>(a);
    const auto fn = *reinterpret_cast<const std::uintptr_t *>(table + 0x10);
    const bool ok = reinterpret_cast<bool (*)(void *, const void *, void *)>(fn)(a, b, c);
    if (!ok && g_forwardChecks)
        g_forwardChecks->callback = fn - g_base;
    CheckForward<8>(ok);
    return ok;
}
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
            struct RestoreTls
            {
                DWORD slot;
                void *previous;
                ~RestoreTls()
                {
                    const auto error = GetLastError();
                    TlsSetValue(slot, previous);
                    SetLastError(error);
                }
            };
            {
                RestoreTls restore{g_cornerRadiusTls, previous};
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
