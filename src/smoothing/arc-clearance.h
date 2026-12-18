#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <optional>

namespace ArcClearance
{
using Descriptor = std::array<std::byte, 0x30>;
struct Edit
{
    Descriptor descriptor;
    float original = 0, applied = 0;
};
inline std::optional<Edit> Prepare(const Descriptor &source, float validatedRadius)
{
    float original = 0;
    std::memcpy(&original, source.data() + 0x28, sizeof(original));
    if (!std::isfinite(original) || original < .15F || original > .65F || !std::isfinite(validatedRadius) ||
        validatedRadius < .14F || validatedRadius >= original - 1.e-6F || original - validatedRadius > .0101F)
        return {};
    Edit edit{source, original, validatedRadius};
    std::memcpy(edit.descriptor.data() + 0x28, &validatedRadius, sizeof(validatedRadius));
    return edit;
}
} // namespace ArcClearance
