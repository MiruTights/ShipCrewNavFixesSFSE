#include "mesh/seam-weld.h"
#include <cassert>
using namespace SeamWeld;

/** @brief Verify seam subdivision and reciprocal adjacency on synthetic meshes. */
int main()
{

    // A genuine gap, height mismatch or cut face must never be bridged.
    const auto synthetic = [](float bend, float height, unsigned flags, double limit) {
        std::vector<Vertex> v{{0, 0, 0, 0}, {2, 0, 0, 0}, {1, 2, 0, 0}, {1, bend, height, 0}, {1, -2, height, 0}};
        std::vector<Triangle> t{{{0, 1, 2}, {65535, 65535, 65535}, 0, 0, 0},
                                {{3, 0, 4}, {65535, 65535, 2}, 0, flags, 0},
                                {{1, 3, 4}, {65535, 1, 65535}, 0, flags, 0}};
        return Build(v, t, limit);
    };
    assert(synthetic(.03F, 0, 0, .05).joins.size() == 1);
    assert(synthetic(-.03F, 0, 0, .05).joins.empty());
    assert(synthetic(.03F, .02F, 0, .05).joins.empty());
    assert(synthetic(.03F, 0, 0x20, .05).joins.empty());
    assert(synthetic(.03F, 0, 0, .01).joins.empty());
    assert(synthetic(.06F, 0, 0, .05).joins.empty());

    // Two slanted edges with separate opposite vertices and one intervening face.
    // The generated neighbor on the right must retain both its data and its backlink.
    constexpr std::uint16_t none = 65535;
    std::vector<Vertex> v{{0, 0, 0, 0}, {2, 0, 0, 0}, {1, 2, .05F, 0}, {1, .029F, 0, 0},
                          {0, -1, 0, 0}, {2, -1, 0, 0}, {3, 2, 0, 0}, {-1, 2, 0, 0}};
    std::vector<Triangle> t{
        {{0, 1, 2}, {none, 4, 5}, 1.8F, 0, 7},
        {{3, 0, 4}, {none, none, 2}, 1.8F, 0, 0},
        {{4, 5, 3}, {none, 3, 1}, 1.8F, 0, 0},
        {{1, 3, 5}, {none, 2, none}, 1.8F, 0, 0},
        {{2, 1, 6}, {0, none, none}, 1.8F, 0x2000, 27},
        {{0, 2, 7}, {0, none, none}, 1.8F, 0, 0}};
    auto result = Build(v, t, .05);
    const auto &faces = result.triangles;
    assert(result.joins.size() == 1 && faces.size() == 7);
    assert(faces[0].neighbors[0] == 3 && faces[3].neighbors[0] == 0);
    assert(faces[6].neighbors[0] == 1 && faces[1].neighbors[0] == 6);
    assert(faces[0].neighbors[2] == 6 && faces[6].neighbors[1] == 0);
    assert(faces[5].neighbors[0] == 6 && faces[6].neighbors[2] == 5);
    assert(faces[4].neighbors == t[4].neighbors && faces[4].extra == 27 && faces[4].flags == 0x2000);
    assert(Build(v, faces, .05).joins.empty());
    assert(Build(v, t, 0).joins.empty() && Build(v, t, .02).joins.empty());
    auto broken = t;
    broken[2].neighbors[2] = none;
    assert(Build(v, broken, .05).joins.empty());
    broken = t;
    broken[2].flags = 0x20;
    assert(Build(v, broken, .05).joins.empty());
    broken = t;
    broken[5].flags = 0x2000;
    assert(Build(v, broken, .05).joins.empty());
    v[3].y = -.029F;
    assert(Build(v, t, .05).joins.empty());
    v[3].y = .029F;
    v[5].z = .015F;
    assert(Build(v, t, .05).joins.empty());
}
