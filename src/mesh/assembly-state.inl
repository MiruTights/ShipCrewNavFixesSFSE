namespace BuildContext
{
/** @brief Preserve the caller's Windows error state during candidate filtering. */
struct ErrorScope
{
    DWORD value = GetLastError();

    /** @brief Restore the saved error code. */
    ~ErrorScope()
    {
        SetLastError(value);
    }
};
inline std::atomic<uint64_t> generations{};
} // namespace BuildContext
// Native assembly sites, memory layouts and per-build state. Mesh pointers are valid only while their
// backing arrays still match.
/** @brief Native call site and expected target relative to the game image. */
struct Site
{
    AL::Location call;
    AL::Location original;
};
// Starfield 1.16.244.0. The first site runs after the append/weld
// loop and still has the combined working mesh in its second argument.
constexpr Site kComponents{AL::Sites::Components, AL::at<39626>};
constexpr Site kNativeTriangleAppend{AL::Sites::TriangleAppend, AL::at<123859>};
constexpr AL::Location kTriangleArrayAllocator = AL::at<392794>;
constexpr AL::Location kGrowTriangleArray = AL::at<123851>;
constexpr std::array<std::uint8_t, 10> kTriangleArrayGrowLayout{0x8B, 0x41, 0x04, 0x8B, 0xF2,
                                                                0x03, 0xC0, 0x45, 0x8B, 0xE1};
constexpr Site kFinalize{AL::Sites::Finalize, AL::at<39627>};
constexpr Site kFinalCut{AL::Sites::FinalCut, AL::at<134503>};
constexpr Site kCutCandidates{AL::Sites::CutCandidates, AL::at<134034>};
constexpr std::array<Site, 5> kObstacleRequests{{{AL::Sites::RequestPrimary, AL::at<49578>},
                                                 {AL::Sites::RequestSecondary, AL::at<49578>},
                                                 {AL::Sites::RequestRefresh, AL::at<49578>},
                                                 {AL::Sites::RequestUpdate, AL::at<49578>},
                                                 {AL::Sites::RequestCreate, AL::at<49578>}}};
constexpr Site kObstacleEligibility{AL::Sites::ObstacleEligibility, AL::at<49589>},
    kObstacleCellGate{AL::Sites::CellGate, AL::at<49574>},
    kObstacleObjectGate{AL::Sites::ObjectGate, AL::at<49590>};
constexpr Site kObstacleSource{AL::Sites::ObstacleSource, AL::at<49594>};
constexpr Site kCollisionCollector{AL::Sites::CollectCollision, AL::at<71809>},
    kCollisionCollectorChild{AL::Sites::CollectChild, AL::at<71809>};
constexpr AL::Location kCollisionPredicate = AL::at<71745>, kCollisionAlwaysPredicate = AL::at<35677>;
constexpr AL::Location kBodyFilterGetter = AL::at<125373>, kCollisionLayerLookup = AL::at<64706>;
constexpr Site kClearCoveredNeighbor{AL::Sites::ClearNeighbor, AL::at<134499>};
constexpr AL::Location kNeighborSetter = kClearCoveredNeighbor.original;
constexpr Site kTransferNeighbor1{AL::Sites::TransferFirst, kNeighborSetter};
constexpr Site kTransferNeighbor2{AL::Sites::TransferSecond, kNeighborSetter};
constexpr AL::Location kUpperCandidateAllowance = AL::at<500084>;
constexpr std::array<std::uint8_t, 18> kCutCandidateArguments{
    0x4D, 0x8D, 0x4F, 0x08, 0x4C, 0x8D, 0x84, 0x24, 0x00, 0x01, 0x00, 0x00, 0x48, 0x8B, 0xD3, 0x49, 0x8B, 0xCE};
constexpr AL::Location kNeighborWrite = AL::Sites::NeighborStore;
constexpr std::array<std::uint8_t, 20> kOriginalNeighborWrites{
    0x66, 0x45, 0x89, 0x6C, 0x47, 0x06,             // mov [r15+rax*2+6], r13w
    0x0F, 0xB7, 0x84, 0x24, 0xA0, 0x00, 0x00, 0x00, // movzx eax, word ptr [rsp+a0h]
    0x66, 0x41, 0x89, 0x44, 0x7F, 0x06              // mov [r15+rdi*2+6], ax
};
constexpr std::array<std::uint8_t, 27> kNeighborSetterFrame{0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24,
                                                            0x18, 0x48, 0x89, 0x4C, 0x24, 0x08, 0x56, 0x57, 0x41,
                                                            0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x50};
