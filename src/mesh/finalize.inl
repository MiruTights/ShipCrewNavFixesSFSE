// Run the native finalizer with the temporary cuts, then validate surviving links and record support for
// repaired surfaces.
// Try the same proven support before native component processing. If the build
// job is incomplete, leave the original late pass in place. No manual goal snap.
/**
 * @brief Verify physical support and fill eligible openings before component labeling.
 *
 * @param context Native mesh assembly context.
 * @param mesh Navigation mesh address.
 */
void RepairBeforeComponents(void *context, uintptr_t mesh) noexcept
{
    BuildContext::ErrorScope guard;
    ShipPhysics::Batch sample;
    auto prev = std::exchange(ShipPhysics::active, &sample);
    try
    {
        MeshArrays pre{}, post{};
        bool matched = FindBuildMesh(context, [&](auto m) { return m == mesh; });
        if (matched && ReadArrays(mesh, false, pre))
        {
            ShipPhysics::holes(sample, context, mesh);
            if (!sample.points.empty())
            {
                if (sample.scene)
                    sample.scene->cuts.clear();
                ShipPhysics::world(sample, PhysicalSupport::player(), "before");
                if (!sample.approved.empty())
                {
                    WeldCombinedMesh(mesh, context, true, &sample.approved);
                    if (ReadArrays(mesh, false, post) && post.triangleCount > pre.triangleCount)
                        earlyRepair = {context, mesh, std::move(sample.approved)};
                }
            }
        }
    }
    catch (...)
    {
    }
    ShipPhysics::active = prev;
}

/**
 * @brief Run native finalization and reconcile surviving seams and support data.
 *
 * @param context Native mesh assembly context.
 */
