// Build a seam edit on a copy and verify capacity and identity before changing native arrays.
/**
 * @brief Check whether a complete destination range can be written.
 *
 * @param address First destination byte.
 * @param size Number of bytes requiring write access.
 */
bool WritableSpan(std::uintptr_t address, std::size_t size) noexcept
{
    MEMORY_BASIC_INFORMATION page{};
    if (!address || !size || !VirtualQuery(reinterpret_cast<const void *>(address), &page, sizeof(page)) ||
        page.State != MEM_COMMIT || page.Protect != PAGE_READWRITE)
    {
        return false;
    }
    const auto offset = address - reinterpret_cast<std::uintptr_t>(page.BaseAddress);
    return offset < page.RegionSize && size <= page.RegionSize - offset;
}

/**
 * @brief Publish rebuilt faces through the native triangle storage after validation.
 *
 * @param mesh Navigation mesh address.
 * @param context Native mesh assembly context.
 * @param finalPass When true, process supported openings without repeating seam subdivision.
 * @param proofs Optional collision evidence for floor openings.
 */
void WeldCombinedMesh(std::uintptr_t mesh, void *context, bool finalPass,
                      const std::vector<Geometry::SurfaceProof> *proofs)
{
    MeshArrays arrays{}, checked{};
    if (!ReadArrays(mesh, false, arrays))
    {
        return;
    }
    std::vector<Vertex> vertices(arrays.vertexCount);
    std::vector<Triangle> triangles(arrays.triangleCount);
    if (!ReadBytes(arrays.vertices, vertices.data(), vertices.size() * sizeof(Vertex)) ||
        !ReadBytes(arrays.triangles, triangles.data(), triangles.size() * sizeof(Triangle)) ||
        !ReadArrays(mesh, false, checked) || checked != arrays)
    {
        return;
    }
    auto result = finalPass ? SeamWeld::Result{} : SeamWeld::Build(vertices, triangles, g_maxSeamOverlapMeters);
#if defined(CREW_PROBE) || defined(CREW_TRACE)
    WeldReport report{mesh, vertices, triangles, result, !finalPass};
#endif
    unsigned repairedOpenings = 0;
    std::vector<Geometry::SurfaceProof> pendingSupports;
    if (proofs && finalPass && Geometry::repairSurfaces)
    {
        std::vector<FloorOpenings::Box> boxes;
        if (!ObstacleBoxes(context, mesh, boxes))
            return;
        auto trial = triangles;
        for (auto &h : FloorOpenings::find(vertices, triangles))
        {
            auto [x, y, z] = h.center;
            auto found =
                std::ranges::find_if(*proofs, [&](auto &p) { return p.center == h.center && p.half == h.half; });
#ifdef CREW_PROBE
            if (found == proofs->end())
                ReleaseProbe::note("GLASS_NO_PROOF mesh=%llX pos=%.3f,%.3f,%.3f", mesh, x, y, z);
#endif
            if (found == proofs->end())
                continue;
            if (!ShipPhysics::verifySurfaceSupport(*found))
            {
#ifdef CREW_PROBE
                ReleaseProbe::note("GLASS_STALE mesh=%llX body=%08X phase=append", mesh, found->body.id);
#endif
                continue;
            }
            bool blocked = false;
            for (auto &b : boxes)
            {
                if (b.high[0] <= x - h.half || b.low[0] >= x + h.half || b.high[1] <= y - h.half ||
                    b.low[1] >= y + h.half)
                    continue;
                if (b.high[2] > z + .035f && b.low[2] < z + 1.95f)
                {
                    blocked = true;
                    break;
                }
            }
            const char *why = blocked ? "headroom" : FloorOpenings::check(h, vertices, trial);
#ifdef CREW_PROBE
            ReleaseProbe::note("GLASS_PATCH mesh=%llX body=%08X check=%s", mesh, found->body.id, why);
#endif
            if (std::string_view(why) == "ready" && repairedOpenings < 32)
            {
                FloorOpenings::append(h, trial);
                pendingSupports.push_back(*found);
                ++repairedOpenings;
            }
        }
        if (repairedOpenings)
            result.triangles.swap(trial);
    }
    if (result.joins.empty() && !repairedOpenings)
    {
        return;
    }
    if (!ReadArrays(mesh, false, checked) || checked != arrays)
    {
        return;
    }
    const auto storage = mesh + AL::abi.OffsetBuilderMeshTriangleArray;
    NativeArrayHeader header{};
    const auto needed = static_cast<std::uint32_t>(result.triangles.size());
    if (!Read(storage, header) || header.count != arrays.triangleCount || header.entries != arrays.triangles ||
        header.capacity < header.count || header.capacity > 0x20000 || !WritableSpan(storage, sizeof(header)))
    {
        return;
    }
    if (header.capacity < needed)
    {
        // Same engine grow method and stride used by its triangle append.
        // It reserves storage without publishing any new triangle IDs.
        const auto reserve = reinterpret_cast<GrowTriangleArrayFn>(g_image + kGrowTriangleArray);
        if (!reserve(reinterpret_cast<void *>(storage), needed, header.count, 0, 0, sizeof(Triangle)))
        {
            return;
        }
    }
    if (!Read(storage, header) || header.count != arrays.triangleCount || header.capacity < needed ||
        !WritableSpan(header.entries, needed * sizeof(Triangle)))
    {
        return;
    }
    for (auto &proof : pendingSupports)
        if (!ShipPhysics::verifySurfaceSupport(proof))
        {
#ifdef CREW_PROBE
            ReleaseProbe::note("GLASS_STALE mesh=%llX body=%08X phase=publish", mesh, proof.body.id);
#endif
            return;
        }
    std::memcpy(reinterpret_cast<void *>(header.entries), result.triangles.data(), needed * sizeof(Triangle));
    *reinterpret_cast<std::uint32_t *>(storage) = needed;
#if defined(CREW_PROBE) || defined(CREW_TRACE)
#ifdef CREW_PROBE
    // A build event alone does not prove that a mesh was modified.
    ReleaseProbe::record("SCOPE_WRITE ctx=%p mesh=%llX final=%d before=%u after=%u openings=%u", context, mesh,
                         int(finalPass), unsigned(arrays.triangleCount), unsigned(needed), repairedOpenings);
    if (repairedOpenings)
        ReleaseProbe::note("GLASS_WRITE mesh=%llX openings=%u triangles=%u", mesh, repairedOpenings,
                           unsigned(needed));
#endif
    report.published = true;
#endif
}