constexpr std::array<std::uint8_t, 3> kBeforeNeighborWrites{0x48, 0x63, 0xC7}; // movsxd rax, edi
constexpr std::array<std::uint8_t, 2> kAfterNeighborWrites{0xEB, 0x19};        // jump to epilogue
constexpr std::array<std::uint8_t, 8> kPlaneFrameLoad{0x48, 0x8D, 0x94, 0x24, 0xE8, 0x01, 0x00, 0x00};
constexpr std::array<std::uint8_t, 8> kSourceSideSave{0x48, 0x89, 0x8C, 0x24, 0xA0, 0x00, 0x00, 0x00};
constexpr AL::Location kObstacleVtable = AL::at<395134>;
constexpr double kCutGeometryTolerance = 0.002;
constexpr std::uint16_t kNoNeighbor = 0xFFFF;
constexpr std::uint32_t kDeletedTriangle = 0x8;
constexpr std::uint32_t kMaxMeshCount = 512;
using SeamWeld::Triangle;
using SeamWeld::Vertex;

/** @brief Three coordinates in the assembly coordinate system. */
using Position = std::array<float, 3>;
bool g_enableObstacleBuilder = false, g_includeStaticPanels = false;

/** @brief Reference and transform information for the current obstacle. */
struct ObstacleContext
{
    ObstacleAdapter::Reference reference{};
    ObstacleAdapter::Decision decision{};
    std::vector<PackGeometry::Mesh> packs;
    PanelParts::Profile runtimeProfile{};
    float panelYaw = 0;
    bool hasProfile = false;
    Position panelMin{}, panelMax{};
    std::uintptr_t panelNode{};
    std::array<float, 16> panelTransform{};
    unsigned bodiesAccepted = 0, bodiesRejected = 0, panelsAdded = 0;
};
thread_local ObstacleContext *g_obstacle = nullptr;

/** @brief Scoped binding for the obstacle adapter. */
struct AdapterScope
{
    ObstacleContext *previous;

    /**
     * @brief Expose the current obstacle to nested callbacks.
     *
     * @param now Obstacle context to expose during the nested native call.
     */
    explicit AdapterScope(ObstacleContext *now) : previous(std::exchange(g_obstacle, now)) {}

    /** @brief Restore the enclosing obstacle context. */
    ~AdapterScope()
    {
        g_obstacle = previous;
    }
};
constexpr float kWallHeightTolerance = 0.22F;
constexpr std::uint32_t kInactiveFace = 0x28;

/** @brief Bounds and transform of a native navigation cut. */
struct CutVolume
{
    Position origin{};
    Position localMin{}, localMax{};
    Position meshMin{}, meshMax{};
};

/** @brief Memory layout of a native array descriptor. */
struct NativeArrayHeader
{
    std::uint32_t count;
    std::uint32_t capacity;
    std::uintptr_t entries;
};
static_assert(offsetof(NativeArrayHeader, entries) == 8 &&
              sizeof(NativeArrayHeader) == CrewABI::profile.StrideNativeHeader);

/** @brief Projected outline used to test overlap with a walkable face. */
struct CutFootprint
{
    Position origin{};
    std::array<Position, 2> axes{};
    std::array<double, 2> min{}, max{};
    double top = 0;
};
static_assert(sizeof(Vertex) == CrewABI::profile.StrideVertex);
static_assert(sizeof(Triangle) == CrewABI::profile.StrideTriangle &&
              offsetof(Triangle, neighbors) == CrewABI::profile.OffsetTriangleNeighbors);

/** @brief Addresses and counts identifying one live navigation mesh. */
struct MeshArrays
{
    std::uintptr_t vertices = 0, triangles = 0;
    std::uint32_t vertexCount = 0, triangleCount = 0;

