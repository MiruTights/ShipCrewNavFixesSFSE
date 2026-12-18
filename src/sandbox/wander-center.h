#pragma once
namespace WanderCenter
{
inline bool Supported(unsigned package) noexcept
{
    return package == 0x279291 || package == 0x225B31;
}
} // namespace WanderCenter
