#include "mesh/seam-weld.h"
#include <cassert>
using namespace SeamWeld;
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
}
