// Observe writes during the current cut. A later repair must recheck the final mesh because triangle
// indices can change.
/**
 * @brief Recover the source face and side of a native neighbor clear.
 *
 * @param frame Native stack frame at the intercepted store.
 * @param[out] index Source triangle index.
 * @param[out] side Source side index.
 */
bool ReadClearSource(std::uintptr_t frame, std::uint16_t &index, std::size_t &side) noexcept
{
    std::uintptr_t savedRbx = 0;
    std::uint64_t sideOffset = 0;
    if (!Read(frame + AL::abi.OffsetNeighborFrameSavedRegister, savedRbx) ||
        !Read(frame + AL::abi.OffsetNeighborFrameSide, sideOffset) || sideOffset < 6 || sideOffset > 10 ||
        (sideOffset & 1))
    {
        return false;
    }
    index = static_cast<std::uint16_t>(savedRbx);
    side = (sideOffset - 6) / 2;
    return true;
}

/**
 * @brief Record replacement links and detect subsequent clearing writes.
 *
 * @param[in,out] cut Current cut's neighbor write history.
 * @param address Address of the neighbor slot.
 * @param value New neighbor index.
 * @param before Index previously in the slot.
 * @param frame Native stack frame.
 * @param caller Address identifying the calling branch.
 */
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
    if (!Read(cut.view + AL::abi.OffsetViewFaceCount, count) ||
        !Read(cut.view + AL::abi.OffsetViewFaces, triangles) ||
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

/**
 * @brief Classify a neighbor store and dispatch eligible reciprocal repairs.
 *
 * @param address Address of the intercepted neighbor slot.
 * @param value Incoming neighbor index.
 * @param before Previous neighbor index.
 * @param frame Native stack frame for source identification.
 */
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
    Read(frame + AL::abi.OffsetNeighborFrameReturn, returnAddress);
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
