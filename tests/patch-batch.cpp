#include "runtime/patch-batch.h"
#include <cassert>
#include <cstdio>

namespace
{
using namespace Startup;
/** @brief Test adapter for a failure after a write, before a write, or during page setup. */
struct Fault : GameMemory
{
    unsigned opened{}, closed{}, writes{}, failAt{}, deny{};
    /** @brief Emulate an unavailable page.
     * @param p Site being made writable.
     */
    bool open(Patch &p) noexcept
    {
        return ++opened != deny && GameMemory::open(p);
    }
    /** @brief Count balanced protection restores.
     * @param p Site being closed.
     */
    bool close(const Patch &p) noexcept
    {
        ++closed;
        return GameMemory::close(p);
    }
    /** @brief Model a cache flush failure after copying the bytes.
     * @param p Site to update.
     * @param bytes New or original contents.
     */
    bool put(const Patch &p, const void *bytes) noexcept
    {
        return GameMemory::put(p, bytes) && ++writes != failAt;
    }
};
} // namespace

/** @brief Verify a real two-page buffer and independent rollback paths without a running game. */
int main()
{
    auto p = static_cast<unsigned char *>(VirtualAlloc(nullptr, 8192, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    assert(p);
    DWORD old{};
    assert(VirtualProtect(p + 4096, 4096, PAGE_READONLY, &old));
    std::array<unsigned char, 5> before{}, after{1, 2, 3, 4, 5};
    auto base = reinterpret_cast<Address>(p);
    for (unsigned mode = 0; mode < 6; ++mode)
    {
        Batch b;
        for (unsigned offset : {8, 16, 4094, 4104})
            b.stage(base + offset, before, after);
        Fault f;
        if (mode == 0)
            p[16] = 9;
        if (mode == 1)
            f.deny = 4;
        if (mode >= 2 && mode <= 4)
            f.failAt = mode;
        assert(b.publish(f) == (mode == 5));
        assert(b.restored && !b.protectionIssue);
        if (mode < 2)
            assert(!f.writes);
        if (mode == 0)
        {
            assert(p[16] == 9);
            p[16] = 0;
        }
        if (mode == 1)
            assert(f.closed == 3);
        if (mode >= 2 && mode <= 4)
            assert(f.writes == 2 * mode);
        for (unsigned offset : {8, 16, 4094, 4104})
            assert(!std::memcmp(p + offset, mode == 5 ? after.data() : before.data(), 5));
        MEMORY_BASIC_INFORMATION mi{};
        assert(VirtualQuery(p, &mi, sizeof(mi)) && mi.Protect == PAGE_READWRITE);
        assert(VirtualQuery(p + 4096, &mi, sizeof(mi)) && mi.Protect == PAGE_READONLY);
    }
    Batch overlap;
    overlap.stage(base, before, after);
    bool refused = false;
    try
    {
        overlap.stage(base + 4, before, after);
    }
    catch (const std::runtime_error &)
    {
        refused = true;
    }
    assert(refused);
    assert(VirtualFree(p, 0, MEM_RELEASE));
    puts("PASS preflight conflict, protection, rollback after writes 2/3/4, commit and overlap guard");
}
