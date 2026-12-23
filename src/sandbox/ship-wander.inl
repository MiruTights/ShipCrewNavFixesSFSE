// The wander seed is a search origin. The engine chooses the actual destination later in the procedure.
namespace ShipWander
{
using namespace Autonomy;
std::atomic<Addr> cabin{0};
std::atomic<unsigned> cabinId{0};

/** @brief Context shared by nested callbacks during a Wander update. */
struct Iteration
{
    Addr state{}, actor{};
    std::uint64_t serial{};

    unsigned checks{}, misses{}, submits{}, rejects{}, comparisons{}, replacements{};
};
thread_local Iteration *current = nullptr;

/**
 * @brief Associate a submitted request with the active Wander iteration.
 *
 * @param p Captured request and actor context.
 */
void Registered(const Pending &p) noexcept
{
    ErrorScope save;
    const auto cell = Ptr(p.actor + AL::abi.OffsetReferenceParentCell);
    if (cell && Form(cell) == p.retry.cabin)
    {
        cabinId.store(p.retry.cabin, std::memory_order_relaxed);
        cabin.store(cell, std::memory_order_release);
    }
    if (current && current->actor == p.actor)
        current->serial = p.serial;
}

/**
 * @brief Check whether the actor is in a supported ship interior.
 *
 * @param actor Actor reference address.
 */
bool Ship(Addr actor) noexcept
{
    const auto cell = cabin.load(std::memory_order_acquire);
    if (!NavigationScope::shipFixes || !cell || !actor || Ptr(actor + AL::abi.OffsetReferenceParentCell) != cell)
        return false;
    auto *player = RE::PlayerCharacter::GetSingleton();
    if (!player || Ptr(reinterpret_cast<Addr>(player) + AL::abi.OffsetReferenceParentCell) != cell)
        return false;
    const auto owner = NavigationScope::identify(cell, AL::abi, [](auto p, auto &v) { return Read(p, v); });
    return owner.ship && owner.id == cabinId.load(std::memory_order_relaxed);
}

/** @brief Wander request and bounds sampled from native state. */
struct Snapshot
{
    Addr request{}, kind{};
    Location start{}, goal{};
    bool ok{};
    unsigned step = ~0u;
    float timer{}, radius{}, z1{}, z2{};

    /**
     * @brief Read the request and height limits for one iteration.
     *
     * @param state Native Wander state address.
     */
    explicit Snapshot(Addr state) noexcept
    {
        if (!state)
            return;
        Read(state + 0x30, step);
        Read(state + 0x10, timer);
        Read(state + 0x14, radius);
        Read(state + 0x18, z1);
        Read(state + 0x1C, z2);
        request = Ptr(state + 0x20);
        if (!request)
            return;
        kind = Rva(Ptr(request));
        ok = Read(request + AL::abi.OffsetRequestStart, start) && Read(request + AL::abi.OffsetRequestGoal, goal);
    }
};
// Only a burst of empty Wander states may defer a new draw. No native
// references are owned. Revalidate the live follower and request on each tick.
namespace Restart
{
inline bool extendProgress = false;

/** @brief Installed movement solution tracked for progress. */
struct Walk
{
    Addr solution{};
    RouteGuard::Point destination{};
    RouteGuard::Progress progress{};
    bool advanced{}, extended{};
};

/** @brief Recent Wander state used to detect premature restarts. */
struct Record
{
    Addr actor{}, cell{}, package{}, request{}, agent{};
    unsigned form{}, burst{}, held{};
    std::uint64_t submitted{}, moved{}, id{};
    Location marker{}, pos{};
    float deadline{}, lo{}, hi{};
    Walk walk{};
};
inline Record slots[128]{};

/** @brief Actor and controller identity associated with a walk. */
struct Owner
{
    Addr actor{}, agent{}, controller{}, cell{}, type{};
};
inline Owner owners[128]{};
inline SRWLOCK lock = SRWLOCK_INIT;

/** @brief Exclusive access to shared Wander history. */
struct Exclusive
{
    /** @brief Acquire the history lock. */
    Exclusive()
    {
        AcquireSRWLockExclusive(&lock);
    }

