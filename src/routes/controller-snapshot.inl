// Read both the incoming solution and the one the follower is currently using.
struct SwapSnapshot
{
    std::uintptr_t request = 0, solution = 0, vtable = 0;
    bool requestKnown = false, pathKnown = false;
    Location start{}, goal{}, first{}, last{};
    unsigned count = 0;
    std::uint8_t flag = 0;
};
SwapSnapshot Snapshot(std::uintptr_t request, std::uintptr_t solution)
{
    SwapSnapshot x;
    x.request = request;
    x.solution = solution;
    Read(request, x.vtable);
    x.requestKnown = request && Read(request + 0x18, x.start) && Read(request + 0x60, x.goal) && Valid(x.start) &&
                     Valid(x.goal);
    unsigned capacity = 0;
    std::uintptr_t data = 0;
    x.pathKnown = solution && Read(solution + 0x90, x.count) && x.count && x.count <= 16384 &&
                  Read(solution + 0x94, capacity) && x.count <= capacity && Read(solution + 0x98, data) && data &&
                  Read(solution + 0xA4, x.flag) && Read(data, x.first) &&
                  Read(data + 0x58 * (x.count - 1), x.last) && Valid(x.first) && Valid(x.last);
    return x;
}
SwapSnapshot SlotSnapshot(const void *requestSlot, const void *solutionSlot)
{
    std::uintptr_t request = 0, solution = 0;
    Read(reinterpret_cast<std::uintptr_t>(requestSlot), request);
    Read(reinterpret_cast<std::uintptr_t>(solutionSlot), solution);
    return Snapshot(request, solution);
}
SwapSnapshot FollowerSnapshot(std::uintptr_t follower)
{
    std::uintptr_t request = 0, solution = 0;
    Read(follower + 0x238, request);
    Read(follower + 0x240, solution);
    return Snapshot(request, solution);
}
