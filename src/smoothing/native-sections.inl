#include "runtime/addresses.h"
// Synchronous, inside the original graph lifetime. No native pointer is retained by a job.
namespace NativeSections
{

/** @brief Native storage descriptor for a section of the path. */
struct Array
{
    unsigned size, capacity;
    std::uintptr_t arena, data;
};

/** @brief One native element in a route section. */
struct alignas(16) Entry
{
    std::uintptr_t mesh;
    unsigned short face;
    std::byte rest[22];
};
static_assert(sizeof(Array) == 24 && sizeof(Entry) == 32);

/** @brief Temporary storage owned by a smoothing trial. */
struct Scratch
{
    alignas(16) std::array<std::byte, CrewABI::profile.SizeSmoothingContext> data{};

    /**
     * @brief Initialize scratch state for a native smoothing call.
     *
     * @param original Address of the original solution supplying scalar tuning values.
     */
    Scratch(std::uintptr_t original)
    {
        // Empty inline coarse vector, empty owned detailed vector, copy only the scalar tuning block.
        unsigned inlineStorage = 0x80000000u;
        std::memcpy(data.data() + AL::abi.OffsetSmoothScratchInlineStorage, &inlineStorage, 4);
        std::memcpy(data.data() + AL::abi.OffsetSmoothScratchCopiedRegion,
                    reinterpret_cast<const void *>(original + AL::abi.OffsetSmoothScratchCopiedRegion), 0x1c);
    }

    /** @brief Release native storage still owned by the trial. */
    ~Scratch()
    {
        reinterpret_cast<void (*)(void *)>(g_base + AL::at<133875>)(data.data());
    }
};

/** @brief Scoped replacement of native smoothing inputs. */
struct Scope
{
    float radius;
    bool arc, collect;

    SmoothReasons *reasons;

    /**
     * @brief Set the trial radius and isolate rejection tracking from the outer smoothing pass.
     *
     * @param r Corner radius for this temporary smoothing context.
     */
    Scope(float r)
        : radius(std::exchange(g_cornerRadiusStock, r)), arc(std::exchange(g_arcClearanceEligible, true)),
          collect(std::exchange(g_collectCorridorRetry, false)), reasons(std::exchange(g_smoothReasons, nullptr))
    {
    }

    /** @brief Restore the previous radius, arc policy and rejection context. */
    ~Scope()
    {
        g_cornerRadiusStock = radius;
        g_arcClearanceEligible = arc;
        g_collectCorridorRetry = collect;

        g_smoothReasons = reasons;
    }
};

/** @brief Native detailed path layout used during solution exchange. */
struct Detailed
{
    unsigned size, capacity;
    std::uintptr_t data;
};
static_assert(sizeof(Detailed) == CrewABI::profile.SizeDetailed &&
              kDetailedPointStride == CrewABI::profile.StridePathPoint);
} // namespace NativeSections
