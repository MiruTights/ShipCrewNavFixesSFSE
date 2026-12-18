#include "runtime/addresses.h"
// Synchronous, inside the original graph lifetime. No native pointer is retained by a job.
namespace NativeSections
{

struct Array
{
    unsigned size, capacity;
    std::uintptr_t arena, data;
};
struct alignas(16) Entry
{
    std::uintptr_t mesh;
    unsigned short face;
    std::byte rest[22];
};
static_assert(sizeof(Array) == 24 && sizeof(Entry) == 32);
struct Scratch
{
    alignas(16) std::array<std::byte, 0x100> data{};
    Scratch(std::uintptr_t original)
    {
        // Empty inline coarse vector, empty owned detailed vector, copy only the scalar tuning block.
        unsigned inlineStorage = 0x80000000u;
        std::memcpy(data.data() + 16, &inlineStorage, 4);
        std::memcpy(data.data() + 0xbc, reinterpret_cast<const void *>(original + 0xbc), 0x1c);
    }
    ~Scratch()
    {
        reinterpret_cast<void (*)(void *)>(g_base + AL::at<133875>)(data.data());
    }
};
struct Scope
{
    float radius;
    bool arc, collect;

    SmoothReasons *reasons;
    Scope(float r)
        : radius(std::exchange(g_cornerRadiusStock, r)), arc(std::exchange(g_arcClearanceEligible, true)),
          collect(std::exchange(g_collectCorridorRetry, false)), reasons(std::exchange(g_smoothReasons, nullptr))
    {
    }
    ~Scope()
    {
        g_cornerRadiusStock = radius;
        g_arcClearanceEligible = arc;
        g_collectCorridorRetry = collect;

        g_smoothReasons = reasons;
    }
};
struct Detailed
{
    unsigned size, capacity;
    std::uintptr_t data;
};
static_assert(sizeof(Detailed) == 16 && kDetailedPointStride == 0x58);
} // namespace NativeSections
