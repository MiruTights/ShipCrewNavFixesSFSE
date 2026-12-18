// Compare the obstacle footprint against the height of each overlapping floor triangle, including sloped
// surfaces.
bool InternalSide(const Triangle &triangle, std::size_t side) noexcept
{
    return (triangle.flags & (kDeletedTriangle | (1U << side))) == 0;
}
bool ReadFace(const MeshArrays &arrays, std::size_t index, Triangle &face) noexcept
{
    return index < arrays.triangleCount && Read(arrays.triangles + index * sizeof(Triangle), face);
}
EdgePin Pin(std::uintptr_t view, std::size_t index, std::size_t side, const Triangle &face) noexcept
{
    return {view, index, side, face.vertices[side], face.vertices[(side + 1) % 3]};
}
bool IsReverseEdge(const EdgePin &a, const EdgePin &b) noexcept
{
    return a.firstVertex == b.lastVertex && a.lastVertex == b.firstVertex;
}
bool ReadVertex(const MeshArrays &arrays, std::uint16_t index, Vertex &vertex) noexcept
{
    return index < arrays.vertexCount && Read(arrays.vertices + index * sizeof(Vertex), vertex);
}
bool ReadCutVolume(std::uintptr_t obstacle, CutVolume &volume) noexcept
{
    std::uintptr_t vtable = 0;
    return Read(obstacle, vtable) && vtable == g_image + kObstacleVtable && Read(obstacle + 0x40, volume.origin) &&
           Read(obstacle + 0xE0, volume.localMin) && Read(obstacle + 0xF0, volume.localMax) &&
           Read(obstacle + 0x100, volume.meshMin) && Read(obstacle + 0x110, volume.meshMax);
}
using Point = std::array<double, 3>;
double Dot(const Position &axis, const Point &point) noexcept
{
    return axis[0] * point[0] + axis[1] * point[1] + axis[2] * point[2];
}
bool ReadFootprint(std::uintptr_t obstacle, const CutVolume &volume, const Position &padding,
                   CutFootprint &footprint) noexcept
{
    footprint.origin = volume.origin;
    if (!Read(obstacle + 0x90, footprint.axes[0]) || !Read(obstacle + 0xA0, footprint.axes[1]))
    {
        return false;
    }
    for (std::size_t i = 0; i < 3; ++i)
    {
        if (!std::isfinite(volume.origin[i]) || !std::isfinite(volume.localMin[i]) ||
            !std::isfinite(volume.localMax[i]) || volume.localMin[i] > volume.localMax[i] ||
            !std::isfinite(volume.meshMin[i]) || !std::isfinite(volume.meshMax[i]) ||
            volume.meshMin[i] > volume.meshMax[i] || !std::isfinite(padding[i]) || padding[i] < 0)
        {
            return false;
        }
    }
    // Use the actual cutting planes, plus a numerical margin. The wider
    // XY padding belongs to native candidate selection, not the volume.
    for (std::size_t i = 0; i < footprint.axes.size(); ++i)
    {
        const auto &axis = footprint.axes[i];
        const auto lengthSquared = Dot(axis, {axis[0], axis[1], axis[2]});
        if (!std::isfinite(lengthSquared) || std::abs(lengthSquared - 1.0) > 0.01)
        {
            return false;
        }
        footprint.min[i] = volume.localMin[i] * lengthSquared - kCutGeometryTolerance;
        footprint.max[i] = volume.localMax[i] * lengthSquared + kCutGeometryTolerance;
    }
    const auto &y = footprint.axes[1];
    if (std::abs(Dot(footprint.axes[0], {y[0], y[1], y[2]})) > 0.01)
    {
        return false;
    }
    footprint.top = volume.meshMax[2] + g_cutTopAllowance + padding[2] + kCutGeometryTolerance;
    return true;
}
bool EntireOverlapAbove(std::array<Point, 8> polygon, const CutFootprint &footprint) noexcept
{
    if (std::max({polygon[0][2], polygon[1][2], polygon[2][2]}) <= footprint.top)
    {
        return false;
    }
    std::size_t count = 3;
    for (std::size_t plane = 0; plane < 4; ++plane)
    {
        const auto axisIndex = plane / 2;
        const auto &axis = footprint.axes[axisIndex];
        const bool lower = plane % 2 == 0;
        const auto limit = lower ? footprint.min[axisIndex] : footprint.max[axisIndex];
        const auto origin = Dot(axis, {footprint.origin[0], footprint.origin[1], footprint.origin[2]});
        const auto distance = [&](const Point &point) {
            const auto projected = Dot(axis, point) - origin;
            return lower ? projected - limit : limit - projected;
        };
        std::array<Point, 8> next{};
        std::size_t size = 0;
        auto from = polygon[count - 1];
        auto fromDistance = distance(from);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto &to = polygon[i];
            const auto toDistance = distance(to);
            if (size > next.size() - 2)
            {
                return false;
            }
            if ((fromDistance < 0 && toDistance > 0) || (fromDistance > 0 && toDistance < 0))
            {
                const auto fraction = fromDistance / (fromDistance - toDistance);
                next[size++] = {std::lerp(from[0], to[0], fraction), std::lerp(from[1], to[1], fraction),
                                std::lerp(from[2], to[2], fraction)};
            }
            if (toDistance >= 0)
            {
                next[size++] = to;
            }
            from = to;
            fromDistance = toDistance;
        }
        if (size == 0)
        {
            return false;
        }
        polygon = next;
        count = size;
    }
    // Height varies linearly across this clipped convex polygon. It is
    // enough to test the corners, including intersections on sloped faces.
    return std::all_of(polygon.begin(), polygon.begin() + count,
                       [&](const auto &corner) { return corner[2] > footprint.top; });
}
bool CandidateAboveVolume(const MeshArrays &arrays, std::uint16_t index, const CutFootprint &footprint) noexcept
{
    Triangle triangle{};
    if (!ReadFace(arrays, index, triangle))
    {
        return false;
    }
    std::array<Point, 8> polygon{};
    for (std::size_t i = 0; i < triangle.vertices.size(); ++i)
    {
        Vertex vertex{};
        if (!ReadVertex(arrays, triangle.vertices[i], vertex) || !std::isfinite(vertex.x) ||
            !std::isfinite(vertex.y) || !std::isfinite(vertex.z))
        {
            return false;
        }
        polygon[i] = {vertex.x, vertex.y, vertex.z};
    }
    return EntireOverlapAbove(polygon, footprint);
}
