#include "runtime/addresses.h"
namespace ShipPhysics
{
using BuildContext::ErrorScope;
using PhysicalSupport::enabled;
using P = FloorOverlap::P;
template <class T> T field(uintptr_t p, size_t offset = 0)
{
    T v{};
    return p > 65535 && p < 0x7ffffffff000ULL && Read(p + offset, v) ? v : T{};
}
uintptr_t ptr(uintptr_t p, size_t off = 0)
{
    return field<uintptr_t>(p, off);
}
uintptr_t tag(uintptr_t p)
{
    auto v = ptr(p);
    return v > g_image && v - g_image < 0x6000000 ? v - g_image : 0;
}
struct Target
{
    P origin{};
    float half{};
    uint64_t serial{};
};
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
    for (auto &h : list)
    {
        if (batch.points.size() >= 24)
            break;
        auto p = h.center;
        batch.points.push_back({p, h.half, 0});
    }
}

struct Body
{
    HavokTransform::Matrix matrix{};
    unsigned id{}, flags{};
    uintptr_t shape{}, object{};
};
template <class T> T copy(const unsigned char *p)
{
    T value{};
    std::memcpy(&value, p, sizeof(value));
    return value;
}
#include "physics/geometry-query.inl"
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
        query61(batch, iface, table, count, bytes, permit);
    }
}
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