    /** @brief Release the history lock. */
    ~Exclusive()
    {
        ReleaseSRWLockExclusive(&lock);
    }
};

/**
 * @brief Resolve the actor's current AI package.
 *
 * @param actor Actor reference address.
 */
Addr Package(Addr actor) noexcept
{
    auto proc = Ptr(actor + AL::abi.OffsetActorProcess);
    if (!proc)
        return 0;
    auto mid = Ptr(proc + AL::abi.OffsetProcessMid);
    if (mid && Ptr(mid + AL::abi.OffsetMidOncePackage))
        return 0;
    return Ptr(proc + AL::abi.OffsetProcessPackage);
}

/**
 * @brief Measure squared distance between two locations.
 *
 * @param a First location.
 * @param b Second location.
 */
float D2(Location a, Location b) noexcept
{
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x * x + y * y + z * z;
}

/**
 * @brief Locate the restart history slot for an actor.
 *
 * @param id Actor form identifier.
 */
Record &Slot(unsigned id) noexcept
{
    return slots[(id ^ (id >> 8)) % 128];
}

/**
 * @brief Discard history that no longer matches the pending request.
 *
 * @param p Captured request and actor context.
 */
void Invalidate(const Pending &p) noexcept
{
    if (current && current->actor == p.actor && p.vtable == g_base + AL::at<428716>)
        return;
    Exclusive guard;
    auto &r = Slot(p.actorID);
    if (r.actor == p.actor)
        r = {};
}

/**
 * @brief Retain the result of a Wander iteration.
 *
 * @param it Observations made during the Wander update.
 * @param before Request snapshot before the update.
 * @param after Request snapshot after the update.
 */
void Remember(const Iteration &it, const Snapshot &before, const Snapshot &after) noexcept
{
    if (!it.serial || !Ship(it.actor))
        return;
    const auto form = Form(it.actor);
    auto pkg = Package(it.actor);
    Location pos{};
    bool fresh = before.step == 0 && !before.request && after.step == 4 && after.kind == AL::at<428716> &&
                 it.submits == 1 && !it.rejects && it.comparisons == 1 && !it.replacements && !it.misses &&
                 after.ok && pkg && form && Read(it.actor + AL::abi.OffsetReferencePosition, pos) && Valid(pos) &&
                 Valid(after.goal) && after.timer > before.timer;
    auto now = GetTickCount64();
    Exclusive guard;
    auto &r = Slot(form);
    if (!fresh)
    {
        if (r.actor == it.actor && after.step != 3)
            r = {};
        return;
    }
    bool same = r.actor == it.actor && r.form == form && r.package == pkg && r.cell == cabin.load() &&
                now - r.submitted <= 300 && before.timer < r.deadline && D2(r.marker, after.goal) < .01f &&
                r.lo == after.z1 && r.hi == after.z2;
    unsigned burst = same ? r.burst + 1 : 1;
    r = {it.actor, cabin.load(), pkg,       after.request, 0,   form,        burst,    0,
         now,      now,          it.serial, after.goal,    pos, after.timer, after.z1, after.z2};
}

/**
 * @brief Associate an installed solution with its recorded Wander task.
 *
 * @param agent Movement controller associated with the actor.
 * @param request Native movement request address.
 * @param solution Native path solution address.
 */
void Installed(Addr agent, Addr request, Addr solution) noexcept
{
    ErrorScope save;
    if (!agent)
        return;
    auto bound = MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner));
    if (bound)
    {
        auto ctrl = Ptr(bound + AL::abi.OffsetActorController),
             cell = Ptr(bound + AL::abi.OffsetReferenceParentCell), type = Ptr(agent);
        Exclusive guard;
        for (auto &o : owners)
            if (o.agent == agent && o.actor != bound)
                o = {};
        owners[(agent >> 5) % 128] = {bound, agent, ctrl, cell, type};
    }
    if (!agent || !request || !solution || Rva(Ptr(request)) != AL::at<428716>)
        return;
    auto direct = MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner));
    auto now = GetTickCount64();
    Location start{};
    if (!Read(request + AL::abi.OffsetRequestStart, start) || !Valid(start))
        return;
    Exclusive guard;
    for (auto &r : slots)
    {
        if (r.request == request && r.burst >= 2 && now - r.submitted <= 350 &&
            (direct ? r.actor == direct : D2(start, r.pos) < .25f))
        {
            r.agent = agent;
        }
    }
}
// The existing guard projects the actor onto the 3D polyline. Use the
// actor as the near-goal test point since no replacement path exists yet.
/**
 * @brief Measure remaining progress along the installed solution.
 *
 * @param solution Native path solution address.
 * @param count Number of path points.
 * @param pos Current actor position.
 * @param goal Requested destination.
 * @param[in,out] walk Walk measurements and progress timestamps.
 * @param now Current monotonic tick count in milliseconds.
 */
