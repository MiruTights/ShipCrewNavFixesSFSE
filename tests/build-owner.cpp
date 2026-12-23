#include <Windows.h>
#include <array>
#include <vector>
#include <map>
#include <mutex>
#include <algorithm>
#include <cstdio>
#include <cassert>
#include <chrono>
#include <cstring>
#include "runtime/abi.h"
#include "config/navigation-scope.h"
using A = uintptr_t;
namespace AL
{
constexpr auto abi = CrewABI::profile;
}
namespace BuildContext
{
/** @brief Stand-in for native error state preservation. */
struct ErrorScope
{
};
} // namespace BuildContext
namespace PhysicalSupport
{
/** @brief Return no player during offline scope tests. */
A player()
{
    return 0;
}
} // namespace PhysicalSupport
constexpr unsigned kMaxMeshCount = 512;
using Position = std::array<float, 3>;
// Only the memory reader, cut decoder and scope implementation run here.
// Mesh publication, player lookup and job record matching use fixture stubs.
unsigned long long reads = 0;
/** @brief Count checked reads of fixture memory.
 * @param p Local source address.
 * @param[out] v Destination for the complete field.
 */
template <class T> bool Read(A p, T &v)
{
    ++reads;
    SIZE_T n = 0;
    return p && ReadProcessMemory(GetCurrentProcess(), (void *)p, &v, sizeof(v), &n) && n == sizeof(v);
}
constexpr A g_image = 8, kObstacleVtable = 8;
/** @brief Placeholder for mesh validation outside the test. */
struct MeshArrays
{
};
/** @brief Simulate one readable combined mesh.
 * @param p Simulated mesh address.
 * @param published Unused publication flag.
 * @param arrays Unused mesh details.
 */
bool ReadArrays(A p, [[maybe_unused]] bool published, [[maybe_unused]] MeshArrays &arrays)
{
    return p == 123;
}
/** @brief Provide the fixture output mesh.
 * @param context Simulated builder context.
 * @param pred Predicate evaluating the returned mesh.
 */
