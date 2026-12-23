// Remember panel bounds and match them to cut entries before using them in another stage.
bool g_finalizePanels = false, g_packGeometry = false, g_packYaw = false;

/** @brief Identity and geometry retained for a registered panel. */
struct PanelRecord
{
    ObstacleAdapter::Reference source{};
    bool consumed = false;
    std::uintptr_t box{}, node{};
    std::array<float, 16> transform{};
    unsigned ref{};
    ULONGLONG tick{};
    CutVolume bounds{}, second{};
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
 * @brief Cache geometry only. Native lists are untouched until the verified finalization pass.
 * @param record Wall proposal keyed by reference, or PackIn keyed by its native anchor.
 */
void StagePanel(PanelRecord record)
{
    const std::lock_guard lock(g_panelMutex);
    std::erase_if(g_panels,
                  [&](const auto &item) { return record.tick > item.second.tick + BuildOwner::lifetime; });
    if (g_panels.size() >= 512 && !g_panels.contains(record.box))
    {
        auto stale =
            std::find_if(g_panels.begin(), g_panels.end(), [](const auto &kv) { return kv.second.consumed; });
        if (stale != g_panels.end())
            g_panels.erase(stale);
    }
    if (g_panels.size() < 512 || g_panels.contains(record.box))
        g_panels[record.box] = std::move(record);
}

/** @brief Finish a wall proposal after all bodies have been inspected.
 * @param obstacle Complete source request, including rejected native bodies.
 */
void StageWall(const ObstacleContext &obstacle) noexcept;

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
    if (r.split)
    {
        std::array<float, 16> live{};
        if (!r.node || !Read(r.node + 0x80, live) || live != r.transform)
            return false;
    }
    if (!Read(a.address + AL::abi.OffsetReferencePosition, pos) ||
        !Read(a.address + AL::abi.OffsetReferenceAngles, angles))
        return false;
    for (unsigned i = 0; i < 3; ++i)
        if (!(std::abs(pos[i] - a.position[i]) < .001f && std::abs(angles[i] - a.angles[i]) < .001f))
            return false;
    return true;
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