RouteGuard::Decision Measure(Addr solution, unsigned count, Location pos, Location goal, Walk &walk,
                             std::uint64_t now) noexcept
{
    using RouteGuard::Point;
    unsigned capacity{};
    Addr data{};
    if (count < 2 || count > 256 || !Read(solution + AL::abi.OffsetSolutionCapacity, capacity) ||
        capacity < count || !Read(solution + AL::abi.OffsetSolutionPoints, data) || !data)
        return {};
    std::array<Point, 256> points;
    for (unsigned i = 0; i < count; ++i)
    {
        Location l{};
        if (!Read(data + i * kDetailedPointStride, l) || !Valid(l) || l.origin != UINT32_MAX)
            return {};
        points[i] = {l.x, l.y, l.z};
    }
    unsigned size{};
    std::uint8_t partial = 1;
    if (Ptr(solution + AL::abi.OffsetSolutionPoints) != data ||
        !Read(solution + AL::abi.OffsetSolutionCount, size) || size != count ||
        !Read(solution + AL::abi.OffsetSolutionPartial, partial) || partial)
        return {};
    Point here{pos.x, pos.y, pos.z}, end{goal.x, goal.y, goal.z};
    bool first = !walk.solution;
    if (first)
        walk = {solution, end, {0, now}, false};
    if (walk.solution != solution)
        return {};
    auto previous = walk.progress.along;
    auto d = RouteGuard::Check(std::span<const Point>(points.data(), count), here, end, walk.destination, here,
                               walk.progress, now);
    // First observation is the baseline, never evidence of movement.
    if (first && d.keep)
        walk.progress = {d.along, now};
    else if (d.keep && walk.progress.along > previous)
        walk.advanced = true;
    return d;
}

/**
 * @brief Delay a restart while the existing walk is still advancing.
 *
 * @param actor Actor reference address.
 * @param s Current native Wander snapshot.
 */
