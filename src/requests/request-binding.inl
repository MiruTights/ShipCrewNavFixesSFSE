// Register ship requests and bind them to a movement controller. Request storage can be reused, so validate
// the actor, task and goal before inheriting a serial.
/**
 * @brief Capture request identity and navigation context at native setup.
 *
 * @param actor Actor reference address.
 * @param requestSlot Address of the incoming request pointer.
 * @param start Requested starting location.
 * @param goal Requested destination before projection.
 * @param radius Movement radius in meters.
 * @param flags Native request flags.
 * @param auxiliary Additional setup data forwarded unchanged.
 *
 * @note The engine may reuse a request address. Correlate later observations with the recorded owner and
 *     submission serial.
 */
void HookSetup(void *actor, void *const *requestSlot, const void *start, const void *goal, float radius,
               std::uint8_t flags, const void *auxiliary)
{
    std::uintptr_t request = 0;
    std::uint32_t formId = 0;
    const auto actorAddress = reinterpret_cast<std::uintptr_t>(actor);
    Read(reinterpret_cast<std::uintptr_t>(requestSlot), request);

    const bool selected = actorAddress && Read(actorAddress + AL::abi.OffsetFormId, formId) && formId &&
                          formId != 0x14 &&
                          MovementActor(actorAddress + AL::abi.OffsetActorMovement) == actorAddress;
    Location inputStart{}, inputGoal{};
    const bool hasInput = selected && Read(reinterpret_cast<std::uintptr_t>(start), inputStart) &&
                          Read(reinterpret_cast<std::uintptr_t>(goal), inputGoal) && Valid(inputStart) &&
                          Valid(inputGoal);
    if (request)
    {
        std::lock_guard lock(g_pendingLock);
        g_pending.Forget(request);
    }
    g_setup(actor, requestSlot, start, goal, radius, flags, auxiliary);
    Pending pending{.request = request, .submitted = GetTickCount64()};
    pending.actor = actorAddress;
    Read(request, pending.vtable);
    if (!request || !hasInput || !Read(request + AL::abi.OffsetRequestStart, pending.start) ||
        !Read(request + AL::abi.OffsetRequestGoal, pending.goal))
    {
#ifdef CREW_PROBE
        if (selected)
            ScopeAudit::trace(actorAddress, "setup", request, "descriptor");
#endif
        return;
    }

#ifdef CREW_PROBE
    ReleaseProbe::record("SCOPE_INPUT actor=%08X req=%llX type=%llX flags=%u start=%.2f,%.2f,%.2f origin=%08X "
                         "goal=%.2f,%.2f,%.2f endOrigin=%08X",
                         formId, request, pending.vtable >= g_base ? pending.vtable - g_base : 0, unsigned(flags),
                         pending.start.x, pending.start.y, pending.start.z, pending.start.origin, pending.goal.x,
                         pending.goal.y, pending.goal.z, pending.goal.origin);
#endif
    pending.actorID = formId;
    if (!Valid(pending.start) || !Valid(pending.goal) || pending.start.origin != UINT32_MAX ||
        pending.goal.origin != UINT32_MAX)
    {
#ifdef CREW_PROBE
        if (selected)
            ScopeAudit::trace(actorAddress, "setup", request, "location_or_origin");
#endif
        return;
    }
    auto *player = RE::PlayerCharacter::GetSingleton();
    std::uintptr_t actorCell = 0;
    if (!player || !Read(actorAddress + AL::abi.OffsetReferenceParentCell, actorCell) || !actorCell ||
        Ptr(reinterpret_cast<std::uintptr_t>(player) + AL::abi.OffsetReferenceParentCell) != actorCell)
    {
#ifdef CREW_PROBE
        if (selected)
            ScopeAudit::trace(actorAddress, "setup", request, "different_cell");
#endif
        return;
    }
    auto *ship = player->GetSpaceship(true);
    if (!ship || !Read(actorCell + AL::abi.OffsetFormId, pending.retry.cabin) ||
        (pending.retry.cabin >> 24) != 0xFF)
    {
#ifdef CREW_PROBE
        if (selected)
            ScopeAudit::trace(actorAddress, "setup", request, ship ? "cell_id" : "no_ship");
#endif
        return;
    }
    std::uintptr_t interior = 0;
    std::uint8_t kind = 0;
    if (!Read(actorCell + AL::abi.OffsetCellDescriptor, interior) || !interior ||
        !Read(interior + AL::abi.OffsetInteriorKind, kind) || kind != 1)
    {
#ifdef CREW_PROBE
        if (selected)
            ScopeAudit::trace(actorAddress, "setup", request, "interior_kind");
#endif
        return;
    }
#ifdef CREW_PROBE
    // Keep observing actors even when the ship request registry is disabled.
    if (!ScopeAudit::shipFixes)
    {
        ScopeAudit::trace(actorAddress, "setup", request, "ship_disabled");
        return;
    }
#endif
    pending.retry.ship = ship->GetFormID();
    pending.requestSlot = reinterpret_cast<uintptr_t>(requestSlot);
    pending.actorCell = actorCell;
    pending.moveController = Ptr(actorAddress + AL::abi.OffsetActorController);
    pending.requestFlags = flags;
    pending.task = CurrentTask(pending);
    if (!pending.retry.ship)
    {
#ifdef CREW_PROBE
        if (selected)
            ScopeAudit::trace(actorAddress, "setup", request, "ship_id");
#endif
        return;
    }
    {
        std::lock_guard lock(g_pendingLock);
        pending.serial = ++g_serial;
        g_pending.Register(pending);
    }
#ifdef CREW_TRACE
    Flight::track(pending, reinterpret_cast<uintptr_t>(player));
#endif
#ifdef CREW_PROBE
    ScopeAudit::trace(actorAddress, "setup", request, "admitted", pending.retry.ship);
    Lifecycle::registered(pending, inputGoal);
#endif
    EarlyPlan::Submitted(pending);
    Warp::remember(pending, actorCell, reinterpret_cast<uintptr_t>(player));
    ShipWander::Registered(pending);
    ShipWander::Restart::Invalidate(pending);
    WanderEndpoints::Register(pending);
}

