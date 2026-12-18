// The wander seed is a search origin. The engine chooses the actual destination later in the procedure.
namespace ShipWander
{
using namespace Autonomy;
std::atomic<Addr> cabin{0};
struct Iteration
{
    Addr state{}, actor{};
    std::uint64_t serial{};

    unsigned checks{}, misses{}, submits{}, rejects{}, comparisons{}, replacements{};
};
thread_local Iteration *current = nullptr;
void Registered(const Pending &p) noexcept
{
    ErrorScope save;
    const auto cell = Ptr(p.actor + 0xB0);
    if (cell && Form(cell) == p.retry.cabin)
        cabin.store(cell, std::memory_order_relaxed);
    if (current && current->actor == p.actor)
        current->serial = p.serial;
}
bool Ship(Addr actor) noexcept
{
    const auto cell = cabin.load(std::memory_order_relaxed);
    return cell && actor && Ptr(actor + 0xB0) == cell;
}
struct Snapshot
{
    Addr request{}, kind{};
    Location start{}, goal{};
    bool ok{};
    unsigned step = ~0u;
    float timer{}, radius{}, z1{}, z2{};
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
        ok = Read(request + 0x18, start) && Read(request + 0x60, goal);
    }
};
// Only a burst of empty Wander states may defer a new draw. No native
// references are owned. Revalidate the live follower and request on each tick.
namespace Restart
{
inline bool extendProgress = false;
struct Walk
{
    Addr solution{};
    RouteGuard::Point destination{};
    RouteGuard::Progress progress{};
    bool advanced{}, extended{};
};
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
struct Owner
{
    Addr actor{}, agent{}, controller{}, cell{}, type{};
};
inline Owner owners[128]{};
inline SRWLOCK lock = SRWLOCK_INIT;
struct Exclusive
{
    Exclusive()
    {
        AcquireSRWLockExclusive(&lock);
    }
    ~Exclusive()
    {
        ReleaseSRWLockExclusive(&lock);
    }
};
Addr Package(Addr actor) noexcept
{
    auto proc = Ptr(actor + 0x228);
    if (!proc)
        return 0;
    auto mid = Ptr(proc + 8);
    if (mid && Ptr(mid + 0x40))
        return 0;
    return Ptr(proc + 0x20);
}
float D2(Location a, Location b) noexcept
{
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x * x + y * y + z * z;
}
Record &Slot(unsigned id) noexcept
{
    return slots[(id ^ (id >> 8)) % 128];
}
void Invalidate(const Pending &p) noexcept
{
    if (current && current->actor == p.actor && p.vtable == g_base + AL::at<428716>)
        return;
    Exclusive guard;
    auto &r = Slot(p.actorID);
    if (r.actor == p.actor)
        r = {};
}
void Remember(const Iteration &it, const Snapshot &before, const Snapshot &after) noexcept
{
    if (!it.serial || !Ship(it.actor))
        return;
    const auto form = Form(it.actor);
    auto pkg = Package(it.actor);
    Location pos{};
    bool fresh = before.step == 0 && !before.request && after.step == 4 && after.kind == AL::at<428716> &&
                 it.submits == 1 && !it.rejects && it.comparisons == 1 && !it.replacements && !it.misses &&
                 after.ok && pkg && form && Read(it.actor + 0x8C, pos) && Valid(pos) && Valid(after.goal) &&
                 after.timer > before.timer;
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
void Installed(Addr agent, Addr request, Addr solution) noexcept
{
    ErrorScope save;
    if (!agent)
        return;
    auto bound = MovementActor(Ptr(agent + 0x10));
    if (bound)
    {
        auto ctrl = Ptr(bound + 0x240), cell = Ptr(bound + 0xB0), type = Ptr(agent);
        Exclusive guard;
        for (auto &o : owners)
            if (o.agent == agent && o.actor != bound)
                o = {};
        owners[(agent >> 5) % 128] = {bound, agent, ctrl, cell, type};
    }
    if (!agent || !request || !solution || Rva(Ptr(request)) != AL::at<428716>)
        return;
    auto direct = MovementActor(Ptr(agent + 0x10));
    auto now = GetTickCount64();
    Location start{};
    if (!Read(request + 0x18, start) || !Valid(start))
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
RouteGuard::Decision Measure(Addr solution, unsigned count, Location pos, Location goal, Walk &walk,
                             std::uint64_t now) noexcept
{
    using RouteGuard::Point;
    unsigned capacity{};
    Addr data{};
    if (count < 2 || count > 256 || !Read(solution + 0x94, capacity) || capacity < count ||
        !Read(solution + 0x98, data) || !data)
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
    if (Ptr(solution + 0x98) != data || !Read(solution + 0x90, size) || size != count ||
        !Read(solution + 0xA4, partial) || partial)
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
                    MovementActor(actor + 0xF0) == actor && p.moveController &&
                    p.moveController == Ptr(actor + 0x240) && Ptr(r.request) == p.vtable &&
                    Read(actor + 0x8c, pos) && Valid(pos);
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
    const auto solution = Ptr(agent + 0x240);
    const auto direct = MovementActor(Ptr(agent + 0x10));
    Addr queued = 0;
    unsigned count = 0;
    std::uint8_t partial = 1;
    Location pos{}, goal{};
    if (!direct && (o.agent != agent || o.actor != actor || o.cell != r.cell || !o.controller ||
                    Ptr(actor + 0x240) != o.controller || Ptr(agent) != o.type))
        return false;
    if ((direct && direct != actor) || !solution || Ptr(agent + 0x238) != r.request ||
        !Read(agent + 0x248, queued) || queued || Rva(Ptr(r.request)) != AL::at<428716> ||
        !Read(solution + 0xA4, partial) || partial || !Read(solution + 0x90, count) || count < 2 ||
        !Read(actor + 0x8C, pos) || !Valid(pos) || !Read(r.request + 0x60, goal) || !Valid(goal) ||
        D2(pos, goal) < .36f || D2(pos, r.pos) > 4.f || Ptr(agent + 0x238) != r.request ||
        Ptr(agent + 0x240) != solution)
        return false;
    const auto age = now - r.submitted;
    auto walk = r.walk;
    RouteGuard::Decision d{};
    if (extendProgress && age >= 2800)
    {
        d = Measure(solution, count, pos, goal, walk, now);
        if (Ptr(agent + 0x238) != r.request || Ptr(agent + 0x240) != solution || Ptr(agent + 0x248))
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
std::uint8_t ParentPick(Addr parent, Addr args, Addr actor)
{
    auto result =
        reinterpret_cast<std::uint8_t (*)(Addr, Addr, Addr)>(g_base + AL::at<70776>)(parent, args, actor);
    ErrorScope save;
    if (Ship(actor))
    {
        unsigned mode = ~0u, step = ~0u;
        Read(parent + 0x60, mode);
        Read(parent + 0x10, step);
    }
    return result;
}

// Included inside ShipWander. Wrap Wander selection and Sandbox boundary checks.
// Neither the package record nor the request or the idle timer is edited.
namespace Height
{

inline bool avoidSlope = false;
inline float slopeDegrees = 30.f;
inline float meters = 0.f;
float Parse(const char *first, const char *last) noexcept
{
    float value{};
    auto r = std::from_chars(first, last, value);
    return r.ec == std::errc{} && r.ptr == last && std::isfinite(value) && value > 0.f && value <= 100.f ? value
                                                                                                         : 0.f;
}
void Load(std::filesystem::path path)
{
    if (path.empty())
        return;
    auto on = [&](const wchar_t *key) { return GetPrivateProfileIntW(L"Navigation", key, 1, path.c_str()) == 1; };
    approachEnabled = true;
    FloorOverlap::rotate = true;
    FloorOverlap::stepCm = 12;
    Geometry::filterByShape = on(L"FilterLowObstacles");
    Geometry::repairSurfaces = on(L"RepairWalkableSurfaces");
    Geometry::repairBeforeComponents = Geometry::repairSurfaces;
    PhysicalSupport::enabled = Geometry::enabled = Geometry::filterByShape || Geometry::repairSurfaces;
    taskEnabled = partialEnabled = on(L"ProtectRoutes");
    RouteOptions::renew = RouteOptions::rejoin = RouteOptions::revalidate = true;
    RouteOptions::activeOnly = false;
    StartDistance::limitCm = 0;
    branchProgress = adaptiveEdges = RetryHistory::sequential = globalPortalRetry = true;
    sameDeckEnabled = bridgeEnabled = projectedEnabled = wideApproach = true;
    SurfaceGoal::enabled = SurfaceGoal::allowFull = Geometry::repairSurfaces;
    frontierTrials = 8;
    frontierEnabled = sequentialEnabled = directEnabled = true;
    earlyEnabled = retryEarly = ProgressiveSmoothing::enabled = true;
    avoidSlope = Restart::extendProgress = true;
    auto angle = GetPrivateProfileIntW(L"Sandbox", L"WanderSlopeDegrees", 30, path.c_str());
    slopeDegrees = angle >= 1 && angle <= 90 ? float(angle) : 30.f;
    meters = 10.f;
    std::array<wchar_t, 64> raw{};
    auto n = GetPrivateProfileStringW(L"Sandbox", L"WanderHeightMeters", L"10", raw.data(),
                                      static_cast<DWORD>(raw.size()), path.c_str());
    std::array<char, 64> text{};
    if (n && n < raw.size() - 1)
    {
        for (unsigned i = 0; i < n; ++i)
            text[i] = raw[i] <= 127 ? static_cast<char>(raw[i]) : '?';
        meters = Parse(text.data(), text.data() + n);
    }
}
struct Band
{
    float low{}, high{};
};
static_assert(sizeof(Band) == sizeof(LONG64));
inline LONG64 Bits(Band band) noexcept
{
    LONG64 value;
    std::memcpy(&value, &band, sizeof(value));
    return value;
}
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
struct Scope
{
    unsigned package{};
    Band original{}, applied{};
    volatile LONG64 *field{};
    bool restored{};
    Scope(const Iteration &it, const Snapshot &before, bool eligible, bool parent = false) noexcept
    {
        if (!eligible || !meters || !it.actor || !it.state || (it.state & 7))
            return;
        Addr proc = Ptr(it.actor + 0x228);
        if (!proc)
            return;
        Addr mid = Ptr(proc + 8);
        Addr once = mid ? Ptr(mid + 0x40) : 0;
        package = Form(once ? once : Ptr(proc + 0x20));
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
        const auto cell = Ptr(it.actor + 0xB0);
        if (!cell || (Form(cell) >> 24) != 0xFF || MovementActor(it.actor + 0xF0) != it.actor)
            return;
        auto interior = Ptr(cell + 0x58);
        std::uint8_t kind{};
        if (!interior || !Read(interior + 0x68, kind) || kind != 1)
            return;
        auto *player = RE::PlayerCharacter::GetSingleton();
        if (!player || Ptr(reinterpret_cast<Addr>(player) + 0xB0) != cell)
            return;
        if (cell != cabin.load(std::memory_order_relaxed) && !player->GetSpaceship(true))
            return;
        auto *pair = reinterpret_cast<volatile LONG64 *>(it.state + (parent ? 0xA8 : 0x18));
        if (InterlockedCompareExchange64(pair, Bits(applied), Bits(original)) == Bits(original))
            field = pair;
    }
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
    ~Scope()
    {
        Restore();
    }
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;
};
} // namespace Height

void Process(Addr state, Addr args, std::uint8_t flag)
{
    const auto err = GetLastError();
    Iteration it{state, args ? Ptr(Ptr(args)) : 0};
    auto prev = std::exchange(current, &it);
    const Snapshot before(state);
    if (!prev && !flag && Restart::Defer(it.actor, before))
    {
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
    height.Restore();
    if (!it.serial && !Ship(it.actor))
        return;
    const Snapshot after(state);
    Restart::Remember(it, before, after);
    if (before.step == 4 && after.step == 0 && it.misses && !it.submits && before.request == after.request)
        WanderEndpoints::OnIdle(it.actor, state, after.request, after.timer);
}
using Binary = std::uint8_t (*)(Addr, Addr);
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
    overrideRange.Restore();
    return result;
}
} // namespace Height

} // namespace ShipWander
