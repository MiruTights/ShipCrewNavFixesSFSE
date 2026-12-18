#pragma once
namespace WanderCenter
{
/**
 * @brief Identify packages eligible for ship-specific Wander handling.
 *
 * @param package AI package identifier.
 */
inline bool Supported(unsigned package) noexcept
{
    return package == 0x279291 || package == 0x225B31;
}
} // namespace WanderCenter
