#include "runtime/addresses.h"
namespace ShipPhysics
{
using BuildContext::ErrorScope;
using PhysicalSupport::enabled;

/** @brief Coordinates used by the ship physics queries. */
using P = FloorOverlap::P;

/**
 * @brief Read a typed field at a byte offset.
 *
 * @param p Base address of the object.
 * @param offset Field offset in bytes.
 */
template <class T> T field(uintptr_t p, size_t offset = 0)
{
    T v{};
    return p > 65535 && p < 0x7ffffffff000ULL && Read(p + offset, v) ? v : T{};
}

/**
 * @brief Read an address from a native object.
 *
 * @param p Base address of the object.
 * @param off Pointer offset in bytes.
 */
uintptr_t ptr(uintptr_t p, size_t off = 0)
{
    return field<uintptr_t>(p, off);
}

/**
 * @brief Extract the identity tag used by the world query.
 *
 * @param p Native object whose type is queried.
 */
uintptr_t tag(uintptr_t p)
{
    auto v = ptr(p);
    return v > g_image && v - g_image < 0x6000000 ? v - g_image : 0;
}

/** @brief Opening that needs physical support evidence. */
struct Target
{
    P origin{};
    float half{};
    uint64_t serial{};
};

/** @brief Geometry and candidate openings scoped to one assembly pass. */
struct Batch
{
    uintptr_t physicsActor{}, physicsCell{}, physicsWorld{}, bodyInterface{}, bodyTable{};
    unsigned bodyCount{};
    std::map<uintptr_t, Geometry::BodyIdentity> cutBodies;
    std::shared_ptr<Geometry::Scene> scene;
    std::vector<Geometry::SurfaceProof> approved;
    uint64_t pass{}, time{}, next{};
    unsigned scans{};
    std::vector<Target> points;
};
thread_local Batch *active = nullptr;

/**
 * @brief Collect possible floor openings from the mesh under construction.
 *
 * @param[in,out] batch Batch receiving candidate openings.
 * @param ctx Native mesh assembly context.
 * @param mesh Navigation mesh address.
 */
void holes(Batch &batch, void *ctx, uintptr_t mesh)
{
    MeshArrays a{}, b{};
    if (!ReadArrays(mesh, false, a) || a.vertexCount > 65535 || a.triangleCount > 65535)
        return;
    std::vector<Vertex> v(a.vertexCount);
    std::vector<Triangle> f(a.triangleCount);
    if (!ReadBytes(a.vertices, v.data(), v.size() * sizeof(Vertex)) ||
        !ReadBytes(a.triangles, f.data(), f.size() * sizeof(Triangle)) || !ReadArrays(mesh, false, b) || a != b)
        return;
    auto list = FloorOpenings::find(v, f);
    std::vector<FloorOpenings::Box> boxes;
    std::vector<uintptr_t> ids;
    bool ok = ObstacleBoxes(ctx, mesh, boxes, &ids);
    if (Geometry::enabled)
    {
        batch.scene = std::make_shared<Geometry::Scene>();
        auto &scene = *batch.scene;
        scene.verts = v;
        scene.faces = f;
        if (ok)
            for (size_t i = 0; i < boxes.size(); i++)
            {
                if (boxes[i].upright)
                    continue;
                P x{}, y{};
                if (!Read(ids[i] + 0x90, x) || !Read(ids[i] + 0xa0, y))
                    continue;
                if (std::abs(FloorOverlap::dot(x, x) - 1) < .002 && std::abs(FloorOverlap::dot(y, y) - 1) < .002 &&
                    std::abs(FloorOverlap::cross(x, y)[2]) <= .10)
                    scene.cuts.push_back({boxes[i].origin, x, y, ids[i]});
            }
    }
#ifdef CREW_PROBE
    ReleaseProbe::note("GLASS_SCAN mesh=%llX holes=%zu boxes=%zu readable=%d repair=%d early=%d", mesh,
                       list.size(), boxes.size(), int(ok), int(Geometry::repairSurfaces),
                       int(Geometry::repairBeforeComponents));
#endif
    for (auto &h : list)
    {
        if (batch.points.size() >= 24)
            break;
        auto p = h.center;
        batch.points.push_back({p, h.half, 0});
    }
}

/** @brief View of a physics body used by the query. */
struct Body
{
    HavokTransform::Matrix matrix{};
    unsigned id{}, flags{};
    uintptr_t shape{}, object{};
};

/**
 * @brief Copy a typed value from packed bytes without alignment assumptions.
 *
 * @param p First byte of the packed value.
 */
template <class T> T copy(const unsigned char *p)
{
    T value{};
    std::memcpy(&value, p, sizeof(value));
    return value;
}
#include "physics/geometry-query.inl"
/**
 * @brief Gather live collision data for the requested assembly stage.
 *
 * @param[in,out] batch Batch receiving live collision data.
 * @param actor Actor reference used to resolve the world.
 * @param stage Assembly stage requesting geometry.
 */
void world(Batch &batch, uintptr_t actor, const char *stage)
{
    auto cell = ptr(actor, 0xb0);
    auto ctrl = ptr(ptr(ptr(actor, 0x228), 8), 0x458);
    auto rigid = tag(ctrl) == AL::at<471551> ? ptr(ctrl, 0x4e8) : 0;
    auto world = ptr(ptr(rigid, 0xb0), 0x9b0);
    if (Geometry::enabled)
    {
        auto part = tag(ctrl) == AL::at<471419> ? ptr(ptr(ctrl, 0x4d0), 0x40) : 0;
        if ((tag(part) == AL::at<299530> || tag(part) == AL::at<471048>) && part > 0x20)
            world = ptr(part - 0x20, 0x9b0);
        auto byCell = lookupPhysicsWorld(cell);
#ifdef CREW_PROBE
        if (!batch.points.empty())
            ReleaseProbe::note("GLASS_WORLD cell=%llX actorWorld=%llX cellWorld=%llX", cell, world, byCell);
#endif
        if (byCell && tag(world) == AL::at<471072> && byCell != world)
            return;
        if (byCell)
            world = byCell;
    }
    auto phys = tag(world) == AL::at<471072> ? ptr(world, 0x50) : 0;
    auto iface = phys ? phys + 0x20 : 0;
    auto vt = tag(iface);
    auto table = ptr(iface, 0x18);
    auto count = field<unsigned>(iface, 0x20);
    bool known = (vt == AL::at<299530> || vt == AL::at<471048>) && table && count && count <= 131072;
#ifdef CREW_PROBE
    if (!batch.points.empty())
        ReleaseProbe::note("GLASS_TABLE known=%d count=%u world=%llX", int(known), count, world);
#endif
    if (!known || (batch.points.empty() && (!batch.scene || batch.scene->cuts.empty())))
        return;
    std::vector<unsigned char> bytes(size_t(count) * 0xb0);
    if (!ReadBytes(table, bytes.data(), bytes.size()) || ptr(iface, 0x18) != table ||
        field<unsigned>(iface, 0x20) != count || ptr(actor, 0xb0) != cell || ptr(world, 0x50) != phys)
    {
        return;
    }
    if (Geometry::enabled)
    {
        bool permit = (Geometry::repairSurfaces || Geometry::filterByShape) &&
                      std::string_view(stage) == "before" && cell && field<unsigned>(cell, 0x28) >> 24 == 0xff &&
                      lookupPhysicsWorld(cell) == world && ptr(actor, 0xb0) == cell;
        if (permit)
        {
            batch.physicsActor = actor;
            batch.physicsCell = cell;
            batch.physicsWorld = world;
            batch.bodyInterface = iface;
            batch.bodyTable = table;
            batch.bodyCount = count;
        }
#ifdef CREW_PROBE
        if (!batch.points.empty())
            ReleaseProbe::note("GLASS_QUERY permit=%d openings=%zu", int(permit), batch.points.size());
#endif
        query61(batch, iface, table, count, bytes, permit);
    }
}

/**
 * @brief Start a physics batch for a mesh build.
 *
 * @param[in,out] batch Batch to initialize.
 * @param ctx Native mesh assembly context.
 * @param mesh Navigation mesh address.
 * @param pass Assembly pass identifier.
 */
void begin(Batch &batch, void *ctx, uintptr_t mesh, uint64_t pass) noexcept
{
    ErrorScope save;
    try
    {
        batch.pass = pass;
        holes(batch, ctx, mesh);
        world(batch, PhysicalSupport::player(), "before");
    }
    catch (...)
    {
    }
}

/**
 * @brief End the batch and release its active binding.
 *
 * @param[in,out] batch Batch whose active binding ends here.
 */
void end(Batch &batch) noexcept
{
    ErrorScope save;
    try
    {
        batch.cutBodies.clear();
        batch.physicsActor = batch.physicsCell = batch.physicsWorld = batch.bodyInterface = batch.bodyTable = 0;
    }
    catch (...)
    {
    }
}
} // namespace ShipPhysics
