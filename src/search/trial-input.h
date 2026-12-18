// These arrays mirror the game ABI. Keep the native layout and distinguish owned scratch keys from borrowed
// engine storage.
#pragma once
#include "smoothing/corridor-feedback.h"
namespace TrialInput
{
struct Array
{
    unsigned size, capacity;
    uintptr_t arena, data;
};
struct Key
{
    uintptr_t mesh;
    uint16_t face;
    std::byte pad[6];
    unsigned side, tail;
    bool same(const Key &b) const
    {
        return mesh == b.mesh && face == b.face && side == b.side;
    }
};
static_assert(sizeof(Key) == 24 && offsetof(Key, side) == 16 && sizeof(Array) == 24);
struct Trial
{
    std::array<Key, 194> keys{};
    Array input{};
    unsigned previous{};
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
inline void rollback(Array &faces, Array &links, Array &bad, const Trial &t)
{
    faces.size = links.size = 0;
    if (t.previous)
        std::memcpy(reinterpret_cast<void *>(bad.data), t.keys.data(), sizeof(Key) * t.previous);
    bad.size = t.previous;
}
} // namespace TrialInput