bool Defer(Addr actor, const Snapshot &s) noexcept
{
    if (!actor || s.step != 0 || s.request || !Ship(actor))
        return false;
    const auto form = Form(actor);
    Record r;
    Owner o;
    {
        Exclusive guard;
        r = Slot(form);
        o = owners[(r.agent >> 5) % 128];
    }
    auto now = GetTickCount64();
    if (r.actor == actor && r.form == form && !r.agent && r.burst >= 2 && now - r.submitted < 300)
    {
        Pending p{};
        {
            std::lock_guard guard(g_pendingLock);
            if (auto q = g_pending.Find(r.request))
                p = *q;
        }
        Location pos{};
        bool same = r.package && r.package == Package(actor) && r.cell == cabin.load() && s.timer < r.deadline &&
                    r.lo == s.z1 && r.hi == s.z2 && p.serial == r.id && p.actor == actor && p.actorID == form &&
                    p.vtable == g_base + AL::at<428716> && p.task.package == r.package &&
                    WanderCenter::Supported(p.task.packageId) && p.task.matches(CurrentTask(p)) &&
                    MovementActor(actor + AL::abi.OffsetActorMovement) == actor && p.moveController &&
                    p.moveController == Ptr(actor + AL::abi.OffsetActorController) && Ptr(r.request) == p.vtable &&
                    Read(actor + AL::abi.OffsetReferencePosition, pos) && Valid(pos);
        bool eligible = WanderPolicy::wait(r.burst, now - r.submitted, D2(pos, r.pos), same, false);
        bool hold = false;
        if (eligible)
        {
            Exclusive guard;
            auto &live = Slot(form);
            if (live.id == r.id && live.actor == actor && !live.agent && GetTickCount64() - live.submitted < 150)
            {
                ++live.held;
                hold = true;
            }
        }

        if (hold)
            return true;
    }
    if (r.actor != actor || r.form != form || r.burst < 2 || !r.agent || r.cell != cabin.load() ||
        r.package != Package(actor) || !(s.timer < r.deadline) || r.lo != s.z1 || r.hi != s.z2 ||
        now - r.submitted > (extendProgress ? 20000u : 4000u) || now - r.moved > 900)
        return false;
    const auto agent = r.agent;
    const auto solution = Ptr(agent + AL::abi.OffsetFollowerSolution);
    const auto direct = MovementActor(Ptr(agent + AL::abi.OffsetFollowerOwner));
    Addr queued = 0;
    unsigned count = 0;
    std::uint8_t partial = 1;
    Location pos{}, goal{};
    if (!direct && (o.agent != agent || o.actor != actor || o.cell != r.cell || !o.controller ||
                    Ptr(actor + AL::abi.OffsetActorController) != o.controller || Ptr(agent) != o.type))
        return false;
    if ((direct && direct != actor) || !solution || Ptr(agent + AL::abi.OffsetFollowerActive) != r.request ||
        !Read(agent + AL::abi.OffsetFollowerPending, queued) || queued || Rva(Ptr(r.request)) != AL::at<428716> ||
        !Read(solution + AL::abi.OffsetSolutionPartial, partial) || partial ||
        !Read(solution + AL::abi.OffsetSolutionCount, count) || count < 2 ||
        !Read(actor + AL::abi.OffsetReferencePosition, pos) || !Valid(pos) ||
        !Read(r.request + AL::abi.OffsetRequestGoal, goal) || !Valid(goal) || D2(pos, goal) < .36f ||
        D2(pos, r.pos) > 4.f || Ptr(agent + AL::abi.OffsetFollowerActive) != r.request ||
        Ptr(agent + AL::abi.OffsetFollowerSolution) != solution)
        return false;
    const auto age = now - r.submitted;
    auto walk = r.walk;
    RouteGuard::Decision d{};
    if (extendProgress && age >= 2800)
    {
        d = Measure(solution, count, pos, goal, walk, now);
        if (Ptr(agent + AL::abi.OffsetFollowerActive) != r.request ||
            Ptr(agent + AL::abi.OffsetFollowerSolution) != solution || Ptr(agent + AL::abi.OffsetFollowerPending))
            return false;
        if (age <= 4000)
        {
            if (!d.keep)
                walk = {};
        }
        else
        {
            if (!d.keep || !r.walk.solution || !walk.advanced || now - walk.progress.tick > 900)
            {
                return false;
            }
            walk.extended = true;
        }
    }
    {
        Exclusive guard;
        auto &live = Slot(form);
        if (live.id != r.id || live.agent != agent)
            return false;
        if (D2(pos, r.pos) > .01f)
        {
            live.pos = pos;
            live.moved = now;
        }
        live.walk = walk;
    }
    return true;
}
} // namespace Restart
// Included inside ShipWander. Wrap Wander selection and Sandbox boundary checks.
// Neither the package record nor the request or the idle timer is edited.
namespace Height
{

inline bool avoidSlope = false;
inline float slopeDegrees = 30.f;
inline float meters = 0.f;

/** @brief Vertical offsets allowed around the Sandbox center. */
struct Band
{
    float low{}, high{};
};
static_assert(sizeof(Band) == sizeof(LONG64));

/**
 * @brief Pack both height limits into one atomic value.
 *
 * @param band Lower and upper height limits.
 */
inline LONG64 Bits(Band band) noexcept
{
    LONG64 value;
    std::memcpy(&value, &band, sizeof(value));
    return value;
}

/**
 * @brief Select the configured range for supported packages.
 *
 * @param package AI package identifier.
 * @param native Original height bounds.
 * @param range Configured vertical range in meters.
 * @param[out] result Selected height limits.
 */
inline bool Select(unsigned package, Band native, float range, Band &result) noexcept
{
    if ((package != 0x00279291 && package != 0x00225B31) || !(range > 0.f && range <= 100.f) ||
        !std::isfinite(native.low) || !std::isfinite(native.high) || !(native.low < native.high) ||
        std::abs(native.low) > 100000.f || std::abs(native.high) > 100000.f)
        return false;
    float center = native.low + (native.high - native.low) * .5f;
    result = {center - range, center + range};
    return result.low < result.high && Bits(result) != Bits(native);
}

/** @brief Temporary replacement of the native vertical limits. */
struct Scope
{
    unsigned package{};
    Band original{}, applied{};
    volatile LONG64 *field{};
    bool restored{};