    /**
     * @brief Compare backing storage and dimensions of two views.
     *
     * @par Parameters in declaration order
     * 1. Other mesh array descriptor.
     */
    bool operator==(const MeshArrays &) const = default;
};

/** @brief Identity of an edge retained across a cut. */
struct EdgePin
{
    std::uintptr_t view;
    std::size_t triangle;
    std::size_t side;
    std::uint16_t firstVertex;
    std::uint16_t lastVertex;

    /**
     * @brief Check whether two pins refer to the same edge.
     *
     * @par Parameters in declaration order
     * 1. Other pinned edge.
     */
    bool operator==(const EdgePin &) const = default;
};

/** @brief Neighbor change recorded during triangle replacement. */
struct Transfer
{
    EdgePin edge;
    std::uint16_t replacement;
};

/** @brief Candidate reciprocal link to restore after a cut. */
struct Repair
{
    std::uint64_t cut;
    EdgePin edge;
    EdgePin replacement;
    std::array<std::uint16_t, 3> edgeVertices;
    std::array<std::uint16_t, 3> replacementVertices;
};

/** @brief Meshes participating in the current welding pass. */
struct WeldedBatch
{
    const void *context = nullptr;
    std::vector<std::uintptr_t> views;
    std::uintptr_t job{};
    NavigationScope::Cell owner{};
    bool authorized{};
};

/** @brief Per-pass state carried through native finalization. */
struct FinalizeState
{
    WeldedBatch batch;
    uint64_t buildGeneration = 0;
    std::map<std::pair<std::uintptr_t, std::size_t>, Repair> repairs;
    bool repairEnabled = false;
    bool heightEnabled = false;
};

/** @brief Neighbor writes tracked during the final cut. */
struct FinalCutState
{
    std::uint64_t serial;
    std::uintptr_t view;
    FinalizeState *pass;
    std::map<std::size_t, Transfer> transfers;
    FinalizeState *heightPass = nullptr;
    bool lowObstacle = false;
};

/** @brief Signature of the native connected component builder. */
using ComponentFn = void (*)(void *, void *, void *);

/** @brief Signature of the native mesh builder. */
using BuildFn = void (*)(void *);

/** @brief Signature of the final cut routine. */
using FinalCutFn = std::uint8_t (*)(void *, void *, std::uint32_t, const void *, const void *, bool, void *,
                                    void *);

/** @brief Signature of the native cut candidate selector. */
using CutCandidatesFn = void (*)(void *, const void *, const Position *, NativeArrayHeader *);

/** @brief Engine allocator for growing the triangle array. */
using GrowTriangleArrayFn = bool (*)(void *, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                     std::uint32_t);

/** @brief Signature of the obstacle source callback. */
using ObstacleSourceFn = bool (*)(void *, const void *, std::uint8_t, std::uint8_t, std::uint8_t, void *, void *);
std::uintptr_t g_image = 0;
std::atomic_uint64_t g_cutSerial{0};
bool g_enableNeighborWrites = false;
bool g_enableCoveredContext = false;
bool g_enableObstacleSource = false;
bool g_repairReciprocalLinks = false;
bool g_filterCutHeight = false;
bool g_weldSeamEdges = false;
double g_maxSeamOverlapMeters = 0;
double g_cutTopAllowance = 0;
thread_local WeldedBatch g_weldedBatch;
thread_local FinalizeState *g_finalize = nullptr;
thread_local FinalCutState *g_finalCut = nullptr;

/**
 * @brief Copy the requested bytes only if the entire range is readable.
 *
 * @param address Source address in game memory.
 * @param[out] out Destination buffer with room for the entire copy.
 * @param size Number of bytes to copy.
 */
bool ReadBytes(std::uintptr_t address, void *out, std::size_t size) noexcept
{
    SIZE_T read = 0;
    return address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), out, size, &read) &&
           read == size;
}

/**
 * @brief Read a complete typed value from game memory.
 *
 * @param address Source address in game memory.
 * @param[out] out Storage for the value read.
 */
template <class T> bool Read(std::uintptr_t address, T &out) noexcept
{
    return ReadBytes(address, &out, sizeof(T));
}
