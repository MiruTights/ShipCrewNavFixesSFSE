// Keep a copy of the verified path and its mesh identity. A later controller update may replace the native
// solution in place.
using RouteGuard::Point;

/** @brief Route geometry and ownership evidence retained for a later replan. */
struct CheckedRoute
{
    TaskRoute::Key task{};
    RouteArea::Keys area;
    uint64_t verifiedAt{};
    float verifiedDistance{};
    std::uint64_t inheritedFrom = 0;
    std::uint64_t serial = 0, created = 0;
    std::uintptr_t request = 0, solution = 0;
    Point goal{};
    CorridorMemory::Verified mesh{};
    std::vector<Point> path;
    RouteGuard::Progress progress{};
};

/**
 * @brief Compute a stamp for the relevant route area.
 *
 * @param r Route whose geometry is being sampled.
 * @param[out] keys Area keys computed for the path.
 */
std::optional<CorridorMemory::Stamp> AreaStamp(const CheckedRoute &r, RouteArea::Keys &keys)
{
    return CorridorMemory::Capture<false>(
        CorridorFeedback::Portal{r.mesh.stamp.mesh},
        [](std::uintptr_t a, void *p, std::size_t size) {
            SIZE_T n = 0;
            return a && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(a), p, size, &n) &&
                   n == size;
        },
        [&](const auto &v, const auto &f) { keys = RouteArea::Scan(r.path, v, f); });
}

/**
 * @brief Capture geometry around the route for subsequent revalidation.
 *
 * @param[in,out] r Checked route receiving the current area evidence.
 */
void SaveArea(CheckedRoute &r)
{
    r.area.clear();
    auto live = AreaStamp(r, r.area);
    if (!live || *live != r.mesh.stamp)
        r.area.clear();
}
std::mutex g_guardLock;
ActorHistory<CheckedRoute, 8> g_checked;

/**
 * @brief Convert an engine location into route coordinates.
 *
 * @param l Location to convert to route coordinates.
 */
Point XYZ(const Location &l)
{
    return {l.x, l.y, l.z};
}

/**
 * @brief Copy a validated route from native solution storage.
 *
 * @param solution Native path solution address.
 * @param[out] points Validated path points in travel order.
 */
bool ReadRoute(std::uintptr_t solution, std::vector<Point> &points)
{
    unsigned count = 0, capacity = 0;
    std::uintptr_t data = 0;
    std::uint8_t flag = 1;
    if (!solution || !Read(solution + AL::abi.OffsetSolutionPartial, flag) || flag ||
        !Read(solution + AL::abi.OffsetSolutionCount, count) || count < 2 || count > 256 ||
        !Read(solution + AL::abi.OffsetSolutionCapacity, capacity) || capacity < count ||
        !Read(solution + AL::abi.OffsetSolutionPoints, data) || !data)
        return false;
    points.reserve(count);
    for (unsigned i = 0; i < count; ++i)
    {
        Location l{};
        if (!Read(data + i * kDetailedPointStride, l) || !Valid(l) || l.origin != UINT32_MAX)
            return false;
        points.push_back(XYZ(l));
    }
    return true;
}

/**
 * @brief Cache a verified route for its owning actor.
 *
 * @param p Captured request and actor context.
 * @param solution Native path solution address.
 * @param mesh Mesh associated with the installed route.
 */
void RememberRoute(const Pending &p, std::uintptr_t solution, const CorridorMemory::Verified &mesh)
{
    CheckedRoute saved;
    if (!ReadRoute(solution, saved.path) || RouteGuard::Distance(saved.path.back(), XYZ(p.goal)) > .24f)
        return;
    saved.task = p.task;
    saved.serial = p.serial;
    saved.request = p.request;
    saved.solution = solution;
    saved.goal = XYZ(p.goal);
    saved.created = GetTickCount64();
    saved.progress.tick = saved.created;
    saved.mesh = mesh;
    SaveArea(saved);
    std::lock_guard lock(g_guardLock);
    g_checked.Push(p.actorID, std::move(saved));
}

/**
 * @brief Extract the available prefix of a partial solution.
 *
 * @param solution Native path solution address.
 * @param[out] points Available points from the incomplete path.
 */
bool ReadPartialPath(std::uintptr_t solution, std::vector<Point> &points)
{
    unsigned count = 0, capacity = 0;
    std::uintptr_t data = 0;
    std::uint8_t flag = 1;
    if (!solution || !Read(solution + AL::abi.OffsetSolutionPartial, flag) || flag > 1 ||
        !Read(solution + AL::abi.OffsetSolutionCount, count) || count < 2 || count > 256 ||
        !Read(solution + AL::abi.OffsetSolutionCapacity, capacity) || capacity < count ||
        !Read(solution + AL::abi.OffsetSolutionPoints, data) || !data)
        return false;
    points.reserve(count);
    for (unsigned i = 0; i < count; ++i)
    {
        Location l{};
        if (!Read(data + i * kDetailedPointStride, l) || !Valid(l) || l.origin != UINT32_MAX)
            return false;
        points.push_back(XYZ(l));
    }
    return true;
}
