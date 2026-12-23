// Prepare temporary obstacle lists for the native finalizer. Restore the original list when the batch
// leaves scope.
#include "mesh/restore-link.inl"
// The native finalizer skips runs with +A0 set. Only borrow bodies that are
// still in this build, or recreate verified bounds linked by the same precut.
/**
 * @brief Determine the reference floor for a packed object.
 *
 * @param view Mesh view under the object.
 * @param shape Packed object geometry.
 */
std::optional<float> PackFloor(std::uintptr_t view, const PackGeometry::Mesh &shape)
{
    MeshArrays ar{};
    if (!ReadArrays(view - AL::abi.OffsetBuilderMeshView, false, ar) || ar.triangleCount > 65535)
        return {};
    std::vector<Vertex> v(ar.vertexCount);
    std::vector<Triangle> t(ar.triangleCount);
    if (!ReadBytes(ar.vertices, v.data(), v.size() * sizeof(Vertex)) ||
        !ReadBytes(ar.triangles, t.data(), t.size() * sizeof(Triangle)))
        return {};
    const auto &b = shape.bounds;
    std::vector<float> samples;
    for (float u : {.15f, .5f, .85f})
        for (float w : {.15f, .5f, .85f})
        {
            Position pt{std::lerp(b.lo[0], b.hi[0], u), std::lerp(b.lo[1], b.hi[1], w), b.lo[2] - .12f};
            for (auto &face : t)
            {
                auto [i, j, k] = face.vertices;
                if ((face.flags & kInactiveFace) || std::max({i, j, k}) >= v.size())
                    continue;
                if (auto z = WallFaceHeight(pt, v[i], v[j], v[k], .43f))
                {
                    samples.push_back(*z);
                    break;
                }
            }
        }
    if (samples.size() < 2)
        return {};
    std::sort(samples.begin(), samples.end());
    if (samples.back() - samples.front() > .14f)
        return {};
    return samples[samples.size() / 2];
}

/** @brief Owner of temporary cut volumes used during native processing. */
struct PanelBatch
{
    /** @brief Create an empty owner for temporary obstacle storage. */
    PanelBatch() = default;

    /**
     * @brief Prevent duplicate ownership of temporary panel storage.
     *
     * @par Parameters in declaration order
     * 1. Panel batch whose temporary objects must not be copied.
     */
    PanelBatch(const PanelBatch &) = delete;
    std::uintptr_t list = 0;
    NativeArrayHeader saved{};
    std::vector<std::uintptr_t> entries, owned;

    /** @brief Release the temporary panel objects. */
    ~PanelBatch()
    {
        if (list)
        {
            NativeArrayHeader now{};
            if (Read(list, now) && now.entries == reinterpret_cast<std::uintptr_t>(entries.data()))
                std::memcpy(reinterpret_cast<void *>(list), &saved, sizeof(saved));
        }
        for (auto box : owned)
            ReleasePanel(box);
    }

