#include "wander-center.h"
#include "actor-history.h"
#include "SFSE/SFSE.h"
#include "RE/Starfield.h"
#include "native-adapter.h"
namespace ShipMesh
{
void Install(std::uintptr_t, REL::Trampoline &);
}
#include "smoothing.h"

#include "radius-source-stub.h"
#include "arc-clearance.h"
#include "ship-corridor.h"
#include "route-guard.h"
#include "route-area.h"
#include "deck-branch.h"
#include "local-branch.h"
#include "approach.h"
#include "request-identity.h"
#include "corridor-memory.h"
#include <Windows.h>
#undef ERROR
#include <array>
#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cwchar>
#include <cstring>
#include <filesystem>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <unordered_set>
#include <vector>
namespace
{
constexpr std::uintptr_t kSetup = 0x1A9EB00;
constexpr std::uintptr_t kInstall = 0x27161A0;
constexpr std::size_t kDetailedPointStride = 0x58;
constexpr std::uintptr_t kEdgeWidthCompare = 0xE9CD93;
constexpr std::array<std::uint8_t, 8> kOriginalWidthCompare{
    0xC5, 0xD2, 0x59, 0xCD, // vmulss xmm1, xmm5, xmm5
    0xC5, 0xF8, 0x2F, 0xE1  // vcomiss xmm4, xmm1
};
constexpr std::array<std::uint8_t, 11> kWidthCompareContinuation{0x0F, 0x93, 0xC0, 0x84, 0xC0, 0x0F,
                                                                 0x84, 0xFA, 0x02, 0x00, 0x00};
constexpr std::array<std::uint8_t, 8> kClampStandardWidth{
    0xC5, 0xF2, 0x5D, 0x0D, 0, 0, 0, 0 // vminss xmm1, xmm1, [rip + capSquared]
};
constexpr std::uintptr_t kRequestFilterWidthCompare = 0x2764910;
constexpr std::array<std::uint8_t, 10> kOriginalRequestFilterCompare{
    0xC4, 0x41, 0x02, 0x59, 0xD7, // vmulss xmm10, xmm15, xmm15
    0xC4, 0xC1, 0x78, 0x2F, 0xC2  // vcomiss xmm0, xmm10
};
constexpr std::array<std::uint8_t, 6> kRequestFilterContinuation{
    0x0F, 0x83, 0x94, 0x02, 0x00, 0x00 // jae 2764BB4
};
constexpr std::array<std::uint8_t, 9> kClampRequestFilterWidth{
    0xC4, 0x61, 0x2A, 0x5D, 0x15, 0, 0, 0, 0 // vminss xmm10, xmm10, [rip + capSquared]
};
constexpr std::uintptr_t kSmoothFlaggedCompare = 0x26DCA39;
constexpr std::array<std::uint8_t, 9> kSmoothFlaggedCompareBytes{
    0xC4, 0xC1, 0x12, 0x59, 0xCD, // vmulss xmm1, xmm13, xmm13
    0xC5, 0xF8, 0x2F, 0xD1        // vcomiss xmm2, xmm1
};
constexpr std::array<std::uint8_t, 6> kSmoothFlaggedContinuation{0x0F, 0x83, 0x90, 0x00, 0x00, 0x00};
constexpr std::uintptr_t kSmoothFallbackSquare = 0x26DD807;
constexpr std::array<std::uint8_t, 5> kSmoothFallbackSquareBytes{0xC4, 0x41, 0x12, 0x59,
                                                                 0xF5}; // vmulss xmm14, xmm13, xmm13
constexpr std::array<std::uint8_t, 10> kSmoothFallbackContinuation{0x41, 0x8B, 0xF5, 0x80, 0xBD,
                                                                   0x28, 0x02, 0x00, 0x00, 0x00};
constexpr std::uintptr_t kSmoothFallbackCompareSite = 0x26DD8F9;
constexpr std::array<std::uint8_t, 11> kSmoothFallbackCompare{
    0xC4, 0xC1, 0x78, 0x2F, 0xD6, 0x0F, 0x83, 0x8D, 0x00, 0x00, 0x00 // vcomiss xmm2, xmm14; jae
};
constexpr std::array<std::uint8_t, 9> kClampSmoothFallbackWidth{
    0xC4, 0x61, 0x0A, 0x5D, 0x35, 0, 0, 0, 0 // vminss xmm14, xmm14, [rip + capSquared]
};
struct CallSite
{
    std::uintptr_t at;
    std::uintptr_t original;
};
constexpr CallSite kSetupSite1{0x1A9DE1D, kSetup};
constexpr CallSite kSetupSite2{0x1A9E7E8, kSetup};
constexpr CallSite kSegmentSite{0x26C00BE, 0x26C1CE0};
constexpr CallSite kGraphSite{0x26C3B1D, 0x26C5150};
constexpr CallSite kBadNodeWarningSite{0x26C3FF7, 0x26BC630};
constexpr CallSite kRequestFilterSite{0x26C5667, 0x27647D0};
constexpr CallSite kSmoothSite{0x26C40E2, 0x26C5A90};
constexpr std::array kInstallSites{CallSite{0x271002B, kInstall}, CallSite{0x271248A, kInstall},
                                   CallSite{0x271416C, kInstall}};
constexpr std::array<std::uint8_t, 12> kRequestLayout{0x48, 0x8D, 0x4F, 0x18, 0xE8, 0x55,
                                                      0x37, 0xBD, 0x00, 0x88, 0x5F, 0x42};
constexpr std::array<std::uint8_t, 12> kDetailedPointLayout{0x44, 0x8B, 0x89, 0x90, 0x00, 0x00,
                                                            0x00, 0x49, 0x8B, 0xF8, 0xC5, 0x7A};
struct Location
{
    float x;
    float y;
    float z;
    std::uint32_t origin;
};
static_assert(sizeof(Location) == 16);
struct RetryKey
{
    std::uint32_t cabin = 0, ship = 0;
};
struct FollowerBinding
{
    std::uintptr_t type = 0, interfaceType = 0, controller = 0;
};
bool g_partialDeck = false;
struct Pending
{
    std::uintptr_t request;
    std::uint64_t serial;
    std::uint64_t submitted;
    unsigned actorID = 0;
    Location start;
    Location goal;
    RetryKey retry{};
    std::uintptr_t actor = 0, vtable = 0, follower = 0;
    std::uint64_t parentSerial = 0;
    FollowerBinding binding{};
    std::optional<CorridorMemory::Verified> corridorMemory;
};
struct DeckSnapshot
{
    std::uintptr_t mesh = 0;
    std::vector<unsigned> path;
    std::vector<SeamWeld::Triangle> faces;
    std::vector<SeamWeld::Vertex> vertices;
};
// Per-search state is restored when the engine re-enters the segment solver.
struct SegmentState
{
    std::uint64_t serial;
    std::uint32_t attempt;
    float stockWidth;
    std::uintptr_t retryRequest = 0;
    bool fullChain = false;
    ShipCorridor::Proof crossDeckProof{};
    std::optional<CorridorMemory::Verified> routeMesh;
    bool routeSmoothed = false;
    DeckBranch::Candidate branch{};
    std::shared_ptr<DeckSnapshot> local;
    bool nativeRetry = false;
    std::optional<CorridorMemory::Stamp> branchStamp;
    bool feedbackUsed = false;
    std::optional<CorridorFeedback::Portal> feedbackPortal;
    bool feedbackAbsent = false;
    std::optional<CorridorMemory::Verified> reusedFeedback;
};
struct RejectedEdge
{
    std::uintptr_t mesh = 0, site = 0;
    std::uint16_t triangle = UINT16_MAX;
    std::uint32_t side = UINT32_MAX;
};
struct SmoothReasons
{
    std::uintptr_t list = 0;
    std::array<RejectedEdge, 256> candidates{};
    unsigned count = 0;
    bool overflow = false;
};
thread_local SmoothReasons *g_smoothReasons = nullptr;
using SetupFn = void (*)(void *, void *const *, const void *, const void *, float, std::uint8_t, const void *);
using SegmentFn = bool (*)(void *, std::uint32_t, std::uint32_t);
using GraphFn = bool (*)(void *, const void *, const void *, const void *, void *, void *, const void *);
using AddBadEdgeFn = void (*)(void *, const void *);
using RequestFilterFn = bool (*)(const void *, const void *);
using PathWarningFn = void (*)(void *, const char *, ...);
using SmoothFn = bool (*)(void *, const void *, const void *, void *, const void *, void *, bool);
using InstallFn = void (*)(void *, const void *, const void *);
std::uintptr_t g_base = 0;
SetupFn g_setup = nullptr;
SegmentFn g_segment = nullptr;
GraphFn g_graph = nullptr;
SmoothFn g_smooth = nullptr;
InstallFn g_install = nullptr;
ActorHistory<Pending, 128> g_pending;
std::uint64_t g_serial = 0;
std::mutex g_pendingLock;
float g_edgeWidthCap = 0.0F;
float g_requestFilterWidthCap = 0.0F;
thread_local SegmentState g_segmentState{};
bool g_alignCornerRadius = false;
float g_cornerRadiusMargin = .001F;
bool g_cornerRadiusAtSource = false;
DWORD g_cornerRadiusTls = TLS_OUT_OF_INDEXES;
bool g_alignArcClearance = false;
struct FeedbackFilter
{
    CorridorMemory::Verified memory{};
};
thread_local FeedbackFilter *g_feedbackFilter = nullptr;
thread_local bool g_collectCorridorRetry = false;
thread_local bool g_arcClearanceEligible = false;
thread_local float g_cornerRadiusStock = 0;
float EffectiveWidth(float stock, float cap) noexcept
{
    return cap > 0.0F ? std::min(stock, cap) : stock;
}
template <class T> bool Read(std::uintptr_t address, T &value) noexcept
{
    SIZE_T bytes = 0;
    return address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), &value, sizeof(value),
                             &bytes) &&
           bytes == sizeof(value);
}
bool Valid(const Location &location) noexcept
{
    constexpr float limit = 1.0e8f;
    return std::isfinite(location.x) && std::isfinite(location.y) && std::isfinite(location.z) &&
           std::abs(location.x) < limit && std::abs(location.y) < limit && std::abs(location.z) < limit;
}

// The upper word marks a ship segment. The low word is only nonzero
// while the engine is building circles for an eligible complete chain.
constexpr std::uintptr_t kShipSegment = std::uintptr_t{1} << 32;
struct SegmentScope
{
    void *saved;
    explicit SegmentScope(bool ship)
    {
        auto error = GetLastError();
        saved = TlsGetValue(g_cornerRadiusTls);
        TlsSetValue(g_cornerRadiusTls, reinterpret_cast<void *>(ship ? kShipSegment : 0));
        SetLastError(error);
    }
    ~SegmentScope()
    {
        auto error = GetLastError();
        TlsSetValue(g_cornerRadiusTls, saved);
        SetLastError(error);
    }
};

