#include "seam-weld.h"
#include "obstacle-adapter.h"
#include "static-panel.h"
#include "dynamic-panel.h"
#include "pack-geometry.h"
#include <mutex>
#include "SFSE/SFSE.h"
#include "native-adapter.h"
#include <Windows.h>
#undef ERROR
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace
{
struct Site
{
    std::uintptr_t call;
    std::uintptr_t original;
};
// Starfield 1.16.244.0. The first site runs after the append/weld
// loop and still has the combined working mesh in its second argument.
constexpr Site kComponents{0x3B4134, 0x3BA800};
constexpr Site kNativeTriangleAppend{0x26EF312, 0x22CC0D0};
constexpr std::uintptr_t kTriangleArrayAllocator = 0x4AF7088;
constexpr std::uintptr_t kGrowTriangleArray = 0x22CBA00;
constexpr std::array<std::uint8_t, 7> kTriangleAllocatorReference{0x48, 0x8D, 0x05, 0x8F, 0x7D, 0x40, 0x02};
constexpr std::array<std::uint8_t, 9> kTriangleArrayGrowAdapter{0x48, 0x8B, 0x49, 0x08, 0xE9,
                                                                0x27, 0x5E, 0x00, 0x02};
constexpr std::array<std::uint8_t, 10> kTriangleArrayGrowLayout{0x8B, 0x41, 0x04, 0x8B, 0xF2,
                                                                0x03, 0xC0, 0x45, 0x8B, 0xE1};
constexpr Site kFinalize{0x3B507F, 0x3BAB50};
constexpr Site kFinalCut{0x3BACD3, 0x26F00B0};
constexpr Site kCutCandidates{0x26F01ED, 0x26B8540};
constexpr std::array<Site, 5> kObstacleRequests{{{0x694BCE, 0x692F00},
                                                 {0x694C27, 0x692F00},
                                                 {0x91E252, 0x692F00},
                                                 {0x92AA69, 0x692F00},
                                                 {0xA2BC2F, 0x692F00}}};
constexpr Site kObstacleEligibility{0x692F46, 0x6944C0}, kObstacleCellGate{0x6944F3, 0x692BE0},
    kObstacleObjectGate{0x694572, 0x694680};
constexpr Site kObstacleSource{0x692FB8, 0x6951E0};
constexpr Site kCollisionCollector{0xE74993, 0xE74FC0}, kCollisionCollectorChild{0xE751F5, 0xE74FC0};
constexpr std::uintptr_t kCollisionPredicate = 0xE69110, kCollisionAlwaysPredicate = 0x2B75D0;
constexpr std::uintptr_t kBodyFilterGetter = 0x2376F60, kCollisionLayerLookup = 0xBCDFD0;
constexpr Site kClearCoveredNeighbor{0x26F0E6F, 0x26EF8A0};
constexpr std::uintptr_t kNeighborSetter = kClearCoveredNeighbor.original;
constexpr Site kTransferNeighbor1{0x26EF629, kNeighborSetter};
constexpr Site kTransferNeighbor2{0x26EF720, kNeighborSetter};
constexpr std::uintptr_t kUpperCandidateAllowance = 0x4F041F4;
constexpr std::array<std::uint8_t, 18> kCutCandidateArguments{
    0x4D, 0x8D, 0x4F, 0x08, 0x4C, 0x8D, 0x84, 0x24, 0x00, 0x01, 0x00, 0x00, 0x48, 0x8B, 0xD3, 0x49, 0x8B, 0xCE};
constexpr std::array<std::uint8_t, 8> kUpperCandidateAllowanceLoad{0xC5, 0x7A, 0x10, 0x2D, 0xD4, 0xB9, 0x84, 0x02};
constexpr std::uintptr_t kNeighborWrite = 0x26EF9EE;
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
constexpr std::array<std::uint8_t, 8> kPlaneToleranceLoad{0xC5, 0x7A, 0x10, 0x05, 0xCD, 0x45, 0x81, 0x02};
constexpr std::array<std::uint8_t, 8> kPlaneFrameLoad{0x48, 0x8D, 0x94, 0x24, 0xE8, 0x01, 0x00, 0x00};
constexpr std::array<std::uint8_t, 8> kSourceSideSave{0x48, 0x89, 0x8C, 0x24, 0xA0, 0x00, 0x00, 0x00};
constexpr std::uintptr_t kObstacleVtable = 0x4B07290;
constexpr double kCutGeometryTolerance = 0.002;
constexpr std::uint16_t kNoNeighbor = 0xFFFF;
constexpr std::uint32_t kDeletedTriangle = 0x8;
constexpr std::uint32_t kMaxMeshCount = 512;
using SeamWeld::Triangle;
using SeamWeld::Vertex;
using Position = std::array<float, 3>;
bool g_enableObstacleBuilder = false, g_includeStaticPanels = false;
struct ObstacleContext
{
    ObstacleAdapter::Reference reference{};
    ObstacleAdapter::Decision decision{};
    std::vector<PackGeometry::Mesh> packs;
    PanelParts::Profile runtimeProfile{};
    float panelYaw = 0;
    bool hasProfile = false;
    std::uintptr_t panelBody = 0;
    unsigned bodiesAccepted = 0, bodiesRejected = 0, panelsAdded = 0;
};
thread_local ObstacleContext *g_obstacle = nullptr;
struct AdapterScope
{
    ObstacleContext *previous;
    explicit AdapterScope(ObstacleContext *now) : previous(std::exchange(g_obstacle, now)) {}
    ~AdapterScope()
    {
        g_obstacle = previous;
    }
};
constexpr float kWallHeightTolerance = 0.22F;
constexpr std::uint32_t kInactiveFace = 0x28;
struct CutVolume
{
    Position origin{};
    Position localMin{}, localMax{};
    Position meshMin{}, meshMax{};
};
struct NativeArrayHeader
{
    std::uint32_t count;
    std::uint32_t capacity;
    std::uintptr_t entries;
};
static_assert(offsetof(NativeArrayHeader, entries) == 8 && sizeof(NativeArrayHeader) == 16);
struct CutFootprint
{
    Position origin{};
    std::array<Position, 2> axes{};
    std::array<double, 2> min{}, max{};
    double top = 0;
};
static_assert(sizeof(Vertex) == 16);
static_assert(sizeof(Triangle) == 24 && offsetof(Triangle, neighbors) == 6);
struct MeshArrays
{
    std::uintptr_t vertices = 0, triangles = 0;
    std::uint32_t vertexCount = 0, triangleCount = 0;
    bool operator==(const MeshArrays &) const = default;
};
struct EdgePin
{
    std::uintptr_t view;
    std::size_t triangle;
    std::size_t side;
    std::uint16_t firstVertex;
    std::uint16_t lastVertex;
    bool operator==(const EdgePin &) const = default;
};
struct Transfer
{
    EdgePin edge;
    std::uint16_t replacement;
};
struct Repair
{
    std::uint64_t cut;
    EdgePin edge;
    EdgePin replacement;
    std::array<std::uint16_t, 3> edgeVertices;
    std::array<std::uint16_t, 3> replacementVertices;
};
struct WeldedBatch
{
    const void *context = nullptr;
    std::vector<std::uintptr_t> views;
};
struct FinalizeState
{
    WeldedBatch batch;
    std::map<std::pair<std::uintptr_t, std::size_t>, Repair> repairs;
    bool repairEnabled = false;
    bool heightEnabled = false;
};
struct FinalCutState
{
    std::uint64_t serial;
    std::uintptr_t view;
    FinalizeState *pass;
    std::map<std::size_t, Transfer> transfers;
    FinalizeState *heightPass = nullptr;
};
using ComponentFn = void (*)(void *, void *, void *);
using BuildFn = void (*)(void *);
using FinalCutFn = std::uint8_t (*)(void *, void *, std::uint32_t, const void *, const void *, bool, void *,
                                    void *);
using CutCandidatesFn = void (*)(void *, const void *, const Position *, NativeArrayHeader *);
using GrowTriangleArrayFn = bool (*)(void *, std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t,
                                     std::uint32_t);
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
bool ReadBytes(std::uintptr_t address, void *out, std::size_t size) noexcept
{
    SIZE_T read = 0;
    return address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), out, size, &read) &&
           read == size;
}
template <class T> bool Read(std::uintptr_t address, T &out) noexcept
{
    return ReadBytes(address, &out, sizeof(T));
}
bool Matches(Site site) noexcept
{
    std::array<std::uint8_t, 5> instruction{};
    if (!Read(g_image + site.call, instruction) || instruction[0] != 0xE8)
    {
        return false;
    }
    std::int32_t displacement = 0;
    std::memcpy(&displacement, instruction.data() + 1, sizeof(displacement));
    return static_cast<std::int64_t>(site.call + instruction.size()) + displacement ==
           static_cast<std::int64_t>(site.original);
}
template <std::size_t N> bool Matches(std::uintptr_t rva, const std::array<std::uint8_t, N> &expected) noexcept
{
    std::array<std::uint8_t, N> actual{};
    return Read(g_image + rva, actual) && actual == expected;
}
bool ReadArrays(std::uintptr_t mesh, bool published, MeshArrays &a) noexcept
{
    if (!mesh)
    {
        return false;
    }
    if (published)
    {
        if (!Read(mesh + 0x10, a.vertexCount) || !Read(mesh + 0x20, a.triangleCount))
        {
            return false;
        }
    }
    else
    {
        std::uint16_t count = 0;
        if (!Read(mesh + 0x50, count) || !Read(mesh + 0x60, a.triangleCount))
        {
            return false;
        }
        a.vertexCount = count;
    }
    return a.vertexCount >= 3 && a.vertexCount <= UINT16_MAX && a.triangleCount > 0 &&
           a.triangleCount <= UINT16_MAX && Read(mesh + (published ? 0x18 : 0x58), a.vertices) && a.vertices &&
           Read(mesh + (published ? 0x28 : 0x68), a.triangles) && a.triangles;
}
std::optional<float> WallFaceHeight(const Position &sample, const Vertex &a, const Vertex &b, const Vertex &c,
                                    float heightTolerance = kWallHeightTolerance) noexcept
{
    const auto cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (!std::isfinite(cross) || std::abs(cross) < 1e-7F)
    {
        return std::nullopt;
    }
    const auto x = sample[0] - a.x, y = sample[1] - a.y;
    const auto u = (x * (c.y - a.y) - y * (c.x - a.x)) / cross;
    const auto v = ((b.x - a.x) * y - (b.y - a.y) * x) / cross;
    if (std::min({u, v, 1.0F - u - v}) < -0.0001F)
    {
        return std::nullopt;
    }
    const auto z = a.z + u * (b.z - a.z) + v * (c.z - a.z);
    return std::isfinite(z) && std::abs(z - sample[2]) <= heightTolerance ? std::optional<float>(z) : std::nullopt;
}
void CollectComponents(const void *array, WeldedBatch &batch)
{
    const auto header = reinterpret_cast<std::uintptr_t>(array);
    std::uint32_t count = 0;
    std::uintptr_t entries = 0;
    if (!Read(header, count) || count > kMaxMeshCount || !Read(header + 0x10, entries) || !entries)
    {
        return;
    }
    for (std::uint32_t i = 0; i < count; ++i)
    {
        std::uintptr_t mesh = 0;
        if (Read(entries + i * sizeof(mesh), mesh) && mesh)
        {
            if (g_repairReciprocalLinks || g_filterCutHeight || g_includeStaticPanels)
            {
                batch.views.push_back(mesh + 0x40);
            }
        }
    }
}
template <class Predicate> bool FindBuildMesh(const void *context, Predicate &&matches)
{
    std::uintptr_t job = 0, entries = 0;
    std::uint32_t count = 0;
    if (!Read(reinterpret_cast<std::uintptr_t>(context) + 8, job) || !job || !Read(job + 8, count) ||
        count > kMaxMeshCount || !Read(job + 0x10, entries) || !entries)
    {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i)
    {
        std::uintptr_t record = 0, mesh = 0;
        if (Read(entries + 0x98 * i + 0x60, record) && record && Read(record + 0x30, mesh) && mesh &&
            matches(mesh))
        {
            return true;
        }
    }
    return false;
}
void WeldCombinedMesh(std::uintptr_t mesh);
void HookComponents(void *context, void *meshSlot, void *output)
{
    std::uintptr_t mesh = 0;
    const bool hasMesh = Read(reinterpret_cast<std::uintptr_t>(meshSlot), mesh) && mesh;
    if (g_weldSeamEdges && hasMesh)
    {
        try
        {
            WeldCombinedMesh(mesh);
        }
        catch (...)
        {
        }
    }
    reinterpret_cast<ComponentFn>(g_image + kComponents.original)(context, meshSlot, output);
    WeldedBatch batch{context, {}};
    try
    {
        CollectComponents(output, batch);
    }
    catch (...)
    {
        batch = {};
    }
    g_weldedBatch = std::move(batch);
}
bool InternalSide(const Triangle &triangle, std::size_t side) noexcept
{
    return (triangle.flags & (kDeletedTriangle | (1U << side))) == 0;
}
bool ReadFace(const MeshArrays &arrays, std::size_t index, Triangle &face) noexcept
{
    return index < arrays.triangleCount && Read(arrays.triangles + index * sizeof(Triangle), face);
}
EdgePin Pin(std::uintptr_t view, std::size_t index, std::size_t side, const Triangle &face) noexcept
{
    return {view, index, side, face.vertices[side], face.vertices[(side + 1) % 3]};
}
bool IsReverseEdge(const EdgePin &a, const EdgePin &b) noexcept
{
    return a.firstVertex == b.lastVertex && a.lastVertex == b.firstVertex;
}
bool ReadVertex(const MeshArrays &arrays, std::uint16_t index, Vertex &vertex) noexcept
{
    return index < arrays.vertexCount && Read(arrays.vertices + index * sizeof(Vertex), vertex);
}
bool ReadCutVolume(std::uintptr_t obstacle, CutVolume &volume) noexcept
{
    std::uintptr_t vtable = 0;
    return Read(obstacle, vtable) && vtable == g_image + kObstacleVtable && Read(obstacle + 0x40, volume.origin) &&
           Read(obstacle + 0xE0, volume.localMin) && Read(obstacle + 0xF0, volume.localMax) &&
           Read(obstacle + 0x100, volume.meshMin) && Read(obstacle + 0x110, volume.meshMax);
}
using Point = std::array<double, 3>;
double Dot(const Position &axis, const Point &point) noexcept
{
    return axis[0] * point[0] + axis[1] * point[1] + axis[2] * point[2];
}
bool ReadFootprint(std::uintptr_t obstacle, const CutVolume &volume, const Position &padding,
                   CutFootprint &footprint) noexcept
{
    footprint.origin = volume.origin;
    if (!Read(obstacle + 0x90, footprint.axes[0]) || !Read(obstacle + 0xA0, footprint.axes[1]))
    {
        return false;
    }
    for (std::size_t i = 0; i < 3; ++i)
    {
        if (!std::isfinite(volume.origin[i]) || !std::isfinite(volume.localMin[i]) ||
            !std::isfinite(volume.localMax[i]) || volume.localMin[i] > volume.localMax[i] ||
            !std::isfinite(volume.meshMin[i]) || !std::isfinite(volume.meshMax[i]) ||
            volume.meshMin[i] > volume.meshMax[i] || !std::isfinite(padding[i]) || padding[i] < 0)
        {
            return false;
        }
    }
    // Use the actual cutting planes, plus a numerical margin. The wider
    // XY padding belongs to native candidate selection, not the volume.
    for (std::size_t i = 0; i < footprint.axes.size(); ++i)
    {
        const auto &axis = footprint.axes[i];
        const auto lengthSquared = Dot(axis, {axis[0], axis[1], axis[2]});
        if (!std::isfinite(lengthSquared) || std::abs(lengthSquared - 1.0) > 0.01)
        {
            return false;
        }
        footprint.min[i] = volume.localMin[i] * lengthSquared - kCutGeometryTolerance;
        footprint.max[i] = volume.localMax[i] * lengthSquared + kCutGeometryTolerance;
    }
    const auto &y = footprint.axes[1];
    if (std::abs(Dot(footprint.axes[0], {y[0], y[1], y[2]})) > 0.01)
    {
        return false;
    }
    footprint.top = volume.meshMax[2] + g_cutTopAllowance + padding[2] + kCutGeometryTolerance;
    return true;
}
bool EntireOverlapAbove(std::array<Point, 8> polygon, const CutFootprint &footprint) noexcept
{
    if (std::max({polygon[0][2], polygon[1][2], polygon[2][2]}) <= footprint.top)
    {
        return false;
    }
    std::size_t count = 3;
    for (std::size_t plane = 0; plane < 4; ++plane)
    {
        const auto axisIndex = plane / 2;
        const auto &axis = footprint.axes[axisIndex];
        const bool lower = plane % 2 == 0;
        const auto limit = lower ? footprint.min[axisIndex] : footprint.max[axisIndex];
        const auto origin = Dot(axis, {footprint.origin[0], footprint.origin[1], footprint.origin[2]});
        const auto distance = [&](const Point &point) {
            const auto projected = Dot(axis, point) - origin;
            return lower ? projected - limit : limit - projected;
        };
        std::array<Point, 8> next{};
        std::size_t size = 0;
        auto from = polygon[count - 1];
        auto fromDistance = distance(from);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto &to = polygon[i];
            const auto toDistance = distance(to);
            if (size > next.size() - 2)
            {
                return false;
            }
            if ((fromDistance < 0 && toDistance > 0) || (fromDistance > 0 && toDistance < 0))
            {
                const auto fraction = fromDistance / (fromDistance - toDistance);
                next[size++] = {std::lerp(from[0], to[0], fraction), std::lerp(from[1], to[1], fraction),
                                std::lerp(from[2], to[2], fraction)};
            }
            if (toDistance >= 0)
            {
                next[size++] = to;
            }
            from = to;
            fromDistance = toDistance;
        }
        if (size == 0)
        {
            return false;
        }
        polygon = next;
        count = size;
    }
    // Height varies linearly across this clipped convex polygon. It is
    // enough to test the corners, including intersections on sloped faces.
    return std::all_of(polygon.begin(), polygon.begin() + count,
                       [&](const auto &corner) { return corner[2] > footprint.top; });
}
bool CandidateAboveVolume(const MeshArrays &arrays, std::uint16_t index, const CutFootprint &footprint) noexcept
{
    Triangle triangle{};
    if (!ReadFace(arrays, index, triangle))
    {
        return false;
    }
    std::array<Point, 8> polygon{};
    for (std::size_t i = 0; i < triangle.vertices.size(); ++i)
    {
        Vertex vertex{};
        if (!ReadVertex(arrays, triangle.vertices[i], vertex) || !std::isfinite(vertex.x) ||
            !std::isfinite(vertex.y) || !std::isfinite(vertex.z))
        {
            return false;
        }
        polygon[i] = {vertex.x, vertex.y, vertex.z};
    }
    return EntireOverlapAbove(polygon, footprint);
}
bool WritableSpan(std::uintptr_t address, std::size_t size) noexcept
{
    MEMORY_BASIC_INFORMATION page{};
    if (!address || !size || !VirtualQuery(reinterpret_cast<const void *>(address), &page, sizeof(page)) ||
        page.State != MEM_COMMIT || page.Protect != PAGE_READWRITE)
    {
        return false;
    }
    const auto offset = address - reinterpret_cast<std::uintptr_t>(page.BaseAddress);
    return offset < page.RegionSize && size <= page.RegionSize - offset;
}
void WeldCombinedMesh(std::uintptr_t mesh)
{
    MeshArrays arrays{}, checked{};
    if (!ReadArrays(mesh, false, arrays))
    {
        return;
    }
    std::vector<Vertex> vertices(arrays.vertexCount);
    std::vector<Triangle> triangles(arrays.triangleCount);
    if (!ReadBytes(arrays.vertices, vertices.data(), vertices.size() * sizeof(Vertex)) ||
        !ReadBytes(arrays.triangles, triangles.data(), triangles.size() * sizeof(Triangle)) ||
        !ReadArrays(mesh, false, checked) || checked != arrays)
    {
        return;
    }
    const auto result = SeamWeld::Build(vertices, triangles, g_maxSeamOverlapMeters);
    if (result.joins.empty())
    {
        return;
    }
    if (!ReadArrays(mesh, false, checked) || checked != arrays)
    {
        return;
    }
    const auto storage = mesh + 0x60;
    NativeArrayHeader header{};
    const auto needed = static_cast<std::uint32_t>(result.triangles.size());
    if (!Read(storage, header) || header.count != arrays.triangleCount || header.entries != arrays.triangles ||
        header.capacity < header.count || header.capacity > 0x20000 || !WritableSpan(storage, sizeof(header)))
    {
        return;
    }
    if (header.capacity < needed)
    {
        // Same engine grow method and stride used by its triangle append.
        // It reserves storage without publishing any new triangle IDs.
        const auto reserve = reinterpret_cast<GrowTriangleArrayFn>(g_image + kGrowTriangleArray);
        if (!reserve(reinterpret_cast<void *>(storage), needed, header.count, 0, 0, sizeof(Triangle)))
        {
            return;
        }
    }
    if (!Read(storage, header) || header.count != arrays.triangleCount || header.capacity < needed ||
        !WritableSpan(header.entries, needed * sizeof(Triangle)))
    {
        return;
    }
    std::memcpy(reinterpret_cast<void *>(header.entries), result.triangles.data(), needed * sizeof(Triangle));
    *reinterpret_cast<std::uint32_t *>(storage) = needed;
}
void FilterCutCandidates(FinalCutState &cut, const void *cutEntry, const Position *padding,
                         NativeArrayHeader *list)
{
    std::uintptr_t obstacle = 0;
    CutVolume volume{};
    Position nativePadding{};
    MeshArrays arrays{};
    NativeArrayHeader candidates{};
    const auto listAddress = reinterpret_cast<std::uintptr_t>(list);
    if (!Read(reinterpret_cast<std::uintptr_t>(cutEntry), obstacle) || !ReadCutVolume(obstacle, volume) ||
        !Read(reinterpret_cast<std::uintptr_t>(padding), nativePadding) || !Read(listAddress, candidates) ||
        candidates.count > candidates.capacity || !ReadArrays(cut.view - 0x40, false, arrays) ||
        candidates.count > arrays.triangleCount)
    {
        return;
    }
    CutFootprint footprint{};
    if (!ReadFootprint(obstacle, volume, nativePadding, footprint))
    {
        return;
    }
    if (!candidates.count)
    {
        return;
    }
    std::vector<std::uint16_t> kept(candidates.count);
    if (!ReadBytes(candidates.entries, kept.data(), kept.size() * sizeof(kept.front())))
    {
        return;
    }
    std::erase_if(kept, [&](auto index) { return CandidateAboveVolume(arrays, index, footprint); });
    const auto removed = candidates.count - static_cast<std::uint32_t>(kept.size());
    if (removed)
    {
        if (!WritableSpan(candidates.entries, candidates.count * sizeof(kept.front())) ||
            !WritableSpan(listAddress, sizeof(NativeArrayHeader)))
        {
            return;
        }
        // The builder owns this list on this thread. Preserve capacity
        // and order, and publish the new count after compacting the IDs.
        if (!kept.empty())
        {
            std::memcpy(reinterpret_cast<void *>(candidates.entries), kept.data(),
                        kept.size() * sizeof(kept.front()));
        }
        list->count = static_cast<std::uint32_t>(kept.size());
    }
}
bool g_finalizePanels = false, g_splitPanels = false, g_packGeometry = false, g_packYaw = false;
struct PanelRecord
{
    ObstacleAdapter::Reference source{};
    bool consumed = false;
    std::uintptr_t box{}, sibling{}, view{};
    unsigned ref{};
    ULONGLONG tick{};
    CutVolume bounds{}, authored{}, second{};
    bool split = false;
    std::vector<PackGeometry::Mesh> packs;
};
std::mutex g_panelMutex;
std::map<std::uintptr_t, PanelRecord> g_panels;
bool SamePanel(const CutVolume &a, const CutVolume &b) noexcept
{
    for (unsigned i = 0; i < 3; ++i)
        if (!(std::abs(a.meshMin[i] - b.meshMin[i]) < .001f && std::abs(a.meshMax[i] - b.meshMax[i]) < .001f))
            return false;
    return true;
}
void RecordPanel(std::uintptr_t box, unsigned ref, const CutVolume &v, std::uintptr_t list,
                 const CutVolume &second)
{
    PanelRecord r{};
    r.box = box;
    if (g_obstacle)
        r.source = g_obstacle->reference;
    r.ref = ref;
    r.bounds = v;
    r.split = g_splitPanels;
    r.second = second;
    r.tick = GetTickCount64();
    NativeArrayHeader h{};
    if (Read(list, h) && h.count == 1 && h.entries && Read(h.entries, r.sibling) &&
        !ReadCutVolume(r.sibling, r.authored))
        r.sibling = 0;
    const std::lock_guard lock(g_panelMutex);
    std::erase_if(g_panels, [&](const auto &item) {
        return r.tick > item.second.tick + ((item.second.split || !item.second.packs.empty()) ? 120000 : 30000);
    });
    if (g_panels.size() >= 512 && !g_panels.contains(box))
    {
        auto it =
            std::find_if(g_panels.begin(), g_panels.end(), [](const auto &kv) { return kv.second.consumed; });
        if (it != g_panels.end())
            g_panels.erase(it);
    }
    if (g_panels.size() < 512 || g_panels.contains(box))
        g_panels[box] = r;
}
// Reuse only an active reference and a physical first half independently
// confirmed in the current engine job. Never revive a historical view address.
bool VerifyPanel(const PanelRecord &r) noexcept
{
    const auto &a = r.source;
    if (!a.address || !r.ref || r.ref != a.id)
        return false;
    if (r.split ? a.baseType != 0x29 : (a.baseType != 0x2B || r.packs.empty()))
        return false;
    auto b = ObstacleAdapter::Capture(a.address, [](auto p, auto &v) { return Read(p, v); });
    if (!b || b->id != a.id || b->base != a.base || b->baseId != a.baseId || b->cell != a.cell ||
        b->cellId != a.cellId || b->flags != a.flags)
        return false;
    Position pos{}, angles{};
    if (!Read(a.address + 0x8C, pos) || !Read(a.address + 0x80, angles))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (!(std::abs(pos[i] - a.position[i]) < .001f && std::abs(angles[i] - a.angles[i]) < .001f))
            return false;
    return true;
}
void BindPanel(std::uintptr_t view, const void *entry)
{
    std::uintptr_t id = 0;
    if (!Read(reinterpret_cast<std::uintptr_t>(entry), id) || !id)
        return;
    const std::lock_guard lock(g_panelMutex);
    for (auto &[_, r] : g_panels)
        if (!r.consumed && r.sibling == id)
        {
            CutVolume v{};
            if (ReadCutVolume(id, v) && SamePanel(v, r.authored))
                r.view = (!r.view || r.view == view) ? view : UINTPTR_MAX;
        }
}
void HookCutCandidates(void *view, const void *cutEntry, const Position *padding, NativeArrayHeader *candidates)
{
    reinterpret_cast<CutCandidatesFn>(g_image + kCutCandidates.original)(view, cutEntry, padding, candidates);
    auto *cut = g_finalCut;
    if (g_finalizePanels && !cut)
        try
        {
            BindPanel(reinterpret_cast<std::uintptr_t>(view), cutEntry);
        }
        catch (...)
        {
        }
    const auto viewAddress = reinterpret_cast<std::uintptr_t>(view);
    if (cut && cut->heightPass && cut->view == viewAddress)
    {
        try
        {
            FilterCutCandidates(*cut, cutEntry, padding, candidates);
        }
        catch (...)
        {
        }
    }
}
bool HookObstacleRequest(void *manager, void *reference, void *navSlot, std::uint8_t type, std::uint8_t mode,
                         std::uint8_t flags, void *options)
{
    using Fn = bool (*)(void *, void *, void *, std::uint8_t, std::uint8_t, std::uint8_t, void *);
    const auto original = reinterpret_cast<Fn>(g_image + 0x692F00);
    ObstacleContext obstacle;
    bool observe = false;
    const auto error = GetLastError();
    if (auto ref = ObstacleAdapter::Capture(reinterpret_cast<std::uintptr_t>(reference),
                                            [](auto p, auto &x) { return Read(p, x); }))
    {
        obstacle.reference = *ref;
        observe = true;
    }
    SetLastError(error);
    AdapterScope scope(observe ? &obstacle : nullptr);

    return original(manager, reference, navSlot, type, mode, flags, options);
}
bool HookObstacleEligibility(void *reference)
{
    const auto original = reinterpret_cast<bool (*)(void *)>(g_image + kObstacleEligibility.original);
    return NativeAdapter::Forward(
        original, [] {},
        [&](bool result) {
            if (g_obstacle && g_obstacle->reference.address == reinterpret_cast<std::uintptr_t>(reference))
            {
                g_obstacle->decision.eligible = result;
            }
        },
        reference);
}
bool HookObstacleCellGate(void *cell)
{
    const auto original = reinterpret_cast<bool (*)(void *)>(g_image + kObstacleCellGate.original);
    return NativeAdapter::Forward(
        original, [] {},
        [&](bool result) {
            if (g_obstacle)
            {
                g_obstacle->decision.cellAllowed = result;
            }
        },
        cell);
}
bool HookObstacleObjectGate(void *unused, void *reference)
{
    const auto original = reinterpret_cast<bool (*)(void *, void *)>(g_image + kObstacleObjectGate.original);
    return NativeAdapter::Forward(
        original, [] {},
        [&](bool result) {
            if (g_obstacle && g_obstacle->reference.address == reinterpret_cast<std::uintptr_t>(reference))
            {
                g_obstacle->decision.objectAllowed = result;
            }
        },
        unused, reference);
}
// Keep the native decision and optionally admit an independently verified panel.
// Recursive collector calls carry the exact scene node; no search by model or coordinate.
using CollisionPredicate = bool (*)(void *);
struct CollisionCollection
{
    std::uintptr_t node = 0;
    CollisionPredicate predicate = nullptr;
};
thread_local CollisionCollection *g_collisionCollection = nullptr;
struct CollisionCollectionScope
{
    CollisionCollection *previous;
    explicit CollisionCollectionScope(CollisionCollection *value)
        : previous(std::exchange(g_collisionCollection, value))
    {
    }
    ~CollisionCollectionScope()
    {
        g_collisionCollection = previous;
    }
};
bool HookCollisionPredicate(void *body)
{
    // The collector only installs this wrapper inside a validated reference scope.
    // Copy the context before the native call, so nested native collection cannot replace it.
    const auto context = *g_collisionCollection;
    bool extra = false;
    const auto native = NativeAdapter::Forward(
        context.predicate, [] {},
        [&](bool accepted) {
            if (!g_obstacle)
                return;
            if (accepted)
                ++g_obstacle->bodiesAccepted;
            else
                ++g_obstacle->bodiesRejected;
            const auto &r = g_obstacle->reference;
            std::uint32_t filter = UINT32_MAX, layerFlags = UINT32_MAX;
            const auto result = reinterpret_cast<const std::uint32_t *(*)(void *, std::uint32_t *)>(
                g_image + kBodyFilterGetter)(body, &filter);
            const bool filterRead = result == &filter && filter != UINT32_MAX;
            std::uintptr_t layerRecord = 0;
            if (filterRead)
                layerRecord = reinterpret_cast<std::uintptr_t (*)(std::uint32_t)>(g_image + kCollisionLayerLookup)(
                    filter & 0x7F);
            const bool layerRead = layerRecord && Read(layerRecord + 0x40, layerFlags);
            std::uintptr_t descriptor = 0, embedded = 0;
            std::uint8_t interiorKind = 255;
            if ((r.cellFlags & 1) && Read(r.cell + 0x58, descriptor) && descriptor)
                Read(descriptor + 0x68, interiorKind);
            const auto &gates = g_obstacle->decision;
            float scale = 0;
            Position origin{};
            if (g_includeStaticPanels && !accepted && context.node && filterRead && layerRead &&
                context.predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionPredicate) &&
                gates.eligible && gates.cellAllowed && gates.objectAllowed && r.baseType == 0x29 &&
                Read(r.base + 0x130, embedded) && Read(context.node + 0xB0, origin) &&
                Read(context.node + 0xBC, scale))
            {
                auto bounds = r;
                extra =
                    Read(r.base + 0x50, bounds.minimum) && Read(r.base + 0x5C, bounds.maximum) &&
                    Read(r.address + 0x80, bounds.angles) && Read(r.address + 0x8C, bounds.position) &&
                    StaticPanel::Eligible(bounds, interiorKind, filter, layerFlags, embedded != 0, origin, scale);
            }
            if (g_packGeometry && !accepted && r.baseType == 0x2B && interiorKind == 1 && filterRead &&
                (filter & 127) == 1 && layerRead && layerFlags == 0 && gates.eligible && gates.cellAllowed &&
                gates.objectAllowed &&
                context.predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionPredicate) &&
                g_obstacle->packs.size() < (g_packYaw ? 8u : 4u))
            {
                PackGeometry::Mesh pack;
                const auto why = PackGeometry::Decode(pack, ReadBytes, reinterpret_cast<std::uintptr_t>(body),
                                                      context.node, g_image, false, g_packYaw);
                const auto sameClass = std::count_if(g_obstacle->packs.begin(), g_obstacle->packs.end(),
                                                     [&](const auto &v) { return v.rotated == pack.rotated; });
                pack.sourceNode = context.node;
                if (std::string_view(why) == "ok" && sameClass < 4)
                    g_obstacle->packs.push_back(std::move(pack));
            }
            if (extra && g_splitPanels)
            {
                auto &obstacle = *g_obstacle;
                obstacle.panelYaw = r.angles[2];
                // Fail closed on unreadable data. Never admit an entire body just because decoding failed.
                extra = false;
                PackGeometry::Mesh mesh;
                auto reason = PackGeometry::Decode(mesh, ReadBytes, reinterpret_cast<std::uintptr_t>(body),
                                                   context.node, g_image, true);
                if (std::string_view(reason) == "ok")
                    reason = PanelParts::Analyze(mesh, obstacle.runtimeProfile, obstacle.panelYaw);
                if (std::string_view(reason) == "ok")
                {
                    obstacle.hasProfile = true;
                    extra = true;
                }
            }
            if (extra)
            {
                ++g_obstacle->panelsAdded;
                g_obstacle->panelBody = reinterpret_cast<std::uintptr_t>(body);
            }
        },
        body);
    return native || extra;
}
void HookCollisionCollection(void *nodeSlot, CollisionPredicate predicate, void *output)
{
    using Fn = void (*)(void *, CollisionPredicate, void *);
    const auto original = reinterpret_cast<Fn>(g_image + kCollisionCollector.original);
    const bool inherited = predicate == HookCollisionPredicate && g_collisionCollection;
    const bool known = predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionPredicate) ||
                       predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionAlwaysPredicate);
    CollisionCollection context{};
    const auto error = GetLastError();
    const bool observe = g_obstacle && (inherited || known);
    if (observe)
    {
        Read(reinterpret_cast<std::uintptr_t>(nodeSlot), context.node);
        context.predicate = inherited ? g_collisionCollection->predicate : predicate;
    }
    const auto forwarded = observe     ? HookCollisionPredicate
                           : inherited ? g_collisionCollection->predicate
                                       : predicate;
    CollisionCollectionScope scope(observe ? &context : nullptr);
    SetLastError(error);
    NativeAdapter::Forward(original, [] {}, [] {}, nodeSlot, forwarded, output);
}
constexpr Site kPanelBoxMaker{0x695839, 0x696AE0};
bool g_panelBoxes = false;
bool PanelBounds(const ObstacleContext &t, const CutVolume &v) noexcept
{
    const auto &r = t.reference;
    if (t.panelsAdded != 1 || t.bodiesAccepted || t.bodiesRejected != 1 || t.decision.added0 != 1 ||
        !(std::abs(std::sin(2.f * r.angles[2])) < .002f))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (!std::isfinite(v.meshMin[i]) || !std::isfinite(v.meshMax[i]))
            return false;
    const float x = v.meshMax[0] - v.meshMin[0], y = v.meshMax[1] - v.meshMin[1], z = v.meshMax[2] - v.meshMin[2];
    const float length = std::max(x, y), width = std::min(x, y);
    const float baseLength = std::max(r.maximum[0] - r.minimum[0], r.maximum[1] - r.minimum[1]);
    return width >= .15f && width <= .6f && length >= 2.4f && length <= 6.f &&
           std::abs(length - baseLength) < .12f && z >= 1.9f && z <= 3.2f &&
           std::abs(v.meshMin[2] - r.position[2]) < .1f;
}
void ReleasePanel(std::uintptr_t object) noexcept
{
    std::uintptr_t vt = 0, destroy = 0;
    if (object && Read(object, vt) && vt == g_image + kObstacleVtable && Read(vt + 8, destroy) && destroy &&
        InterlockedDecrement(reinterpret_cast<volatile LONG *>(object + 8)) == 0)
        reinterpret_cast<void (*)(void *)>(destroy)(reinterpret_cast<void *>(object));
}
// Only exchange a newly created, exclusively owned native array element.
// Never overwrite a shared obstacle or the authored geometry in list 1.
const char *ConvertPanel(const ObstacleContext &obstacle, std::uintptr_t list, std::uintptr_t &old,
                         std::uintptr_t &box, CutVolume &v, CutVolume &second)
{
    NativeArrayHeader h{};
    unsigned owners = 0;
    std::uintptr_t body = 0;
    if (obstacle.panelsAdded != 1 || obstacle.bodiesAccepted || obstacle.bodiesRejected != 1 ||
        obstacle.decision.added0 != 1 || !Read(list, h) || h.count != 1 || !h.entries || !Read(h.entries, old) ||
        !ReadCutVolume(old, v))
        return "not_single";
    if (!PanelBounds(obstacle, v))
        return "bounds";
    if (g_splitPanels && (!obstacle.hasProfile || !PanelParts::Split(obstacle.runtimeProfile, obstacle.panelYaw,
                                                                     obstacle.reference.position, v, second)))
        return "profile_mismatch";
    if (!Read(old + 0x28, body) || !body || body != obstacle.panelBody)
        return "body_mismatch";
    if (!Read(old + 8, owners) || owners != 1 || !WritableSpan(h.entries, sizeof(old)))
        return "shared";
    alignas(16) std::array<float, 16> transform{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Position lo{}, hi{};
    for (unsigned i = 0; i < 3; ++i)
    {
        transform[12 + i] = std::midpoint(v.meshMin[i], v.meshMax[i]);
        lo[i] = v.meshMin[i] - transform[12 + i];
        hi[i] = v.meshMax[i] - transform[12 + i];
    }
    std::uintptr_t source = 0;
    using MakeBox = void *(*)(std::uintptr_t *, const float *, const Position *, const Position *, std::uint16_t,
                              const std::uintptr_t *);
    reinterpret_cast<MakeBox>(g_image + kPanelBoxMaker.original)(&box, transform.data(), &lo, &hi, 0, &source);
    CutVolume check{};
    NativeArrayHeader now{};
    bool ok = box && ReadCutVolume(box, check) && Read(box + 8, owners) && owners == 1;
    for (unsigned i = 0; i < 3 && ok; ++i)
        ok = std::abs(check.meshMin[i] - v.meshMin[i]) < .01f && std::abs(check.meshMax[i] - v.meshMax[i]) < .01f;
    if (!ok || !Read(list, now) || now.entries != h.entries || now.count != 1 || !Read(old + 8, owners) ||
        owners != 1 ||
        InterlockedCompareExchangePointer(reinterpret_cast<void *volatile *>(h.entries),
                                          reinterpret_cast<void *>(box),
                                          reinterpret_cast<void *>(old)) != reinterpret_cast<void *>(old))
    {
        ReleasePanel(box);
        box = 0;
        return "verification_failed";
    }
    ReleasePanel(old);
    return "converted";
}
bool HookObstacleSource(void *reference, const void *transform, std::uint8_t type, std::uint8_t mode,
                        std::uint8_t flags, void *options, void *volumes)
{
    const auto ref = reinterpret_cast<std::uintptr_t>(reference);
    const auto output = reinterpret_cast<std::uintptr_t>(volumes);
    constexpr std::array lists{0x78, 0x88};
    std::array<std::uint32_t, lists.size()> before{};
    before.fill(UINT32_MAX);
    for (std::size_t i = 0; i < lists.size(); ++i)
    {
        Read(output + lists[i], before[i]);
    }
    const auto created = reinterpret_cast<ObstacleSourceFn>(g_image + kObstacleSource.original)(
        reference, transform, type, mode, flags, options, volumes);
    if (g_obstacle && g_obstacle->reference.address == ref)
    {
        auto &d = g_obstacle->decision;
        unsigned after0 = 0;
        if (Read(output + lists[0], after0) && before[0] != UINT32_MAX && after0 >= before[0])
            d.added0 = after0 - before[0];
        // A native sibling is an identity anchor only. Never change its filter, bounds or ownership.
        if (created && g_packGeometry && !g_obstacle->packs.empty() && d.added0 == 1 && before[0] == 0)
        {
            try
            {
                NativeArrayHeader h{};
                PanelRecord record{};
                if (Read(output + lists[0], h) && h.count == 1 && Read(h.entries, record.box) &&
                    ReadCutVolume(record.box, record.bounds))
                {
                    record.tick = GetTickCount64();
                    record.ref = g_obstacle->reference.id;
                    record.source = g_obstacle->reference;
                    record.packs = std::move(g_obstacle->packs);
                    const std::lock_guard lock(g_panelMutex);
                    std::erase_if(g_panels, [&](const auto &item) {
                        return record.tick >
                               item.second.tick +
                                   ((item.second.split || !item.second.packs.empty()) ? 120000 : 30000);
                    });
                    if (g_panels.size() >= 512 && !g_panels.contains(record.box))
                    {
                        auto stale = std::find_if(g_panels.begin(), g_panels.end(),
                                                  [](const auto &kv) { return kv.second.consumed; });
                        if (stale != g_panels.end())
                            g_panels.erase(stale);
                    }
                    if (g_panels.size() < 512 || g_panels.contains(record.box))
                        g_panels[record.box] = std::move(record);
                }
            }
            catch (...)
            {
            }
        }
        if (created && g_panelBoxes && g_obstacle->panelsAdded)
        {
            std::uintptr_t old = 0, box = 0;
            CutVolume v{};
            CutVolume second{};
            ConvertPanel(*g_obstacle, output + lists[0], old, box, v, second);
            if (box && g_finalizePanels)
                try
                {
                    RecordPanel(box, g_obstacle->reference.id, v, output + lists[1], second);
                }
                catch (...)
                {
                }
        }
    }
    return created;
}
bool DecodeNeighbor(std::uintptr_t address, std::uintptr_t triangles, std::uint32_t count, std::size_t &index,
                    std::size_t &side) noexcept
{
    if (!triangles || address < triangles)
    {
        return false;
    }
    const auto offset = address - triangles;
    index = offset / sizeof(Triangle);
    const auto field = offset % sizeof(Triangle);
    constexpr auto neighbors = offsetof(Triangle, neighbors);
    if (index >= count || index >= kNoNeighbor || field < neighbors ||
        field >= neighbors + 3 * sizeof(std::uint16_t) || (field & 1))
    {
        return false;
    }
    side = (field - neighbors) / sizeof(std::uint16_t);
    return true;
}
bool AcrossEdge(const MeshArrays &arrays, const Repair &repair, const Triangle &a, const Triangle &b) noexcept
{
    Vertex first{}, last{}, thirdA{}, thirdB{};
    if (!ReadVertex(arrays, repair.edge.firstVertex, first) || !ReadVertex(arrays, repair.edge.lastVertex, last) ||
        !ReadVertex(arrays, a.vertices[(repair.edge.side + 2) % 3], thirdA) ||
        !ReadVertex(arrays, b.vertices[(repair.replacement.side + 2) % 3], thirdB))
    {
        return false;
    }
    const auto x = last.x - first.x, y = last.y - first.y;
    const auto crossA = x * (thirdA.y - first.y) - y * (thirdA.x - first.x);
    const auto crossB = x * (thirdB.y - first.y) - y * (thirdB.x - first.x);
    constexpr float epsilon = 1e-6F;
    return std::isfinite(first.z) && std::isfinite(last.z) && std::isfinite(thirdA.z) && std::isfinite(thirdB.z) &&
           std::isfinite(crossA) && std::isfinite(crossB) &&
           ((crossA > epsilon && crossB < -epsilon) || (crossA < -epsilon && crossB > epsilon));
}
const char *RestoreLink(const void *context, const Repair &repair) noexcept
{
    const auto mesh = repair.edge.view - 0x40;
    if (!FindBuildMesh(context, [&](auto activeMesh) { return mesh == activeMesh; }))
    {
        return "mesh_left_build";
    }
    MeshArrays arrays{};
    Triangle edge{}, replacement{};
    if (!ReadArrays(mesh, false, arrays) || !ReadFace(arrays, repair.edge.triangle, edge) ||
        !ReadFace(arrays, repair.replacement.triangle, replacement))
    {
        return "mesh_changed";
    }
    if (edge.vertices != repair.edgeVertices || replacement.vertices != repair.replacementVertices ||
        !IsReverseEdge(repair.edge, repair.replacement) || !InternalSide(edge, repair.edge.side) ||
        !InternalSide(replacement, repair.replacement.side) || edge.neighbors[repair.edge.side] != kNoNeighbor ||
        replacement.neighbors[repair.replacement.side] != repair.edge.triangle ||
        !AcrossEdge(arrays, repair, edge, replacement))
    {
        return "no_longer_reciprocal";
    }
    MeshArrays current{};
    if (!ReadArrays(mesh, false, current) || arrays != current)
    {
        return "mesh_changed";
    }
    const auto address = arrays.triangles + repair.edge.triangle * sizeof(Triangle) +
                         offsetof(Triangle, neighbors) + repair.edge.side * sizeof(std::uint16_t);
    MEMORY_BASIC_INFORMATION page{};
    if (address % alignof(SHORT) || !VirtualQuery(reinterpret_cast<const void *>(address), &page, sizeof(page)) ||
        page.State != MEM_COMMIT || (page.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        (page.Protect & 0xFF) != PAGE_READWRITE)
    {
        return "not_writable";
    }
    auto *slot = reinterpret_cast<volatile SHORT *>(address);
    const auto prior = InterlockedCompareExchange16(slot, static_cast<SHORT>(repair.replacement.triangle), -1);
    return prior == -1 ? "restored" : "changed_before_write";
}
// The native finalizer skips runs with +A0 set. Only borrow bodies that are
// still in this build, or recreate verified bounds linked by the same precut.
std::optional<float> PackFloor(std::uintptr_t view, const PackGeometry::Mesh &shape)
{
    MeshArrays ar{};
    if (!ReadArrays(view - 0x40, false, ar) || ar.triangleCount > 65535)
        return {};
    std::vector<Vertex> v(ar.vertexCount);
    std::vector<Triangle> t(ar.triangleCount);
    if (!ReadBytes(ar.vertices, v.data(), v.size() * sizeof(Vertex)) ||
        !ReadBytes(ar.triangles, t.data(), t.size() * sizeof(Triangle)))
        return {};
    const auto &b = shape.bounds;
    std::vector<float> samples;
    for (float u : {.15f, .5f, .85f})
        for (float w : {.15f, .5f, .85f})
        {
            Position pt{std::lerp(b.lo[0], b.hi[0], u), std::lerp(b.lo[1], b.hi[1], w), b.lo[2] - .12f};
            for (auto &face : t)
            {
                auto [i, j, k] = face.vertices;
                if ((face.flags & kInactiveFace) || std::max({i, j, k}) >= v.size())
                    continue;
                if (auto z = WallFaceHeight(pt, v[i], v[j], v[k], .43f))
                {
                    samples.push_back(*z);
                    break;
                }
            }
        }
    if (samples.size() < 2)
        return {};
    std::sort(samples.begin(), samples.end());
    if (samples.back() - samples.front() > .14f)
        return {};
    return samples[samples.size() / 2];
}
struct PanelBatch
{
    PanelBatch() = default;
    PanelBatch(const PanelBatch &) = delete;
    std::uintptr_t list = 0;
    NativeArrayHeader saved{};
    std::vector<std::uintptr_t> entries, owned;
    ~PanelBatch()
    {
        if (list)
        {
            NativeArrayHeader now{};
            if (Read(list, now) && now.entries == reinterpret_cast<std::uintptr_t>(entries.data()))
                std::memcpy(reinterpret_cast<void *>(list), &saved, sizeof(saved));
        }
        for (auto box : owned)
            ReleasePanel(box);
    }
    void prepare(void *context, const WeldedBatch &batch)
    {
        if (!g_finalizePanels || batch.context != context || batch.views.size() != 1)
            return;
        const auto view = batch.views.front();
        std::map<std::uintptr_t, PanelRecord> records;
        {
            const std::lock_guard lock(g_panelMutex);
            records = g_panels;
        }
        if (records.empty())
            return;
        std::uintptr_t job = 0, components = 0, target = 0;
        unsigned count = 0;
        if (!Read(reinterpret_cast<std::uintptr_t>(context) + 8, job) || !job || !Read(job + 8, count) ||
            count > kMaxMeshCount || !Read(job + 0x10, components))
            return;
        std::map<std::uintptr_t, bool> present;
        std::vector<CutVolume> activeVolumes;
        for (unsigned i = 0; i < count; ++i)
        {
            auto component = components + i * 0x98;
            std::uintptr_t record = 0, mesh = 0, runs = 0;
            unsigned ready = 0, n = 0;
            if (!Read(component + 0x60, record) || !record || !Read(record + 0x18, ready) || !ready ||
                !Read(record + 0x30, mesh) || mesh + 0x40 != view)
                continue;
            if (!Read(component, n) || n > 4096 || !Read(component + 8, runs))
                return;
            for (unsigned j = 0; j < n; ++j)
            {
                const auto run = runs + j * 0xB0;
                std::uintptr_t deferred = 0;
                NativeArrayHeader h{};
                if (!Read(run + 0xA0, deferred) || !Read(run + 0x78, h) || h.count > 4096 || h.count > h.capacity)
                    return;
                if (!h.count)
                    continue;
                if (!deferred)
                {
                    target = run + 0x78;
                    saved = h;
                }
                for (unsigned k = 0; k < h.count; ++k)
                {
                    std::uintptr_t id = 0;
                    if (!Read(h.entries + k * 8, id))
                        return;
                    CutVolume current{};
                    if (!deferred && ReadCutVolume(id, current))
                        activeVolumes.push_back(current);
                    if (auto it = records.find(id); it != records.end())
                    {
                        CutVolume v{};
                        if (ReadCutVolume(id, v) && SamePanel(v, it->second.bounds))
                            present[id] = present[id] || !deferred;
                    }
                }
            }
        }
        if (!target || !WritableSpan(target, sizeof(saved)))
            return;
        entries.resize(saved.count);
        if (!ReadBytes(saved.entries, entries.data(), saved.count * 8))
            return;
        entries.reserve(4096);
        owned.reserve(4096);
        unsigned packCount = 0;
        // Spend the existing batch budget on previously supported geometry first.
        for (unsigned pass = 0; pass < (g_packYaw ? 2u : 1u); ++pass)
            for (auto &[id, r] : records)
            {
                if (pass && r.packs.empty())
                    continue;
                const auto age = GetTickCount64() - r.tick;
                const bool replay = r.consumed || age > 30000;
                if (replay)
                {
                    if (age > 120000 || !present.contains(id))
                        continue;
                    if (!VerifyPanel(r))
                    {
                        continue;
                    }
                }
                else if (r.view == UINTPTR_MAX || (r.view && r.view != view))
                    continue;
                const auto it = present.find(id);
                if (it == present.end() && r.view != view)
                    continue;
                const bool active = it != present.end() && it->second;
                auto create = [&](const CutVolume &bounds) -> std::uintptr_t {
                    std::uintptr_t add = 0, source = 0;
                    alignas(16) std::array<float, 16> matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
                    Position lo{}, hi{};
                    for (unsigned k = 0; k < 3; ++k)
                    {
                        matrix[12 + k] = std::midpoint(bounds.meshMin[k], bounds.meshMax[k]);
                        lo[k] = bounds.meshMin[k] - matrix[12 + k];
                        hi[k] = bounds.meshMax[k] - matrix[12 + k];
                    }
                    using Make = void *(*)(std::uintptr_t *, const float *, const Position *, const Position *,
                                           std::uint16_t, const std::uintptr_t *);
                    reinterpret_cast<Make>(g_image + kPanelBoxMaker.original)(&add, matrix.data(), &lo, &hi, 0,
                                                                              &source);
                    if (add)
                        owned.push_back(add);
                    CutVolume verified{};
                    return add && ReadCutVolume(add, verified) && SamePanel(verified, bounds) ? add : 0;
                };
                if (!r.packs.empty())
                {
                    if (it == present.end())
                        continue;
                    for (const auto &shape : r.packs)
                    {
                        if (shape.rotated != (pass == 1))
                            continue;
                        if (replay)
                        {
                            std::array<float, 16> m{};
                            if (!shape.hasTransform || !shape.sourceNode || !Read(shape.sourceNode + 0x80, m) ||
                                m != shape.world)
                            {
                                continue;
                            }
                        }
                        const auto floor = PackFloor(view, shape);
                        const auto parts =
                            floor ? PackGeometry::Parts(shape, *floor) : std::vector<PackGeometry::Box>{};
                        if (parts.empty() || packCount + parts.size() > 192 ||
                            entries.size() + parts.size() > 4096)
                        {
                            continue;
                        }
                        std::vector<std::uintptr_t> pending;
                        for (const auto &part : parts)
                        {
                            CutVolume v{};
                            v.meshMin = part.lo;
                            v.meshMax = part.hi;
                            auto box = create(v);
                            if (!box)
                                break;
                            pending.push_back(box);
                        }
                        if (pending.size() != parts.size())
                            continue;
                        for (std::size_t j = 0; j < parts.size(); ++j)
                        {
                            const auto box = pending[j];
                            CutVolume piece{};
                            piece.meshMin = parts[j].lo;
                            piece.meshMax = parts[j].hi;
                            if (replay && std::ranges::any_of(activeVolumes,
                                                              [&](const auto &v) { return SamePanel(v, piece); }))
                                continue;
                            entries.push_back(box);
                            ++packCount;
                        }
                    }
                    continue;
                }
                if (entries.size() + unsigned(!active) + unsigned(r.split) > 4096)
                    continue;
                const auto add = active ? id : it != present.end() ? id : create(r.bounds);
                bool needsOther = r.split;
                if (replay &&
                    std::ranges::any_of(activeVolumes, [&](const auto &v) { return SamePanel(v, r.second); }))
                    needsOther = false;
                const auto other = needsOther ? create(r.second) : 0;
                if (!add || (needsOther && !other))
                    continue;
                if (!active)
                    entries.push_back(add);
                if (other)
                {
                    entries.push_back(other);
                }
            }
        // A view address can be reused on re-entry. Consume only this batch's bindings.
        {
            const std::lock_guard lock(g_panelMutex);
            for (const auto &[id, r] : records)
                if (r.view == view || present.contains(id))
                {
                    auto it = g_panels.find(id);
                    if (it != g_panels.end() && it->second.tick == r.tick && it->second.ref == r.ref)
                    {
                        if (r.split || !r.packs.empty())
                        {
                            it->second.consumed = true;
                            it->second.view = 0;
                            it->second.sibling = 0;
                        }
                        else
                            g_panels.erase(it);
                    }
                }
        }
        NativeArrayHeader now{};
        if (entries.size() == saved.count || !Read(target, now) || std::memcmp(&now, &saved, sizeof(now)))
            return;
        const auto size = static_cast<unsigned>(entries.size());
        const NativeArrayHeader updated{size, size, reinterpret_cast<std::uintptr_t>(entries.data())};
        list = target;
        std::memcpy(reinterpret_cast<void *>(list), &updated, sizeof(updated));
    }
};
void HookFinalize(void *context)
{
    FinalizeState pass;
    pass.batch = std::exchange(g_weldedBatch, WeldedBatch{});
    const bool embedded = pass.batch.context == context && !pass.batch.views.empty();
    pass.repairEnabled = g_repairReciprocalLinks && embedded;
    pass.heightEnabled = g_filterCutHeight && embedded;
    const auto previous = std::exchange(g_finalize, &pass);
    {
        PanelBatch panels;
        if (embedded && g_finalizePanels)
            try
            {
                panels.prepare(context, pass.batch);
            }
            catch (...)
            {
            }
        reinterpret_cast<BuildFn>(g_image + kFinalize.original)(context);
    }
    g_finalize = previous;
    if (pass.repairEnabled)
    {
        for (const auto &[key, repair] : pass.repairs)
        {
            (void)RestoreLink(context, repair);
        }
    }
}
std::uint8_t HookFinalCut(void *result, void *view, std::uint32_t mode, const void *cutEntry, const void *options,
                          bool update, void *firstCallback, void *secondCallback)
{
    const auto original = reinterpret_cast<FinalCutFn>(g_image + kFinalCut.original);
    auto *pass = g_finalize;
    if (!pass)
    {
        return original(result, view, mode, cutEntry, options, update, firstCallback, secondCallback);
    }
    const auto viewAddress = reinterpret_cast<std::uintptr_t>(view);
    const bool embedded = std::ranges::find(pass->batch.views, viewAddress) != pass->batch.views.end();
    const bool repair = pass->repairEnabled && embedded;
    const bool height = pass->heightEnabled && embedded;

    if (!repair && !height)
        return original(result, view, mode, cutEntry, options, update, firstCallback, secondCallback);
    FinalCutState cut{++g_cutSerial, viewAddress, repair ? pass : nullptr, {}};
    cut.heightPass = height ? pass : nullptr;
    auto *previous = std::exchange(g_finalCut, &cut);
    const auto status = original(result, view, mode, cutEntry, options, update, firstCallback, secondCallback);
    g_finalCut = previous;
    if (repair && status != 1)
    {
        // If a cut failed, its observations cannot authorize any repair.
        std::erase_if(pass->repairs, [&](const auto &item) { return item.second.cut == cut.serial; });
    }
    return status;
}
bool ReadClearSource(std::uintptr_t frame, std::uint16_t &index, std::size_t &side) noexcept
{
    std::uintptr_t savedRbx = 0;
    std::uint64_t sideOffset = 0;
    if (!Read(frame + 0x88, savedRbx) || !Read(frame + 0x80 + 0xA0, sideOffset) || sideOffset < 6 ||
        sideOffset > 10 || (sideOffset & 1))
    {
        return false;
    }
    index = static_cast<std::uint16_t>(savedRbx);
    side = (sideOffset - 6) / 2;
    return true;
}
void TrackCutWrite(FinalCutState &cut, std::uintptr_t address, std::uint32_t value, std::uint32_t before,
                   std::uintptr_t frame, std::uintptr_t caller)
{
    const bool transfer = caller == kTransferNeighbor1.call || caller == kTransferNeighbor2.call;
    auto &repairs = cut.pass->repairs;
    if (!transfer && repairs.empty() && cut.transfers.empty())
    {
        return;
    }
    std::uintptr_t triangles = 0;
    std::uint32_t count = 0;
    std::size_t index = 0, side = 0;
    if (!Read(cut.view + 0x20, count) || !Read(cut.view + 0x28, triangles) ||
        !DecodeNeighbor(address, triangles, count, index, side))
    {
        return;
    }
    const auto slot = index * 3 + side;
    const auto key = std::pair{cut.view, slot};
    repairs.erase(key);
    // Any intervening write supersedes this edge's transfer.
    const auto moved = cut.transfers.extract(slot);
    Triangle dest{};
    if (before == value || !Read(triangles + index * sizeof(Triangle), dest) || dest.neighbors[side] != value ||
        !InternalSide(dest, side))
    {
        return;
    }
    const auto edge = Pin(cut.view, index, side, dest);
    if (transfer && before != kNoNeighbor && value < count && value < kNoNeighbor && value != index)
    {
        cut.transfers.emplace(slot, Transfer{edge, static_cast<std::uint16_t>(value)});
        return;
    }
    if (caller != kClearCoveredNeighbor.call || value != kNoNeighbor || moved.empty() ||
        moved.mapped().replacement != before || moved.mapped().edge != edge)
    {
        return;
    }
    std::uint16_t sourceIndex = 0;
    std::size_t sourceSide = 0;
    Triangle source{};
    if (!ReadClearSource(frame, sourceIndex, sourceSide) || sourceIndex != before || sourceIndex >= count ||
        !Read(triangles + sourceIndex * sizeof(Triangle), source) || !InternalSide(source, sourceSide) ||
        source.neighbors[sourceSide] != index)
    {
        return;
    }
    const auto replacement = Pin(cut.view, sourceIndex, sourceSide, source);
    if (IsReverseEdge(edge, replacement))
    {
        repairs.emplace(key, Repair{cut.serial, edge, replacement, dest.vertices, source.vertices});
    }
}
std::uint32_t ProcessNeighborWrite(std::uintptr_t address, std::uint32_t value, std::uint32_t before,
                                   std::uintptr_t frame) noexcept
{
    auto *cut = g_finalCut;
    if (!cut)
    {
        return value;
    }
    const bool repair = cut->pass && cut->pass->repairEnabled;
    std::uintptr_t returnAddress = 0;
    Read(frame + 0x78, returnAddress);
    const auto returnRva = returnAddress >= g_image + 5 ? returnAddress - g_image : 0;
    auto caller = returnRva ? returnRva - 5 : 0;
    if (repair)
    {
        try
        {
            TrackCutWrite(*cut, address, value, before, frame, caller);
        }
        catch (...)
        {
            cut->pass->repairEnabled = false;
        }
    }
    return value;
}
bool WriteDisplacement(std::uint8_t *field, std::uintptr_t next, std::uintptr_t destination) noexcept
{
    const auto displacement = static_cast<std::int64_t>(destination) - static_cast<std::int64_t>(next);
    if (displacement < (std::numeric_limits<std::int32_t>::min)() ||
        displacement > (std::numeric_limits<std::int32_t>::max)())
    {
        return false;
    }
    const auto relative = static_cast<std::int32_t>(displacement);
    std::memcpy(field, &relative, sizeof(relative));
    return true;
}
bool InstallNeighborWriteHook(REL::Trampoline &trampoline)
{
    constexpr auto resume = kNeighborWrite + kOriginalNeighborWrites.size();
    if (!Matches(kFinalCut) || !Matches(kNeighborSetter, kNeighborSetterFrame) ||
        !Matches(kNeighborWrite - kBeforeNeighborWrites.size(), kBeforeNeighborWrites) ||
        !Matches(kNeighborWrite, kOriginalNeighborWrites) || !Matches(resume, kAfterNeighborWrites) ||
        trampoline.free_size() < 64 + 14)
    {
        return false;
    }
    // The original function has an aligned stack and outgoing shadow
    // space here. Its unconditional epilogue does not read scratch registers.
    constexpr std::array<std::uint8_t, 9> captureAddressAndOld{
        0x49, 0x8D, 0x4C, 0x7F, 0x06, // lea rcx, [r15+rdi*2+6]
        0x44, 0x0F, 0xB7, 0x01        // movzx r8d, word ptr [rcx]
    };
    constexpr std::array<std::uint8_t, 16> invokeAndResume{
        0x8B, 0xD0,                // mov edx, eax
        0x4C, 0x8B, 0xCC,          // mov r9, rsp (the setter's frame)
        0xFF, 0x15, 0x05, 0, 0, 0, // call observer address after the jump
        0xE9, 0,    0,    0, 0     // jmp to the original epilogue jump
    };
    constexpr auto addressOffset =
        captureAddressAndOld.size() + kOriginalNeighborWrites.size() + invokeAndResume.size();
    std::array<std::uint8_t, addressOffset + sizeof(std::uintptr_t)> relay{};
    auto out = std::copy(captureAddressAndOld.begin(), captureAddressAndOld.end(), relay.begin());
    out = std::copy(kOriginalNeighborWrites.begin(), kOriginalNeighborWrites.end(), out);
    std::copy(invokeAndResume.begin(), invokeAndResume.end(), out);
    const auto observer = reinterpret_cast<std::uintptr_t>(&ProcessNeighborWrite);
    std::memcpy(relay.data() + addressOffset, &observer, sizeof(observer));
    const auto site = g_image + kNeighborWrite;
    const auto stub = reinterpret_cast<std::uintptr_t>(trampoline.allocate(relay.size()));
    std::array<std::uint8_t, kOriginalNeighborWrites.size()> entry{};
    entry.fill(0x90);
    entry[0] = 0xE9;
    if (!WriteDisplacement(entry.data() + 1, site + 5, stub) ||
        !WriteDisplacement(relay.data() + addressOffset - 4, stub + addressOffset, g_image + resume))
    {
        return false;
    }
    std::memcpy(reinterpret_cast<void *>(stub), relay.data(), relay.size());
    if (!FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void *>(stub), relay.size()))
    {
        return false;
    }
    REL::WriteSafe(site, entry.data(), entry.size());
    if (!Matches(kNeighborWrite, entry))
    {
        return false;
    }
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<const void *>(site), entry.size());
    trampoline.write_call<5>(g_image + kFinalCut.call, HookFinalCut);
    return true;
}

} // namespace
namespace ShipMesh
{
void Install(std::uintptr_t image, REL::Trampoline &trampoline)
{
    g_maxSeamOverlapMeters = .05;
    g_image = image;
    if (trampoline.free_size() < 512 || !Matches(kComponents) || !Matches(kFinalize))
        return;
    std::uintptr_t growAdapter = 0;
    g_weldSeamEdges = Matches(kNativeTriangleAppend) && Matches(0x26EF2F2, kTriangleAllocatorReference) &&
                      Matches(0x2C5BD0, kTriangleArrayGrowAdapter) &&
                      Matches(kGrowTriangleArray + 0x13, kTriangleArrayGrowLayout) &&
                      Read(g_image + kTriangleArrayAllocator + sizeof(std::uintptr_t), growAdapter) &&
                      growAdapter == g_image + 0x2C5BD0;
    trampoline.write_call<5>(g_image + kComponents.call, HookComponents);
    trampoline.write_call<5>(g_image + kFinalize.call, HookFinalize);
    g_enableNeighborWrites = InstallNeighborWriteHook(trampoline);
    g_enableCoveredContext = g_enableNeighborWrites && Matches(kClearCoveredNeighbor) &&
                             Matches(0x26F0BEB, kPlaneToleranceLoad) && Matches(0x26F0C4C, kPlaneFrameLoad) &&
                             Matches(0x26F0DCC, kSourceSideSave);
    g_enableObstacleSource =
        g_enableNeighborWrites && trampoline.free_size() >= 2 * 14 && Matches(kObstacleSource);
    if (g_enableObstacleSource)
    {
        trampoline.write_call<5>(g_image + kObstacleSource.call, HookObstacleSource);
    }
    g_enableObstacleBuilder =
        g_enableObstacleSource && trampoline.free_size() >= 8 * 14 &&
        std::ranges::all_of(kObstacleRequests, [](const auto &site) { return Matches(site); }) &&
        Matches(kObstacleEligibility) && Matches(kObstacleCellGate) && Matches(kObstacleObjectGate);
    if (g_enableObstacleBuilder)
    {
        trampoline.write_call<5>(g_image + 0x694BCE, HookObstacleRequest);
        trampoline.write_call<5>(g_image + 0x694C27, HookObstacleRequest);
        trampoline.write_call<5>(g_image + 0x91E252, HookObstacleRequest);
        trampoline.write_call<5>(g_image + 0x92AA69, HookObstacleRequest);
        trampoline.write_call<5>(g_image + 0xA2BC2F, HookObstacleRequest);
        trampoline.write_call<5>(g_image + kObstacleEligibility.call, HookObstacleEligibility);
        trampoline.write_call<5>(g_image + kObstacleCellGate.call, HookObstacleCellGate);
        trampoline.write_call<5>(g_image + kObstacleObjectGate.call, HookObstacleObjectGate);
    }
    const bool collectorReady =
        g_enableObstacleBuilder && trampoline.free_size() >= 2 * 14 && Matches(kCollisionCollector) &&
        Matches(kCollisionCollectorChild) &&
        Matches(kCollisionPredicate, std::array<std::uint8_t, 14>{0x48, 0x83, 0xEC, 0x28, 0x48, 0x8D, 0x54, 0x24,
                                                                  0x38, 0xE8, 0x42, 0xDE, 0x50, 0x01});

    g_includeStaticPanels = collectorReady && Matches(kPanelBoxMaker);
    g_panelBoxes = g_finalizePanels = g_splitPanels = g_packGeometry = g_packYaw = g_includeStaticPanels;
    if (collectorReady)
    {
        trampoline.write_call<5>(g_image + kCollisionCollector.call, HookCollisionCollection);
        trampoline.write_call<5>(g_image + kCollisionCollectorChild.call, HookCollisionCollection);
    }
    g_repairReciprocalLinks = g_enableCoveredContext && Matches(kTransferNeighbor1) && Matches(kTransferNeighbor2);
    float upperAllowance = 0;
    const bool verifiedCandidates =
        trampoline.free_size() >= 14 && Matches(kCutCandidates) &&
        Matches(kCutCandidates.call - kCutCandidateArguments.size(), kCutCandidateArguments);
    g_filterCutHeight =
        g_enableNeighborWrites && verifiedCandidates && Matches(0x26B8818, kUpperCandidateAllowanceLoad) &&
        Read(g_image + kUpperCandidateAllowance, upperAllowance) && std::abs(upperAllowance - 0.2286F) < 1e-6F;
    if (g_filterCutHeight)
    {
        g_cutTopAllowance = upperAllowance;
    }

    if (g_filterCutHeight || (g_finalizePanels && verifiedCandidates))
    {
        trampoline.write_call<5>(g_image + kCutCandidates.call, HookCutCandidates);
    }
}
} // namespace ShipMesh
