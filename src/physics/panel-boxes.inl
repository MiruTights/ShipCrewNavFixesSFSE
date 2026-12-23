// Transform supported collision shapes into individual boxes so doorways between parts stay open.
/**
 * @brief Check obstacle bounds against its placement.
 *
 * @param t Reference and placement of the observed object.
 * @param v Candidate cut volume.
 */
bool PanelBounds(const ObstacleContext &t, const CutVolume &v) noexcept
{
    const auto &r = t.reference;
    if (t.panelsAdded != 1 || t.bodiesAccepted || t.bodiesRejected != 1 ||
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

/**
 * @brief Release a native panel object.
 *
 * @param object Native panel object to release.
 */
void ReleasePanel(std::uintptr_t object) noexcept
{
    std::uintptr_t vt = 0, destroy = 0;
    if (object && Read(object, vt) && vt == g_image + kObstacleVtable &&
        Read(vt + AL::abi.VtableSlotObstacleVtableDestroy, destroy) && destroy &&
        InterlockedDecrement(reinterpret_cast<volatile LONG *>(object + 8)) == 0)
        reinterpret_cast<void (*)(void *)>(destroy)(reinterpret_cast<void *>(object));
}
/**
 * @brief Derive both wall parts from the rejected collision mesh without editing the native run.
 * @param t Completed reference request including its measured profile and live transform.
 */
void StageWall(const ObstacleContext &t) noexcept
{
    BuildContext::ErrorScope save;
    const auto &r = t.reference;
    if (!g_finalizePanels || !t.hasProfile || !t.panelNode || !r.address)
        return;
    try
    {
        PanelRecord record{};
        record.source = r;
        record.ref = r.id;
        record.box = r.address;
        record.node = t.panelNode;
        record.transform = t.panelTransform;
        record.tick = GetTickCount64();
        record.split = true;
        auto &v = record.bounds;
        v.meshMin.fill(std::numeric_limits<float>::max());
        v.meshMax.fill(std::numeric_limits<float>::lowest());
        for (unsigned corner = 0; corner < 8; ++corner)
        {
            Position local{};
            for (unsigned k = 0; k < 3; ++k)
                local[k] = (corner & (1u << k)) ? t.panelMax[k] : t.panelMin[k];
            const auto pt = PackGeometry::YawPoint(t.panelTransform, local);
            for (unsigned k = 0; k < 3; ++k)
            {
                if (!std::isfinite(pt[k]))
                    return;
                v.meshMin[k] = std::min(v.meshMin[k], pt[k]);
                v.meshMax[k] = std::max(v.meshMax[k], pt[k]);
            }
        }
        const bool valid =
            PanelBounds(t, v) && PanelParts::Split(t.runtimeProfile, t.panelYaw, r.position, v, record.second);
#ifdef CREW_PROBE
        ReleaseProbe::note("PANEL ref=%08X cell=%08X deferred=1 valid=%d nativeWrite=0", r.id, r.cellId,
                           int(valid));
#endif
        if (valid)
            StagePanel(std::move(record));
    }
    catch (...)
    {
    }
}

/**
 * @brief Observe native output and stage PackIn geometry without changing the engine lists.
 *
 * @param reference Object reference supplying the obstacle.
 * @param transform Native placement transform.
 * @param type Native obstacle type.
 * @param mode Source processing mode.
 * @param flags Engine selection flags.
 * @param options Additional source options.
 * @param volumes Native destination for the resulting cut volumes.
 */
bool HookObstacleSource(void *reference, const void *transform, std::uint8_t type, std::uint8_t mode,
                        std::uint8_t flags, void *options, void *volumes)
{
    const auto ref = reinterpret_cast<std::uintptr_t>(reference);
    const auto output = reinterpret_cast<std::uintptr_t>(volumes);
    const std::array lists{AL::abi.OffsetRunPrimary, AL::abi.OffsetRunSecondary};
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
                    StagePanel(std::move(record));
                }
            }
            catch (...)
            {
            }
        }
    }
    if (created)
        BuildOwner::remember(ref, output, before);
    return created;
}
