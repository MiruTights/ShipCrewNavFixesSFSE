#include <cstdint>
#pragma once
/**
 * @brief Save a mesh snapshot tagged with the assembly stage.
 *
 * @par Parameters in declaration order
 * 1. Assembly stage used to label the dump.
 * 2. Navigation mesh address.
 * 3. Address of the first vertex.
 * 4. Address of the first triangle.
 * 5. Vertex count.
 * 6. Triangle count.
 */
void TraceMesh(const char *, uintptr_t, uintptr_t, uintptr_t, unsigned, unsigned) noexcept;

/**
 * @brief Record a cut volume and its native status.
 *
 * @par Parameters in declaration order
 * 1. Mesh view receiving the cut.
 * 2. Native obstacle box address.
 * 3. Result reported by the cut routine.
 * 4. Lower corner in mesh coordinates.
 * 5. Upper corner in mesh coordinates.
 */
void TraceObstacle(uintptr_t, uintptr_t, unsigned, const float *, const float *) noexcept;

/**
 * @brief Report which mesh hooks passed installation checks.
 *
 * @par Parameters in declaration order
 * 1. Seam welding installed.
 * 2. Reciprocal link repair installed.
 * 3. Height filtering installed.
 * 4. Panel processing installed.
 * 5. PackIn processing installed.
 * 6. Yaw handling installed.
 */
void TraceMeshHooks(bool, bool, bool, bool, bool, bool) noexcept;

/**
 * @brief Record one assembly-wide summary or an individual overlap.
 * @param message Preformatted seam diagnostics from the mesh installer.
 */
void TraceWeld(const char *message) noexcept;
