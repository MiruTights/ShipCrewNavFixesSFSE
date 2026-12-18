#include "recovery/rescue-physics.h"
#include <cassert>
#include <cstdio>
/** @brief Check physical support and rejection of obstructed landing positions. */
int main()
{
    using namespace Rescue;
    Shape floor{{{-3, -3, 0}, {3, -3, 0}, {3, 3, 0}, {-3, 3, 0}}, 1, 1, 0, {-3, -3, 0}, {3, 3, 0}};
    Shape wall{{{0, -2, 0}, {0, 2, 0}, {0, 2, 3}, {0, -2, 3}}, 2, 1, 0, {0, -2, 0}, {0, 2, 3}};
    P p{-1, 0, 0}, q{1, 0, 0};
    assert(check({floor}, p, q).rank() == 0);
    auto a = check({floor, wall}, {-.2f, 0, 0}, p);
    assert(a.viable() && a.rank() == 1 && a.initial == 2 && !a.later);
    auto b = check({floor, wall}, p, q);
    assert(b.viable() && b.rank() == 2 && b.later == 2 && !b.initial);
    assert(!check({floor, wall}, p, {.15f, 0, 0}).viable());
    wall.boundsOnly = true;
    assert(check({floor, wall}, p, {.15f, 0, 0}).boundBlock == 2);
    floor.boundsOnly = true;
    assert(!check({floor}, p, q).viable());
    assert(parseRadius(L"1.75") == 1.75f && parseRadius(L"nan") == 2 && parseRadius(L"-1") == 2 &&
           parseRadius(L"3.1") == 2 && parseRadius(L"1m") == 2);
    for (int flags = 0; flags < 1024; flags++)
    {
        bool ok = eligible(!(flags & 1), flags & 2, !(flags & 4), !(flags & 8), flags & 16,
                           (flags & 32) ? 677 : 65535, (flags & 64) ? 1001 : 140, (flags & 128) ? .16f : .01f,
                           (flags & 256) ? 1.2f : 2.155648f, (flags & 512) ? 2.1f : 1.500298f);
        assert(ok == (flags == 0));
    }
    assert(eligible(true, false, true, true, 0, 65535, 62, 0, 11.990689f, 1.5143958f));
}