/**
 * @brief Check whether a type address belongs to the game image.
 *
 * @param type Candidate type address to check against the image.
 */
bool GameType(std::uintptr_t type)
{
    return AL::runtime.table(g_base, type);
}

/**
 * @brief Validate the actor associated with a movement controller.
 *
 * @param pending Captured request and actor context.
 * @param follower Movement controller associated with the actor.
 * @param binding Captured controller identity to validate.
 */
bool BoundActor(const Pending &pending, std::uintptr_t follower, const FollowerBinding &binding)
{
    if (!binding.type || !binding.interfaceType || !binding.controller || !pending.actor || !follower)
        return false;
    std::uintptr_t type = 0, interfaceType = 0, controller = 0, owner = 0, ownerType = 0;
    unsigned form = 0;
    if (!Read(follower, type) || type != binding.type ||
        !Read(follower + AL::abi.OffsetFollowerInterface, interfaceType) ||
        interfaceType != binding.interfaceType ||
        !Read(pending.actor + AL::abi.OffsetActorController, controller) || controller != binding.controller ||
        !Read(pending.actor + AL::abi.OffsetFormId, form) || form != pending.actorID ||
        MovementActor(pending.actor + AL::abi.OffsetActorMovement) != pending.actor ||
        !Read(follower + AL::abi.OffsetFollowerOwner, owner) || !Read(owner, ownerType) || !GameType(ownerType))
        return false;
    // A directly decoded different actor always invalidates the cached binding.
    const auto direct = MovementActor(owner);
    return !direct || direct == pending.actor;
}

/**
 * @brief Collect evidence that the controller owns the submitted request.
 *
 * @param pending Captured request and actor context.
 */
RequestIdentity::Ownership RequestOwnership(const Pending &pending)
{
    RequestIdentity::Ownership proof;
    proof.shipLocal = pending.retry.ship && pending.retry.cabin;
    if (!proof.shipLocal || !pending.follower || !pending.actor)
        return proof;
    std::uintptr_t owner = 0, active = 0, queued = 0, cell = 0;
    unsigned form = 0, cellId = 0;
    Read(pending.follower + AL::abi.OffsetFollowerOwner, owner);
    Read(pending.follower + AL::abi.OffsetFollowerActive, active);
    Read(pending.follower + AL::abi.OffsetFollowerPending, queued);
    proof.held = active == pending.request || queued == pending.request;
    proof.actor =
        Read(pending.actor + AL::abi.OffsetFormId, form) && form == pending.actorID &&
        (MovementActor(owner) == pending.actor || BoundActor(pending, pending.follower, pending.binding));
    proof.cell = Read(pending.actor + AL::abi.OffsetReferenceParentCell, cell) &&
                 Read(cell + AL::abi.OffsetFormId, cellId) && cellId == pending.retry.cabin;
    return proof;
}
namespace WanderEndpoints
{
/**
 * @brief Check ownership before reusing cached request state.
 *
 * @par Parameters in declaration order
 * 1. Captured request and actor context.
 */
bool ownsRequest(const Pending &) noexcept;
} // namespace WanderEndpoints

