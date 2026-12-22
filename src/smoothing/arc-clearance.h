#pragma once
#include "runtime/addresses.h"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>

namespace ArcClearance
{
/** @brief Native description of the corner clearance geometry. */
using Descriptor = std::array<std::byte, CrewABI::profile.SizeArcDescriptor>;

/** @brief Temporary changes needed to align an arc with the effective radius. */
struct Edit
{
    Descriptor descriptor;
    float original = 0, applied = 0;
};

/**
 * @brief Prepare a bounded radius correction for the current arc test.
 *
 * @param source Original native arc descriptor.
 * @param validatedRadius Radius validated for the current path in meters.
 */
inline std::optional<Edit> Prepare(const Descriptor &source, float validatedRadius)
{
    float original = 0;
    std::memcpy(&original, source.data() + CrewABI::profile.OffsetArcDescriptorRadius, sizeof(original));
    if (!std::isfinite(original) || original < .15F || original > .65F || !std::isfinite(validatedRadius) ||
        validatedRadius < .14F || validatedRadius >= original - 1.e-6F || original - validatedRadius > .0101F)
        return {};
    Edit edit{source, original, validatedRadius};
    std::memcpy(edit.descriptor.data() + CrewABI::profile.OffsetArcDescriptorRadius, &validatedRadius,
                sizeof(validatedRadius));
    return edit;
}
} // namespace ArcClearance
