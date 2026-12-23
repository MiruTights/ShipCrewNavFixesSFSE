// Read both the incoming solution and the one the follower is currently using.
/** @brief Request and solution read together at a controller transition. */
struct SwapSnapshot
{
    std::uintptr_t request = 0, solution = 0, vtable = 0;
    bool requestKnown = false, pathKnown = false;
    Location start{}, goal{}, first{}, last{};
    unsigned count = 0;
    std::uint8_t flag = 0;
};

/**
 * @brief Capture movement state for a request and solution pair.
 *
 * @param request Native movement request address.
 * @param solution Native path solution address.
 */
SwapSnapshot Snapshot(std::uintptr_t request, std::uintptr_t solution)
{
    SwapSnapshot x;
    x.request = request;
    x.solution = solution;
    Read(request, x.vtable);
    x.requestKnown = request && Read(request + AL::abi.OffsetRequestStart, x.start) &&
                     Read(request + AL::abi.OffsetRequestGoal, x.goal) && Valid(x.start) && Valid(x.goal);
    unsigned capacity = 0;
    std::uintptr_t data = 0;
    x.pathKnown = solution && Read(solution + AL::abi.OffsetSolutionCount, x.count) && x.count &&
                  x.count <= 16384 && Read(solution + AL::abi.OffsetSolutionCapacity, capacity) &&
                  x.count <= capacity && Read(solution + AL::abi.OffsetSolutionPoints, data) && data &&
                  Read(solution + AL::abi.OffsetSolutionPartial, x.flag) && Read(data, x.first) &&
                  Read(data + AL::abi.StridePathPoint * (x.count - 1), x.last) && Valid(x.first) && Valid(x.last);
    return x;
}

/**
 * @brief Read the incoming slots before native installation.
 *
 * @param requestSlot Address of the incoming request pointer.
 * @param solutionSlot Address of the incoming solution pointer.
 */
SwapSnapshot SlotSnapshot(const void *requestSlot, const void *solutionSlot)
{
    std::uintptr_t request = 0, solution = 0;
    Read(reinterpret_cast<std::uintptr_t>(requestSlot), request);
    Read(reinterpret_cast<std::uintptr_t>(solutionSlot), solution);
    return Snapshot(request, solution);
}

/**
 * @brief Read the request and solution actually held by the follower.
 *
 * @param follower Movement controller associated with the actor.
 */
SwapSnapshot FollowerSnapshot(std::uintptr_t follower)
{
    std::uintptr_t request = 0, solution = 0;
    Read(follower + AL::abi.OffsetFollowerActive, request);
    Read(follower + AL::abi.OffsetFollowerSolution, solution);
    return Snapshot(request, solution);
}