#include "requests/travel-binding.inl"

/**
 * @brief Find the retained context for a native request.
 *
 * @param request Native movement request address.
 */
Pending FindPending(std::uintptr_t request)
{
    if (!request)
        return {};
    Pending pending{};
    const auto now = GetTickCount64();
    {
        const std::lock_guard lock(g_pendingLock);
        if (const auto *entry = g_pending.Find(request))
            pending = *entry;
    }
    Location start{}, goal{};
    std::uintptr_t type = 0;
    if (!pending.serial || !Read(request + AL::abi.OffsetRequestStart, start) ||
        !Read(request + AL::abi.OffsetRequestGoal, goal) || !Read(request, type))
        return {};
    const auto age = now >= pending.submitted ? now - pending.submitted : UINT64_MAX;
    const bool changed = !RequestIdentity::Same(start, pending.start) || age > 30000;
    const auto owner = changed ? RequestOwnership(pending) : RequestIdentity::Ownership{};
    auto match =
        RequestIdentity::Check(pending.start, pending.goal, start, goal, pending.vtable, type, age, owner);
    if (EdgeEligibility::stable && match == RequestIdentity::Match::changed_goal && pending.serial &&
        pending.retry.ship && RequestIdentity::requestDrift(pending.start, pending.goal, start, goal, age))
    {
        // A Wander request is registered before the follower receives it.
        const bool wander = type == g_base + AL::at<428716>;
        const auto proof = RequestOwnership(pending);
        const bool bound = wander ? WanderEndpoints::ownsRequest(pending)
                                  : (type == g_base + AL::at<429184> && proof.held && proof.actor && proof.cell);
        const bool task = bound && pending.task.matches(CurrentTask(pending));
        bool generation = false;
        if (task)
        {
            std::lock_guard lock(g_pendingLock);
            auto *slot = g_pending.Find(request);
            generation = slot && slot->serial == pending.serial && slot->actor == pending.actor &&
                         slot->vtable == type && slot->submitted == pending.submitted;
        }
        if (generation)
        {
            match = RequestIdentity::Match::owned_update;
            pending.goal = goal; // Local view only. Keep the original registration as the tolerance anchor.
        }
    }
    if (TravelBinding::allowDrift && match == RequestIdentity::Match::not_owned && !pending.follower &&
        !pending.parentSerial && TravelBinding::drift(pending, start))
        match = RequestIdentity::Match::owned_update;
    if (!RequestIdentity::Accepted(match))
    {
#ifdef CREW_PROBE
        Autonomy::ErrorScope save;
        constexpr const char *reasons[] = {"exact",        "owned_update",  "invalid_point", "changed_goal",
                                           "changed_type", "changed_space", "not_owned"};
        ReleaseProbe::record("REQUEST_FILTER actor=%08X seq=%llu req=%llX reason=%s age=%llu "
                             "start=%.4f,%.4f,%.4f goal=%.4f,%.4f,%.4f held=%d",
                             pending.actorID, pending.serial, request, reasons[unsigned(match)], age, start.x,
                             start.y, start.z, goal.x, goal.y, goal.z, int(owner.held));
#endif
        return {};
    }
    // Use the current descriptor for all floor/chain checks, not the creation snapshot.
    std::uintptr_t currentCell = 0;
    unsigned id = 0, form = 0;
    if (!Read(pending.actor + AL::abi.OffsetFormId, form) || form != pending.actorID ||
        !Read(pending.actor + AL::abi.OffsetReferenceParentCell, currentCell) ||
        !Read(currentCell + AL::abi.OffsetFormId, id) || id != pending.retry.cabin)
        return {};
    pending.start = start;
    return pending;
}

