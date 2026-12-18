// A cleared neighbor can be restored only if the replacement triangle survives and still points back across
// the same edge.
/**
 * @brief Convert a neighbor field address into a triangle index and side.
 *
 * @param address Address of the neighbor field being written.
 * @param triangles Base address of the triangle array.
 * @param count Triangle count.
 * @param[out] index Index of the containing triangle.
 * @param[out] side Local side index within that triangle.
 */
bool DecodeNeighbor(std::uintptr_t address, std::uintptr_t triangles, std::uint32_t count, std::size_t &index,
                    std::size_t &side) noexcept
{
    if (!triangles || address < triangles)
    {
        return false;
    }
    const auto offset = address - triangles;
    index = offset / sizeof(Triangle);
    const auto field = offset % sizeof(Triangle);
    constexpr auto neighbors = offsetof(Triangle, neighbors);
    if (index >= count || index >= kNoNeighbor || field < neighbors ||
        field >= neighbors + 3 * sizeof(std::uint16_t) || (field & 1))
    {
        return false;
    }
    side = (field - neighbors) / sizeof(std::uint16_t);
    return true;
}

/**
 * @brief Check the opposite face across a shared edge.
 *
 * @param arrays Current mesh storage descriptor.
 * @param repair Proposed reciprocal link repair.
 * @param a Face with the missing neighbor.
 * @param b Surviving replacement face.
 */
bool AcrossEdge(const MeshArrays &arrays, const Repair &repair, const Triangle &a, const Triangle &b) noexcept
{
    Vertex first{}, last{}, thirdA{}, thirdB{};
    if (!ReadVertex(arrays, repair.edge.firstVertex, first) || !ReadVertex(arrays, repair.edge.lastVertex, last) ||
        !ReadVertex(arrays, a.vertices[(repair.edge.side + 2) % 3], thirdA) ||
        !ReadVertex(arrays, b.vertices[(repair.replacement.side + 2) % 3], thirdB))
    {
        return false;
    }
    const auto x = last.x - first.x, y = last.y - first.y;
    const auto crossA = x * (thirdA.y - first.y) - y * (thirdA.x - first.x);
    const auto crossB = x * (thirdB.y - first.y) - y * (thirdB.x - first.x);
    constexpr float epsilon = 1e-6F;
    return std::isfinite(first.z) && std::isfinite(last.z) && std::isfinite(thirdA.z) && std::isfinite(thirdB.z) &&
           std::isfinite(crossA) && std::isfinite(crossB) &&
           ((crossA > epsilon && crossB < -epsilon) || (crossA < -epsilon && crossB > epsilon));
}

/**
 * @brief Restore a missing neighbor only if the surviving opposite side still points back.
 *
 * @param context Native mesh assembly context.
 * @param repair Pinned sides and expected replacement face.
 *
 * @note Recheck the backing arrays and use an atomic comparison so a later neighbor assignment is never
 *     overwritten.
 */
const char *RestoreLink(const void *context, const Repair &repair) noexcept
{
    const auto mesh = repair.edge.view - 0x40;
    if (!FindBuildMesh(context, [&](auto activeMesh) { return mesh == activeMesh; }))
    {
        return "mesh_left_build";
    }
    MeshArrays arrays{};
    Triangle edge{}, replacement{};
    if (!ReadArrays(mesh, false, arrays) || !ReadFace(arrays, repair.edge.triangle, edge) ||
        !ReadFace(arrays, repair.replacement.triangle, replacement))
    {
        return "mesh_changed";
    }
    if (RouteOptions::activeOnly && ((edge.flags | replacement.flags) & kInactiveFace))
        return "inactive_side";
    if (edge.vertices != repair.edgeVertices || replacement.vertices != repair.replacementVertices ||
        !IsReverseEdge(repair.edge, repair.replacement) || !InternalSide(edge, repair.edge.side) ||
        !InternalSide(replacement, repair.replacement.side) || edge.neighbors[repair.edge.side] != kNoNeighbor ||
        replacement.neighbors[repair.replacement.side] != repair.edge.triangle ||
        !AcrossEdge(arrays, repair, edge, replacement))
    {
        return "no_longer_reciprocal";
    }
    MeshArrays current{};
    if (!ReadArrays(mesh, false, current) || arrays != current)
    {
        return "mesh_changed";
    }
    const auto address = arrays.triangles + repair.edge.triangle * sizeof(Triangle) +
                         offsetof(Triangle, neighbors) + repair.edge.side * sizeof(std::uint16_t);
    MEMORY_BASIC_INFORMATION page{};
    if (address % alignof(SHORT) || !VirtualQuery(reinterpret_cast<const void *>(address), &page, sizeof(page)) ||
        page.State != MEM_COMMIT || (page.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        (page.Protect & 0xFF) != PAGE_READWRITE)
    {
        return "not_writable";
    }
    auto *slot = reinterpret_cast<volatile SHORT *>(address);
    const auto prior = InterlockedCompareExchange16(slot, static_cast<SHORT>(repair.replacement.triangle), -1);
    return prior == -1 ? "restored" : "changed_before_write";
}
