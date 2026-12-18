/**
 * @file route-options.h
 * @brief Store route protection switches shared by installation and progress checks.
 */
#pragma once
namespace RouteOptions
{
inline bool fingerprintMesh{};
inline bool revalidate{}, activeOnly{}, compare{};
inline bool frontierVolumes{}, renew{}, rejoin{}, publish{};
inline float x{}, y{}, z{}, r{};
} // namespace RouteOptions