    /**
     * @brief Install the selected height band for the current iteration.
     *
     * @param it Current Wander iteration.
     * @param before Original native request and height bounds.
     * @param eligible Whether this update qualifies for the override.
     * @param parent Whether the bounds belong to the parent Sandbox procedure.
     */
    Scope(const Iteration &it, const Snapshot &before, bool eligible, bool parent = false) noexcept
    {
        if (!eligible || !meters || !it.actor || !it.state || (it.state & 7))
            return;
        Addr proc = Ptr(it.actor + AL::abi.OffsetActorProcess);
        if (!proc)
            return;
        Addr mid = Ptr(proc + AL::abi.OffsetProcessMid);
        Addr once = mid ? Ptr(mid + AL::abi.OffsetMidOncePackage) : 0;
        package = Form(once ? once : Ptr(proc + AL::abi.OffsetProcessPackage));
        original = {before.z1, before.z2};
        if (parent)
        {
            if ((package != 0x279291 && package != 0x225B31) ||
                !(before.z1 < 0.f && before.z1 >= -100.f && before.z2 > 0.f && before.z2 <= 100.f))
                return;
            original = {before.z2, before.z1};
            applied = {meters, -meters};
            if (Bits(original) == Bits(applied))
                return;
        }
        else if (!Select(package, original, meters, applied))
            return;
        const auto cell = Ptr(it.actor + AL::abi.OffsetReferenceParentCell);
        if (!NavigationScope::shipFixes || MovementActor(it.actor + AL::abi.OffsetActorMovement) != it.actor ||
            !NavigationScope::identify(cell, AL::abi, [](auto p, auto &v) { return Read(p, v); }).ship)
            return;
        auto *player = RE::PlayerCharacter::GetSingleton();
        if (!player || Ptr(reinterpret_cast<Addr>(player) + AL::abi.OffsetReferenceParentCell) != cell)
            return;
        if (!player->GetSpaceship(true))
            return;
        auto *pair = reinterpret_cast<volatile LONG64 *>(it.state + (parent ? 0xA8 : 0x18));
        if (InterlockedCompareExchange64(pair, Bits(applied), Bits(original)) == Bits(original))
            field = pair;
    }

    /** @brief Restore the original bounds after the native check. */
    void Restore() noexcept
    {
        if (!field || restored)
            return;
        restored = InterlockedCompareExchange64(field, Bits(original), Bits(applied)) == Bits(applied);
        if (!restored)
        {
            field = nullptr;
        }
    }

    /** @brief Restore any height band still owned by this scope. */
    ~Scope()
    {
        Restore();
    }

    /**
     * @brief Prevent two scopes from owning the same temporary override.
     *
     * @par Parameters in declaration order
     * 1. Height override whose ownership cannot be copied.
     */
    Scope(const Scope &) = delete;

    /**
     * @brief Disallow assignment of a live height override.
     *
     * @par Parameters in declaration order
     * 1. Height override whose ownership cannot be assigned.
     */
    Scope &operator=(const Scope &) = delete;
};
} // namespace Height

/**
 * @brief Run the native Wander update with scoped height and restart handling.
 *
 * @param state Native Wander state.
 * @param args Engine update arguments.
 * @param flag Native processing flag.
 */