void HookFinalize(void *context)
{
    FinalizeState pass;
    if (PhysicalSupport::enabled)
        pass.buildGeneration = ++BuildContext::generations;
    pass.batch = std::exchange(g_weldedBatch, WeldedBatch{});
    const bool embedded = pass.batch.context == context && !pass.batch.views.empty();
#ifdef CREW_PROBE
    ReleaseProbe::note("FINALIZE pass=%llu ctx=%p captured=%p embedded=%d views=%zu", pass.buildGeneration,
                       context, pass.batch.context, int(embedded), pass.batch.views.size());
#endif
    ShipPhysics::Batch physicsBatch;
    bool collectPhysics = PhysicalSupport::enabled && embedded && pass.batch.views.size() == 1;
    auto previousPhysicsBatch = std::exchange(ShipPhysics::active, collectPhysics ? &physicsBatch : nullptr);
    if (collectPhysics)
        ShipPhysics::begin(physicsBatch, context, pass.batch.views.front() - 0x40, pass.buildGeneration);
    if (collectPhysics && g_weldSeamEdges && Geometry::repairSurfaces && !physicsBatch.approved.empty())
    {
        BuildContext::ErrorScope protectError;
        try
        {
            const auto mesh = pass.batch.views.front() - 0x40;
            MeshArrays prior{};
            const bool known = ReadArrays(mesh, false, prior);
            WeldCombinedMesh(mesh, context, true, &physicsBatch.approved);
            if (known)
            {
                [[maybe_unused]] const auto outcome =
                    SurfaceIndex::extend(mesh, prior.triangleCount, physicsBatch.approved.size());
#ifdef CREW_PROBE
                ReleaseProbe::note("GLASS_INDEX pass=%llu first=%u result=%s", pass.buildGeneration,
                                   prior.triangleCount, outcome);
#endif
            }
        }
        catch (...)
        {
        }
    }
#ifdef CREW_TRACE
    auto traceSnapshot = [&](const char *stage) {
        BuildContext::ErrorScope save;
        if (embedded)
            for (auto tracedView : pass.batch.views)
            {
                MeshArrays a{};
                if (ReadArrays(tracedView - 64, false, a))
                    TraceMesh(stage, tracedView - 64, a.vertices, a.triangles, a.vertexCount, a.triangleCount);
            }
    };
    traceSnapshot("before");
#endif
    pass.repairEnabled = g_repairReciprocalLinks && embedded;
    pass.heightEnabled = g_filterCutHeight && embedded;
    auto probeError = GetLastError();
    SetLastError(probeError);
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
#ifdef CREW_TRACE
    traceSnapshot("native");
#endif
    g_finalize = previous;
    ShipPhysics::active = previousPhysicsBatch;
    auto builtCell = physicsBatch.physicsCell;
    if (collectPhysics)
    {
        std::lock_guard lock(surfaceMutex);
        surfaceCabin = builtCell;
        surfaceProofs.clear();
    }
#ifdef CREW_PROBE
    ReleaseProbe::note("GLASS_FINAL pass=%llu collect=%d cell=%llX early=%zu late=%zu sameContext=%d",
                       pass.buildGeneration, int(collectPhysics), builtCell, earlyRepair.proofs.size(),
                       physicsBatch.approved.size(), int(earlyRepair.context == context));
#endif
    auto approvedSurfaces = std::move(physicsBatch.approved);
    if (collectPhysics && earlyRepair.context == context && earlyRepair.mesh == pass.batch.views.front() - 0x40 &&
        approvedSurfaces.empty())
        approvedSurfaces = std::move(earlyRepair.proofs);
    earlyRepair = {};
    if (collectPhysics)
        ShipPhysics::end(physicsBatch);
    if (pass.repairEnabled)
    {
        for (const auto &[key, repair] : pass.repairs)
        {
            RestoreLinkPreservingError(context, repair);
        }
    }
    if (collectPhysics && !approvedSurfaces.empty())
    {
        BuildContext::ErrorScope protectError;
        try
        {
            MeshArrays a{};
            if (ReadArrays(pass.batch.views.front() - 0x40, false, a) && a.triangleCount <= 65535 &&
                a.vertexCount <= 65535)
            {
                std::vector<Vertex> v(a.vertexCount);
                std::vector<Triangle> f(a.triangleCount);
                if (ReadBytes(a.vertices, v.data(), v.size() * sizeof(Vertex)) &&
                    ReadBytes(a.triangles, f.data(), f.size() * sizeof(Triangle)))
                {
                    for (auto &p : approvedSurfaces)
                    {
                        unsigned live = 0, links = 0;
                        for (unsigned i = 0; i < f.size(); i++)
                        {
                            auto &t = f[i];
                            auto [x, y, z] = t.vertices;
                            if ((t.flags & 0x28) || std::max({x, y, z}) >= v.size() ||
                                !WallFaceHeight(p.center, v[x], v[y], v[z], .04f))
                                continue;
                            ++live;
                            for (auto n : t.neighbors)
                                if (n < f.size() && !(f[n].flags & 0x28) &&
                                    std::ranges::find(f[n].neighbors, i) != f[n].neighbors.end())
                                    ++links;
                        }
#ifdef CREW_PROBE
                        ReleaseProbe::note("GLASS_LINKS pass=%llu body=%08X pos=%.3f,%.3f,%.3f faces=%u links=%u",
                                           pass.buildGeneration, p.body.id, p.center[0], p.center[1], p.center[2],
                                           live, links);
#endif
                        if (builtCell && live == 2 && links == 6)
                        {
                            std::lock_guard lock(surfaceMutex);
                            if (surfaceCabin == builtCell)
                                surfaceProofs.push_back(p);
                        }
                    }
                }
            }
        }
        catch (...)
        {
        }
    }
#ifdef CREW_TRACE
    traceSnapshot("final");
#endif
#ifdef CREW_PROBE
    // Snapshot only after native processing, link repair and verification of floor support.
    {
        BuildContext::ErrorScope preserve;
        static_assert(sizeof(Vertex) == 16 && sizeof(Triangle) == 24);
        ReleaseProbe::note("FINAL pass=%llu ctx=%p repairs=%zu", pass.buildGeneration, context,
                           pass.repairs.size());
        if (embedded)
            for (auto view : pass.batch.views)
            {
                MeshArrays a{};
                if (ReadArrays(view - 0x40, false, a))
                    ReleaseProbe::snapshot(pass.buildGeneration, view - 0x40, a.vertices, a.triangles,
                                           a.vertexCount, a.triangleCount);
                else
                    ReleaseProbe::note("ARRAYS_FAILED view=%llX", view);
            }
        ReleaseProbe::flush(true);
    }
#endif
}

/**
 * @brief Track neighbor changes while the engine applies a cut.
 *
 * @param result Native result buffer passed through to the cut routine.
 * @param view Mesh view affected by the cut.
 * @param mode Native cut mode.
 * @param cutEntry Obstacle entry describing the cut.
 * @param options Native cutting options.
 * @param update Engine update flag.
 * @param firstCallback First callback forwarded to the engine.
 * @param secondCallback Second callback forwarded to the engine.
 */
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
#ifdef CREW_TRACE
    BuildContext::ErrorScope preserveCutError;
    uintptr_t tracedBox{};
    CutVolume tracedVolume{};
    if (embedded && Read(uintptr_t(cutEntry), tracedBox) && ReadCutVolume(tracedBox, tracedVolume))
        TraceObstacle(viewAddress, tracedBox, unsigned(status), &tracedVolume.meshMin[0],
                      &tracedVolume.meshMax[0]);
#endif

    if (repair && status != 1)
    {
        // If a cut failed, its observations cannot authorize any repair.
        std::erase_if(pass->repairs, [&](const auto &item) { return item.second.cut == cut.serial; });
    }
    return status;
}