template <class P> bool FindBuildMesh([[maybe_unused]] const void *context, P pred)
{
    return pred(123);
}
/** @brief Mirror the native cut fields used by the shared decoder. */
struct CutVolume
{
    Position origin{};
    Position localMin{}, localMax{};
    Position meshMin{}, meshMax{};
};
/** @brief List descriptor matching the approved native layout. */
struct NativeArrayHeader
{
    std::uint32_t count;
    std::uint32_t capacity;
    std::uintptr_t entries;
};
/** @brief Scope fields carried from input to output verification. */
struct WeldedBatch
{
    const void *context = nullptr;
    std::vector<std::uintptr_t> views;
    std::uintptr_t job{};
    NavigationScope::Cell owner{};
    bool authorized{};
};
#include "physics/cut-volume.inl"
#include "mesh/build-owner.inl"
/** @brief Synthetic native storage addressed through the approved runtime profile. */
struct Blob
{
    unsigned char b[320]{};
    /** @brief Address of the simulated native allocation. */
    A ptr()
    {
        return (A)b;
    }
    /** @brief Write a field at a native offset.
     * @param off Field byte offset.
     * @param v Value to store.
     */
    template <class T> void put(unsigned off, T v)
    {
        assert(off + sizeof(v) <= sizeof(b));
        memcpy(b + off, &v, sizeof(v));
    }
};
/** @brief Exercise stage ownership, address reuse, expiry and saturation without a game process. */
int main()
{
    using namespace BuildOwner;
    const auto a = AL::abi;
    Blob ref, ext, cabin, ground, desc, job, ctx, entry, run;
    std::vector<Blob> boxes(8620);
    std::vector<A> ids;
    for (auto &box : boxes)
    {
        box.put(0, A(16));
        ids.push_back(box.ptr());
    }
    desc.put(a.OffsetInteriorKind, 1);
    for (auto c : {&cabin, &ground})
    {
        c->put(a.OffsetFormType, 0x49);
        c->put(a.OffsetFormId, c == &cabin ? 0xFF123456u : 0xFF001122u);
        c->put(a.OffsetCellFlags, c == &cabin ? 1 : 0);
        c->put(a.OffsetCellDescriptor, desc.ptr());
    }
    for (auto r : {&ref, &ext})
    {
        r->put(a.OffsetFormType, 0x4A);
        r->put(a.OffsetFormId, 99);
        r->put(a.OffsetReferenceParentCell, r == &ref ? cabin.ptr() : ground.ptr());
    }
    ctx.put(a.OffsetBuildContextJob, job.ptr());
    job.put(a.OffsetBuildJobCount, 1);
    job.put(a.OffsetBuildJobEntries, entry.ptr());
    entry.put(a.OffsetComponentRunCount, 1);
    entry.put(a.OffsetComponentRuns, run.ptr());
    auto list = [&](unsigned i, unsigned n) { run.put(a.OffsetRunPrimary, NativeArrayHeader{n, n, A(&ids[i])}); };
    A mesh = 123;
    auto test = [&]() { return classify(&ctx, A(&mesh), mesh); };
    auto capture = [&](Blob &r, unsigned i, unsigned n) {
        list(i, n);
        remember(r.ptr(), run.ptr(), {0, 0});
    };
    list(0, 1);
    assert(!test().authorized);
    capture(ref, 0, 1);
    assert(test().authorized);
    list(0, 2);
    assert(test().authorized);
    capture(ext, 1, 1);
    list(0, 2);
    assert(!test().authorized);
    // The stale exterior reference no longer votes. The live ship reference still does.
    ext.put(a.OffsetFormId, 100);
    assert(test().authorized);
    ext.put(a.OffsetFormId, 99);
    list(1, 1);
    assert(!test().authorized);
    sources.clear();
    insertionOrder.clear();
    // Replay the source counts from the main ship job in Probe 5, then introduce
    // one confirmed exterior reference between the two stages.
    capture(ref, 0, 785);
    list(0, 3728);
    auto ship = test();
    assert(ship.authorized);
    ship.views.push_back(mesh + a.OffsetBuilderMeshView);
    assert(classify(&ctx, 0, 0, &ship).authorized);
    capture(ext, 3727, 1);
    list(0, 3728);
    assert(!test().authorized);
    assert(!classify(&ctx, 0, 0, &ship).authorized);
    list(785, 2942);
    assert(!test().authorized);
    sources.clear();
    insertionOrder.clear();
    capture(ref, 0, 817);
    auto b = test();
    assert(b.authorized);
    b.views.push_back(mesh + a.OffsetBuilderMeshView);
    assert(classify(&ctx, 0, 0, &b).authorized);
    ++b.job;
    assert(!classify(&ctx, 0, 0, &b).authorized);
    NavigationScope::shipFixes = false;
    assert(!test().authorized);
    NavigationScope::shipFixes = true;
    auto bench = [&](const char *label, int reps, auto f) {
        reads = 0;
        auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < reps; ++i)
            f();
        printf("%s mean ms=%.2f reads=%llu\n", label,
               std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / reps,
               reads / reps);
    };
    bench("817 scan", 5, [&]() { assert(test().authorized); });
    sources.clear();
    insertionOrder.clear();
    bench("400 fresh", 1, [&]() { capture(ext, 0, 400); });
    capture(ext, 400, 4096);
    capture(ext, 4496, 3696);
    assert(sources.size() == 8192);
    bench("400 over limit", 1, [&]() { capture(ref, 8192, 400); });
    assert(test().authorized);
    assert(sources.size() == capacity && insertionOrder.size() == capacity);
    // Eviction leaves no ownership evidence. A missing entry cannot authorize a job on its own.
    ids[8193] = ids[0];
    list(8193, 1);
    assert(!test().authorized);
    list(8192, 2);
    assert(test().authorized);
    ids[8193] = ids[8192];
    assert(test().authorized);
    // Reusing an address after the scan started invalidates that decision.
    Scan scanned;
    scanned.observe(ids[8192]);
    assert(scanned.consistent());
    capture(ext, 8192, 1);
    assert(!scanned.consistent());
    assert(!test().authorized);
    capture(ref, 0, 1);
    run.put(a.OffsetRunSecondary, NativeArrayHeader{1, 1, A(&ids[8192])});
    assert(!test().authorized);
    run.put(a.OffsetRunSecondary, NativeArrayHeader{});
    assert(test().authorized);
    boxes[0].put(0x100, 1.0f);
    assert(!test().authorized);
    boxes[0].put(0x100, 0.0f);
    assert(test().authorized);
    sources.clear();
    insertionOrder.clear();
    capture(ref, 0, 1);
    sources.at(ids[0]).captured -= lifetime + 1;
    assert(!test().authorized);
    puts("PASS scope: 785 verified + 2943 unknown, mixed job, reuse, overflow, expiry");
}