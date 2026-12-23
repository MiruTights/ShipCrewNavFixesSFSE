// The component builder creates a 2D grid before HookFinalize. Extend it only for
// supported faces published after that build, while the mesh still belongs to this job.
namespace SurfaceIndex
{
/** @brief Native grid embedded in a mesh view. Buckets hold 16-bit face IDs. */
struct Grid
{
    unsigned side;
    float stepX, stepY;
    Position low, high;
    unsigned padding;
    uintptr_t buckets;
};
static_assert(offsetof(Grid, buckets) == 0x28);

/** @brief Count new IDs already present in the native buckets. Never resize a bucket here.
 * @param grid Verified native grid header.
 * @param first First newly appended face.
 * @param end Exclusive mesh triangle count.
 * @param[out] mask One bit per new face seen in at least one bucket.
 */
bool coverage(const Grid &grid, unsigned first, unsigned end, uint64_t &mask)
{
    mask = 0;
    std::vector<uint16_t> ids;
    size_t budget = size_t(end) * grid.side * grid.side;
    for (unsigned i = 0; i < grid.side * grid.side; ++i)
    {
        NativeArrayHeader bucket{};
        if (!Read(grid.buckets + i * sizeof(bucket), bucket) || bucket.count > bucket.capacity ||
            bucket.count > end || bucket.count > budget || bucket.capacity > 65536 ||
            (bucket.capacity && !WritableSpan(bucket.entries, size_t(bucket.capacity) * sizeof(uint16_t))) ||
            (!bucket.capacity && bucket.entries))
            return false;
        if (!bucket.count)
            continue;
        budget -= bucket.count;
        if (!bucket.entries)
            return false;
        ids.resize(bucket.count);
        if (!ReadBytes(bucket.entries, ids.data(), ids.size() * sizeof(uint16_t)))
            return false;
        for (auto id : ids)
        {
            if (id >= end)
                return false;
            if (id >= first)
                mask |= uint64_t{1} << (id - first);
        }
    }
    return true;
}

/** @brief Ask the engine's grid builder to index a contiguous batch once.
 * @param mesh Owner of the completed single-component mesh.
 * @param before Number of faces before the late repair.
 * @param openings Number of physically approved openings in the batch.
 * @return Outcome for the diagnostic build. Invalid inputs skip insertion without rebuilding the grid.
 */
const char *extend(uintptr_t mesh, unsigned before, size_t openings)
{
    if (!AL::Sites::IndexRange || !AL::Sites::IndexBounds ||
        !Matches(Site{AL::Sites::IndexRange, AL::at<133989>}) ||
        !Matches(Site{AL::Sites::IndexBounds, AL::at<133990>}))
        return "entry";
    MeshArrays a{};
    if (!before || !ReadArrays(mesh, false, a) || a.triangleCount > UINT16_MAX || a.triangleCount <= before ||
        a.triangleCount - before > 64 || (a.triangleCount - before) % 2 ||
        (a.triangleCount - before) / 2 > openings)
        return "range";
    const auto view = mesh + AL::abi.OffsetBuilderMeshView;
    Grid grid{};
    if (!Read(view + AL::abi.OffsetViewGrid, grid) || !grid.side || grid.side > 12 || !grid.buckets ||
        !std::isfinite(grid.stepX) || !std::isfinite(grid.stepY) || !(grid.stepX > 0 && grid.stepY > 0))
        return "grid";
    uint64_t allocated{};
    if (!Read(grid.buckets - 8, allocated) || allocated != grid.side * grid.side ||
        !WritableSpan(grid.buckets, allocated * sizeof(NativeArrayHeader)))
        return "storage";
    for (unsigned j = 0; j < 2; ++j)
    {
        float size = grid.high[j] - grid.low[j];
        if (!std::isfinite(size) || !(size > 0) ||
            std::abs(size - grid.side * (j ? grid.stepY : grid.stepX)) > .01f)
            return "extent";
    }
    for (unsigned i = before; i < a.triangleCount; ++i)
    {
        Triangle face{};
        if (!Read(a.triangles + i * sizeof(Triangle), face) || (face.flags & 0x28))
            return "face";
        for (auto id : face.vertices)
        {
            Vertex v{};
            if (id >= a.vertexCount || !Read(a.vertices + id * sizeof(Vertex), v) ||
                !(v.x >= grid.low[0] && v.x <= grid.high[0] && v.y >= grid.low[1] && v.y <= grid.high[1]))
                return "outside";
        }
    }
    uint64_t mask{};
    if (!coverage(grid, before, a.triangleCount, mask))
        return "buckets";
    if (mask)
        return "already_present";
    MeshArrays live{};
    Grid current{};
    if (!ReadArrays(mesh, false, live) || live != a || !Read(view + AL::abi.OffsetViewGrid, current) ||
        std::memcmp(&current, &grid, sizeof(grid)))
        return "stale";
    // ID 133988 initializes the grid and delegates [0, count-1] to ID 133989.
    // Reuse only that inner operation. Rebuilding the owner would free existing buckets.
    using InsertRange = bool (*)(uintptr_t, uint16_t, uint16_t);
    if (!reinterpret_cast<InsertRange>(g_image + AL::at<133989>)(view, uint16_t(before),
                                                                 uint16_t(a.triangleCount - 1)))
        return "native_failed";
    if (!Read(view + AL::abi.OffsetViewGrid, current) || current.buckets != grid.buckets ||
        current.side != grid.side || !coverage(current, before, a.triangleCount, mask))
        return "unverified";
    // Never retry a partially filled batch. Duplicate IDs invalidate the native candidate list.
    return mask == (UINT64_MAX >> (64 - (a.triangleCount - before))) ? "indexed" : "incomplete";
}
} // namespace SurfaceIndex
