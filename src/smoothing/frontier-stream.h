#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <vector>
namespace FrontierStream
{
// Keep one root descriptor and only traversable arcs. This buffer is independent
// of state/ray tracing and is local to one synchronous native graph run.
/**
 * @brief Check whether the remaining gap is constrained by endpoint clearance.
 *
 * @param gap Measured gap at the endpoint.
 * @param radius Actor radius in meters.
 * @param dynamic Whether the dynamic clearance rule applies.
 */
inline bool tightEnd(double gap, float radius, bool dynamic)
{
    const double clearance =
        dynamic && std::isfinite(radius) && radius >= .15f && radius <= .65f ? std::max(.25, double(radius)) : .25;
    return std::isfinite(gap) && gap >= 0 && gap < clearance;
}

/** @brief Directed smoothing connection retained for frontier analysis. */
struct Arc
{
    std::uintptr_t source{}, target{};
    unsigned sourceIndex{}, index{};
    float result{};
};

/** @brief Collect reachable arcs during one smoothing run. */
struct Collector
{
    bool enabled{}, failed{};
    unsigned evaluated{};
    std::vector<Arc> states;

    /**
     * @brief Record the outcome of a node evaluation.
     *
     * @param result Native evaluation score.
     * @param root Whether this is the root graph state.
     * @param read Callback for reading native memory.
     */
    template <class Read> void finish(float result, bool root, Read read) noexcept
    {
        if (!enabled || failed)
            return;
        ++evaluated;
        if (!root && !(std::isfinite(result) && result >= 0))
            return;
        try
        {
            auto x = read();
            if (!x.source || (!x.target && result >= 0))
            {
                failed = true;
                return;
            }
            states.push_back({x.source, x.target, x.sourceIndex, x.index, result});
        }
        catch (...)
        {
            failed = true;
        }
    }

    /**
     * @brief Resolve collected connections into corridor progress.
     *
     * @param s Smoothing session used to resolve shape identities.
     * @param[in,out] reach Destination for the reachable boundary.
     */
    template <class Session, class Reach> void resolve(const Session &s, Reach &reach) const noexcept
    {
        /** @brief Read-only view over the collected arc states. */
        struct View
        {
            const std::vector<Arc> &states;
            decltype(s.shapes) const &shapes;
            bool truncated;
        };
        reach.capture(View{states, s.shapes, failed || s.shapes.empty()});
    }
};
// Compare the same portion of the *original* strip before and after a splice.
// A longer detour alone must not be counted as progress.
/** @brief Reference path and progress for comparing subsequent attempts. */
struct Anchor
{
    std::vector<unsigned> path;
    unsigned high = UINT32_MAX;
    unsigned progress = 0;

    /**
     * @brief Measure how far the trial advanced along the original route.
     *
     * @param original Original reference corridor.
     * @param chain Chain evaluated by the current attempt.
     * @param h Furthest reached index in that chain.
     */
    static unsigned measure(const std::vector<unsigned> &original, const std::vector<unsigned> &chain, unsigned h)
    {
        if (h >= chain.size())
            return 0;
        for (unsigned i = h + 1; i > 0; --i)
        {
            auto it = std::find(original.begin(), original.end(), chain[i - 1]);
            if (it != original.end())
                return unsigned(it - original.begin()) + 1;
        }
        return 0;
    }

    /**
     * @brief Retain a reference point for the next comparison.
     *
     * @param original Original reference corridor.
     * @param chain Chain evaluated by the current attempt.
     * @param h Furthest reached index in that chain.
     */
    void save(const std::vector<unsigned> &original, const std::vector<unsigned> &chain, unsigned h)
    {
        path = chain;
        high = h;
        progress = measure(original, chain, h);
    }

    /**
     * @brief Check whether the new attempt lost previously verified progress.
     *
     * @param original Original reference corridor.
     * @param chain Chain evaluated by the current attempt.
     * @param h Furthest reached index in that chain.
     */
    bool regressed(const std::vector<unsigned> &original, const std::vector<unsigned> &chain, unsigned h) const
    {
        return !path.empty() && h < chain.size() && measure(original, chain, h) < progress;
    }
};
} // namespace FrontierStream