std::uintptr_t Ptr(std::uintptr_t address)
{
    std::uintptr_t p = 0;
    Read(address, p);
    return p;
}
constexpr std::uintptr_t kActorMovementState = 0x4CB8EE0, kNpcMovementController = 0x4CC0DB0;
std::uintptr_t MovementActor(std::uintptr_t owner) noexcept
{
    if (owner < 0xF0 || Ptr(owner) != g_base + kActorMovementState)
    {
        return 0;
    }
    const auto actor = owner - 0xF0;
    const auto controller = Ptr(actor + 0x240);
    std::uint8_t type = 0;
    return Ptr(controller) == g_base + kNpcMovementController && Ptr(controller + 0xB8) == actor &&
                   Read(actor + 0x2E, type) && type == 0x4B
               ? actor
               : 0;
}
#include "ship-wander.inl"
void HookSetup(void *actor, void *const *requestSlot, const void *start, const void *goal, float radius,
               std::uint8_t flags, const void *auxiliary)
{
    std::uintptr_t request = 0;
    std::uint32_t formId = 0;
    const auto actorAddress = reinterpret_cast<std::uintptr_t>(actor);
    Read(reinterpret_cast<std::uintptr_t>(requestSlot), request);

    const bool selected = actorAddress && Read(actorAddress + 0x28, formId) && formId && formId != 0x14 &&
                          MovementActor(actorAddress + 0xF0) == actorAddress;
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
    if (!request || !hasInput || !Read(request + 0x18, pending.start) || !Read(request + 0x60, pending.goal))
    {
        return;
    }

    pending.actorID = formId;
    if (!Valid(pending.start) || !Valid(pending.goal) || pending.start.origin != UINT32_MAX ||
        pending.goal.origin != UINT32_MAX)
        return;
    auto *player = RE::PlayerCharacter::GetSingleton();
    std::uintptr_t actorCell = 0;
    if (!player || !Read(actorAddress + 0xB0, actorCell) || !actorCell ||
        Ptr(reinterpret_cast<std::uintptr_t>(player) + 0xB0) != actorCell)
        return;
    auto *ship = player->GetSpaceship(true);
    if (!ship || !Read(actorCell + 0x28, pending.retry.cabin) || (pending.retry.cabin >> 24) != 0xFF)
        return;
    std::uintptr_t interior = 0;
    std::uint8_t kind = 0;
    if (!Read(actorCell + 0x58, interior) || !interior || !Read(interior + 0x68, kind) || kind != 1)
        return;
    pending.retry.ship = ship->GetFormID();
    if (!pending.retry.ship)
        return;
    {
        std::lock_guard lock(g_pendingLock);
        pending.serial = ++g_serial;
        g_pending.Register(pending);
    }
    ShipWander::Registered(pending);
    ShipWander::Restart::Invalidate(pending);
    WanderEndpoints::Register(pending);
}
bool GameType(std::uintptr_t type)
{
    return type >= g_base && type - g_base < 0x7000000;
}
bool BoundActor(const Pending &pending, std::uintptr_t follower, const FollowerBinding &binding)
{
    if (!binding.type || !binding.interfaceType || !binding.controller || !pending.actor || !follower)
        return false;
    std::uintptr_t type = 0, interfaceType = 0, controller = 0, owner = 0, ownerType = 0;
    unsigned form = 0;
    if (!Read(follower, type) || type != binding.type || !Read(follower + 0x30, interfaceType) ||
        interfaceType != binding.interfaceType || !Read(pending.actor + 0x240, controller) ||
        controller != binding.controller || !Read(pending.actor + 0x28, form) || form != pending.actorID ||
        MovementActor(pending.actor + 0xF0) != pending.actor || !Read(follower + 0x10, owner) ||
        !Read(owner, ownerType) || !GameType(ownerType))
        return false;
    // A directly decoded different actor always invalidates the cached binding.
    const auto direct = MovementActor(owner);
    return !direct || direct == pending.actor;
}
RequestIdentity::Ownership RequestOwnership(const Pending &pending)
{
    RequestIdentity::Ownership proof;
    proof.shipLocal = pending.retry.ship && pending.retry.cabin;
    if (!proof.shipLocal || !pending.follower || !pending.actor)
        return proof;
    std::uintptr_t owner = 0, active = 0, queued = 0, cell = 0;
    unsigned form = 0, cellId = 0;
    Read(pending.follower + 0x10, owner);
    Read(pending.follower + 0x238, active);
    Read(pending.follower + 0x248, queued);
    proof.held = active == pending.request || queued == pending.request;
    proof.actor =
        Read(pending.actor + 0x28, form) && form == pending.actorID &&
        (MovementActor(owner) == pending.actor || BoundActor(pending, pending.follower, pending.binding));
    proof.cell = Read(pending.actor + 0xB0, cell) && Read(cell + 0x28, cellId) && cellId == pending.retry.cabin;
    return proof;
}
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
    if (!pending.serial || !Read(request + 0x18, start) || !Read(request + 0x60, goal) || !Read(request, type))
        return {};
    const auto age = now >= pending.submitted ? now - pending.submitted : UINT64_MAX;
    const bool changed = !RequestIdentity::Same(start, pending.start) || age > 30000;
    const auto owner = changed ? RequestOwnership(pending) : RequestIdentity::Ownership{};
    const auto match =
        RequestIdentity::Check(pending.start, pending.goal, start, goal, pending.vtable, type, age, owner);
    if (!RequestIdentity::Accepted(match))
    {
        return {};
    }
    // Use the current descriptor for all floor/chain checks, not the creation snapshot.
    std::uintptr_t currentCell = 0;
    unsigned id = 0, form = 0;
    if (!Read(pending.actor + 0x28, form) || form != pending.actorID || !Read(pending.actor + 0xB0, currentCell) ||
        !Read(currentCell + 0x28, id) || id != pending.retry.cabin)
        return {};
    pending.start = start;
    return pending;
}
void BindRequest(const Pending &pending, std::uintptr_t follower)
{
    if (!pending.retry.ship || !pending.actor || !follower)
        return;
    std::uintptr_t owner = 0;
    Read(follower + 0x10, owner);
    FollowerBinding binding{};
    if (MovementActor(owner) == pending.actor)
    {
        Read(follower, binding.type);
        Read(follower + 0x30, binding.interfaceType);
        Read(pending.actor + 0x240, binding.controller);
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
Pending InheritOwnedRequest(std::uintptr_t follower, std::uintptr_t request)
{
    std::uintptr_t previous = 0;
    Read(follower + 0x238, previous);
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
    child.corridorMemory = parent.corridorMemory;
    if (!Read(request, child.vtable) || !Read(request + 0x18, child.start) || !Read(request + 0x60, child.goal) ||
        RequestIdentity::Check(child.start, parent.goal, child.start, child.goal, parent.vtable, child.vtable, 0,
                               {}) != RequestIdentity::Match::exact ||
        child.start.origin != UINT32_MAX || child.goal.origin != UINT32_MAX)
        return {};
    child.retry = parent.retry;
    {
        const std::lock_guard lock(g_pendingLock);
        child.serial = ++g_serial;
        g_pending.Register(child);
    }
    return child;
}
std::optional<CorridorMemory::Stamp> CaptureFeedbackMesh(const CorridorFeedback::Portal &portal)
{
    return CorridorMemory::Capture(portal, [](std::uintptr_t address, void *data, std::size_t size) {
        SIZE_T n = 0;
        return address &&
               ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), data, size, &n) &&
               n == size;
    });
}
Pending FindSearch(void *context)
{
    std::uintptr_t request = 0;
    Read(reinterpret_cast<std::uintptr_t>(context) + 0x38, request);
    return FindPending(request);
}
using RouteGuard::Point;
struct CheckedRoute
{
    RouteArea::Keys area;
    std::uint64_t inheritedFrom = 0;
    std::uint64_t serial = 0, created = 0;
    std::uintptr_t request = 0, solution = 0;
    Point goal{};
    CorridorMemory::Verified mesh{};
    std::vector<Point> path;
    RouteGuard::Progress progress{};
};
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
void SaveArea(CheckedRoute &r)
{
    r.area.clear();
    auto live = AreaStamp(r, r.area);
    if (!live || *live != r.mesh.stamp)
        r.area.clear();
}
std::mutex g_guardLock;
ActorHistory<CheckedRoute, 8> g_checked;
ActorHistory<CheckedRoute, 8> g_partial;

