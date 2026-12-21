// Pending records travel between hooks. SegmentState belongs to the current thread and is restored after a
// nested search.
/** @brief Engine coordinates and their origin identifier. */
struct Location
{
    float x;
    float y;
    float z;
    std::uint32_t origin;
};
static_assert(sizeof(Location) == 16);

/** @brief Ship and cabin identity used to scope search retries. */
struct RetryKey
{
    std::uint32_t cabin = 0, ship = 0;
};

/** @brief Controller identity captured when a movement request is bound. */
struct FollowerBinding
{
    std::uintptr_t type = 0, interfaceType = 0, controller = 0;
};
bool approachEnabled = false;
bool partialEnabled = false, taskEnabled = false, earlyEnabled = false;

/** @brief Snapshot linking a submitted request to its actor, task and route state. */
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
/**
 * @brief Notify early replanning of a newly submitted request.
 *
 * @par Parameters in declaration order
 * 1. Captured request and actor context.
 */
void Submitted(const Pending &) noexcept;
} // namespace EarlyPlan

/** @brief Copied geometry used by search and smoothing for one mesh. */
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
/** @brief Prepared result of an expanded graph search. */
struct Prepared;
} // namespace ExpandedSearch
namespace ProgressiveSmoothing
{
/** @brief Deferred prefix for progressive smoothing. */
struct Plan;
inline bool enabled = false;

/**
 * @brief Publish eligible progressive results after native smoothing.
 *
 * @par Parameters in declaration order
 * 1. Captured request and actor context.
 * 2. Native navigation search context.
 * 3. Whether the native search succeeded.
 */
void finish(const Pending &, void *, bool) noexcept;
} // namespace ProgressiveSmoothing
namespace SurfaceGoal
{
/** @brief Deferred route to a corrected surface goal. */
struct Candidate;
inline bool enabled = false, allowFull = false, correctStart = false;

/**
 * @brief Try a corrected goal on a physically supported surface.
 *
 * @par Parameters in declaration order
 * 1. Captured request and actor context.
 * 2. Native navigation search context.
 * 3. Native search start descriptor.
 * 4. Native search destination descriptor.
 * 5. Native list of rejected transitions.
 * 6. Native graph face storage.
 * 7. Native transition array.
 * 8. Original graph search controls.
 */
void trial(const Pending &, void *, const void *, const void *, const void *, void *, void *,
           const void *) noexcept;

/**
 * @brief Compare a corrected solution with the original result before publication.
 *
 * @par Parameters in declaration order
 * 1. Captured request and actor context.
 * 2. Native navigation search context.
 * 3. [in,out] Search success flag updated if the correction is published.
 */
void finish(const Pending &, void *, bool &) noexcept;
} // namespace SurfaceGoal
#include "search/retry-policy.h"
/** @brief Search and smoothing state shared by attempts for one segment. */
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
#ifdef CREW_DEV
    std::shared_ptr<RetryPolicy::Evidence> firstPassEvidence;
    std::optional<CorridorMemory::Verified> firstPassMesh;
#endif
    bool nativeRetry = false;
    std::optional<CorridorMemory::Verified> queuedPortal;
    bool triedPortal = false, acceptedPortal = false;

    /** @brief Directed portal retained for a subsequent search. */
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

#ifdef CREW_TRACE
/** @brief Edge and rejection site recorded during smoothing. */
struct RejectedEdge
{
    std::uintptr_t mesh = 0, site = 0;
    std::uint16_t triangle = UINT16_MAX;
    std::uint32_t side = UINT32_MAX;
};

#endif

/** @brief Bind the active exclusion list for clearance checks and optional Dev tracing. */
struct SmoothReasons
{
    std::uintptr_t list = 0;
#ifdef CREW_TRACE
    std::array<RejectedEdge, 256> candidates{};
    unsigned count = 0;
    bool overflow = false;
#endif
};
thread_local SmoothReasons *g_smoothReasons = nullptr;

/** @brief Native request initialization signature. */
using SetupFn = void (*)(void *, void *const *, const void *, const void *, float, std::uint8_t, const void *);

/** @brief Native segment search signature. */
using SegmentFn = bool (*)(void *, std::uint32_t, std::uint32_t);

/** @brief Native graph search signature. */
using GraphFn = bool (*)(void *, const void *, const void *, const void *, void *, void *, const void *);

/** @brief Native rejected edge insertion signature. */
using AddBadEdgeFn = void (*)(void *, const void *);

/** @brief Native edge filter signature. */
using RequestFilterFn = bool (*)(const void *, const void *);

/** @brief Native path warning signature. */
using PathWarningFn = void (*)(void *, const char *, ...);

/** @brief Native smoothing signature. */
using SmoothFn = bool (*)(void *, const void *, const void *, void *, const void *, void *, bool);

/** @brief Native controller installation signature. */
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
