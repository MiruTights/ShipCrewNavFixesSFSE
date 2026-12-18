#include "routes/route-area.h"
#include "smoothing/corridor-memory.h"
#include <cassert>
#include <cstring>
using namespace RouteArea;

/** @brief Exercise route refresh against simulated native storage. */
int main()
{
    Point path[] = {{0, 0, 0}, {4, 0, 0}, {8, 0, 0}};
    SeamWeld::Vertex verts[] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {6, 0, 0}, {7, 0, 0}, {7, 1, 0}};
    SeamWeld::Triangle faces[] = {{{0, 1, 2}}, {{3, 4, 5}}};
    auto keys = Scan(path, verts, faces);
    assert(keys.size() == 2);
    unsigned char mesh[512]{}, info[256]{};
    auto set = [](auto *p, auto value) { std::memcpy(p, &value, sizeof value); };

    /** @brief Address type used by the simulated memory reader. */
    using Addr = std::uintptr_t;
    set(mesh + 0x198, Addr(info));
    set(info + 0xb8, 42u);
    set(mesh + 0x10, 6u);
    set(mesh + 0x20, 2u);
    set(mesh + 0x18, Addr(verts));
    set(mesh + 0x28, Addr(faces));
    CorridorMemory::Stamp prior{};
    prior.mesh = Addr(mesh);
    prior.info = Addr(info);
    prior.meshId = 42;
    const char *reason = nullptr;
    bool unstable = false, unreadable = false;
    auto verify = [&](unsigned edge) {
        unsigned passes = 0;
        return Refresh(
            prior, path, keys, edge,
            [&](Addr addr, void *dst, size_t bytes) {
                if (addr == Addr(faces))
                {
                    if (unreadable)
                        return false;
                    if (unstable && ++passes == 2)
                        faces[1].flags |= 1;
                }
                std::memcpy(dst, reinterpret_cast<void *>(addr), bytes);
                return true;
            },
            reason);
    };
    auto reader = [](Addr address, void *dst, std::size_t count) {
        std::memcpy(dst, reinterpret_cast<void *>(address), count);
        return true;
    };
    auto noPortal = CorridorFeedback::Portal{Addr(mesh)};
    assert(!CorridorMemory::Capture(noPortal, reader));
    auto direct = CorridorMemory::Capture<false>(noPortal, reader);
    assert(direct && direct->meshId == 42);
    const char *fullReason = nullptr;
    assert(Refresh(*direct, path, {}, 0, reader, fullReason));
    assert(verify(0));
    faces[0].flags = 8;
    assert(!Refresh(*direct, path, {}, 0, reader, fullReason));
    assert(!verify(0) && verify(1));
    SeamWeld::Vertex relocated[6];
    std::memcpy(relocated, verts, sizeof verts);
    set(mesh + 0x18, Addr(relocated));
    assert(verify(1));
    relocated[4].x += .1f;
    assert(!verify(1));
    relocated[4].x = 7;
    faces[1].neighbors[0] = 1;
    assert(!verify(1));
    faces[1].neighbors[0] = 0;
    set(info + 0xb8, 43u);
    assert(!verify(1));
    set(info + 0xb8, 42u);
    unreadable = true;
    assert(!verify(1));
    unreadable = false;
    unstable = true;
    assert(!verify(1));
    assert(!verify(2));
}
