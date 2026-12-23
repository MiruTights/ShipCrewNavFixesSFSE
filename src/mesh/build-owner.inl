// Relate live build inputs to their source cells. Multiple builds can reuse the same
// context and run on different threads, so neither the context nor the player is an owner.
namespace BuildOwner
{
using Address = std::uintptr_t;
using Cell = NavigationScope::Cell;

/** @brief A short-lived association, not permission to edit a future job. */
struct Source
{
    Address reference{};
    unsigned form{};
    Cell cell{};
    CutVolume volume{};
    ULONGLONG captured{};
};
std::mutex sourceLock;
std::map<Address, Source> sources;
constexpr ULONGLONG lifetime = 120000;

/** @brief Resolve cell identity from the reference currently supplying a native cut.
 * @param ref Native obstacle reference.
 */
Cell parent(Address ref) noexcept
{
    Address cell{};
    if (!ref || !Read(ref + AL::abi.OffsetReferenceParentCell, cell))
        return {};
    return NavigationScope::identify(cell, AL::abi, [](auto p, auto &v) { return Read(p, v); });
}

/** @brief Index the final cut pointers after native creation and any panel conversion.
 * @param ref Reference that produced the volumes.
 * @param output Native run holding both obstacle lists.
 * @param before List lengths before the native call.
 */
void remember(Address ref, Address output, const std::array<unsigned, 2> &before) noexcept
{
    BuildContext::ErrorScope save;
    try
    {
        if (!output || !ref || !NavigationScope::shipFixes)
            return;
        const auto now = GetTickCount64();
        Source source{ref};
        std::uint8_t type{};
        if (!Read(ref + AL::abi.OffsetFormType, type) || type != 0x4A ||
            !Read(ref + AL::abi.OffsetFormId, source.form) || !source.form)
            return;
        source.cell = parent(ref);
        source.captured = now;
        const std::array<Address, 2> lists{AL::abi.OffsetRunPrimary,
                                           AL::abi.OffsetRunPrimary + sizeof(NativeArrayHeader)};
        for (unsigned i = 0; i < lists.size(); ++i)
        {
            NativeArrayHeader h{};
            if (!Read(output + lists[i], h) || !h.entries || h.count > h.capacity || h.count > 4096)
                continue;
            for (unsigned k = before[i]; k < h.count; ++k)
            {
                Address box{};
                if (!Read(h.entries + k * sizeof(Address), box) || !box)
                    continue;
                const bool valid = source.cell.address && ReadCutVolume(box, source.volume);
                std::lock_guard lock(sourceLock);
                sources.erase(box);
                if (sources.size() >= 8192)
                    std::erase_if(sources, [&](const auto &item) {
                        return now >= item.second.captured && now - item.second.captured > lifetime;
                    });
                if (valid && sources.size() < 8192)
                    sources.emplace(box, source);
            }
        }
    }
    catch (...)
    {
    } // Missing observations must leave the native builder usable.
}

/** @brief Verify a current list entry against its reference, bounds and live cell.
 * @param box Native cut pointer read back from this build.
 * @param evidence Accumulated ownership for this job.
 */
void observe(Address box, NavigationScope::Evidence &evidence)
{
    Source source{};
    {
        std::lock_guard lock(sourceLock);
        auto it = sources.find(box);
        if (it == sources.end())
            return;
        source = it->second;
    }
    CutVolume v{};
    unsigned form{};
    if (GetTickCount64() - source.captured > lifetime || !ReadCutVolume(box, v) ||
        v.origin != source.volume.origin || v.localMin != source.volume.localMin ||
        v.localMax != source.volume.localMax || v.meshMin != source.volume.meshMin ||
        v.meshMax != source.volume.meshMax || !Read(source.reference + AL::abi.OffsetFormId, form) ||
        form != source.form || parent(source.reference) != source.cell)
        return;
    evidence.add(source.cell);
}

/** @brief Read the job bound to this exact component or finalization invocation.
 * @param context Current builder context.
 * @param job Job pointer captured before scanning.
 * @param evidence Receives only validated source references.
 */
bool scan(const void *context, Address &job, NavigationScope::Evidence &evidence)
{
    const auto slot = Address(context) + AL::abi.OffsetBuildContextJob;
    Address entries{}, current{};
    unsigned count{};
    if (!context || !Read(slot, job) || !job || !Read(job + AL::abi.OffsetBuildJobCount, count) || !count ||
        count > kMaxMeshCount || !Read(job + AL::abi.OffsetBuildJobEntries, entries) || !entries)
        return false;
    unsigned budget = 65536;
    for (unsigned i = 0; i < count; ++i)
    {
        const auto component = entries + i * AL::abi.StrideComponent;
        Address runs{};
        unsigned n{};
        if (!Read(component, n) || n > 4096 || n > budget ||
            (n && (!Read(component + AL::abi.OffsetComponentRuns, runs) || !runs)))
            return false;
        budget -= n;
        for (unsigned j = 0; j < n; ++j)
        {
            const auto run = runs + j * AL::abi.StrideRun;
            for (auto offset : std::array<Address, 2>{AL::abi.OffsetRunPrimary,
                                                      AL::abi.OffsetRunPrimary + sizeof(NativeArrayHeader)})
            {
                NativeArrayHeader h{};
                if (!Read(run + offset, h) || h.count > h.capacity || h.count > 4096 || h.count > budget ||
                    (h.count && !h.entries))
                    return false;
                budget -= h.count;
                for (unsigned k = 0; k < h.count; ++k)
                {
                    Address box{};
                    if (!Read(h.entries + k * sizeof(Address), box))
                        return false;
                    if (box)
                        observe(box, evidence);
                }
            }
        }
    }
    return Read(slot, current) && job == current;
}

/**
 * @brief Verify the native input slot while the combined mesh is still private.
 * Component records are populated by the original call and cannot identify its input.
 * @param slot Mesh pointer slot supplied by this invocation.
 * @param mesh Combined mesh sampled before scanning the job.
 */
bool inputMatches(Address slot, Address mesh) noexcept
{
    Address current{};
    MeshArrays arrays{};
    return slot && mesh && Read(slot, current) && current == mesh && ReadArrays(mesh, false, arrays);
}

/**
 * @brief Match native output views against the active job after component creation.
 * @param batch Views observed on return from the same component call.
 */
bool outputsMatch(const WeldedBatch &batch)
{
    return !batch.views.empty() && std::ranges::all_of(batch.views, [&](Address view) {
        return FindBuildMesh(batch.context,
                             [&](Address candidate) { return candidate + AL::abi.OffsetBuilderMeshView == view; });
    });
}

/** @brief Resolve ownership again at finalization so a stale batch cannot authorize edits.
 * @param context Active native context.
 * @param slot Native input slot, unused at finalization.
 * @param mesh Original combined mesh, or zero when validating the component batch.
 * @param previous Earlier component decision, if checking finalization.
 */
WeldedBatch classify(const void *context, Address slot, Address mesh,
                     const WeldedBatch *previous = nullptr) noexcept
{
    BuildContext::ErrorScope save;
    WeldedBatch batch{context, {}};
    NavigationScope::Evidence evidence{};
    bool complete = false;
    try
    {
        complete = scan(context, batch.job, evidence);
    }
    catch (...)
    {
    }
    batch.owner = evidence.owner;
    const bool stable = !previous || (previous->context == context && previous->job == batch.job &&
                                      previous->authorized && previous->owner == batch.owner);
    const bool bound = complete && (previous ? outputsMatch(*previous) : inputMatches(slot, mesh));
    batch.authorized = bound && complete && stable && evidence.permits(NavigationScope::shipFixes);
#ifdef CREW_PROBE
    ReleaseProbe::note("BUILD_SCOPE phase=%s ctx=%p job=%llX cell=%08X hits=%u ship=%d mixed=%d complete=%d "
                       "stable=%d bound=%d edit=%d",
                       previous ? "final" : "components", context, batch.job, batch.owner.id, evidence.matches,
                       int(batch.owner.ship), int(evidence.mixed), int(complete), int(stable), int(bound),
                       int(batch.authorized));
#endif
    return batch;
}
/** @brief Player-based physics queries must sample the same interior as the build.
 * @param batch Authorized mesh assembly.
 */
bool physicsMatches(const WeldedBatch &batch) noexcept
{
    const auto actor = PhysicalSupport::player();
    return batch.authorized && actor && parent(actor) == batch.owner;
}
} // namespace BuildOwner
