#include "recovery/embedded-policy.h"
#include <cassert>
#include <cstdio>

/** @brief Test replay geometry, repeated evidence, island classification and landing limits. */
int main()
{
    using namespace Embedded;
    P pos{-1.401f, 22.454f, 1.141f}, target{-1.129f, 21.729f, 1.173f};
    Shape wall{{{-1.708f, 21.494f, 1.141f},
                {-1.708f, 22.533f, 1.141f},
                {-1.708f, 22.533f, 3.641f},
                {-1.708f, 21.494f, 3.641f}},
               0x1000ec1,
               1,
               0,
               {-1.708f, 21.494f, 1.141f},
               {-1.708f, 22.533f, 3.641f}};
    // Replay Andreja's bound destination. Both retained pointers and the packed suffix are engine-owned.
    assert(binding(2908, 42, 42, 30000, 28118));
    assert(!binding(2908, 0, 42, 30000, 28118));
    assert(!binding(2908, 41, 42, 30000, 28118));
    assert(!binding(2908, 42, 42, 30000, 30000));
    assert(!binding(30000, 42, 42, 30000, 28118));
    assert(binding(UINT16_MAX, 0, 42, 30000, 28118));
    assert(!binding(UINT16_MAX, 41, 42, 30000, 28118));
    std::array<unsigned char, 48> blob{};
    blob.fill(0xab);
    auto expected = blob;
    uint16_t triangle = 28118;
    std::memcpy(expected.data(), &target, 12);
    std::memcpy(expected.data() + 32, &triangle, 2);
    writeTarget(blob.data(), target, true, triangle);
    assert(blob == expected);
    blob.fill(0xab);
    expected[32] = expected[33] = 0xab;
    writeTarget(blob.data(), target, false, triangle);
    assert(blob == expected);
    puts("PASS bound landing: mesh identity, bounds, retained references, packed location");
    assert(deep(wall, pos));
    assert(!deep(wall, target));
    assert(!deep(wall, pos + P{.055f, 0, 0}));
    wall.boundsOnly = true;
    assert(!deep(wall, pos));
    wall.boundsOnly = false;
    for (auto layer : {2u, 4u, 8u, 10u, 22u, 26u, 27u, 35u})
    {
        wall.layer = layer;
        assert(!deep(wall, pos));
    }
    Sample a{1, 2, 3, 4, 5, 6, 3, wall.body, 0, 10000, pos};
    auto b = a;
    b.failures = 4;
    b.tick += 10870;
    b.pos = {-1.398f, 22.456f, 1.141f};
    assert(repeated(a, b));
    assert(!repeated(a, a));
    assert(!repeated({}, b));
    for (int i = 0; i < 10; i++)
    {
        auto wrong = b;
        switch (i)
        {
        case 0:
            wrong.agent++;
            break;
        case 1:
            wrong.actor++;
            break;
        case 2:
            wrong.cell++;
            break;
        case 3:
            wrong.mesh++;
            break;
        case 4:
            wrong.body++;
            break;
        case 5:
            wrong.tick += 30001;
            break;
        case 6:
            wrong.tick = a.tick + 200;
            break;
        case 7:
            wrong.pos.x += .2f;
            break;
        case 8:
            wrong.ship++;
            break;
        case 9:
            wrong.failures = 1;
            break;
        }
        assert(!repeated(a, wrong));
    }
    assert(nearby(pos, target, 2.f));
    assert(!nearby(pos, target, .5f));
    assert(!nearby(pos, pos + P{0, 0, .6f}, 2.f));
    a.body = b.body = 0;
    assert(!repeated(a, b));
    a.island = b.island = 2;
    assert(repeated(a, b));
    Map m{};
    m.v = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    T f{};
    f.vertices[0] = 0;
    f.vertices[1] = 1;
    f.vertices[2] = 2;
    m.t = {f};
    m.raw.main = 1;
    m.raw.label = {2};
    assert(islandAt(m, {.1f, .1f, 0}) == 2);
    assert(!islandAt(m, {2, 2, 0}));
    m.t.push_back(f);
    m.raw.label.push_back(1);
    assert(!islandAt(m, {.1f, .1f, 0}));
    puts("PASS embedded recovery: static depth, paired failures, island overlap, local radius");
}