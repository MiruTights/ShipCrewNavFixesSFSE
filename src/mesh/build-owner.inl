// Track native inputs across worker threads. Neither the builder context nor the player
// alone establishes ownership. Only live, verified sources contribute a cell.
namespace BuildOwner
{
using Address = std::uintptr_t;
using Cell = NavigationScope::Cell;
constexpr ULONGLONG lifetime = 120000;
constexpr size_t capacity = 8192;

/** @brief Short-lived observation, revalidated on each pass. */
struct Source
{
    Address reference{};
    unsigned form{};
    Cell cell{};
    CutVolume volume{};
    ULONGLONG captured{}, serial{};
};

std::mutex sourceLock;
std::map<Address, Source> sources;
std::map<ULONGLONG, Address> insertionOrder;
ULONGLONG sequence{};
#ifdef CREW_PROBE
unsigned evicted{}, retired{}, replaced{};
#endif

/** @brief Resolve the live parent of a reference.
 * @param ref Native obstacle or actor reference.
 */
Cell parent(Address ref) noexcept
{
    Address cell{};
    if (!ref || !Read(ref + AL::abi.OffsetReferenceParentCell, cell))
        return {};
    return NavigationScope::identify(cell, AL::abi, [](auto p, auto &v) { return Read(p, v); });
}

/** @brief Replace one association and reclaim at most four old entries per insert.
 * @param box Native cut address. Missing entries are never a positive ownership signal.
 * @param source Current source or an empty record to invalidate a recycled address.
 */
void publish(Address box, Source source)
{
    std::lock_guard lock(sourceLock);
    if (auto it = sources.find(box); it != sources.end())
    {
        insertionOrder.erase(it->second.serial);
        sources.erase(it);
#ifdef CREW_PROBE
        ++replaced;
#endif
    }
    if (!source.cell.address)
        return;
    for (unsigned n = 0; n < 4 && !insertionOrder.empty(); ++n)
    {
        auto first = insertionOrder.begin();
        auto it = sources.find(first->second);
        const bool expired = it != sources.end() && source.captured >= it->second.captured &&
                             source.captured - it->second.captured > lifetime;
        if (!expired && sources.size() < capacity)
            break;
#ifdef CREW_PROBE
        if (expired)
            ++retired;
        else
            ++evicted;
#endif
        if (it != sources.end())
            sources.erase(it);
        insertionOrder.erase(first);
    }
    source.serial = ++sequence;
    insertionOrder.emplace(source.serial, box);
    try
    {
        sources.emplace(box, source);
    }
    catch (...)
    {
        insertionOrder.erase(source.serial);
        throw;
    }
}

/** @brief Capture both native lists without modifying them.
 * @param ref Native reference that supplied the cuts.
 * @param output Run containing the lists.
 * @param before List lengths before the native call.
 */
void remember(Address ref, Address output, const std::array<unsigned, 2> &before) noexcept
{
    BuildContext::ErrorScope save;
    try
    {
        if (!output || !NavigationScope::shipFixes)
            return;
        Source source{ref};
        std::uint8_t type{};
        if (ref && Read(ref + AL::abi.OffsetFormType, type) && type == 0x4A &&
            Read(ref + AL::abi.OffsetFormId, source.form) && source.form)
            source.cell = parent(ref);
        source.captured = GetTickCount64();
        const std::array lists{AL::abi.OffsetRunPrimary, AL::abi.OffsetRunSecondary};
        for (unsigned i = 0; i < lists.size(); ++i)
        {
            NativeArrayHeader h{};
            if (!Read(output + lists[i], h) || !h.entries || h.count > h.capacity || h.count > 4096)
                continue;
            for (unsigned k = before[i]; k < h.count; ++k)
            {
                Address box{};
                if (Read(h.entries + k * sizeof(Address), box) && box)
                {
                    const bool valid = source.cell.address && ReadCutVolume(box, source.volume);
                    publish(box, valid ? source : Source{});
                }
            }
        }
    }
    catch (...)
    {
    }
}

/** @brief Pass-local memoization. No validation result survives the native component call. */
struct Scan
{
    NavigationScope::Evidence evidence{};
    std::map<Address, ULONGLONG> seen;
    std::map<Address, Cell> cells;
    unsigned missing{}, invalid{}, expired{}, duplicates{}, auxiliary{};

