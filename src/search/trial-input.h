// These arrays mirror the game ABI. Keep the native layout and distinguish owned scratch keys from borrowed
// engine storage.
#pragma once
#include "runtime/abi.h"
#include "smoothing/corridor-feedback.h"
namespace TrialInput
{
/** @brief Layout of a native array passed to graph search. */
struct Array
{
    unsigned size, capacity;
    uintptr_t arena, data;
};

/** @brief Directed face side qualified by its owning mesh. */
struct Key
{
    uintptr_t mesh;
    uint16_t face;
    std::byte pad[6];
    unsigned side, tail;

    /**
     * @brief Compare mesh, face and side identity.
     *
     * @param b Other directed edge key.
     */
    bool same(const Key &b) const
    {
        return mesh == b.mesh && face == b.face && side == b.side;
    }
};
static_assert(sizeof(Key) == CrewABI::profile.StrideGraphKey &&
              offsetof(Key, face) == CrewABI::profile.OffsetGraphKeyFace &&
              offsetof(Key, side) == CrewABI::profile.OffsetGraphKeySide &&
              sizeof(Array) == CrewABI::profile.StrideGraphArray &&
              offsetof(Array, data) == CrewABI::profile.OffsetGraphArrayData);

/** @brief Private storage for trial keys and the corresponding native view. */
struct Trial
{
    std::array<Key, 194> keys{};
    Array input{};
    unsigned previous{};

    /**
     * @brief Copy native exclusions into bounded scratch storage.
     *
     * @param src Original native exclusions.
     * @param p Portal to exclude during this trial.
     */
    bool prepare(Array src, const CorridorFeedback::Portal &p)
    {
        if (src.size > 128 || src.size > src.capacity || (src.size && !src.data) || !p.mesh ||
            p.triangle >= 65535 || p.reverseTriangle >= 65535 || p.triangle == p.reverseTriangle || p.side >= 3 ||
            p.reverseSide >= 3)
            return false;
        previous = src.size;
        if (previous)
            std::memcpy(keys.data(), reinterpret_cast<const void *>(src.data), sizeof(Key) * previous);
        input = {previous, unsigned(keys.size()), src.arena, reinterpret_cast<uintptr_t>(keys.data())};
        for (bool reverse : {false, true})
        {
            auto bytes = p.Key(reverse);
            Key k{};
            std::memcpy(&k, bytes.data(), sizeof(k));
            unsigned i = 0;
            while (i < input.size && !keys[i].same(k))
                ++i;
            if (i == input.size)
                keys[input.size++] = k;
        }
        return input.size > previous;
    }
};
// Native graph outputs are flat 32-byte face records and 24-byte edge keys.
/**
 * @brief Validate the trial output against the original request.
 *
 * @param found Whether native search reported a path.
 * @param faces Face array produced by the trial.
 * @param links Link array produced by the trial.
 * @param p Portal the trial was meant to avoid.
 * @param start Expected start face.
 * @param end Expected end face.
 * @param before Exclusion count before the trial.
 * @param after Exclusion count after the trial.
 */
inline const char *check(bool found, Array faces, Array links, const CorridorFeedback::Portal &p, unsigned start,
                         unsigned end, unsigned before, unsigned after)
{
    if (!found)
        return "no_path";
    if (faces.size < 2 || faces.size > 16384 || faces.size > faces.capacity || !faces.data ||
        links.size != faces.size - 1 || links.size > links.capacity || !links.data)
        return "arrays";
    unsigned prev = UINT32_MAX;
    for (unsigned i = 0; i < faces.size; ++i)
    {
        uintptr_t mesh;
        uint16_t face;
        auto rec = reinterpret_cast<const std::byte *>(faces.data) + i * 32;
        std::memcpy(&mesh, rec, 8);
        std::memcpy(&face, rec + 8, 2);
        if (mesh != p.mesh || face == 65535)
            return "mesh";
        if ((!i && face != start) || (i + 1 == faces.size && face != end))
            return "partial";
        if ((prev == p.triangle && face == p.reverseTriangle) || (prev == p.reverseTriangle && face == p.triangle))
            return "present";
        prev = face;
    }
    if (before != after)
        return "post_filter";
    return nullptr;
}

/**
 * @brief Restore the saved array state after an unsuccessful attempt.
 *
 * @param[in,out] faces Face array to reset.
 * @param[in,out] links Transition array to reset.
 * @param[in,out] bad Exclusions to restore.
 * @param t Trial holding the original keys and count.
 */
inline void rollback(Array &faces, Array &links, Array &bad, const Trial &t)
{
    faces.size = links.size = 0;
    if (t.previous)
        std::memcpy(reinterpret_cast<void *>(bad.data), t.keys.data(), sizeof(Key) * t.previous);
    bad.size = t.previous;
}
} // namespace TrialInput
