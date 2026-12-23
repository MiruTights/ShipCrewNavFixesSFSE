// The engine labels connected components here. Repair supported openings before that step when the physics
// evidence is ready.
namespace ShipPhysics
{
/**
 * @brief Recheck the physical evidence for a proposed floor patch.
 *
 * @par Parameters in declaration order
 * 1. Captured support evidence for the floor opening.
 */
bool verifySurfaceSupport(const Geometry::SurfaceProof &);
}

/**
 * @brief Apply compatible seam repairs to the combined ship mesh.
 *
 * @param mesh Navigation mesh address.
 * @param context Native mesh assembly context.
 * @param finalPass When true, process supported openings without repeating seam subdivision.
 * @param proofs Optional collision evidence for floor openings.
 */
void WeldCombinedMesh(std::uintptr_t mesh, void *context, bool finalPass,
                      const std::vector<Geometry::SurfaceProof> *proofs = nullptr);

#ifdef CREW_PROBE
/** @brief Track early repairs only for the post-finalization link audit. */
struct EarlyRepair
{
    void *context{};
    uintptr_t mesh{};
    std::vector<Geometry::SurfaceProof> proofs;
};
thread_local EarlyRepair earlyRepair;
#endif

/**
 * @brief Insert supported faces before the engine assigns component identifiers.
 *
 * @par Parameters in declaration order
 * 1. Native mesh assembly context.
 * 2. Navigation mesh address.
 */
void RepairBeforeComponents(void *, uintptr_t) noexcept;

/**
 * @brief Prepare floor repairs and seam links before native component labeling.
 *
 * @param context Native mesh assembly context.
 * @param meshSlot Address of the native mesh pointer.
 * @param[out] output Component collection populated by the native builder.
 *
 * @note The native builder must see the new faces before it labels connected regions.
 */
void HookComponents(void *context, void *meshSlot, void *output)
{
    std::uintptr_t mesh = 0;
    const bool hasMesh = Read(reinterpret_cast<std::uintptr_t>(meshSlot), mesh) && mesh;
    auto batch = BuildOwner::classify(context, reinterpret_cast<std::uintptr_t>(meshSlot), mesh);
    if (batch.authorized && g_weldSeamEdges && hasMesh)
    {
        try
        {
            WeldCombinedMesh(mesh, context, false);
        }
        catch (...)
        {
        }
    }
#ifdef CREW_PROBE
    earlyRepair = {};
#endif
    if (hasMesh && g_weldSeamEdges && Geometry::repairBeforeComponents && BuildOwner::physicsMatches(batch))
        RepairBeforeComponents(context, mesh);
    reinterpret_cast<ComponentFn>(g_image + kComponents.original)(context, meshSlot, output);
    try
    {
        CollectComponents(output, batch);
    }
    catch (...)
    {
        batch = {};
    }
#ifdef CREW_PROBE
    ReleaseProbe::note("COMPONENTS ctx=%p mesh=%llX views=%zu previous=%p", context, mesh, batch.views.size(),
                       g_weldedBatch.context);
#endif
    g_weldedBatch = std::move(batch);
}
