/**
 * @brief Decode the native cut volume.
 *
 * @param obstacle Native cut box address.
 * @param[out] volume Decoded cut bounds and placement.
 */
bool ReadCutVolume(std::uintptr_t obstacle, CutVolume &volume) noexcept
{
    // Read one checked span instead of issuing six separate cross-page queries.
    std::array<std::byte, 0x110 + sizeof(Position)> bytes{};
    if (!Read(obstacle, bytes))
        return false;
    std::uintptr_t vtable{};
    std::memcpy(&vtable, bytes.data(), sizeof(vtable));
    if (vtable != g_image + kObstacleVtable)
        return false;
    auto copy = [&](size_t offset, Position &p) { std::memcpy(&p, bytes.data() + offset, sizeof(p)); };
    copy(0x40, volume.origin);
    copy(0xE0, volume.localMin);
    copy(0xF0, volume.localMax);
    copy(0x100, volume.meshMin);
    copy(0x110, volume.meshMax);
    return true;
}