/**
 * @brief Associate a verified request with its active follower.
 *
 * @param pending Captured request and actor context.
 * @param follower Movement controller associated with the actor.
 */
void BindRequest(const Pending &pending, std::uintptr_t follower)
{
    if (!pending.retry.ship || !pending.actor || !follower)
        return;
    std::uintptr_t owner = 0;
    Read(follower + AL::abi.OffsetFollowerOwner, owner);
    FollowerBinding binding{};
    if (MovementActor(owner) == pending.actor)
    {
        Read(follower, binding.type);
        Read(follower + AL::abi.OffsetFollowerInterface, binding.interfaceType);
        Read(pending.actor + AL::abi.OffsetActorController, binding.controller);
        if (!GameType(binding.type) || !GameType(binding.interfaceType))
            binding = {};
    }
    else
    {
        // Reuse only a binding established earlier through the actor's verified inline state.
        std::array<Pending, 128> candidates{};
        {
            const std::lock_guard lock(g_pendingLock);
            std::ranges::copy(g_pending.For(pending.actorID), candidates.begin());
        }
        for (const auto &old : candidates)
            if (old.actor == pending.actor && old.follower == follower && old.retry.ship == pending.retry.ship &&
                old.retry.cabin == pending.retry.cabin && BoundActor(pending, follower, old.binding))
            {
                binding = old.binding;
                break;
            }
        if (!binding.type)
            return;
    }
    const std::lock_guard lock(g_pendingLock);
    auto *entry = g_pending.Find(pending.request);
    if (entry && entry->serial == pending.serial)

    {
        entry->follower = follower;
        entry->binding = binding;
    }
}

/**
 * @brief Transfer context to a related request after verifying controller ownership.
 *
 * @param follower Movement controller associated with the actor.
 * @param request Related request whose ownership must be verified.
 */
Pending InheritOwnedRequest(std::uintptr_t follower, std::uintptr_t request)
{
    std::uintptr_t previous = 0;
    Read(follower + AL::abi.OffsetFollowerActive, previous);
    if (!request || !previous || request == previous)
        return {};
    const auto parent = FindPending(previous);
    if (!parent.serial)
        return {};
    const auto owned = RequestOwnership(parent);
    if (!owned.shipLocal || !owned.held || !owned.actor || !owned.cell || parent.follower != follower)
        return {};
    Pending child{};
    child.request = request;
    child.submitted = GetTickCount64();
    child.actor = parent.actor;
    child.actorID = parent.actorID;
    child.follower = follower;
    child.parentSerial = parent.serial;
    child.binding = parent.binding;
    child.recoveredFrom = parent.recoveredFrom;
    if (!Read(request, child.vtable) || !Read(request + AL::abi.OffsetRequestStart, child.start) ||
        !Read(request + AL::abi.OffsetRequestGoal, child.goal) ||
        RequestIdentity::Check(child.start, parent.goal, child.start, child.goal, parent.vtable, child.vtable, 0,
                               {}) != RequestIdentity::Match::exact ||
        child.start.origin != UINT32_MAX || child.goal.origin != UINT32_MAX)
        return {};
    child.retry = parent.retry;
    child.task = parent.task;
    {
        const std::lock_guard lock(g_pendingLock);
        child.serial = ++g_serial;
        g_pending.Register(child);
    }
#ifdef CREW_PROBE
    Lifecycle::registered(child, child.goal);
#endif
    return child;
}

/**
 * @brief Record the mesh used to evaluate corridor feedback.
 *
 * @param portal Directed transition identifying the mesh to retain.
 */
std::optional<CorridorMemory::Stamp> CaptureFeedbackMesh(const CorridorFeedback::Portal &portal)
{
    return CorridorMemory::Capture(portal, [](std::uintptr_t address, void *data, std::size_t size) {
        SIZE_T n = 0;
        return address &&
               ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), data, size, &n) &&
               n == size;
    });
}

/**
 * @brief Resolve the pending context for a native search.
 *
 * @param context Native navigation search context.
 */
Pending FindSearch(void *context)
{
    std::uintptr_t request = 0;
    Read(reinterpret_cast<std::uintptr_t>(context) + AL::abi.OffsetSearchContextRequest, request);
    return FindPending(request);
}
