// Pending records travel between hooks. SegmentState belongs to the current thread and is restored after a
// nested search.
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
bool approachEnabled = false;
bool partialEnabled = false, taskEnabled = false, earlyEnabled = false;
struct Pending
{
    TaskRoute::Key task{};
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
    uintptr_t requestSlot{}, actorCell{}, moveController{};
    unsigned requestFlags{};
};
namespace EarlyPlan
{
void Submitted(const Pending &) noexcept;
}
struct DeckSnapshot
{
    std::uintptr_t mesh = 0;
    std::vector<unsigned> path;
    std::vector<SeamWeld::Triangle> faces;
    std::vector<SeamWeld::Vertex> vertices;
};
// Per-search state is restored when the engine re-enters the segment solver.
bool branchProgress = false, adaptiveEdges = false, sameDeckEnabled = false, bridgeEnabled = false,
     projectedEnabled = false, retryEarly = false, wideApproach = false;
unsigned frontierTrials = 4;
bool frontierEnabled = false, sequentialEnabled = false, directEnabled = false;
bool globalPortalRetry = false;
namespace ExpandedSearch
{
struct Prepared;
}
namespace ProgressiveSmoothing
{
struct Plan;
inline bool enabled = false;
void finish(const Pending &, void *, bool) noexcept;
} // namespace ProgressiveSmoothing
namespace SurfaceGoal
{
struct Candidate;
inline bool enabled = false, allowFull = false;
void trial(const Pending &, void *, const void *, const void *, const void *, void *, void *,
           const void *) noexcept;
void finish(const Pending &, void *, bool &) noexcept;
} // namespace SurfaceGoal
#include "search/retry-policy.h"
struct SegmentState
{
    std::uint64_t serial;
    std::uint32_t attempt;
    float stockWidth;
    std::uintptr_t retryRequest = 0;
    bool fullChain = false;
    ShipCorridor::Proof crossDeckProof{};
    std::optional<CorridorMemory::Verified> routeMesh;
    ShipCorridor::Proof sameDeckProof{};
    bool routeSmoothed = false;
    std::uintptr_t projectedSolution{};

    std::shared_ptr<DeckSnapshot> local;

    std::array<float, 3> projectedEnd{};
    std::shared_ptr<SurfaceGoal::Candidate> surfaceCandidate;
    unsigned startFace = UINT32_MAX, endFace = UINT32_MAX;
    std::shared_ptr<RetryPolicy::Evidence> firstPassEvidence;
    std::optional<CorridorMemory::Verified> firstPassMesh;
    bool nativeRetry = false;
    std::optional<CorridorMemory::Verified> queuedPortal;
    bool triedPortal = false, acceptedPortal = false;
    struct RetryGate
    {
        uintptr_t mesh;
        unsigned face, side;
    };
    std::array<RetryGate, 194> retryGates{};
    unsigned retryGateCount = 0;
    bool hasPortalEvidence = false;
    std::shared_ptr<const std::vector<unsigned>> previousChain;
    std::shared_ptr<ExpandedSearch::Prepared> preparedSearch;
    std::shared_ptr<ProgressiveSmoothing::Plan> prefixPlan;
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
thread_local bool g_collectCorridorRetry = false;
thread_local bool g_arcClearanceEligible = false;
thread_local float g_cornerRadiusStock = 0;
