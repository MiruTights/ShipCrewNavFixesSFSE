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
// Only exchange a newly created, exclusively owned native array element.
// Never overwrite a shared obstacle or the authored geometry in list 1.
/**
 * @brief Convert a verified obstacle into a panel cut.
 *
 * @param obstacle Source reference and decoded panel geometry.
 * @param list Native obstacle list.
 * @param[out] old Original obstacle address.
 * @param[out] box Replacement box address.
 * @param[out] v First solid cut volume.
 * @param[out] second Second solid cut volume.
 */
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

    /** @brief Native box construction routine. */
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

/**
 * @brief Adapt eligible obstacle sources before passing them to the builder.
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
#ifdef CREW_PROBE
            const char *reason =
#endif
                ConvertPanel(*g_obstacle, output + lists[0], old, box, v, second);
#ifdef CREW_PROBE
            ReleaseProbe::note("PANEL ref=%08X box=%llX result=%s first=%.3f,%.3f,%.3f:%.3f,%.3f,%.3f "
                               "second=%.3f,%.3f,%.3f:%.3f,%.3f,%.3f",
                               g_obstacle->reference.id, box, reason, v.meshMin[0], v.meshMin[1], v.meshMin[2],
                               v.meshMax[0], v.meshMax[1], v.meshMax[2], second.meshMin[0], second.meshMin[1],
                               second.meshMin[2], second.meshMax[0], second.meshMax[1], second.meshMax[2]);
#endif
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
    if (created)
        BuildOwner::remember(ref, output, before);
    return created;
}
