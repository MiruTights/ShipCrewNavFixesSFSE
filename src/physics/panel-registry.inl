// Remember panel bounds and match them to cut entries before using them in another stage.
bool g_finalizePanels = false, g_splitPanels = false, g_packGeometry = false, g_packYaw = false;

/** @brief Identity and geometry retained for a registered panel. */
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

/**
 * @brief Check whether a reference still describes the recorded panel.
 *
 * @param a First cut volume.
 * @param b Second cut volume.
 */
bool SamePanel(const CutVolume &a, const CutVolume &b) noexcept
{
    for (unsigned i = 0; i < 3; ++i)
        if (!(std::abs(a.meshMin[i] - b.meshMin[i]) < .001f && std::abs(a.meshMax[i] - b.meshMax[i]) < .001f))
            return false;
    return true;
}

/**
 * @brief Store a panel for use during candidate selection.
 *
 * @param box Address of the primary box.
 * @param ref Reference form ID.
 * @param v Primary cut volume.
 * @param list Native list owning the cut.
 * @param second Companion cut volume.
 */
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
/**
 * @brief Validate the recorded panel against the live obstacle.
 *
 * @param r Panel record to compare with native storage.
 */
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

/**
 * @brief Associate a native cut with a verified panel.
 *
 * @param view Mesh view receiving the cut.
 * @param entry Cut entry to associate with a panel.
 */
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

/**
 * @brief Select cut candidates with the current panel geometry bound.
 *
 * @param view Mesh view receiving the cut.
 * @param cutEntry Native obstacle entry.
 * @param padding Extra clearance around the cut.
 * @param[in,out] candidates Candidate triangles supplied to the native selector.
 */
void HookCutCandidates(void *view, const void *cutEntry, const Position *padding, NativeArrayHeader *candidates)
{
    reinterpret_cast<CutCandidatesFn>(g_image + kCutCandidates.original)(view, cutEntry, padding, candidates);
    auto *cut = g_finalCut;
    if (g_finalizePanels && !cut && (!g_finalize || g_finalize->batch.authorized))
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