    /**
     * @brief Prepare separate cut boxes for validated object parts.
     *
     * @param context Native mesh assembly context.
     * @param batch Mesh views affected by the temporary obstacles.
     */
    void prepare(void *context, const WeldedBatch &batch)
    {
#ifdef CREW_PROBE
        /** @brief Report skip counts even on an early return from batch preparation. */
        struct BatchReport
        {
            void *context;
            const char *stage = "binding";
            unsigned records{}, present{}, expired{}, invalid{}, wrongView{}, missing{}, noFloor{}, limit{},
                failedBox{}, queued{}, packed{}, published{};

            /** @brief Queue one summary while the native list is still owned by the batch. */
            ~BatchReport()
            {
                ReleaseProbe::note(
                    "BATCH ctx=%p stage=%s records=%u present=%u expired=%u invalid=%u wrongView=%u "
                    "missing=%u noFloor=%u limit=%u failedBox=%u queued=%u packed=%u published=%u",
                    context, stage, records, present, expired, invalid, wrongView, missing, noFloor, limit,
                    failedBox, queued, packed, published);
            }
        } report{context};
#endif
        if (!g_finalizePanels || batch.context != context || batch.views.size() != 1)
            return;
        const auto view = batch.views.front();
        std::map<std::uintptr_t, PanelRecord> records;
        {
            const std::lock_guard lock(g_panelMutex);
            records = g_panels;
        }
#ifdef CREW_PROBE
        report.records = unsigned(records.size());
        report.stage = "records";
#endif
        if (records.empty())
            return;
        std::uintptr_t job = 0, components = 0, target = 0;
        unsigned count = 0;
        if (!Read(reinterpret_cast<std::uintptr_t>(context) + AL::abi.OffsetBuildContextJob, job) || !job ||
            !Read(job + AL::abi.OffsetBuildJobCount, count) || count > kMaxMeshCount ||
            !Read(job + AL::abi.OffsetBuildJobEntries, components))
            return;
        std::map<std::uintptr_t, bool> present;
        std::vector<CutVolume> activeVolumes;
        for (unsigned i = 0; i < count; ++i)
        {
            auto component = components + i * AL::abi.StrideComponent;
            std::uintptr_t record = 0, mesh = 0, runs = 0;
            unsigned ready = 0, n = 0;
            if (!Read(component + AL::abi.OffsetComponentRecord, record) || !record ||
                !Read(record + AL::abi.OffsetMeshRecordReady, ready) || !ready ||
                !Read(record + AL::abi.OffsetMeshRecordMesh, mesh) || mesh + AL::abi.OffsetBuilderMeshView != view)
                continue;
            if (!Read(component, n) || n > 4096 || !Read(component + AL::abi.OffsetComponentRuns, runs))
                return;
            for (unsigned j = 0; j < n; ++j)
            {
                const auto run = runs + j * AL::abi.StrideRun;
                std::uintptr_t deferred = 0;
                NativeArrayHeader h{};
                if (!Read(run + AL::abi.OffsetRunDeferred, deferred) || !Read(run + AL::abi.OffsetRunPrimary, h) ||
                    h.count > 4096 || h.count > h.capacity)
                    return;
                if (!h.count)
                    continue;
                if (!deferred)
                {
                    target = run + AL::abi.OffsetRunPrimary;
                    saved = h;
                }
                for (unsigned k = 0; k < h.count; ++k)
                {
                    std::uintptr_t id = 0;
                    if (!Read(h.entries + k * 8, id))
                        return;
                    CutVolume current{};
                    if (!deferred && ReadCutVolume(id, current))
                        activeVolumes.push_back(current);
                    if (auto it = records.find(id); it != records.end())
                    {
                        CutVolume v{};
                        if (ReadCutVolume(id, v) && SamePanel(v, it->second.bounds))
                            present[id] = present[id] || !deferred;
                    }
                }
            }
        }
#ifdef CREW_PROBE
        report.present = unsigned(present.size());
        report.stage = "target";
#endif
        if (!target || !WritableSpan(target, sizeof(saved)))
            return;
        entries.resize(saved.count);
        if (!ReadBytes(saved.entries, entries.data(), saved.count * 8))
            return;
        entries.reserve(4096);
        owned.reserve(4096);
        unsigned packCount = 0;
#ifdef CREW_PROBE
        report.stage = "selection";
#endif
        // Spend the existing batch budget on previously supported geometry first.
        for (unsigned pass = 0; pass < (g_packYaw ? 2u : 1u); ++pass)
            for (auto &[id, r] : records)
            {
                if (r.source.cell != batch.owner.address || r.source.cellId != batch.owner.id)
                    continue;
                if (pass && r.packs.empty())
                    continue;
                const auto age = GetTickCount64() - r.tick;
                const bool replay = r.consumed || age > 30000;
                if (replay)
                {
                    if (age > 120000 || !present.contains(id))
                    {
#ifdef CREW_PROBE
                        ++report.expired;
#endif
                        continue;
                    }
                    if (!VerifyPanel(r))
                    {
#ifdef CREW_PROBE
                        ++report.invalid;
#endif
                        continue;
                    }
                }
                else if (r.view == UINTPTR_MAX || (r.view && r.view != view))
                {
#ifdef CREW_PROBE
                    ++report.wrongView;
#endif
                    continue;
                }
                const auto it = present.find(id);
                if (it == present.end() && r.view != view)
                {
#ifdef CREW_PROBE
                    ++report.missing;
#endif
                    continue;
                }
                const bool active = it != present.end() && it->second;
                auto create = [&](const CutVolume &bounds) -> std::uintptr_t {
                    std::uintptr_t add = 0, source = 0;
                    alignas(16) std::array<float, 16> matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
                    Position lo{}, hi{};
                    for (unsigned k = 0; k < 3; ++k)
                    {
                        matrix[12 + k] = std::midpoint(bounds.meshMin[k], bounds.meshMax[k]);
                        lo[k] = bounds.meshMin[k] - matrix[12 + k];
                        hi[k] = bounds.meshMax[k] - matrix[12 + k];
                    }

                    /** @brief Native factory for a temporary cut volume. */
                    using Make = void *(*)(std::uintptr_t *, const float *, const Position *, const Position *,
                                           std::uint16_t, const std::uintptr_t *);
                    reinterpret_cast<Make>(g_image + kPanelBoxMaker.original)(&add, matrix.data(), &lo, &hi, 0,
                                                                              &source);
                    if (add)
                        owned.push_back(add);
                    CutVolume verified{};
                    return add && ReadCutVolume(add, verified) && SamePanel(verified, bounds) ? add : 0;
                };
                if (!r.packs.empty())
                {
                    if (it == present.end())
                        continue;
                    for (const auto &shape : r.packs)
                    {
                        if (shape.rotated != (pass == 1))
                            continue;
                        if (replay)
                        {
                            std::array<float, 16> m{};
                            if (!shape.hasTransform || !shape.probeNode || !Read(shape.probeNode + 0x80, m) ||
                                m != shape.world)
                            {
                                continue;
                            }
                        }
                        const auto floor = PackFloor(view, shape);
                        const auto parts =
                            floor ? PackGeometry::Parts(shape, *floor) : std::vector<PackGeometry::Box>{};
                        if (parts.empty() || packCount + parts.size() > 192 ||
                            entries.size() + parts.size() > 4096)
                        {
#ifdef CREW_PROBE
                            if (!floor)
                                ++report.noFloor;
                            else if (!parts.empty())
                                ++report.limit;
#endif
                            continue;
                        }
                        std::vector<std::uintptr_t> pending;
                        for (const auto &part : parts)
                        {
                            CutVolume v{};
                            v.meshMin = part.lo;
                            v.meshMax = part.hi;
                            auto box = create(v);
                            if (!box)
                                break;
                            pending.push_back(box);
                        }
                        if (pending.size() != parts.size())
                        {
#ifdef CREW_PROBE
                            ++report.failedBox;
#endif
                            continue;
                        }
                        for (std::size_t j = 0; j < parts.size(); ++j)
                        {
                            const auto box = pending[j];
                            CutVolume piece{};
                            piece.meshMin = parts[j].lo;
                            piece.meshMax = parts[j].hi;
                            if (replay && std::ranges::any_of(activeVolumes,
                                                              [&](const auto &v) { return SamePanel(v, piece); }))
                                continue;
                            entries.push_back(box);
                            ++packCount;
                        }
                    }
                    continue;
                }
                if (entries.size() + unsigned(!active) + unsigned(r.split) > 4096)
                {
#ifdef CREW_PROBE
                    ++report.limit;
#endif
                    continue;
                }
                const auto add = active ? id : it != present.end() ? id : create(r.bounds);
                bool needsOther = r.split;
                if (replay &&
                    std::ranges::any_of(activeVolumes, [&](const auto &v) { return SamePanel(v, r.second); }))
                    needsOther = false;
                const auto other = needsOther ? create(r.second) : 0;
#ifdef CREW_PROBE
                ReleaseProbe::note(
                    "PAIR ctx=%p ref=%08X box=%llX active=%d replay=%d first=%llX needOther=%d second=%llX",
                    context, r.ref, id, int(active), int(replay), add, int(needsOther), other);
#endif
                if (!add || (needsOther && !other))
                {
#ifdef CREW_PROBE
                    ++report.failedBox;
#endif
                    continue;
                }
                if (!active)
                    entries.push_back(add);
                if (other)
                {
                    entries.push_back(other);
                }
            }
#ifdef CREW_PROBE
        report.packed = packCount;
        report.queued = unsigned(entries.size() - saved.count);
        report.stage = report.queued ? "recheck" : "empty";
#endif
        // A view address can be reused on re-entry. Consume only this batch's bindings.
        {
            const std::lock_guard lock(g_panelMutex);
            for (const auto &[id, r] : records)
                if (r.view == view || present.contains(id))
                {
                    auto it = g_panels.find(id);
                    if (it != g_panels.end() && it->second.tick == r.tick && it->second.ref == r.ref)
                    {
                        if (r.split || !r.packs.empty())
                        {
                            it->second.consumed = true;
                            it->second.view = 0;
                            it->second.sibling = 0;
                        }
                        else
                            g_panels.erase(it);
                    }
                }
        }
        NativeArrayHeader now{};
        if (entries.size() == saved.count || !Read(target, now) || std::memcmp(&now, &saved, sizeof(now)))
            return;
        const auto size = static_cast<unsigned>(entries.size());
        const NativeArrayHeader updated{size, size, reinterpret_cast<std::uintptr_t>(entries.data())};
        list = target;
        std::memcpy(reinterpret_cast<void *>(list), &updated, sizeof(updated));
#ifdef CREW_PROBE
        report.published = report.queued;
        report.stage = "published";
#endif
    }
};
