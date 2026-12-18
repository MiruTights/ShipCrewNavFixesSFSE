#include "smoothing/corridor-memory.h"
#include <cassert>
#include <iostream>
/** @brief Check route protection against changes to the navigation mesh. */
int main()
{
    unsigned char mesh[512]{}, info[256]{};
    SeamWeld::Vertex verts[4]{};
    SeamWeld::Triangle faces[3]{{{0, 1, 2}, {1, 65535, 65535}}, {{1, 0, 3}, {0, 65535, 65535}}};
    auto write = [](void *dst, auto v) { std::memcpy(dst, &v, sizeof(v)); };
    write(mesh + 0x198, info);
    write(info + 0xb8, 12u);
    write(mesh + 0x10, 4u);
    write(mesh + 0x18, verts);
    write(mesh + 0x20, 3u);
    write(mesh + 0x28, faces);
    CorridorFeedback::Portal portal{(uintptr_t)mesh, 0, 0, 1, 0};
    auto capture = [&]() {
        return CorridorMemory::Capture(portal, [](uintptr_t from, void *to, size_t n) {
            std::memcpy(to, (void *)from, n);
            return true;
        });
    };
    auto baseline = capture();
    assert(baseline && baseline == capture());
    faces[2].flags = 8;
    assert(baseline != capture());
    faces[2].flags = 0;
    verts[3].x = 2;
    assert(baseline != capture());
    verts[3].x = 0;
    assert(baseline == capture());
    faces[1].neighbors[0] = 65535;
    assert(!capture());
    std::cout << "mesh checks PASS" << std::endl;
}