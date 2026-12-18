#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <string_view>
#include <vector>
#include <cstdint>
#include "mesh/seam-weld.h"
namespace PanelParts
{
/** @brief Measured dimensions of a panel with an opening. */
struct Profile
{
    float x0, x1, y0, left, right, y1, leftX0, leftX1, rightX0, rightX1;
};

/**
 * @brief Transform the two solid portions of the profile into separate volumes.
 *
 * @param p Measured profile of the panel.
 * @param yaw Rotation about the vertical axis.
 * @param origin Panel origin in mesh space.
 * @param[out] first First solid portion.
 * @param[out] second Second solid portion.
 */
template <class Volume>
bool Split(const Profile &p, float yaw, const std::array<float, 3> &origin, Volume &first, Volume &second)
{
    if (!std::isfinite(yaw) || std::abs(std::sin(2 * yaw)) > .002f)
        return false;
    // Starfield stores clockwise yaw. Local Y maps to (+sin, +cos).
    const int axis = std::abs(std::sin(yaw)) > .5 ? 0 : 1;
    const float sign = (axis == 0 ? std::sin(yaw) : std::cos(yaw)) > 0 ? 1.f : -1.f;
    auto y = [&](float v) { return origin[axis] + sign * v; };
    auto x = [&](float v) { return origin[1 - axis] + (axis == 0 ? -sign : sign) * v; };
    auto close = [](float a, float b) { return std::abs(a - b) < .035f; };
    if (!close(first.meshMin[axis], std::min(y(p.y0), y(p.y1))) ||
        !close(first.meshMax[axis], std::max(y(p.y0), y(p.y1))) ||
        !close(first.meshMin[1 - axis], std::min(x(p.x0), x(p.x1))) ||
        !close(first.meshMax[1 - axis], std::max(x(p.x0), x(p.x1))))
        return false;
    // Preserve the live limits if the physical shape is slightly smaller than the asset.
    auto depth = [&](Volume &piece, float lo, float hi) {
        auto &a = piece.meshMin[1 - axis];
        auto &b = piece.meshMax[1 - axis];
        // Contact samples extend 29.4 mm beyond the decoded face. Keep that margin
        // only inside the original physical bounds, never across the opening.
        constexpr float margin = .030f;
        a = std::max(a, std::min(x(lo), x(hi)) - margin);
        b = std::min(b, std::max(x(lo), x(hi)) + margin);
        return b - a > .025f;
    };
    auto low = first, high = first;
    if (!depth(low, p.leftX0, p.leftX1) || !depth(high, p.rightX0, p.rightX1))
        return false;
    first = sign > 0 ? low : high;
    second = sign > 0 ? high : low;
    first.meshMax[axis] = std::min(y(p.left), y(p.right));
    second.meshMin[axis] = std::max(y(p.left), y(p.right));
    return true;
}

/** @brief Face adjacency used to check connectivity across cuts. */
struct Graph
{
    std::vector<SeamWeld::Triangle> faces;
    std::vector<unsigned> label;
    unsigned groups = 0;

    /** @brief Build a connectivity graph from the supplied mesh. */
    void build()
    {
        groups = 0;
        label.assign(faces.size(), 0);
        std::vector<unsigned> todo;
        for (unsigned i = 0; i < faces.size(); ++i)
        {
            if (label[i] || (faces[i].flags & 0x28))
                continue;
            label[i] = ++groups;
            todo.push_back(i);
            while (!todo.empty())
            {
                auto u = todo.back();
                todo.pop_back();
                for (auto v : faces[u].neighbors)
                {
                    if (v == UINT16_MAX || v >= faces.size() || label[v] || (faces[v].flags & 0x28))
                        continue;
                    const auto &back = faces[v].neighbors;
                    if (std::find(back.begin(), back.end(), u) == back.end())
                        continue;
                    label[v] = groups;
                    todo.push_back(v);
                }
            }
        }
    }

    /** @brief Connectivity differences between two assembly stages. */
    struct Delta
    {
        unsigned common = 0, splits = 0, witnessA = 0, witnessB = 0;
    };

    /**
     * @brief Compare reachability before and after panel cuts.
     *
     * @param after Connectivity graph after applying the cuts.
     */
    Delta compare(const Graph &after) const
    {
        Delta d;
        std::vector<unsigned> witness(groups + 1, UINT32_MAX);
        for (unsigned i = 0; i < std::min(label.size(), after.label.size()); ++i)
        {
            if (!label[i] || !after.label[i] || faces[i].vertices != after.faces[i].vertices)
                continue;
            ++d.common;
            auto &first = witness[label[i]];
            if (first == UINT32_MAX)
                first = i;
            else if (first != UINT32_MAX - 1 && after.label[first] != after.label[i])
            {
                ++d.splits;
                d.witnessA = first;
                d.witnessB = i;
                first = UINT32_MAX - 1;
            }
        }
        return d;
    }
};
} // namespace PanelParts