    /** @brief Match a unique volume. Unverified sources only contribute to diagnostics.
     * @param box Cut pointer from an active run.
     */
    void observe(Address box)
    {
        auto [slot, fresh] = seen.emplace(box, 0);
        if (!fresh)
        {
            ++duplicates;
            return;
        }
        Source src{};
        {
            std::lock_guard lock(sourceLock);
            if (auto it = sources.find(box); it != sources.end())
                src = it->second;
        }
        if (!src.serial)
        {
            Address vt{};
            // Only a readable object of a different class can be an auxiliary entry.
            if (Read(box, vt) && vt && vt != g_image + kObstacleVtable)
                ++auxiliary;
            else
                ++missing;
            return;
        }
        slot->second = src.serial;
        if (GetTickCount64() - src.captured > lifetime)
        {
            ++expired;
            return;
        }
        CutVolume v{};
        unsigned form{};
        Address cell{};
        std::uint8_t type{};
        if (!ReadCutVolume(box, v) || v.origin != src.volume.origin || v.localMin != src.volume.localMin ||
            v.localMax != src.volume.localMax || v.meshMin != src.volume.meshMin ||
            v.meshMax != src.volume.meshMax || !Read(src.reference + AL::abi.OffsetFormId, form) ||
            form != src.form || !Read(src.reference + AL::abi.OffsetFormType, type) || type != 0x4A ||
            !Read(src.reference + AL::abi.OffsetReferenceParentCell, cell) || cell != src.cell.address)
        {
            ++invalid;
            return;
        }
        auto [it, first] = cells.try_emplace(cell);
        if (first)
            it->second = NavigationScope::identify(cell, AL::abi, [](auto p, auto &x) { return Read(p, x); });
        if (it->second != src.cell)
        {
            ++invalid;
            return;
        }

        evidence.add(src.cell);
    }

    /** @brief Detect concurrent replacement or eviction before committing a decision.
     * @note Call with sourceLock held. Do not read game memory under the lock.
     */
    bool consistent() const
    {
        for (auto [box, serial] : seen)
        {
            auto it = sources.find(box);
            if ((it == sources.end() ? 0 : it->second.serial) != serial)
                return false;
        }
        return true;
    }
};
/** @brief Read the job bound to this exact component or finalization invocation.
 * @param context Current builder context.
 * @param job Job pointer captured before scanning.
 * @param state Observations for this stage.
 */
bool scan(const void *context, Address &job, Scan &state)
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
        if (!Read(component + AL::abi.OffsetComponentRunCount, n) || n > 4096 || n > budget ||
            (n && (!Read(component + AL::abi.OffsetComponentRuns, runs) || !runs)))
            return false;
        budget -= n;
        for (unsigned j = 0; j < n; ++j)
        {
            const auto run = runs + j * AL::abi.StrideRun;
            for (auto offset : std::array<Address, 2>{AL::abi.OffsetRunPrimary, AL::abi.OffsetRunSecondary})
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
                        state.observe(box);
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
#ifdef CREW_PROBE
    const auto started = std::chrono::steady_clock::now();
    unsigned size{}, drops{}, aged{}, updates{};
#endif
    Scan state;
    const auto &evidence = state.evidence;
    bool unchanged = false;
    bool complete = false;
    try
    {
        complete = NavigationScope::shipFixes && scan(context, batch.job, state);
        std::lock_guard lock(sourceLock);
        unchanged = state.consistent();
#ifdef CREW_PROBE
        size = unsigned(sources.size());
        drops = evicted;
        aged = retired;
        updates = replaced;
#endif
    }
    catch (...)
    {
    }
    batch.owner = evidence.owner;
    const bool stable = !previous || (previous->context == context && previous->job == batch.job &&
                                      previous->authorized && previous->owner == batch.owner);
    const bool bound = complete && (previous ? outputsMatch(*previous) : inputMatches(slot, mesh));
    // Many native cuts bypass the source hook. Require at least one verified ship source
    // and agreement among all verified cells. A concurrent replacement still invalidates the scan.
    batch.authorized = bound && complete && stable && unchanged && evidence.permits(NavigationScope::shipFixes);
#ifdef CREW_PROBE
    const auto us =
        std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count();
    ReleaseProbe::note("SCOPE_CACHE job=%llX phase=%s unique=%zu duplicates=%u auxiliary=%u missing=%u invalid=%u "
                       "expired=%u unchanged=%d size=%u evictions=%u retired=%u replaced=%u us=%lld",
                       batch.job, previous ? "final" : "components", state.seen.size(), state.duplicates,
                       state.auxiliary, state.missing, state.invalid, state.expired, int(unchanged), size, drops,
                       aged, updates, us);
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
