// Limit filtering to the current ship build. Keep native candidates when geometry or height cannot be
// verified.
namespace BuildContext
{
/** @brief Preserve the caller's Windows error state during candidate filtering. */
struct ErrorScope
{
    DWORD value = GetLastError();

    /** @brief Restore the saved error code. */
    ~ErrorScope()
    {
        SetLastError(value);
    }
};
inline std::atomic<uint64_t> generations{};
} // namespace BuildContext
#include "physics/physics-world.inl"
std::mutex surfaceMutex;
uintptr_t surfaceCabin{};
std::vector<Geometry::SurfaceProof> surfaceProofs;

/**
 * @brief Remove cut candidates that have verified vertical clearance.
 *
 * @param cut Current cut context.
 * @param cutEntry Native obstacle entry.
 * @param padding Clearance added to the footprint.
 * @param[in,out] list Candidate list filtered before the native cut.
 */
void FilterCutCandidates(FinalCutState &cut, const void *cutEntry, const Position *padding,
                         NativeArrayHeader *list)
{
    std::uintptr_t obstacle = 0;
    CutVolume volume{};
    Position nativePadding{};
    MeshArrays arrays{};
    NativeArrayHeader candidates{};
    const auto listAddress = reinterpret_cast<std::uintptr_t>(list);
    if (!Read(reinterpret_cast<std::uintptr_t>(cutEntry), obstacle) || !ReadCutVolume(obstacle, volume) ||
        !Read(reinterpret_cast<std::uintptr_t>(padding), nativePadding) || !Read(listAddress, candidates) ||
        candidates.count > candidates.capacity || !ReadArrays(cut.view - 0x40, false, arrays) ||
        candidates.count > arrays.triangleCount)
    {
        return;
    }
    CutFootprint footprint{};
    if (!ReadFootprint(obstacle, volume, nativePadding, footprint))
    {
        return;
    }
    if (!candidates.count)
    {
        return;
    }
    std::vector<std::uint16_t> kept(candidates.count);
    if (!ReadBytes(candidates.entries, kept.data(), kept.size() * sizeof(kept.front())))
    {
        return;
    }
    // This is the original engine-owned list for the current embedded cut only.
    // Never add triangles or repair topology here. Empty it only on a complete low-shape proof.
    if (Geometry::filterByShape && arrays.triangleCount <= 65535 && arrays.vertexCount &&
        std::abs(FloorOverlap::cross(footprint.axes[0], footprint.axes[1])[2]) <= .10f)
    {
        auto savedCutError = GetLastError();
        try
        {
            Geometry::BodyIdentity id{};
            if (Geometry::filterByShape && ShipPhysics::active)
            {
                auto &map = ShipPhysics::active->cutBodies;
                auto it = map.find(obstacle);
                if (it != map.end())
                    id = it->second;
            }
            if (id.shape)
            {
                std::vector<Vertex> floorVertices(arrays.vertexCount);
                std::vector<Triangle> floorFaces(arrays.triangleCount);
                FloorOverlap::Report dynamicReport{};
                const char *current = id.shape ? "read" : "no_unique_body";
                if (ReadBytes(arrays.vertices, floorVertices.data(), floorVertices.size() * sizeof(Vertex)) &&
                    ReadBytes(arrays.triangles, floorFaces.data(), floorFaces.size() * sizeof(Triangle)))
                {
                    if (id.shape)
                        current = ShipPhysics::evaluateObstacle(id, volume, footprint, floorVertices, floorFaces,
                                                                dynamicReport);
                    if (std::string_view(current) == "low")
                    {
                        MeshArrays live{};
                        NativeArrayHeader check{};
                        if (ShipPhysics::isBodyCurrent(id) && ReadArrays(cut.view - 0x40, false, live) &&
                            live == arrays && Read(listAddress, check) && check.entries == candidates.entries &&
                            check.count == candidates.count && check.capacity == candidates.capacity &&
                            WritableSpan(listAddress, sizeof(check)) &&
                            std::all_of(kept.begin(), kept.end(), [&](auto i) { return i < floorFaces.size(); }))
                        {
                            list->count = 0;
                            cut.lowObstacle = true;
                        }
                    }
                }
            }
        }
        catch (...)
        {
        }
        SetLastError(savedCutError);
        if (cut.lowObstacle)
            return;
    }
    std::erase_if(kept, [&](auto index) { return CandidateAboveVolume(arrays, index, footprint); });
    const auto removed = candidates.count - static_cast<std::uint32_t>(kept.size());
    if (removed)
    {
        if (!WritableSpan(candidates.entries, candidates.count * sizeof(kept.front())) ||
            !WritableSpan(listAddress, sizeof(NativeArrayHeader)))
        {
            return;
        }
        // The builder owns this list on this thread. Preserve capacity
        // and order, and publish the new count after compacting the IDs.
        if (!kept.empty())
        {
            std::memcpy(reinterpret_cast<void *>(candidates.entries), kept.data(),
                        kept.size() * sizeof(kept.front()));
        }
        list->count = static_cast<std::uint32_t>(kept.size());
    }
}
