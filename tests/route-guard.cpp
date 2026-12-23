#include "routes/task-route.h"
#include <cassert>
#include <iostream>
using namespace RouteGuard;

/** @brief Verify decisions to retain or replace complete and partial routes. */
int main()
{
    // Only a known procedure transition can differ. Keep strict equality for all other users.
    TaskRoute::Key registered{1, 2, 3, 4, 5, 6, 7, 8, 9, true, {1, 2, 3}};
    auto candidate = registered;
    assert(registered.permitsRetention(candidate, false));
    candidate.procedure++;
    assert(!registered.matches(candidate));
    assert(!registered.permitsRetention(candidate, false));
    assert(registered.permitsRetention(candidate, true));
    for (auto field : {&TaskRoute::Key::actor, &TaskRoute::Key::package, &TaskRoute::Key::type})
    {
        auto changed = candidate;
        ++(changed.*field);
        assert(!registered.permitsRetention(changed, true));
    }
    for (auto field : {&TaskRoute::Key::form, &TaskRoute::Key::cell, &TaskRoute::Key::ship,
                       &TaskRoute::Key::packageId, &TaskRoute::Key::target})
    {
        auto changed = candidate;
        ++(changed.*field);
        assert(!registered.permitsRetention(changed, true));
    }
    auto switched = candidate;
    switched.once = false;
    assert(!registered.permitsRetention(switched, true));
    switched = candidate;
    switched.goal[2] -= 3.45f;
    assert(!registered.permitsRetention(switched, true));
    candidate.procedure = -1;
    assert(!registered.permitsRetention(candidate, true));
    assert(!registered.permitsRetention({}, true));
    // Cabot ascent, request 44, 01:57:02.179
    Point path[] = {{2.597421f, 12.966672f, -2.359475f}, {1.548414f, 13.957002f, -2.359475f},
                    {.686331f, 14.931604f, -2.359476f},  {.234613f, 15.958136f, -2.359476f},
                    {.330294f, 24.582949f, -2.196392f},  {.599134f, 25.456882f, -2.189366f},
                    {2.158164f, 26.095354f, -1.764199f}, {5.608494f, 27.410801f, 1.303608f},
                    {5.813278f, 27.601522f, 1.303608f},  {5.827182f, 27.881018f, 1.303608f},
                    {5.642338f, 28.091122f, 1.303608f},  {5.461442f, 28.170446f, 1.303608f},
                    {3.466193f, 28.180269f, 1.303608f},  {1.345064f, 28.000057f, 1.372762f},
                    {.281092f, 24.588545f, 1.303608f},   {.247969f, 22.536385f, 1.140524f},
                    {.240774f, 19.679598f, 1.188290f}};
    Point goal{.240774f, 19.679598f, 1.140525f}, cut{.415134f, 19.768473f, -2.309476f};
    Point actor{.209513f, 16.354055f, -2.304412f}, next{.285537f, 18.293411f, -2.359941f};
    Progress state{0, 10000};
    auto d = Check(path, actor, goal, goal, cut, state, 12273);
    std::cout << d.reason << " edge=" << d.edge << " offset=" << d.offset << " remaining=" << d.remaining
              << std::endl;
    assert(d.keep && d.edge == 3 && d.offset < .06f);
    assert(Check(path, next, goal, goal, cut, state, 13700).keep);
    assert(!Check(path, next, goal, cut, cut, state, 13701).keep);
    assert(!Check(path, next, goal, goal, goal, state, 13701).keep);
    assert(!Check(path, actor, goal, goal, cut, state, 13701).keep);
    assert(!Check(path, Point{2, 18, -2}, goal, goal, cut, state, 13701).keep);
    assert(!Check(path, next, goal, goal, cut, state, 16701).keep);
    assert(!Check(path, goal, goal, goal, cut, state, 17000).keep);
    assert(!Check(path, next, cut, cut, goal, state, 17000).keep);
    std::cout << "PASS" << std::endl;
}