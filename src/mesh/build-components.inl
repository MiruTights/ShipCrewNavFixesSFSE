// The engine labels connected components here. Repair supported openings before that step when the physics
// evidence is ready.
namespace ShipPhysics
{
bool verifySurfaceSupport(const Geometry::SurfaceProof &);
}
void WeldCombinedMesh(std::uintptr_t mesh, void *context, bool finalPass,
                      const std::vector<Geometry::SurfaceProof> *proofs = nullptr);
struct EarlyRepair
{
    void *context{};
    uintptr_t mesh{};
    std::vector<Geometry::SurfaceProof> proofs;
};
thread_local EarlyRepair earlyRepair;
void RepairBeforeComponents(void *, uintptr_t) noexcept;
void HookComponents(void *context, void *meshSlot, void *output)
{
    std::uintptr_t mesh = 0;
    const bool hasMesh = Read(reinterpret_cast<std::uintptr_t>(meshSlot), mesh) && mesh;
    if (g_weldSeamEdges && hasMesh)
    {
        try
        {
            WeldCombinedMesh(mesh, context, false);
        }
        catch (...)
        {
        }
    }
    earlyRepair = {};
    if (hasMesh && g_weldSeamEdges && Geometry::repairBeforeComponents)
        RepairBeforeComponents(context, mesh);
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
