/**
 * @brief Decode native bounds and transforms into a cut volume.
 *
 * @param obstacle Native cut box address.
 * @param[out] volume Decoded cut bounds and placement.
 */
bool ReadCutVolume(std::uintptr_t obstacle, CutVolume &volume) noexcept;

/**
 * @brief Collect the cut boxes produced for an obstacle.
 *
 * @param ctx Native mesh assembly context.
 * @param mesh Navigation mesh address.
 * @param[in,out] boxes Collected obstacle bounds.
 * @param ids Optional destination for the corresponding object identifiers.
 */
bool ObstacleBoxes(void *ctx, uintptr_t mesh, std::vector<FloorOpenings::Box> &boxes,
                   std::vector<uintptr_t> *ids = nullptr)
{
    uintptr_t job = 0, components = 0;
    unsigned count = 0, matched = 0;
    if (!Read(uintptr_t(ctx) + AL::abi.OffsetBuildContextJob, job) || !job ||
        !Read(job + AL::abi.OffsetBuildJobCount, count) || !count || count > kMaxMeshCount ||
        !Read(job + AL::abi.OffsetBuildJobEntries, components) || !components)
        return false;
    for (unsigned i = 0; i < count; ++i)
    {
        auto component = components + i * AL::abi.StrideComponent;
        uintptr_t record = 0, current = 0, runs = 0;
        unsigned n = 0;
        if (!Read(component + AL::abi.OffsetComponentRecord, record) || !record ||
            !Read(record + AL::abi.OffsetMeshRecordMesh, current) || current != mesh)
            continue;
        ++matched;
        if (!Read(component, n) || n > 4096 || !Read(component + AL::abi.OffsetComponentRuns, runs) ||
            (!runs && n))
            return false;
        for (unsigned j = 0; j < n; ++j)
        {
            auto run = runs + j * AL::abi.StrideRun;
            uintptr_t deferred = 0;
            NativeArrayHeader list{};
            if (!Read(run + AL::abi.OffsetRunDeferred, deferred) || !Read(run + AL::abi.OffsetRunPrimary, list) ||
                list.count > 4096 || list.count > list.capacity)
                return false;
            if (deferred)
                continue;
            for (unsigned k = 0; k < list.count; ++k)
            {
                uintptr_t id = 0;
                CutVolume b{};
                Position x{}, y{};
                if (boxes.size() >= 32768 || !Read(list.entries + k * 8, id) || !ReadCutVolume(id, b))
                    return false;
                for (auto p : {b.meshMin, b.meshMax, b.origin, b.localMin, b.localMax})
                    for (float a : p)
                        if (!std::isfinite(a))
                            return false;
                bool upright = Read(id + 0x90, x) && Read(id + 0xA0, y) &&
                               std::abs(x[2]) + std::abs(y[2]) < .001f &&
                               std::abs(x[0] * y[1] - x[1] * y[0] - 1) < .001f &&
                               std::min(std::abs(x[0]), std::abs(x[1])) < .001f;
                if (ids)
                    ids->push_back(id);
                boxes.push_back({b.origin, b.localMin, b.localMax, b.meshMin, b.meshMax, upright});
            }
        }
    }
    return matched && !boxes.empty();
}
