#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <vector>
namespace FrontierStream
{
// Keep one root descriptor and only traversable arcs. This buffer is independent
// of state/ray tracing and is local to one synchronous native graph run.
inline bool tightEnd(double gap, float radius, bool dynamic)
{
    const double clearance =
        dynamic && std::isfinite(radius) && radius >= .15f && radius <= .65f ? std::max(.25, double(radius)) : .25;
    return std::isfinite(gap) && gap >= 0 && gap < clearance;
}
struct Arc
{
    std::uintptr_t source{}, target{};
    unsigned sourceIndex{}, index{};
    float result{};
};
struct Collector
{
    bool enabled{}, failed{};
    unsigned evaluated{};
    std::vector<Arc> states;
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
    template <class Session, class Reach> void resolve(const Session &s, Reach &reach) const noexcept
    {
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
struct Anchor
{
    std::vector<unsigned> path;
    unsigned high = UINT32_MAX;
    unsigned progress = 0;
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
    void save(const std::vector<unsigned> &original, const std::vector<unsigned> &chain, unsigned h)
    {
        path = chain;
        high = h;
        progress = measure(original, chain, h);
    }
    bool regressed(const std::vector<unsigned> &original, const std::vector<unsigned> &chain, unsigned h) const
    {
        return !path.empty() && h < chain.size() && measure(original, chain, h) < progress;
    }
};
} // namespace FrontierStream