Point XYZ(const Location &l)
{
    return {l.x, l.y, l.z};
}
bool ReadRoutePoints(std::uintptr_t solution, std::vector<Point> &points, bool allowPartial = true);
bool ReadRoute(std::uintptr_t solution, std::vector<Point> &points)
{
    return ReadRoutePoints(solution, points, false);
}
void RememberRoute(const Pending &p, std::uintptr_t solution, const CorridorMemory::Verified &mesh)
{
    CheckedRoute saved;
    if (!ReadRoute(solution, saved.path) || RouteGuard::Distance(saved.path.back(), XYZ(p.goal)) > .24f)
        return;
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
bool ReadRoutePoints(std::uintptr_t solution, std::vector<Point> &points, bool allowPartial)
{
    unsigned count = 0, capacity = 0;
    std::uintptr_t data = 0;
    std::uint8_t flag = 1;
    if (!solution || !Read(solution + 0xA4, flag) || flag > unsigned(allowPartial) ||
        !Read(solution + 0x90, count) || count < 2 || count > 256 || !Read(solution + 0x94, capacity) ||
        capacity < count || !Read(solution + 0x98, data) || !data)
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
bool HookSegment(void *context, std::uint32_t first, std::uint32_t last)
{
    const auto pending = FindSearch(context);
    const auto previous = std::exchange(g_segmentState, SegmentState{pending.serial, 0, -1.0F});

    // The width stubs use this thread's slot only during a ship NPC segment.
    SegmentScope scope(pending.serial != 0);
    if (first == 0 && last == 1 && pending.retry.ship && pending.retry.cabin)
    {
        g_segmentState.retryRequest = pending.request;
    }
    const bool found = g_segment(context, first, last);

    if (g_partialDeck && !found && pending.serial && g_segmentState.routeMesh &&
        g_segmentState.retryRequest == pending.request && first == 0 && last == 1 && g_segmentState.fullChain &&
        pending.retry.ship && pending.retry.cabin &&
        (g_segmentState.crossDeckProof || std::abs(pending.goal.z - pending.start.z) <= .25f))
    {
        try
        {
            CheckedRoute r{};
            r.solution = Ptr(reinterpret_cast<std::uintptr_t>(context) + 0x40);
            std::uint8_t flag = 0;
            if (r.solution && Read(r.solution + 0xA4, flag) && flag == 1 && ReadRoutePoints(r.solution, r.path) &&
                r.path.size() >= 6 && (g_segmentState.crossDeckProof || r.path.size() >= 12) &&
                std::abs(r.path.back()[2] - pending.goal.z) <= .45f)
            {
                r.serial = pending.serial;
                r.request = pending.request;
                r.created = GetTickCount64();
                r.progress.tick = r.created;
                r.goal = XYZ(pending.goal);
                r.mesh = *g_segmentState.routeMesh;
                SaveArea(r);
                std::lock_guard lock(g_guardLock);
                g_partial.Push(pending.actorID, std::move(r));
            }
        }
        catch (...)
        {
        }
    }
    if (found && pending.serial && g_segmentState.routeMesh && g_segmentState.routeSmoothed &&
        g_segmentState.retryRequest == pending.request && first == 0 && last == 1)
    {
        try
        {
            std::uintptr_t solution = 0;
            if (Read(reinterpret_cast<std::uintptr_t>(context) + 0x40, solution))
                RememberRoute(pending, solution, *g_segmentState.routeMesh);
        }
        catch (...)
        {
        }
    }
    g_segmentState = previous;
    return found;
}
ShipCorridor::Proof AuditShipCorridor(std::uintptr_t data, unsigned count, const void *start,
                                      const void *goal) noexcept
{
    using namespace ShipCorridor;
    Proof proof;
    try
    {
        if (!data || !count || count > 16384)
        {
            proof.status = Status::invalid_array;
            return proof;
        }
        std::uintptr_t fromInfo = 0, toInfo = 0, mesh = 0, info = 0, vp = 0, tp = 0;
        unsigned nv = 0, nt = 0;
        std::uint16_t first = UINT16_MAX, last = UINT16_MAX;
        const auto a = reinterpret_cast<std::uintptr_t>(start), b = reinterpret_cast<std::uintptr_t>(goal);
        if (!Read(a + 0x10, fromInfo) || !Read(b + 0x10, toInfo) || !fromInfo || fromInfo != toInfo)
        {
            proof.status = Status::different_mesh;
            return proof;
        }
        if (!Read(data, mesh) || !mesh || !Read(mesh + 0x198, info) || info != fromInfo)
        {
            proof.status = Status::different_mesh;
            return proof;
        }
        if (!Read(a + 0x20, first) || !Read(b + 0x20, last) || !Read(mesh + 0x10, nv) || !nv || nv > 65535 ||
            !Read(mesh + 0x20, nt) || !nt || nt > 65535 || !Read(mesh + 0x18, vp) || !Read(mesh + 0x28, tp))
        {
            proof.status = Status::unreadable;
            return proof;
        }
        std::vector<std::array<std::byte, 0x20>> entries(count);
        std::vector<SeamWeld::Vertex> vertices(nv);
        std::vector<SeamWeld::Triangle> faces(nt);
        const auto copy = [](std::uintptr_t address, void *out, std::size_t bytes) {
            SIZE_T n = 0;
            return address &&
                   ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), out, bytes,
                                     &n) &&
                   n == bytes;
        };
        if (!copy(data, entries.data(), count * 0x20u) || !copy(vp, vertices.data(), nv * sizeof(vertices[0])) ||
            !copy(tp, faces.data(), nt * sizeof(faces[0])))
        {
            proof.status = Status::unreadable;
            return proof;
        }
        std::vector<unsigned> path;
        path.reserve(count);
        for (unsigned i = 0; i < count; ++i)
        {
            std::uintptr_t owner = 0;
            std::uint16_t triangle = UINT16_MAX;
            std::memcpy(&owner, entries[i].data(), 8);
            std::memcpy(&triangle, entries[i].data() + 8, 2);
            if (owner != mesh)
            {
                proof.status = Status::different_mesh;
                proof.failedIndex = i;
                return proof;
            }
            path.push_back(triangle);
        }
        auto checked = Validate(path, faces, vertices, first, last);
        if (checked)
        {
            for (unsigned i = 1; i < count; ++i)
            {
                auto u = path[i - 1], v = path[i];
                if (u == v)
                    continue;
                for (unsigned j = 0; j < 3; ++j)
                    for (unsigned k = 0; k < 3; ++k)
                    {
                        if (faces[u].neighbors[j] != v || faces[v].neighbors[k] != u)
                            continue;
                        CorridorFeedback::Portal portal{mesh, u, j, v, k};
                        auto stamp = CaptureFeedbackMesh(portal);
                        if (stamp)
                            g_segmentState.routeMesh =
                                CorridorMemory::Verified{portal, *stamp, GetTickCount64(), g_segmentState.serial};
                    }
                break;
            }
        }
        if (checked && g_segmentState.attempt == 1 && g_segmentState.retryRequest && !g_segmentState.feedbackUsed)
        {
            auto &tr = g_segmentState;
            Location from{}, to{};
            if (Read(tr.retryRequest + 0x18, from) && Read(tr.retryRequest + 0x60, to) && Valid(from) &&
                Valid(to) && from.origin == UINT32_MAX && to.origin == UINT32_MAX &&
                std::abs(from.z - to.z) > 1.5f)
            {
                const float width =
                    std::max(.05f, std::max(EffectiveWidth(tr.stockWidth, g_edgeWidthCap),
                                            EffectiveWidth(tr.stockWidth, g_requestFilterWidthCap)));
                try
                {
                    tr.branch = DeckBranch::Select(mesh, path, faces, vertices, from.z, to.z, width);
                    if (tr.branch.length)
                        tr.branchStamp = CaptureFeedbackMesh(tr.branch.portal);
                }
                catch (...)
                {
                    tr.branch = {};
                    tr.branchStamp.reset();
                }
            }
        }
        if (checked && g_segmentState.routeMesh && !g_segmentState.feedbackUsed &&
            (checked.maxZ - checked.minZ < .70f || (g_segmentState.retryRequest && g_segmentState.attempt <= 2)))
        {
            try
            {
                auto snap = std::make_shared<DeckSnapshot>();
                snap->mesh = mesh;
                snap->path = std::move(path);
                snap->faces = std::move(faces);
                snap->vertices = std::move(vertices);
                g_segmentState.local = std::move(snap);
            }
            catch (...)
            {
            }
        }
        return checked;
    }
    catch (...)
    {
        proof.status = Status::allocation_failed;
        return proof;
    }
}
bool HookGraph(void *context, const void *start, const void *goal, const void *badNodes, void *triangles,
               void *exclusions, const void *controls)
{
    const auto pending = FindSearch(context);
    const auto badNodeArray = reinterpret_cast<std::uintptr_t>(badNodes);
    std::uint32_t badBefore = 0;
    bool readBadBefore = false;
    const auto attempt = pending.serial && pending.serial == g_segmentState.serial ? ++g_segmentState.attempt : 0;
    if (attempt)
    {
        g_segmentState.stockWidth = -1.0F;
    }
    if (pending.serial)
    {
        readBadBefore = Read(badNodeArray, badBefore);
        float agentRadius = 0.0F;
        if (Read(pending.request + 0x148, agentRadius) && std::isfinite(agentRadius) && agentRadius >= 0.0F)
        {
            const float originalWidth = 2.0F * agentRadius;
            if (attempt)
            {
                g_segmentState.stockWidth = originalWidth;
            }
        }
    }
    // Only use the existing second attempt after the engine itself skipped smoothing.
    // The skip already gave this segment its own mutable exclusion list.
    auto &segment = g_segmentState;
    if (attempt == 2 && segment.nativeRetry && segment.local && segment.routeMesh && readBadBefore &&
        badBefore > 0 && badBefore <= 32 && pending.request == segment.retryRequest && pending.retry.cabin &&
        pending.retry.ship && pending.start.origin == UINT32_MAX && pending.goal.origin == UINT32_MAX &&
        std::abs(pending.goal.z - pending.start.z) <= .20f)
    {
        try
        {
            const auto &snap = *segment.local;
            auto pick = Approach::Select(segment.routeMesh->stamp.mesh, snap.path, snap.faces, snap.vertices,
                                         segment.stockWidth * .5f, pending.start.z);
            auto live = pick.avoid.mesh ? CaptureFeedbackMesh(pick.avoid) : std::optional<CorridorMemory::Stamp>{};
            std::uintptr_t fromInfo = 0, toInfo = 0;
            const bool stable =
                live && *live == segment.routeMesh->stamp &&
                Read(reinterpret_cast<std::uintptr_t>(start) + 0x10, fromInfo) && fromInfo == live->info &&
                Read(reinterpret_cast<std::uintptr_t>(goal) + 0x10, toInfo) && toInfo == live->info;

            if (stable)
            {
                for (bool reverse : {false, true})
                {
                    const auto key = pick.avoid.Key(reverse);
                    const auto lookup = reinterpret_cast<int (*)(const void *, const void *)>(g_base + 0xE580B0);
                    if (lookup(badNodes, key.data()) != -1)
                        continue;
                    unsigned n = 0;
                    reinterpret_cast<AddBadEdgeFn>(g_base + 0x2DC030)(reinterpret_cast<void *>(badNodeArray),
                                                                      key.data());
                    if (!Read(badNodeArray, n) || n != badBefore + 1)
                        break;
                    badBefore = n;
                }
            }
        }
        catch (...)
        {
        }
    }
    FeedbackFilter feedback;
    bool reuse = false;
    g_segmentState.reusedFeedback.reset();
    if (pending.corridorMemory && pending.serial == g_segmentState.serial &&
        g_segmentState.retryRequest == pending.request && pending.retry.ship && pending.retry.cabin &&
        pending.start.origin == UINT32_MAX && pending.goal.origin == UINT32_MAX &&
        std::abs(pending.start.z - pending.goal.z) > .25F)
    {
        const auto &saved = *pending.corridorMemory;
        std::uintptr_t a = 0, b = 0;
        const auto owned = RequestOwnership(pending);
        const bool scope = CorridorMemory::Fresh(saved, GetTickCount64()) && owned.held && owned.actor &&
                           owned.cell && Read(reinterpret_cast<std::uintptr_t>(start) + 0x10, a) &&
                           Read(reinterpret_cast<std::uintptr_t>(goal) + 0x10, b) && a == b &&
                           a == saved.stamp.info;
        const auto live = scope ? CaptureFeedbackMesh(saved.portal) : std::optional<CorridorMemory::Stamp>{};
        reuse = live && *live == saved.stamp;
        if (reuse)
            feedback.memory = saved;
    }
    const auto previousFeedback = std::exchange(g_feedbackFilter, reuse ? &feedback : nullptr);

    const bool found = g_graph(context, start, goal, badNodes, triangles, exclusions, controls);

    g_feedbackFilter = previousFeedback;
    if (!pending.serial)
    {
        return found;
    }
    std::uint32_t count = 0;
    std::uintptr_t data = 0;
    const auto array = reinterpret_cast<std::uintptr_t>(triangles);
    Read(array, count);
    Read(array + 0x10, data);
    g_segmentState.fullChain = false;
    std::uintptr_t fromInfo = 0, toInfo = 0;
    if (g_segmentState.serial == pending.serial && g_segmentState.retryRequest == pending.request && found &&
        data && count >= 2 && count <= 16384 && Read(reinterpret_cast<std::uintptr_t>(start) + 0x10, fromInfo) &&
        fromInfo && Read(reinterpret_cast<std::uintptr_t>(goal) + 0x10, toInfo) && fromInfo == toInfo)
    {
        const auto matchesEnd = [&](std::uintptr_t item, const void *descriptor) {
            std::uintptr_t mesh = 0, info = 0;
            std::uint16_t actual = UINT16_MAX, expected = UINT16_MAX;
            return Read(item, mesh) && mesh && Read(mesh + 0x198, info) && info == fromInfo &&
                   Read(item + 8, actual) && actual != UINT16_MAX &&
                   Read(reinterpret_cast<std::uintptr_t>(descriptor) + 0x20, expected) && actual == expected;
        };
        g_segmentState.fullChain = matchesEnd(data, start) && matchesEnd(data + (count - 1) * 0x20, goal);
    }
    g_segmentState.local.reset();
    g_segmentState.routeMesh.reset();
    g_segmentState.routeSmoothed = false;
    g_segmentState.crossDeckProof = {};
    if (pending.serial && g_segmentState.retryRequest == pending.request && pending.retry.ship &&
        pending.retry.cabin && found && g_segmentState.fullChain &&
        !(std::abs(pending.start.z - pending.goal.z) > .25F))
        (void)AuditShipCorridor(data, count, start, goal);
    if (std::abs(pending.start.z - pending.goal.z) > .25F)
    {
        auto &proof = g_segmentState.crossDeckProof;
        if (g_segmentState.serial != pending.serial || g_segmentState.retryRequest != pending.request ||
            !pending.retry.ship || !pending.retry.cabin)
            proof.status = ShipCorridor::Status::context_mismatch;
        else if (!found)
            proof.status = ShipCorridor::Status::search_failed;
        else
            proof = AuditShipCorridor(data, count, start, goal);
        g_segmentState.fullChain = bool(proof);
    }
    if (reuse && found && g_segmentState.fullChain && bool(g_segmentState.crossDeckProof))
    {
        const auto &avoided = feedback.memory.portal;
        bool readable = data && count && count <= 16384, present = false;
        std::uintptr_t previousMesh = 0;
        std::uint16_t previousTriangle = UINT16_MAX;
        for (unsigned i = 0; readable && i < count; ++i)
        {
            std::uintptr_t mesh = 0;
            std::uint16_t triangle = UINT16_MAX;
            readable = Read(data + 0x20 * i, mesh) && Read(data + 0x20 * i + 8, triangle);
            if (mesh == avoided.mesh && previousMesh == mesh &&
                ((previousTriangle == avoided.triangle && triangle == avoided.reverseTriangle) ||
                 (previousTriangle == avoided.reverseTriangle && triangle == avoided.triangle)))
                present = true;
            previousMesh = mesh;
            previousTriangle = triangle;
        }
        if (readable && !present)
            g_segmentState.reusedFeedback = feedback.memory;
    }
    if (g_segmentState.feedbackPortal)
    {
        const auto &avoided = *g_segmentState.feedbackPortal;
        bool present = false, readable = data && count && count <= 16384;
        std::uintptr_t previousMesh = 0;
        std::uint16_t previousTri = UINT16_MAX;
        for (unsigned i = 0; readable && i < count; ++i)
        {
            std::uintptr_t owner = 0;
            std::uint16_t t = UINT16_MAX;
            readable = Read(data + 0x20 * i, owner) && Read(data + 0x20 * i + 8, t);
            if (owner == avoided.mesh && previousMesh == owner &&
                ((previousTri == avoided.triangle && t == avoided.reverseTriangle) ||
                 (previousTri == avoided.reverseTriangle && t == avoided.triangle)))
                present = true;
            previousMesh = owner;
            previousTri = t;
        }
        g_segmentState.feedbackAbsent = found && readable && !present;
    }
    return found;
}
void HookBadNodeWarning(void *logger, const char *message)
{
    if (g_segmentState.serial)
    {
        if (g_segmentState.attempt == 1)
            g_segmentState.nativeRetry = true;
    }
    const auto original = reinterpret_cast<PathWarningFn>(g_base + kBadNodeWarningSite.original);
    original(logger, message);
}
bool AllowsRememberedPortal(const void *edge)
{
    auto *filter = g_feedbackFilter;
    if (!filter)
        return true;
    std::uintptr_t mesh = 0;
    std::uint16_t triangle = UINT16_MAX;
    unsigned side = UINT32_MAX;
    const auto address = reinterpret_cast<std::uintptr_t>(edge);
    if (!Read(address, mesh) || !Read(address + 8, triangle) || !Read(address + 0x10, side) ||
        !CorridorMemory::Rejects(filter->memory, mesh, triangle, side))
        return true;
    return false;
}
bool HookRequestFilter(const void *request, const void *edge)
{
    const auto original = reinterpret_cast<RequestFilterFn>(g_base + kRequestFilterSite.original);
    const bool accepted = original(request, edge) && AllowsRememberedPortal(edge);
    return accepted;
}
RejectedEdge SmoothKey(std::uintptr_t address)
{
    RejectedEdge key{};
    Read(address, key.mesh);
    Read(address + 8, key.triangle);
    Read(address + 0x10, key.side);
    return key;
}
void RememberRejection(std::uintptr_t site, const void *edge)
{
    auto *rejections = g_smoothReasons;
    if (!rejections)
        return;
    if (rejections->count >= rejections->candidates.size())
    {
        rejections->overflow = true;
        return;
    }
    auto key = SmoothKey(reinterpret_cast<std::uintptr_t>(edge));
    key.site = site;
    rejections->candidates[rejections->count++] = key;
}
template <std::uintptr_t Site> int HookSmoothLookup(const void *list, const void *edge)
{
    const auto result = reinterpret_cast<int (*)(const void *, const void *)>(g_base + 0xE580B0)(list, edge);
    if (result == -1 && g_smoothReasons && reinterpret_cast<std::uintptr_t>(list) == g_smoothReasons->list)
        RememberRejection(Site, edge);
    return result;
}
struct ForwardChecks
{
    unsigned failures = 0, mask = 0;

