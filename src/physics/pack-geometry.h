#include "runtime/addresses.h"
#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#include <map>
#include <cstring>
namespace PackGeometry
{
/** @brief Position in the decoded object geometry. */
using P = std::array<float, 3>;

/** @brief Triangle of a decoded collision mesh. */
using Tri = std::array<P, 3>;

/** @brief Bounds of one obstacle part. */
struct Box
{
    P lo, hi;
};

/** @brief Decoded collision faces for a placed object. */
struct Mesh
{
    std::vector<Tri> faces;
    Box bounds{};
    std::uintptr_t shape = 0, tree = 0, probeNode = 0;
    bool rotated = false, hasTransform = false;
    std::array<float, 16> world{};
};

/** @brief Native descriptor for packed data. */
struct Array
{
    std::uintptr_t data;
    unsigned count, capacity;
};

/** @brief Packed section layout used to decode Havok triangles. */
struct Section
{
    std::byte skip[48];
    P offset, step;
    unsigned packed, shared, prim, run;
    unsigned char nPacked, nPrim, pad[6];
};
static_assert(sizeof(Section) == 96);
// NiTransform stores the world-space basis vectors consecutively. Translation is
// already in ship space. Do not rotate it again or apply the PackIn parent twice.
/**
 * @brief Transform a point using the object's yaw and translation.
 *
 * @param m Placement transform.
 * @param p Local point to rotate and translate.
 */
inline P YawPoint(const std::array<float, 16> &m, const P &p)
{
    return {m[12] + p[0] * m[0] + p[1] * m[4], m[13] + p[0] * m[1] + p[1] * m[5], m[14] + p[2] * m[10]};
}

/**
 * @brief Reject transforms unsupported by the yaw decoder.
 *
 * @param m Placement transform to validate.
 */
inline const char *CheckYaw(const std::array<float, 16> &m)
{
    if (std::abs(m[2]) + std::abs(m[6]) + std::abs(m[8]) + std::abs(m[9]) > .002f)
        return "tilt_axis";
    if (std::abs(m[0] * m[5] - m[1] * m[4] - 1.f) > .002f || std::abs(m[0] * m[0] + m[1] * m[1] - 1.f) > .002f ||
        std::abs(m[5] - m[0]) > .001f || std::abs(m[4] + m[1]) > .001f)
        return "non_rigid_xy";
    return "ok";
}
// hknpCompressedMeshShapeData / hkcdStaticMeshTree. Copy arrays before decoding.
/**
 * @brief Decode bounded mesh sections through the supplied memory reader.
 *
 * @param[out] out Decoded collision mesh.
 * @param read Callback for reading native memory.
 * @param body Native physics body address.
 * @param node Scene node used for placement.
 * @param image Image base for resolving engine types.
 * @param localPanel Decode in the panel's local frame.
 * @param packYaw Allow rotated PackIn geometry.
 * @param rawGeometry Request the raw shape geometry.
 * @param shapeAddress Explicit shape address when available.
 * @param recovery Enable decoding for landing verification.
 */
template <class Reader>
const char *Decode(Mesh &out, Reader read, std::uintptr_t body, std::uintptr_t node, std::uintptr_t image,
                   bool localPanel = false, bool packYaw = false, bool rawGeometry = false,
                   std::uintptr_t shapeAddress = 0, bool recovery = false)
{
    auto get = [&](auto addr, auto &v) { return addr > 65535 && read(addr, &v, sizeof(v)); };
    std::uintptr_t sys = 0, data = 0, rows = 0, vt = 0;
    unsigned index = 0, count = 0;
    if (shapeAddress)
    {
        if (!rawGeometry || !localPanel || !get(shapeAddress, vt) || vt != image + AL::at<294615>)
            return "shape";
        out.shape = shapeAddress;
    }
    else
    {
        if (!get(body + 0x20, sys) || !get(body + 0x28, index) || !get(sys + 0x18, data))
            return "body";
        if (!data && !get(sys + 0x10, data))
            return "system";
        if (!get(data + 0x40, count) || count > 4096 || index >= count || !get(data + 0x38, rows) || !rows ||
            !get(rows + index * 0xC0, out.shape) || !get(out.shape, vt) || vt != image + AL::at<294615>)
            return "shape";
    }
    if (!get(out.shape + 0x40, out.tree) || !out.tree)
        return "tree";
    auto tree = out.tree;
    P lo{}, hi{};
    std::array<float, 16> mat{};
    if (!get(tree + 48, lo) || !get(tree + 64, hi) || (!shapeAddress && !get(node + 0x80, mat)))
        return "transform";
    for (auto f : mat)
        if (!std::isfinite(f))
            return "matrix";
    if (!localPanel)
    {
        out.world = mat;
        out.hasTransform = true;
    }
    // The shadow reader validates the full transform separately and needs unscaled vertices.
    if (rawGeometry && !localPanel)
        return "raw_requires_local";
    if (!rawGeometry && (std::abs(mat[15] - 1) > .001f || std::abs(mat[10] - 1) > .001f))
        return "tilted";
    for (int i = 0; i < 3; ++i)
    {
        if (!(hi[i] > lo[i] &&
              hi[i] - lo[i] < (recovery     ? 32.f
                               : localPanel ? 6.01f
                                            : 5.f) &&
              std::abs(lo[i]) < (recovery ? 32 : 8)))
            return "extent";
        out.bounds.lo[i] = 1e6f;
        out.bounds.hi[i] = -1e6f;
    }
    // Preserve the legacy transform for axis-aligned cases.
    if (!localPanel && (std::abs(std::abs(mat[0]) - 1) > .001f || std::abs(mat[5] - mat[0]) > .001f ||
                        std::abs(mat[1]) + std::abs(mat[4]) + std::abs(mat[8]) + std::abs(mat[9]) +
                                std::abs(mat[2]) + std::abs(mat[6]) >
                            .002f))
    {
        if (!packYaw)
            return "rotation";
        const auto reason = CheckYaw(mat);
        if (std::strcmp(reason, "ok") != 0)
            return reason;
        out.rotated = true;
    }
    std::vector<Section> sections;
    std::vector<std::array<unsigned char, 4>> prim;
    std::vector<std::uint16_t> indices;
    std::vector<unsigned> packed;
    std::vector<std::uint64_t> shared;
    auto copy = [&](int offset, auto &dst, unsigned cap) {
        Array h{};
        if (!get(tree + offset, h) || h.count > cap)
            return false;
        dst.resize(h.count);
        return !h.count || (h.data > 65535 && read(h.data, dst.data(), dst.size() * sizeof(dst[0])));
    };
    if (!copy(96, sections, 256) || sections.empty() || !copy(112, prim, 16384) || prim.empty() ||
        !copy(128, indices, 65535) || !copy(144, packed, 65535) || !copy(160, shared, 65535))
        return "arrays";
    unsigned total = 0;
    for (auto &s : sections)
    {
        if (s.prim != total || s.nPrim > prim.size() - total)
            return "range";
        for (unsigned j = 0; j < s.nPrim; ++j)
        {
            auto ids = prim[total++];
            // Disabled primitive (DE AD DE AD) in shipped multi-section meshes.
            // Restrict this change to the independent Havok reader.
            if (shapeAddress && ids == std::array<unsigned char, 4>{0xde, 0xad, 0xde, 0xad})
                continue;
            std::array<P, 4> q{};
            for (int i = 0; i < 4; ++i)
            {
                unsigned id = ids[i];
                if (id < s.nPacked)
                {
                    auto ix = std::size_t(s.packed) + id;
                    if (ix >= packed.size())
                        return "packed";
                    auto bits = packed[ix];
                    for (int k = 0; k < 3; ++k)
                        q[i][k] = s.offset[k] + s.step[k] * float((bits >> (11 * k)) & 2047);
                }
                else
                {
                    auto ix = std::size_t(s.shared) + id - s.nPacked;
                    if (ix >= indices.size() || indices[ix] >= shared.size())
                        return "shared";
                    auto bits = shared[indices[ix]];
                    for (int k = 0; k < 3; ++k)
                    {
                        auto mask = k == 2 ? 4194303u : 2097151u;
                        q[i][k] = lo[k] + (hi[k] - lo[k]) * float((bits >> (21 * k)) & mask) / float(mask);
                    }
                }
                for (int k = 0; k < 3; ++k)
                {
                    auto &v = q[i][k];
                    if (!(v >= lo[k] - .01f && v <= hi[k] + .01f))
                        return "vertex";
                }
                if (out.rotated)
                    q[i] = YawPoint(mat, q[i]);
                for (int k = 0; k < 3; ++k)
                {
                    auto &v = q[i][k];
                    if (!localPanel && !out.rotated)
                        v = mat[12 + k] + v * mat[5 * k];
                    if (!std::isfinite(v) || std::abs(v) > 1.e6f)
                        return "world_vertex";
                    out.bounds.lo[k] = std::min(out.bounds.lo[k], v);
                    out.bounds.hi[k] = std::max(out.bounds.hi[k], v);
                }
            }
            out.faces.push_back({q[0], q[1], q[2]});
            if (ids[2] != ids[3])
                out.faces.push_back({q[0], q[2], q[3]});
        }
    }
    if (out.rotated)
    {
        std::array<float, 16> live{};
        if (!get(node + 0x80, live) || live != mat)
            return "transform_changed";
    }
    std::uintptr_t check = 0;
    return total == prim.size() && get(out.shape + 0x40, check) && check == tree ? "ok" : "incomplete";
}
// Slice each triangle into narrow strips. Merge only occupied adjacent grid cells.
// Open gaps are never filled by a component bounding rectangle.
/**
 * @brief Group above-floor collision geometry into separate obstacle boxes.
 *
 * @param m Decoded collision mesh.
 * @param floor Reference elevation of the walkable floor.
 */
inline std::vector<Box> Parts(const Mesh &m, float floor)
{
    constexpr float step = .10f;
    const auto &b = m.bounds;
    if (b.lo[2] < floor - .30f || b.lo[2] > floor + .55f || b.hi[2] < floor + .38f || b.hi[2] > floor + 2.05f)
        return {};
    int nx = int(std::ceil((b.hi[0] - b.lo[0]) / step)), ny = int(std::ceil((b.hi[1] - b.lo[1]) / step));
    if (nx < 1 || ny < 1 || nx > 40 || ny > 40)
        return {};
    bool grid[40][40]{};

    /** @brief Polygon used during part extraction. */
    using Poly = std::vector<P>;
    auto clip = [](const Poly &in, int k, float plane, float sign) {
        Poly r;
        if (in.empty())
            return r;
        P prev = in.back();
        for (auto v : in)
        {
            bool a = (prev[k] - plane) * sign >= 0, c = (v[k] - plane) * sign >= 0;
            if (a != c)
            {
                P h{};
                float t = (plane - prev[k]) / (v[k] - prev[k]);
                for (int j = 0; j < 3; ++j)
                    h[j] = prev[j] + t * (v[j] - prev[j]);
                r.push_back(h);
            }
            if (c)
                r.push_back(v);
            prev = v;
        }
        return r;
    };
    for (auto &t : m.faces)
    {
        auto poly = clip(clip(Poly(t.begin(), t.end()), 2, floor + .25f, 1), 2, floor + 1.65f, -1);
        if (poly.empty())
            continue;
        float low = poly[0][1], high = low;
        for (auto v : poly)
        {
            low = std::min(low, v[1]);
            high = std::max(high, v[1]);
        }
        for (int y = std::clamp(int((low - b.lo[1]) / step), 0, ny - 1);
             y <= std::clamp(int((high - b.lo[1]) / step), 0, ny - 1); ++y)
        {
            float edge = b.lo[1] + y * step;
            auto row = clip(clip(poly, 1, edge, 1), 1, edge + step, -1);
            if (row.empty())
                continue;
            float l = row[0][0], r = l;
            for (auto v : row)
            {
                l = std::min(l, v[0]);
                r = std::max(r, v[0]);
            }
            for (int x = std::clamp(int((l - b.lo[0]) / step), 0, nx - 1);
                 x <= std::clamp(int((r - b.lo[0]) / step), 0, nx - 1); ++x)
                grid[y][x] = true;
        }
    }
    std::vector<Box> boxes;
    for (int y = 0; y < ny; ++y)
        for (int x = 0; x < nx; ++x)
            if (grid[y][x])
            {
                int end = x + 1;
                while (end < nx && grid[y][end])
                    ++end;
                int stop = y;
                while (stop < ny && std::all_of(grid[stop] + x, grid[stop] + end, [](bool v) { return v; }))
                {
                    std::fill(grid[stop] + x, grid[stop] + end, false);
                    ++stop;
                }
                Box part{{b.lo[0] + x * step, b.lo[1] + y * step, floor - .025f},
                         {std::min(b.hi[0], b.lo[0] + end * step), std::min(b.hi[1], b.lo[1] + stop * step),
                          std::min(b.hi[2], floor + 1.65f)}};
                if (part.hi[0] - part.lo[0] > .025f && part.hi[1] - part.lo[1] > .025f)
                    boxes.push_back(part);
            }
    return boxes.size() <= 48 ? boxes : std::vector<Box>{};
}
} // namespace PackGeometry
