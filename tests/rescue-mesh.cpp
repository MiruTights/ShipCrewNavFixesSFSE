#include "recovery/rescue-physics.h"
#include <cassert>
#include <cstdio>
/** @brief Check recovery component selection and nearby landing candidates. */
int main()
{
    using namespace Rescue;
    constexpr auto b = UINT16_MAX;
    V v[] = {{0, 0, 0}, {3, 0, 0}, {0, 3, 0}, {-.6f, 1, 0}, {-.1f, 1, 0}, {-.6f, 1.5f, 0}, {-.1f, 1.5f, 0}};
    T t[] = {{{0, 1, 2}, {b, b, b}}, {{3, 4, 5}, {b, 2, b}}, {{5, 4, 6}, {1, b, b}}};
    bool reuse = false;
    auto m = analyze(1, v, t, .2f, reuse);
    assert(!reuse && m->raw.parts.size() == 3 && m->raw.parts[m->raw.main].count == 1);
    assert(analyze(1, v, t, .2f, reuse) == m && reuse);

    auto a = candidates(*m, {-.3f, 1.2f, 1.18f});
    assert(!a.choices.empty() && a.choices.front().face == 0);
    assert(candidates(*m, {-.3f, 1.2f, 1.51f}).choices.empty());
    assert(candidates(*m, {-2.1f, 1.2f, 0}).choices.empty());
    t[2].neighbors[0] = b;
    assert(analyze(1, v, t, .2f, reuse)->raw.parts.size() == 4 && !reuse);
    v[1].z = 3;
    assert(!candidates(*analyze(1, v, t, .2f, reuse), {.5f, 1, .7f}).choices.empty());
    Shape floor{{{-3, -3, 0}, {3, -3, 0}, {3, 3, 0}, {-3, 3, 0}}, 1, 1, 0, {-3, -3, 0}, {3, 3, 0}};
    Shape wall{{{0, -2, 0}, {0, 2, 0}, {0, 2, 3}, {0, -2, 3}}, 2, 1, 0, {0, -2, 0}, {0, 2, 3}};
    P p{-1, 0, 0}, q{1, 0, 0};
    assert(check({floor}, p, q).pass());
    assert(!check({}, p, q).pass());
    auto c = check({floor, wall}, p, q);
    assert(c.support == 31 && c.wall == 2 && !c.block && !c.pass());
    assert(check({floor, wall}, p, {.2f, 0, 0}).block == 2);
    V narrow[] = {{0, 0, 0}, {.1f, 0, 0}, {0, 3, 0}, {0, -3, 0}, {4, 4, 0}, {5, 4, 0}, {4, 4.4f, 0}};
    T corridor[] = {{{0, 1, 2}, {1, b, b}}, {{1, 0, 3}, {0, b, b}}, {{4, 5, 6}, {b, b, b}}};
    auto z = analyze(3, narrow, corridor, .2f, reuse);
    assert(z->raw.parts.size() == 3 && z->normal.parts.size() == 4 && z->adaptive.parts.size() == 3);
    assert(z->normal.main != z->normal.label[2] && z->adaptive.label[0] == z->adaptive.label[1]);
}
