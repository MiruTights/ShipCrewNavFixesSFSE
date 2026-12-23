// Read engine-owned objects without extending their lifetime. A readable pointer alone does not establish
// ownership.
/**
 * @brief Limit the native minimum edge width when a cap is configured.
 *
 * @param stock Native minimum width.
 * @param cap Configured upper bound in meters, zero for no override.
 */
float EffectiveWidth(float stock, float cap) noexcept
{
    return cap > 0.0F ? std::min(stock, cap) : stock;
}

/**
 * @brief Read an entire typed value from game memory.
 *
 * @param address Source address in game memory.
 * @param[out] value Storage for the complete value.
 */
template <class T> bool Read(std::uintptr_t address, T &value) noexcept
{
    SIZE_T bytes = 0;
    return address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), &value, sizeof(value),
                             &bytes) &&
           bytes == sizeof(value);
}

/**
 * @brief Validate a location before using it in navigation calculations.
 *
 * @param location Location to validate.
 */
bool Valid(const Location &location) noexcept
{
    constexpr float limit = 1.0e8f;
    return std::isfinite(location.x) && std::isfinite(location.y) && std::isfinite(location.z) &&
           std::abs(location.x) < limit && std::abs(location.y) < limit && std::abs(location.z) < limit;
}

// The upper word marks a ship segment. The low word is only nonzero
// while the engine is building circles for an eligible complete chain.
constexpr std::uintptr_t kShipSegment = std::uintptr_t{1} << 32;

/** @brief Scoped thread-local binding for the active search segment. */
struct SegmentScope
{
    void *saved;

    /**
     * @brief Expose the current segment to nested search callbacks.
     *
     * @param ship Whether this segment belongs to an eligible ship search.
     */
    explicit SegmentScope(bool ship)
    {
        auto error = GetLastError();
        saved = TlsGetValue(g_cornerRadiusTls);
        TlsSetValue(g_cornerRadiusTls, reinterpret_cast<void *>(ship ? kShipSegment : 0));
        SetLastError(error);
    }

    /** @brief Restore the enclosing segment after search returns. */
    ~SegmentScope()
    {
        auto error = GetLastError();
        TlsSetValue(g_cornerRadiusTls, saved);
        SetLastError(error);
    }
};

/**
 * @brief Read a native pointer from the given address.
 *
 * @param address Address of the pointer field.
 */
std::uintptr_t Ptr(std::uintptr_t address)
{
    std::uintptr_t p = 0;
    Read(address, p);
    return p;
}
constexpr AL::Location kActorMovementState = AL::at<451618>, kNpcMovementController = AL::at<452731>;

/**
 * @brief Resolve the actor associated with a movement interface.
 *
 * @param owner Movement owner from which to resolve the actor.
 */
std::uintptr_t MovementActor(std::uintptr_t owner) noexcept
{
    if (owner < AL::abi.OffsetActorMovement || Ptr(owner) != g_base + kActorMovementState)
    {
        return 0;
    }
    const auto actor = owner - AL::abi.OffsetActorMovement;
    const auto controller = Ptr(actor + AL::abi.OffsetActorController);
    std::uint8_t type = 0;
    return Ptr(controller) == g_base + kNpcMovementController &&
                   Ptr(controller + AL::abi.OffsetControllerActor) == actor &&
                   Read(actor + AL::abi.OffsetFormType, type) && type == 0x4B
               ? actor
               : 0;
}

namespace EdgeEligibility
{
inline constexpr bool rankCandidates = true, retainExclusions = true, evidence = true, overflow = true,
                      stable = true, local = true, align = true;
}
namespace Autonomy
{
/** @brief Preserve the thread's Windows error state across hook work. */
struct ErrorScope
{
    DWORD saved = GetLastError();

    /** @brief Restore the incoming error code. */
    ~ErrorScope()
    {
        SetLastError(saved);
    }
};

/** @brief Address of a game object or instruction. */
using Addr = std::uintptr_t;

/**
 * @brief Convert a game address to an image-relative offset.
 *
 * @param p Address within the game image.
 */
Addr Rva(Addr p) noexcept
{
    return AL::runtime.table(g_base, p) ? p - g_base : 0;
}

/**
 * @brief Read the actor's form identifier.
 *
 * @param p Reference address whose form ID is requested.
 */
unsigned Form(Addr p) noexcept
{
    unsigned id = 0;
    if (p)
        Read(p + AL::abi.OffsetFormId, id);
    return id;
}
} // namespace Autonomy
/**
 * @brief Capture the movement task used to validate route ownership.
 *
 * @param p Captured request and actor context.
 */
TaskRoute::Key CurrentTask(const Pending &p) noexcept
{
    TaskRoute::Key key{};
    // Return an invalid key on failure. Never let a partial read authorize inheritance.
    auto missing = []([[maybe_unused]] const char *field) {
        TaskRoute::Key invalid{};
#if defined(CREW_DEV) || defined(CREW_PROBE)
        invalid.capture = field;
#endif
        return invalid;
    };
    if (!p.actor || !p.actorID || !p.retry.ship || !p.retry.cabin)
        return missing("binding");
    const auto process = Ptr(p.actor + AL::abi.OffsetActorProcess);
    if (!process)
        return missing("process");
    const auto mid = Ptr(process + AL::abi.OffsetProcessMid);
    const auto once = mid ? Ptr(mid + AL::abi.OffsetMidOncePackage) : 0;
    const auto slot = once ? mid + AL::abi.OffsetMidOnceSlot : process + AL::abi.OffsetProcessPackageSlot;
    key.package = once ? once : Ptr(process + AL::abi.OffsetProcessPackage);
    if (!key.package)
        return missing("package");
    key.packageId = Autonomy::Form(key.package);
    if (!key.packageId)
        return missing("package_id");
    if (!Read(slot + AL::abi.OffsetTaskSlotTarget, key.target))
        return missing("target");
    if (!Read(slot + AL::abi.OffsetTaskSlotProcedure, key.procedure))
        return missing("procedure");
#if defined(CREW_DEV) || defined(CREW_PROBE)
    key.capture = "ok";
#endif
    key.actor = p.actor;
    key.type = p.vtable;
    key.form = p.actorID;
    key.ship = p.retry.ship;
    key.cell = p.retry.cabin;
    key.once = once != 0;
    key.goal = {p.goal.x, p.goal.y, p.goal.z};
    return key;
}
