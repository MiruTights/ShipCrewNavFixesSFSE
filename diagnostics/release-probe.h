#pragma once
#if !defined(CREW_PROBE) || defined(CREW_DEV) || defined(CREW_TRACE)
#error ReleaseProbe must use the Release feature set.
#endif
#include <cstdint>

namespace ReleaseProbe
{
/**
 * @brief Buffer a build event without opening a file or starting a writer.
 * @param format Printf format for one short diagnostic record.
 * @param ... Scalar values copied into the record before the hook returns.
 */
void note(const char *format, ...) noexcept;

/**
 * @brief Copy final arrays while the engine still owns a valid view.
 * @param generation Assembly pass number for correlation with the summary.
 * @param mesh Address identifying the finalized mesh.
 * @param vertices Address of the native vertex array.
 * @param faces Address of the native triangle array.
 * @param nv Number of vertices.
 * @param nt Number of triangles.
 */
void snapshot(std::uint64_t generation, std::uintptr_t mesh, std::uintptr_t vertices, std::uintptr_t faces,
              unsigned nv, unsigned nt) noexcept;

/**
 * @brief Buffer an independent route or startup record.
 * @param format Payload format.
 * @param ... Values formatted on the caller's thread.
 */
void record(const char *format, ...) noexcept;

/**
 * @brief Schedule a drain of buffered events.
 * @param completed True after the engine has finalized the mesh.
 */
void flush(bool completed = false) noexcept;
} // namespace ReleaseProbe