void Process(Addr state, Addr args, std::uint8_t flag)
{
    const auto err = GetLastError();
    Iteration it{state, args ? Ptr(Ptr(args)) : 0};
    auto prev = std::exchange(current, &it);
    const Snapshot before(state);
    if (!prev && !flag && Restart::Defer(it.actor, before))
    {
#ifdef CREW_PROBE
        ScopeAudit::wander(it.actor, before.step, before.request, 0, 0, true, false);
#endif
        current = prev;
        SetLastError(err);
        return;
    }
    SetLastError(err);
    Height::Scope height(it, before, !prev && !flag);
    SetLastError(err);
    reinterpret_cast<void (*)(Addr, Addr, std::uint8_t)>(g_base + AL::at<71041>)(state, args, flag);
    ErrorScope save;
    current = prev;
#ifdef CREW_PROBE
    const bool adjusted = height.field != nullptr;
#endif
    height.Restore();
#ifdef CREW_PROBE
    if (adjusted && !height.restored)
        ScopeAudit::trace(it.actor, "height", before.request, "restore_mismatch");
    ScopeAudit::wander(it.actor, before.step, before.request, it.submits, it.rejects, false, adjusted);
#endif
    if (!it.serial && !Ship(it.actor))
        return;
    const Snapshot after(state);
    Restart::Remember(it, before, after);
    if (before.step == 4 && after.step == 0 && it.misses && !it.submits && before.request == after.request)
        WanderEndpoints::OnIdle(it.actor, state, after.request, after.timer);
}

/** @brief Signature of a two-argument Wander callback. */
using Binary = std::uint8_t (*)(Addr, Addr);

/**
 * @brief Forward a movement submission and update the active iteration.
 *
 * @param actor Actor reference address.
 * @param slot Address of the submitted request slot.
 */
template <AL::Location site> std::uint8_t Submit(Addr actor, Addr slot)
{
    auto result = reinterpret_cast<Binary>(g_base + AL::at<100905>)(actor, slot);
    ErrorScope save;
    auto *it = current;
    if (it && it->actor == actor && it->state + 0x20 == slot)
    {
        ++it->submits;
        if (!result)
            ++it->rejects;
    }
    return result;
}

/**
 * @brief Observe the native actor check during Wander processing.
 *
 * @param actor Actor reference address.
 */
std::uint8_t Check(Addr actor)
{
    auto result = reinterpret_cast<std::uint8_t (*)(Addr)>(g_base + AL::at<100930>)(actor);
    ErrorScope save;
    if (current && current->actor == actor)
    {
        ++current->checks;
        if (!result)
            ++current->misses;
    }
    return result;
}

/**
 * @brief Compare the controller request with the request expected by Wander.
 *
 * @param controller Movement controller being queried.
 * @param slot Request slot returned by the native lookup.
 */
std::uint8_t Lookup(Addr controller, Addr slot)
{
    auto result = reinterpret_cast<Binary>(g_base + AL::at<82033>)(controller, slot);
    ErrorScope save;
    auto *it = current;
    if (it)
    {
        ++it->comparisons;
        const auto expected = Ptr(it->state + 0x20), actual = Ptr(slot);
        if (expected != actual)
        {
            ++it->replacements;
        }
    }
    return result;
}
} // namespace ShipWander

namespace ShipWander
{
namespace Height
{
// Sandbox checks the actor's Z relative to the center even after Wander
// picked a valid destination. Its two offsets are stored upper first.
/**
 * @brief Use the same height band for Sandbox boundary checks and restore it afterward.
 *
 * @param parent Parent Sandbox procedure state.
 * @param actor Actor reference address.
 */
template <AL::Location site> std::uint8_t CheckBoundary(Addr parent, Addr actor)
{
    auto err = GetLastError();
    Band offsets{};
    const bool known = meters && parent && actor && Read(parent + 0xA8, offsets);
    const Iteration it{parent, actor};
    Snapshot limits(0);
    limits.z1 = offsets.high;
    limits.z2 = offsets.low;
    Scope overrideRange(it, limits, known, true);
    SetLastError(err);
    const auto result = reinterpret_cast<std::uint8_t (*)(Addr, Addr)>(g_base + AL::at<70783>)(parent, actor);
    ErrorScope save;
#ifdef CREW_PROBE
    const bool changed = overrideRange.field != nullptr;
#endif
    overrideRange.Restore();
#ifdef CREW_PROBE
    if (changed)
        ScopeAudit::trace(actor, "boundary", 0, overrideRange.restored ? "restored" : "changed");
#endif
    return result;
}
} // namespace Height

} // namespace ShipWander
