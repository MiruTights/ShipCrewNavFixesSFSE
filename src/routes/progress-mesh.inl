/** @brief Mesh identity and geometry used to validate progress. */
struct ProgressMesh
{
    TaskRoute::Key key{};
    CorridorMemory::Verified mesh{};
    std::uint64_t tick{}, serial{};
};
ActorHistory<ProgressMesh, 4> progressMeshes;
// A geometry witness only. Never inherit another actor's route, key or goal.
/** @brief Mesh evidence associated with one ship interior. */
struct CabinRecord
{
    unsigned cell{}, ship{};
    uint64_t tick{}, serial{};
    CorridorMemory::Stamp stamp{};
};
std::array<CabinRecord, 32> cabinRecords{};
unsigned cabinCursor = 0;
ActorHistory<CheckedRoute, 8> progressPaths, installedFull;

/**
 * @brief Refresh the recorded cabin mesh for route validation.
 *
 * @param p Captured request and actor context.
 */
void TrackMesh(const Pending &p) noexcept
{
    if (RouteOptions::revalidate && p.serial && p.retry.cabin && p.retry.ship &&
        g_segmentState.retryRequest == p.request && g_segmentState.routeMesh && g_segmentState.fullChain &&
        g_segmentState.routeMesh->source == p.serial)
    {
        try
        {
            std::lock_guard lock(g_guardLock);
            cabinRecords[cabinCursor++ % cabinRecords.size()] = {p.retry.cabin, p.retry.ship, GetTickCount64(),
                                                                 p.serial, g_segmentState.routeMesh->stamp};
        }
        catch (...)
        {
        }
    }
    if ((!partialEnabled && !taskEnabled) || !p.serial || !g_segmentState.routeMesh || !g_segmentState.fullChain ||
        g_segmentState.retryRequest != p.request || !p.task.matches(p.task))
        return;
    try
    {
        ProgressMesh x{p.task, *g_segmentState.routeMesh, GetTickCount64(), p.serial};
        std::lock_guard lock(g_guardLock);
        progressMeshes.Push(p.actorID, std::move(x));
    }
    catch (...)
    {
    }
}