    unsigned volumeCalls = 0;
    float volumeRadius = 0;
};
thread_local ForwardChecks *g_forwardChecks = nullptr;
template <unsigned Bit> void CheckForward(bool passed)
{
    if (auto *checks = g_forwardChecks)
    {

        if (!passed)
        {
            ++checks->failures;
            checks->mask |= Bit;
        }
    }
}
template <std::uintptr_t Original, unsigned Bit>
bool HookForwardFive(void *a, const void *b, const void *c, void *d, const void *e)
{
    const bool ok = reinterpret_cast<bool (*)(void *, const void *, const void *, void *, const void *)>(
        g_base + Original)(a, b, c, d, e);
    CheckForward<Bit>(ok);
    return ok;
}
bool HookNavRay(void *from, void *target, void *output, void *parameters, void *auxiliary, float *cost)
{
    const bool ok = reinterpret_cast<bool (*)(void *, void *, void *, void *, void *, float *)>(
        g_base + 0x275F8D0)(from, target, output, parameters, auxiliary, cost);
    Smoothing::RayProbe(from, target, output, ok);
    return ok;
}
bool HookSegmentVolume(void *input, void *rules)
{
    const auto address = reinterpret_cast<std::uintptr_t>(input);
    float fullWidth = 0;
    Read(address + 0x2C, fullWidth);
    const bool result = reinterpret_cast<bool (*)(void *, void *)>(g_base + 0x275FF90)(input, rules);
    if (g_forwardChecks)
    {
        ++g_forwardChecks->volumeCalls;
        g_forwardChecks->volumeRadius = fullWidth * .5F;
    }
    return result;
}
bool HookForwardGeometry(void *a, const void *b, const void *c, void *d, const void *e, const void *f, void *g,
                         bool h, bool i, void *j)
{
    using Fn = bool (*)(void *, const void *, const void *, void *, const void *, const void *, void *, bool, bool,
                        void *);
    const bool ok = reinterpret_cast<Fn>(g_base + 0x275ECB0)(a, b, c, d, e, f, g, h, i, j);
    CheckForward<2>(ok);
    return ok;
}
bool HookForwardFour(void *a, const void *b, const void *c, void *d)
{
    const auto original =
        reinterpret_cast<bool (*)(void *, const void *, const void *, void *)>(g_base + 0x275E950);
    const bool stock = original(a, b, c, d);
    bool ok = stock;
    auto *checks = g_forwardChecks;
    if (!stock && g_alignArcClearance && g_arcClearanceEligible && checks && !checks->failures &&
        checks->volumeCalls)
    {
        ArcClearance::Descriptor descriptor{};
        float cornerRadius = 0;
        if (Read(reinterpret_cast<std::uintptr_t>(a), descriptor) &&
            Read(reinterpret_cast<std::uintptr_t>(c) + 0xC, cornerRadius) && std::isfinite(cornerRadius) &&
            cornerRadius >= .15F)
        {
            if (auto edit = ArcClearance::Prepare(descriptor, checks->volumeRadius))
            {
                ok = original(edit->descriptor.data(), b, c, d);
            }
        }
    }
    CheckForward<4>(ok);
    return ok;
}
bool HookForwardCallback(void *a, const void *b, void *c)
{
    const auto table = *reinterpret_cast<const std::uintptr_t *>(a);
    const auto fn = *reinterpret_cast<const std::uintptr_t *>(table + 0x10);
    const bool ok = reinterpret_cast<bool (*)(void *, const void *, void *)>(fn)(a, b, c);
    CheckForward<8>(ok);
    return ok;
}
void HookCornerShapeBuild(void *builder)
{
    if (g_cornerRadiusAtSource)
    {
        const bool eligible = g_cornerRadiusStock >= .15F && g_cornerRadiusStock <= .65F;
        const float radius =
            eligible ? std::min(g_cornerRadiusStock,
                                std::max(g_cornerRadiusStock - .01F, std::min(g_cornerRadiusStock, .01F)) +
                                    g_cornerRadiusMargin)
                     : 0;
        std::uint32_t bits = 0;
        std::memcpy(&bits, &radius, sizeof(bits));
        const auto savedError = GetLastError();
        const auto previous = TlsGetValue(g_cornerRadiusTls);
        if (TlsSetValue(g_cornerRadiusTls,
                        reinterpret_cast<void *>((reinterpret_cast<std::uintptr_t>(previous) & kShipSegment) |
                                                 std::uintptr_t(bits))))
        {
            struct RestoreTls
            {
                DWORD slot;
                void *previous;
                ~RestoreTls()
                {
                    const auto error = GetLastError();
                    TlsSetValue(slot, previous);
                    SetLastError(error);
                }
            };
            {
                RestoreTls restore{g_cornerRadiusTls, previous};
                SetLastError(savedError);
                reinterpret_cast<void (*)(void *)>(g_base + 0x26D5F50)(builder);
            }
            Smoothing::Shapes(builder);
            return;
        }
        SetLastError(savedError);
    }
    reinterpret_cast<void (*)(void *)>(g_base + 0x26D5F50)(builder);
    Smoothing::Shapes(builder);
}
bool HookSmoothRun(void *builder, const void *start, const void *end)
{
    using Fn = bool (*)(void *, const void *, const void *);

    Smoothing::Run graph(builder, g_collectCorridorRetry);
    const bool result = reinterpret_cast<Fn>(g_base + 0x26D55C0)(builder, start, end);
    graph.Finish(result);
    return result;
}
unsigned HookFilteredTangents(const void *descriptor, const void *direction, const void *target, void *output)
{
    Smoothing::Tangent tangent(descriptor, target);
    const auto result = reinterpret_cast<unsigned (*)(const void *, const void *, const void *, void *)>(
        g_base + 0x26DBC30)(descriptor, direction, target, output);
    tangent.Finish(result);
    return result;
}
unsigned HookRawTangents(const void *from, const void *to, unsigned side, void *output)
{

    const auto result = reinterpret_cast<unsigned (*)(const void *, const void *, unsigned, void *)>(
        g_base + 0x26D3410)(from, to, side, output);
    if (result == 1 && Smoothing::Tangent::current)
        Smoothing::Tangent::current->single = true;
    return result;
}
float HookSmoothForward(void *builder, const void *state)
{
    Smoothing::Evaluation graph(state);
    ForwardChecks checks;
    const auto previous = std::exchange(g_forwardChecks, g_smoothReasons ? &checks : nullptr);
    const float result = reinterpret_cast<float (*)(void *, const void *)>(g_base + 0x26DC200)(builder, state);
    g_forwardChecks = previous;
    graph.Finish(result, checks.mask);
    return result;
}
// Add at most one rejected portal to the native retry list, never a synthetic path.
bool HookSmooth(void *context, const void *start, const void *goal, void *badNodes, const void *triangles,
                void *exclusions, bool partialInput)
{
    const auto pending = FindSearch(context);
    SmoothReasons reasons{.list = reinterpret_cast<std::uintptr_t>(badNodes)};
    unsigned originalBad = 0;
    const bool known = pending.serial && Read(reasons.list, originalBad);
    const auto previous = std::exchange(g_smoothReasons, pending.serial ? &reasons : nullptr);
    float cornerRadius = 0;
    const float deltaZ = std::abs(pending.start.z - pending.goal.z);
    const bool crossDeck = deltaZ > .25F;
    const bool shipLocal = pending.serial && pending.retry.ship && pending.start.origin == UINT32_MAX &&
                           pending.goal.origin == UINT32_MAX;
    const bool crossVerified = crossDeck && bool(g_segmentState.crossDeckProof);
    const bool align = g_alignCornerRadius && pending.serial && pending.retry.ship && g_segmentState.fullChain &&
                       !partialInput && pending.start.origin == UINT32_MAX && pending.goal.origin == UINT32_MAX &&
                       (deltaZ <= .20F || crossVerified) && Read(pending.request + 0x148, cornerRadius) &&
                       std::isfinite(cornerRadius) && cornerRadius >= .15F && cornerRadius <= .65F;
    const auto previousRadius = std::exchange(g_cornerRadiusStock, align ? cornerRadius : 0);
    const bool graphEligible = shipLocal;
    const auto priorArc =
        std::exchange(g_arcClearanceEligible,
                      graphEligible && !partialInput && g_segmentState.fullChain && (!crossDeck || crossVerified));
    const bool feedbackEligible = align && g_alignArcClearance && crossVerified && !partialInput &&
                                  g_segmentState.fullChain && !g_segmentState.feedbackUsed && known &&
                                  originalBad <= 16384;
    const auto priorCollect = std::exchange(g_collectCorridorRetry, feedbackEligible);
    if (feedbackEligible)
        Smoothing::ResetRetryPortal();
    if (!partialInput)
        WanderEndpoints::Slope(context, goal, triangles);
    const bool found = g_smooth(context, start, goal, badNodes, triangles, exclusions, partialInput);
    auto proposal = feedbackEligible ? Smoothing::TakeRetryPortal() : std::optional<CorridorFeedback::Portal>{};
    g_collectCorridorRetry = priorCollect;
    unsigned badAfterNative = UINT32_MAX;
    auto &tr = g_segmentState;
    bool localProposal = false;
    const bool deckFallback = crossDeck && crossVerified && feedbackEligible && !proposal && !tr.reusedFeedback &&
                              tr.attempt <= 2 && std::abs(pending.goal.z - pending.start.z) > 1.5f;
    if (!found && (!crossDeck || deckFallback) && align && !partialInput && tr.local && tr.routeMesh &&
        !tr.feedbackUsed && tr.serial == pending.serial && tr.retryRequest == pending.request && known &&
        !reasons.overflow && Read(reasons.list, badAfterNative) && badAfterNative > originalBad &&
        badAfterNative <= 16384)
    {
        try
        {
            const auto &snap = *tr.local;
            std::vector<CorridorFeedback::Portal> blocked;
            std::uintptr_t keys = 0;
            if (Read(reasons.list + 0x10, keys) && keys && badAfterNative <= 64)
                for (unsigned i = 0; i < badAfterNative; ++i)
                {
                    auto key = SmoothKey(keys + i * 0x18);
                    if (key.mesh != snap.mesh || key.side >= 3)
                        continue;
                    if (i >= originalBad &&
                        std::any_of(reasons.candidates.begin(), reasons.candidates.begin() + reasons.count,
                                    [&](const auto &r) {
                                        return r.site == 0x26DDB29 && r.mesh == key.mesh &&
                                               r.triangle == key.triangle && r.side == key.side;
                                    }))
                        blocked.push_back({key.mesh, key.triangle, key.side});
                }
            if (!blocked.empty())
            {
                auto pick = LocalBranch::Select(snap.mesh, snap.path, snap.faces, snap.vertices, blocked,
                                                cornerRadius, pending.start.z);
                if (deckFallback && !pick.steps)
                {
                    pick = LocalBranch::Select(snap.mesh, snap.path, snap.faces, snap.vertices, blocked,
                                               cornerRadius, pending.goal.z);
                }
                if (deckFallback && !pick.steps)
                {
                    for (float floor : {pending.start.z, pending.goal.z})
                    {
                        pick = LocalBranch::AroundGroup(snap.mesh, snap.path, snap.faces, snap.vertices, blocked,
                                                        cornerRadius, floor);
                        if (pick.steps)
                        {
                            break;
                        }
                    }
                }
                const auto live =
                    pick.steps ? CaptureFeedbackMesh(pick.edge) : std::optional<CorridorMemory::Stamp>{};
                localProposal = live && *live == tr.routeMesh->stamp;
                if (localProposal)
                    proposal = pick.edge;
            }
        }
        catch (...)
        {
            localProposal = false;
        }
    }
    if (!found && feedbackEligible && !proposal && tr.attempt == 1 && !tr.reusedFeedback &&
        pending.serial == tr.serial && tr.retryRequest == pending.request && originalBad == 0 &&
        Read(reinterpret_cast<std::uintptr_t>(badNodes), badAfterNative) && !badAfterNative)
    {
        const auto &candidate = tr.branch;
        const auto &edge = candidate.portal;
        auto live = tr.branchStamp ? CaptureFeedbackMesh(edge) : std::optional<CorridorMemory::Stamp>{};
        const bool stable = live && tr.branchStamp && *live == *tr.branchStamp;
        if (stable && candidate.length)
            proposal = edge;
        else if (tr.local && tr.routeMesh && deltaZ > 1.5f)
        {
            try
            {
                const auto &snap = *tr.local;
                float width = std::max(.05f, std::max(EffectiveWidth(tr.stockWidth, g_edgeWidthCap),
                                                      EffectiveWidth(tr.stockWidth, g_requestFilterWidthCap)));
                auto alt = DeckBranch::OtherRamp(snap.mesh, snap.path, snap.faces, snap.vertices, pending.start.z,
                                                 pending.goal.z, width, edge.pathIndex);
                auto stamp = alt.length ? CaptureFeedbackMesh(alt.portal) : std::optional<CorridorMemory::Stamp>{};
                if (stamp && *stamp == tr.routeMesh->stamp)
                    proposal = alt.portal;
            }
            catch (...)
            {
            }
        }
    }
    if (!found && (feedbackEligible || localProposal) && proposal &&
        Read(reinterpret_cast<std::uintptr_t>(badNodes), badAfterNative) && badAfterNative >= originalBad &&
        badAfterNative <= 16384)
    {
        // One undirected portal per native segment. Use the same allocator and key operations as stock smoothing.
        g_segmentState.feedbackUsed = true;
        g_segmentState.feedbackPortal = proposal;

        for (bool reverse : {false, true})
        {
            const auto key = proposal->Key(reverse);
            const auto lookup = reinterpret_cast<int (*)(const void *, const void *)>(g_base + 0xE580B0);
            if (lookup(badNodes, key.data()) != -1)
                continue;
            reinterpret_cast<AddBadEdgeFn>(g_base + 0x2DC030)(badNodes, key.data());
        }
    }
    if (found && !partialInput && crossVerified && pending.serial == g_segmentState.serial &&
        g_segmentState.retryRequest == pending.request && g_segmentState.fullChain &&
        g_segmentState.feedbackPortal && g_segmentState.feedbackAbsent)
    {
        const auto owned = RequestOwnership(pending);
        const auto portal = *g_segmentState.feedbackPortal;
        const auto stamp = owned.held && owned.actor && owned.cell ? CaptureFeedbackMesh(portal)
                                                                   : std::optional<CorridorMemory::Stamp>{};

        if (stamp)
        {
            const std::lock_guard lock(g_pendingLock);
            auto *entry = g_pending.Find(pending.request);
            if (entry && entry->serial == pending.serial)
                entry->corridorMemory = CorridorMemory::Verified{portal, *stamp, GetTickCount64(), pending.serial};
        }
    }
    if (found && !partialInput && crossVerified && pending.serial == g_segmentState.serial &&
        g_segmentState.retryRequest == pending.request && g_segmentState.fullChain &&
        g_segmentState.reusedFeedback)
    {
        const auto used = *g_segmentState.reusedFeedback;
        const auto owned = RequestOwnership(pending);
        Location liveGoal{};
        std::uintptr_t liveType = 0;
        const bool identityValid = Read(pending.request, liveType) && liveType == pending.vtable &&
                                   Read(pending.request + 0x60, liveGoal) &&
                                   RequestIdentity::Same(liveGoal, pending.goal);
        const bool ownerValid = owned.held && owned.actor && owned.cell && identityValid;
        const auto stamp = ownerValid ? CaptureFeedbackMesh(used.portal) : std::optional<CorridorMemory::Stamp>{};

        if (stamp)
        {
            const std::lock_guard lock(g_pendingLock);
            auto *entry = g_pending.Find(pending.request);
            if (entry && entry->serial == pending.serial && entry->corridorMemory)
                (void)CorridorMemory::Renew(*entry->corridorMemory, used, *stamp, true, ownerValid,
                                            GetTickCount64());
        }
    }
    g_arcClearanceEligible = priorArc;
    g_cornerRadiusStock = previousRadius;
    g_smoothReasons = previous;
    g_segmentState.routeSmoothed =
        found && !partialInput && g_segmentState.fullChain && pending.serial == g_segmentState.serial;
    return found;
}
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
// Input is the final point after native Wander shortening, in ship space.
#include "wander-endpoints.inl"
// Only the normal replacement call. The caller owns both queued slots and releases them
// after the void install call. Never retain a native pointer by changing a reference count.
struct Splice
{
    std::uintptr_t follower = 0, from = 0, source = 0, to = 0, solution = 0;
    std::uint64_t tick = 0;
};
thread_local Splice g_splice{};
bool SameFamily(const Pending &child, std::uint64_t source)
{
    std::lock_guard lock(g_pendingLock);
    auto parent = child.parentSerial;
    for (unsigned i = 0; i < 16 && parent && parent < child.serial; ++i)
    {
        const auto records = g_pending.For(child.actorID);
        const auto it = std::ranges::find(records, parent, &Pending::serial);
        if (it == records.end() || child.actor != it->actor || child.retry.ship != it->retry.ship ||
            child.retry.cabin != it->retry.cabin || !RequestIdentity::Same(child.goal, it->goal))
            return false;
        if (parent == source)
            return true;
        parent = it->parentSerial;
    }
    return false;
}
void PromoteRoute(const Pending &child, std::uintptr_t agent, const Splice &splice, std::uintptr_t solution)
{
    if (!splice.source || splice.follower != agent || splice.to != child.request || splice.solution != solution ||
        !child.parentSerial || child.follower != agent || GetTickCount64() - splice.tick > 500)
        return;
    CheckedRoute saved;
    {
        std::lock_guard lock(g_guardLock);
        for (const auto &r : g_checked.For(child.actorID))
            if (r.solution == splice.source && r.request == splice.from && r.serial && !r.inheritedFrom &&
                r.created >= saved.created)
                saved = r;
    }
    if (!saved.serial || GetTickCount64() - saved.created > 30000 || !SameFamily(child, saved.serial))
        return;
    auto proof = RequestOwnership(child);
    if (!proof.shipLocal || !proof.actor || !proof.held || !proof.cell)
        return;
    std::vector<Point> active;
    if (!ReadRoute(solution, active))
        return;
    const auto matched = RouteGuard::Suffix(saved.path, active);
    if (!matched)
        return;
    saved.inheritedFrom = saved.serial;
    saved.serial = child.serial;
    saved.request = child.request;
    saved.solution = solution;
    saved.path = std::move(active);
    // Keep original age and mesh signature. The local prefix has a new distance origin.
    saved.progress = {0, saved.created};
    SaveArea(saved);
    std::lock_guard lock(g_guardLock);
    g_checked.Push(child.actorID, std::move(saved));
}
// A child may carry a splice of the parent's native partial route.
// Fallback for a verified ancestor when the immediate native splice was not retained.
void BindFullPrefix(const Pending &p, std::uintptr_t agent, std::uintptr_t solution)
{
    if (!p.serial || !p.parentSerial || !solution || p.follower != agent || !p.retry.ship || !p.retry.cabin)
        return;
    std::vector<Point> path;
    if (!ReadRoute(solution, path) || path.size() < 7 || RouteGuard::Distance(path.back(), XYZ(p.goal)) > .24f)
        return;
    const auto now = GetTickCount64();
    std::vector<CheckedRoute> sources;
    {
        std::lock_guard lock(g_guardLock);
        for (const auto &r : g_checked.For(p.actorID))
        {
            if (r.serial == p.serial && r.solution == solution)
                return;
            if (r.serial && r.serial < p.serial && !r.inheritedFrom && now - r.created <= 1500 &&
                RouteGuard::Distance(r.goal, XYZ(p.goal)) <= .015f)
                sources.push_back(r);
        }
    }
    std::sort(sources.begin(), sources.end(), [](auto &a, auto &b) { return a.created > b.created; });
    for (auto &r : sources)
    {
        if (!SameFamily(p, r.serial))
            continue;
        unsigned tail = 0;
        const char *reason = "";
        bool ok = RouteArea::PrefixMatch(r.path, path, tail, reason) != 0;
        if (!ok)
            continue;
        auto proof = RequestOwnership(p);
        if (!proof.shipLocal || !proof.actor || !proof.held || !proof.cell)
            return;
        auto live = AreaStamp(r, r.area);
        if (!live || *live != r.mesh.stamp)
        {
            return;
        }
        r.inheritedFrom = r.serial;
        r.serial = p.serial;
        r.request = p.request;
        r.solution = solution;
        r.path = std::move(path);
        r.progress = {0, r.created};
        SaveArea(r);
        std::lock_guard lock(g_guardLock);
        g_checked.Push(p.actorID, std::move(r));
        return;
    }
}
void BindShort(const Pending &p, std::uintptr_t solution)
{
    if (!p.parentSerial || !p.serial || !solution)
        return;
    unsigned count = 0;
    if (!Read(solution + 0x90, count) || count < 3 || count > 4)
        return;
    std::vector<Point> path;
    if (!ReadRoute(solution, path))
        return;
    CheckedRoute r{};
    const auto now = GetTickCount64();
    {
        std::lock_guard lock(g_guardLock);
        for (const auto &x : g_checked.For(p.actorID))
        {
            if (x.serial == p.serial && x.solution == solution)
                return;
            if (x.serial && x.serial < p.serial && !x.inheritedFrom && now - x.created <= 500 &&
                x.created >= r.created && RouteArea::Short(x.path, path))
                r = x;
        }
    }
    if (!r.serial || !SameFamily(p, r.serial))
        return;
    auto proof = RequestOwnership(p);
    if (!proof.shipLocal || !proof.actor || !proof.held || !proof.cell)
        return;
    auto stamp = AreaStamp(r, r.area);
    if (!stamp || *stamp != r.mesh.stamp)
        return;
    r.inheritedFrom = r.serial;
    r.serial = p.serial;
    r.request = p.request;
    r.solution = solution;
    r.path = std::move(path);
    r.progress = {0, r.created};
    SaveArea(r);
    std::lock_guard lock(g_guardLock);
    g_checked.Push(p.actorID, std::move(r));
}
void BindPartial(const Pending &p, std::uintptr_t solution)
{
    if (!g_partialDeck || !p.parentSerial || !p.serial || !solution)
        return;
    std::uint8_t flag = 0;
    std::vector<Point> path;
    if (!Read(solution + 0xA4, flag) || flag != 1 || !ReadRoutePoints(solution, path) || path.size() < 6 ||
        std::abs(path.back()[2] - p.goal.z) > .45f)
        return;
    CheckedRoute saved{};
    const auto now = GetTickCount64();
    {
        std::lock_guard lock(g_guardLock);
        for (auto &r : g_partial.For(p.actorID))
            if (r.serial && r.serial < p.serial && !r.inheritedFrom && now - r.created < 30000 &&
                r.created >= saved.created && RouteGuard::Suffix(r.path, path) >= 4)
                saved = r;
    }
    if (!saved.serial || !SameFamily(p, saved.serial))
        return;
    saved.inheritedFrom = saved.serial;
    saved.serial = p.serial;
    saved.request = p.request;
    saved.solution = solution;
    saved.path = std::move(path);
    saved.progress = {0, now};
    SaveArea(saved);
    std::lock_guard lock(g_guardLock);
    g_partial.Push(p.actorID, std::move(saved));
}
bool PreserveRoute(std::uintptr_t agent, const void *requestSlot, const void *solutionSlot)
{
    auto next = SlotSnapshot(requestSlot, solutionSlot);
    if (!next.pathKnown || next.flag != 1)
        return false;
    auto old = FollowerSnapshot(agent);
    const bool linked = old.request && old.request != next.request;
    // Prove ownership on the live parent. A declined child must never enter the pending table.
    auto p = FindPending(linked ? old.request : next.request);

    if (!p.serial)
        return false;
    RouteGuard::Decision d;
    auto now = GetTickCount64();
    std::uint64_t age = 0;
    Point here{};
    const bool partial = g_partialDeck && old.flag == 1 && old.count >= 6 && p.retry.ship && p.retry.cabin;
    if (!old.pathKnown || (old.flag && !partial) || old.solution == next.solution)
    {
        return false;
    }
    if (!old.requestKnown || !next.requestKnown || (!linked && old.request != next.request) ||
        old.vtable != p.vtable || agent != p.follower || next.goal.origin != UINT32_MAX ||
        p.goal.origin != UINT32_MAX || next.last.origin != UINT32_MAX ||
        RouteGuard::Distance(XYZ(next.goal), XYZ(p.goal)) > .015f)
    {
        return false;
    }
    if (linked)
    {
        auto known = FindPending(next.request);
        if ((known.serial && known.parentSerial != p.serial) || !next.request || next.start.origin != UINT32_MAX ||
            next.first.origin != UINT32_MAX || !RequestIdentity::Same(old.goal, next.goal) ||
            RequestIdentity::Check(next.start, p.goal, next.start, next.goal, p.vtable, next.vtable, 0, {}) !=
                RequestIdentity::Match::exact)
        {
            return false;
        }
    }
    auto proof = RequestOwnership(p);
    if (!proof.held || !proof.actor || !proof.cell || !proof.shipLocal || !Read(p.actor + 0x8C, here))
    {
        return false;
    }
    CheckedRoute saved;
    {
        std::lock_guard lock(g_guardLock);
        for (auto &r : (partial ? g_partial : g_checked).For(p.actorID))
            if (r.serial == p.serial && r.request == p.request && r.solution == old.solution &&
                r.created >= saved.created)
                saved = r;
    }
    if (!saved.serial)
    {
        return false;
    }
    if (linked && !(RouteGuard::Distance(here, XYZ(next.start)) <= 1.f))
    {
        return false;
    }
    age = now - saved.created;
    if (age > 30000)
    {
        return false;
    }
    std::vector<Point> path;
    if (!(partial ? ReadRoutePoints(old.solution, path) : ReadRoute(old.solution, path)) || path != saved.path)
    {
        return false;
    }
    if (partial)
    {
        d = RouteGuard::Partial(path, here, XYZ(next.goal), saved.goal, XYZ(next.last), saved.progress, now);
    }
    else
        d = RouteGuard::Check(path, here, XYZ(next.goal), saved.goal, XYZ(next.last), saved.progress, now);
    if (!d.keep)
    {
        return false;
    }
    const char *validation = "whole_mesh";
    bool same = false;
    {
        const RouteArea::Keys empty;
        same = RouteArea::Refresh(
            saved.mesh.stamp, path, d.offset <= .32f ? saved.area : empty, d.edge,
            [](std::uintptr_t addr, void *dst, std::size_t bytes) {
                SIZE_T n = 0;
                return addr &&
                       ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(addr), dst, bytes,
                                         &n) &&
                       n == bytes;
            },
            validation);
    }
    if (!same)
    {
        return false;
    }
    auto check = FollowerSnapshot(agent);
    auto queued = SlotSnapshot(requestSlot, solutionSlot);
    if ((partial && (!check.pathKnown || check.flag != 1)) || check.solution != old.solution ||
        check.request != p.request || !check.requestKnown || check.goal.origin != UINT32_MAX ||
        RouteGuard::Distance(XYZ(check.goal), saved.goal) > .015f || queued.request != next.request ||
        !queued.requestKnown || !RequestIdentity::Same(queued.goal, next.goal) ||
        queued.solution != next.solution || !queued.pathKnown || queued.flag != 1)
    {
        return false;
    }
    {
        std::lock_guard lock(g_guardLock);
        for (auto &r : (partial ? g_partial : g_checked).For(p.actorID))
            if (r.serial == saved.serial && r.solution == saved.solution && r.created == saved.created)
                r.progress = saved.progress;
    }
    {
        return true;
    }
}
void HookInstall(void *follower, const void *requestSlot, const void *solutionSlot, std::uintptr_t caller)
{
    Pending pending{};
    std::uintptr_t request = 0, incoming = 0;
    const auto agent = reinterpret_cast<std::uintptr_t>(follower);
    const auto splice = std::exchange(g_splice, Splice{});
    if (caller == 0x271248A)
    {
        auto error = GetLastError();
        bool keep = false;
        try
        {
            keep = WanderEndpoints::Keep(agent, requestSlot, solutionSlot) ||
                   PreserveRoute(agent, requestSlot, solutionSlot);
        }
        catch (...)
        {
        }
        SetLastError(error);
        if (keep)
            return;
    }
    NativeAdapter::Forward(
        g_install,
        [&] {
            Read(reinterpret_cast<std::uintptr_t>(requestSlot), request);
            Read(reinterpret_cast<std::uintptr_t>(solutionSlot), incoming);
            pending = FindPending(request);
            if (!pending.serial)
                pending = InheritOwnedRequest(agent, request);
        },
        [&] {
            auto installed = FollowerSnapshot(agent);
            ShipWander::Restart::Installed(agent, installed.request, installed.solution);
            if (caller == 0x271248A)
                WanderEndpoints::Installed(agent, installed);
            if (pending.serial)
            {
                std::uintptr_t activeRequest = 0, activeSolution = 0;
                const bool confirmed = Read(agent + 0x238, activeRequest) && Read(agent + 0x240, activeSolution) &&
                                       activeRequest == request;
                if (confirmed && activeSolution == incoming && caller == 0x271248A)
                {
                    try
                    {
                        PromoteRoute(pending, agent, splice, activeSolution);
                        BindFullPrefix(pending, agent, activeSolution);
                        BindShort(pending, activeSolution);
                        BindPartial(pending, activeSolution);
                    }
                    catch (...)
                    {
                    }
                }
                if (confirmed)
                    BindRequest(pending, agent);
            }
        },
        follower, requestSlot, solutionSlot);
}
template <std::uintptr_t Site>
void HookInstallAt(void *follower, const void *requestSlot, const void *solutionSlot)
{
    HookInstall(follower, requestSlot, solutionSlot, Site);
}
using LocalReplaceFn = bool (*)(void *, const void *, const void *, float, void *, void *);
bool HookLocalReplacement(void *follower, const void *requestSlot, const void *solutionSlot, float parameter,
                          void *outRequestSlot, void *outSolutionSlot)
{
    const auto original = reinterpret_cast<LocalReplaceFn>(g_base + 0x2712B70);
    SwapSnapshot input{};
    const auto agent = reinterpret_cast<std::uintptr_t>(follower);
    return NativeAdapter::Forward(
        original,
        [&] {
            g_splice = {};
            input = SlotSnapshot(requestSlot, solutionSlot);
        },
        [&](bool result) {
            if (result && input.pathKnown && !input.flag && input.requestKnown)
            {
                auto out = SlotSnapshot(outRequestSlot, outSolutionSlot);
                if (out.requestKnown && out.pathKnown && !out.flag && RequestIdentity::Same(input.goal, out.goal))
                    g_splice = {agent, input.request, input.solution, out.request, out.solution, GetTickCount64()};
            }
        },
        follower, requestSlot, solutionSlot, parameter, outRequestSlot, outSolutionSlot);
}
bool Matches(CallSite site) noexcept
{
    std::array<std::uint8_t, 5> bytes{};
    if (!Read(g_base + site.at, bytes) || bytes[0] != 0xE8)
    {
        return false;
    }
    std::int32_t relative = 0;
    std::memcpy(&relative, bytes.data() + 1, sizeof(relative));
    return static_cast<std::int64_t>(site.at + bytes.size()) + relative ==
           static_cast<std::int64_t>(site.original);
}
template <std::size_t N> bool Matches(std::uintptr_t rva, const std::array<std::uint8_t, N> &expected) noexcept
{
    std::array<std::uint8_t, N> bytes{};
    return Read(g_base + rva, bytes) && bytes == expected;
}
std::filesystem::path PluginIni()
{
    HMODULE module = nullptr;
    constexpr auto flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    std::wstring name(32768, L'\0');
    const auto length = GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(&kEdgeWidthCompare), &module)
                            ? GetModuleFileNameW(module, name.data(), static_cast<DWORD>(name.size()))
                            : 0;
    if (!length || length >= name.size())
    {
        return {};
    }
    name.resize(length);
    return std::filesystem::path(name).replace_filename(L"Mosher_ShipCrewNavFixes.ini");
}
float ReadWidthCap(const std::filesystem::path &ini)
{
    if (ini.empty())
    {
        return .20F;
    }
    std::array<wchar_t, 64> setting{};
    const auto count = GetPrivateProfileStringW(L"Navigation", L"MaxMinimumEdgeWidthMeters", L"", setting.data(),
                                                static_cast<DWORD>(setting.size()), ini.c_str());
    if (!count)
    {
        return .20F;
    }
    if (count >= setting.size() - 1 ||
        std::any_of(setting.begin(), setting.begin() + count, [](wchar_t c) { return c > 127; }))
    {
        return .20F;
    }
    std::array<char, 64> input{};
    std::transform(setting.begin(), setting.begin() + count, input.begin(),
                   [](wchar_t c) { return static_cast<char>(c); });
    float cap = 0.0F;
    const auto end = input.data() + count;
    const auto result = std::from_chars(input.data(), end, cap);
    const float squared = cap * cap;
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(cap) || cap < 0.0F ||
        !std::isfinite(squared) || (cap > 0.0F && squared == 0.0F))
    {
        return .20F;
    }
    return cap;
}
bool WriteRelativeDisplacement(std::uint8_t *field, std::uintptr_t nextInstruction, std::uintptr_t target) noexcept
{
    const auto distance = static_cast<std::int64_t>(target) - static_cast<std::int64_t>(nextInstruction);
    if (distance < (std::numeric_limits<std::int32_t>::min)() ||
        distance > (std::numeric_limits<std::int32_t>::max)())
    {
        return false;
    }
    const auto relative = static_cast<std::int32_t>(distance);
    std::memcpy(field, &relative, sizeof(relative));
    return true;
}
bool InstallForwardCallback(REL::Trampoline &trampoline, std::uintptr_t rva,
                            std::uintptr_t callback = reinterpret_cast<std::uintptr_t>(&HookForwardCallback),
                            std::uint8_t slot = 0x10)
{
    const std::array<std::uint8_t, 5> original{0xFF, 0x50, slot, 0x84, 0xC0};
    if (!Matches(rva, original) || trampoline.free_size() < 21)
        return false;
    std::array<std::uint8_t, 21> code{0x48, 0xB8, 0,    0,    0, 0, 0, 0, 0, 0, 0xFF,
                                      0xD0, 0x84, 0xC0, 0xE9, 0, 0, 0, 0, 0, 0};
    std::memcpy(code.data() + 2, &callback, sizeof(callback));
    const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.size()));
    std::array<std::uint8_t, 5> entry{0xE9, 0, 0, 0, 0};
    if (!WriteRelativeDisplacement(entry.data() + 1, g_base + rva + 5, stub) ||
        !WriteRelativeDisplacement(code.data() + 15, stub + 19, g_base + rva + 5))
        return false;
    std::memcpy(reinterpret_cast<void *>(stub), code.data(), code.size());
    if (!FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(stub), code.size()))
        return false;
    REL::WriteSafe(g_base + rva, entry.data(), entry.size());
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(g_base + rva), entry.size());
    return Matches(rva, entry);
}
bool InstallRadiusSource(REL::Trampoline &trampoline)
{
    struct Site
    {
        std::uintptr_t rva;
        std::array<std::uint8_t, 8> bytes;
        unsigned target;
        bool compare;
    };
    constexpr std::array sites{Site{0x26D62BD, {0xC5, 0xFA, 0x10, 0xB0, 0x48, 0x01, 0, 0}, 6, false},
                               Site{0x26D79F0, {0xC5, 0xFA, 0x10, 0x89, 0x48, 0x01, 0, 0}, 1, false},
                               Site{0x26D7687, {0xC5, 0xFA, 0x10, 0x89, 0x48, 0x01, 0, 0}, 1, false},
                               Site{0x26D7EA6, {0xC5, 0xFA, 0x10, 0x80, 0x48, 0x01, 0, 0}, 0, false},
                               Site{0x26D8018, {0xC5, 0xFA, 0x10, 0x80, 0x48, 0x01, 0, 0}, 0, false},
                               Site{0x26D8AA9, {0xC5, 0xF8, 0x2F, 0xB0, 0x48, 0x01, 0, 0}, 6, true}};
    if (trampoline.free_size() < 1024 ||
        std::ranges::any_of(sites, [](const auto &s) { return !Matches(s.rva, s.bytes); }))
        return false;
    const auto slot = TlsAlloc();
    if (slot == TLS_OUT_OF_INDEXES)
        return false;
    if (slot >= 64)
    {
        TlsFree(slot);
        return false;
    }
    g_cornerRadiusTls = slot;
    // Keep the slot reserved for this DLL even if a later patch fails. Installed
    // inactive stubs must never read a TLS slot subsequently reused by another mod.
    for (const auto &s : sites)
    {
        auto code = RadiusSourceStub::Build(s.bytes, slot, s.target, s.compare, g_base + s.rva + s.bytes.size());
        const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.size()));
        std::array<std::uint8_t, 8> entry{0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90};
        if (!WriteRelativeDisplacement(entry.data() + 1, g_base + s.rva + 5, stub))
            return false;
        std::memcpy(reinterpret_cast<void *>(stub), code.data(), code.size());
        if (!FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(stub), code.size()))
            return false;
        REL::WriteSafe(g_base + s.rva, entry.data(), entry.size());
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void *>(g_base + s.rva), entry.size());
        if (!Matches(s.rva, entry))
            return false;
    }
    return true;
}
template <std::size_t N, std::size_t M, std::size_t C>
bool InstallWidthCap(float cap, REL::Trampoline &trampoline, std::uintptr_t rva,
                     const std::array<std::uint8_t, N> &compare, const std::array<std::uint8_t, M> &afterCompare,
                     std::size_t squareInstructionSize, const std::array<std::uint8_t, C> &clamp)
{
    const auto continuation = rva + N;
    if (!Matches(rva, compare) || !Matches(continuation, afterCompare))
    {
        return false;
    }
    // Reproduce the engine's VMULSS and VCOMISS with only a scalar clamp
    // between them. The continuation uses the original flags and registers.

    // cmp dword ptr gs:[TEB.TlsSlots + slot*8 + 4],0 ; je afterClamp
    // The fallback square site has no comparison. Preserve flags there too.
    std::array<std::uint8_t, 14> gate{
        0x9C, 0x65, 0x40, 0x83, 0x3C, 0x25, 0, 0, 0, 0, 0, 0x74, static_cast<std::uint8_t>(C), 0x9D};
    const DWORD displacement = 0x1484 + 8 * g_cornerRadiusTls;
    std::memcpy(gate.data() + 6, &displacement, 4);
    constexpr std::size_t jumpOffset = N + C + 14;
    constexpr std::size_t constantOffset = jumpOffset + 5;
    std::array<std::uint8_t, constantOffset + sizeof(float)> code{};
    const auto afterSquare = std::copy_n(compare.begin(), squareInstructionSize, code.begin());

    auto clampAt = std::copy_n(gate.begin(), 13, afterSquare);
    auto afterClamp = std::copy(clamp.begin(), clamp.end(), clampAt);
    *afterClamp++ = 0x9D;
    std::copy(compare.begin() + squareInstructionSize, compare.end(), afterClamp);
    code[jumpOffset] = 0xE9;
    const auto squared = cap * cap;
    std::memcpy(code.data() + constantOffset, &squared, sizeof(squared));
    const auto site = g_base + rva;
    const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(code.size()));
    std::array<std::uint8_t, N> entry{};
    entry.fill(0x90);
    entry[0] = 0xE9;
    if (!WriteRelativeDisplacement(code.data() + squareInstructionSize + 13 + C - sizeof(std::int32_t),
                                   stub + squareInstructionSize + 13 + C, stub + constantOffset) ||
        !WriteRelativeDisplacement(code.data() + jumpOffset + 1, stub + constantOffset, g_base + continuation) ||
        !WriteRelativeDisplacement(entry.data() + 1, site + 5, stub))
    {
        return false;
    }
    std::memcpy(reinterpret_cast<void *>(stub), code.data(), code.size());
    const auto process = GetCurrentProcess();
    if (!FlushInstructionCache(process, reinterpret_cast<const void *>(stub), code.size()))
    {
        return false;
    }
    const bool protectionRestored = REL::WriteSafe(site, entry.data(), entry.size());
    if (!Matches(rva, entry))
    {
        return false;
    }

    const bool flushed = FlushInstructionCache(process, reinterpret_cast<const void *>(site), entry.size());
    return protectionRestored && flushed;
}
#include "wander-install.inl"
} // namespace
SFSE_PLUGIN_LOAD(const SFSE::LoadInterface *sfse)
{
    if (sfse->RuntimeVersion() != SFSE::RUNTIME_SF_1_16_244)
    {
        return false;
    }
    SFSE::Init(sfse, {.log = false, .trampoline = true, .trampolineSize = 4096, .hook = false});
    g_base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    if (!g_base || !Matches(kSetupSite1) || !Matches(kSetupSite2) || !Matches(kSegmentSite) ||
        !Matches(kGraphSite) || !Matches(kSmoothSite) || !Matches(kBadNodeWarningSite) ||
        !Matches(kRequestFilterSite) || !Matches(0x1A9EB52, kRequestLayout) ||
        !Matches(0x269EE5F, kDetailedPointLayout) ||
        !std::ranges::all_of(kInstallSites, [](auto site) { return Matches(site); }))
        return false;
    constexpr std::array calls{
        CallSite{0x27122FA, 0x2712B70}, CallSite{0x26D5733, 0x26D5F50}, CallSite{0x26DDB29, 0xE580B0},
        CallSite{0x26DBF70, 0x26DBC30}, CallSite{0x26DBCA8, 0x26D3410}, CallSite{0x268A9DB, 0x26D55C0},
        CallSite{0x26DEEF0, 0x26DC200}, CallSite{0x26DC48D, 0x2760E40}, CallSite{0x26DC51F, 0x275ECB0},
        CallSite{0x26DC6CE, 0x275ECB0}, CallSite{0x26DC7B1, 0x275ECB0}, CallSite{0x26DC71F, 0x275E950},
        CallSite{0x275F25C, 0x275FF90}, CallSite{0x275E620, 0x275F8D0}};
    if (!std::ranges::all_of(calls, [](auto site) { return Matches(site); }))
        return false;
    const bool forwardChecks = Matches(0x26DC560, std::array<std::uint8_t, 5>{0xFF, 0x50, 0x10, 0x84, 0xC0}) &&
                               Matches(0x26DC6EC, std::array<std::uint8_t, 5>{0xFF, 0x50, 0x10, 0x84, 0xC0});
    auto &trampoline = REL::GetTrampoline();
    const bool smoothingSites =
        Matches(kSmoothFlaggedCompare, kSmoothFlaggedCompareBytes) &&
        Matches(kSmoothFlaggedCompare + kSmoothFlaggedCompareBytes.size(), kSmoothFlaggedContinuation) &&
        Matches(kSmoothFallbackSquare, kSmoothFallbackSquareBytes) &&
        Matches(kSmoothFallbackSquare + kSmoothFallbackSquareBytes.size(), kSmoothFallbackContinuation) &&
        Matches(kSmoothFallbackCompareSite, kSmoothFallbackCompare);

    ShipWander::Height::Load(PluginIni());
    const auto cap = ReadWidthCap(PluginIni());
    if (!forwardChecks || trampoline.free_size() < 3500 ||
        (cap > 0 && (!smoothingSites || !Matches(kEdgeWidthCompare, kOriginalWidthCompare) ||
                     !Matches(kEdgeWidthCompare + kOriginalWidthCompare.size(), kWidthCompareContinuation) ||
                     !Matches(kRequestFilterWidthCompare, kOriginalRequestFilterCompare) ||
                     !Matches(kRequestFilterWidthCompare + kOriginalRequestFilterCompare.size(),
                              kRequestFilterContinuation))))
        return false;

    g_cornerRadiusAtSource = InstallRadiusSource(trampoline);
    g_alignCornerRadius = g_cornerRadiusAtSource;
    // No caller hook is installed if the stubs could not be initialized.
    // Already written inactive stubs live in the SFSE trampoline.
    if (!g_alignCornerRadius)
        return false;
    if (cap > 0.0F)
    {
        if (InstallWidthCap(cap, trampoline, kEdgeWidthCompare, kOriginalWidthCompare, kWidthCompareContinuation,
                            4, kClampStandardWidth))
        {
            g_edgeWidthCap = cap;
        }
        if (InstallWidthCap(cap, trampoline, kRequestFilterWidthCompare, kOriginalRequestFilterCompare,
                            kRequestFilterContinuation, 5, kClampRequestFilterWidth))
        {
            g_requestFilterWidthCap = cap;
        }
        InstallWidthCap(cap, trampoline, kSmoothFlaggedCompare, kSmoothFlaggedCompareBytes,
                        kSmoothFlaggedContinuation, 5, kClampStandardWidth);
        InstallWidthCap(cap, trampoline, kSmoothFallbackSquare, kSmoothFallbackSquareBytes,
                        kSmoothFallbackContinuation, 5, kClampSmoothFallbackWidth);
    }
    trampoline.write_call<5>(g_base + 0x26D5733, HookCornerShapeBuild);
    trampoline.write_call<5>(g_base + 0x26DBF70, HookFilteredTangents);
    trampoline.write_call<5>(g_base + 0x26DBCA8, HookRawTangents);
    trampoline.write_call<5>(g_base + kBadNodeWarningSite.at, HookBadNodeWarning);
    trampoline.write_call<5>(g_base + kRequestFilterSite.at, HookRequestFilter);
    trampoline.write_call<5>(g_base + 0x26DDB29, HookSmoothLookup<0x26DDB29>);
    trampoline.write_call<5>(g_base + 0x268A9DB, HookSmoothRun);
    trampoline.write_call<5>(g_base + 0x26DEEF0, HookSmoothForward);
    trampoline.write_call<5>(g_base + 0x26DC48D, HookForwardFive<0x2760E40, 1>);
    trampoline.write_call<5>(g_base + 0x26DC51F, HookForwardGeometry);
    trampoline.write_call<5>(g_base + 0x26DC6CE, HookForwardGeometry);
    trampoline.write_call<5>(g_base + 0x26DC7B1, HookForwardGeometry);
    trampoline.write_call<5>(g_base + 0x26DC71F, HookForwardFour);

    g_alignArcClearance =
        InstallForwardCallback(trampoline, 0x26DC560) && InstallForwardCallback(trampoline, 0x26DC6EC);
    trampoline.write_call<5>(g_base + 0x275F25C, HookSegmentVolume);
    trampoline.write_call<5>(g_base + 0x275E620, HookNavRay);
    g_setup = reinterpret_cast<SetupFn>(g_base + kSetup);
    g_segment = reinterpret_cast<SegmentFn>(g_base + kSegmentSite.original);
    g_graph = reinterpret_cast<GraphFn>(g_base + kGraphSite.original);
    g_smooth = reinterpret_cast<SmoothFn>(g_base + kSmoothSite.original);
    g_install = reinterpret_cast<InstallFn>(g_base + kInstall);
    trampoline.write_call<5>(g_base + kSetupSite1.at, HookSetup);
    trampoline.write_call<5>(g_base + kSetupSite2.at, HookSetup);
    trampoline.write_call<5>(g_base + kSegmentSite.at, HookSegment);
    trampoline.write_call<5>(g_base + kGraphSite.at, HookGraph);
    trampoline.write_call<5>(g_base + kSmoothSite.at, HookSmooth);
    trampoline.write_call<5>(g_base + kInstallSites[0].at, HookInstallAt<0x271002B>);
    trampoline.write_call<5>(g_base + kInstallSites[1].at, HookInstallAt<0x271248A>);
    trampoline.write_call<5>(g_base + kInstallSites[2].at, HookInstallAt<0x271416C>);

    trampoline.write_call<5>(g_base + 0x27122FA, HookLocalReplacement);
    ShipMesh::Install(g_base, trampoline);
    InstallShipWander(trampoline);
    return true;
}
