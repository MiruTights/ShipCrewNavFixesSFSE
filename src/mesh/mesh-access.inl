// Validate native arrays and collect the views belonging to this build.
/**
 * @brief Verify the target of a relative call before patching it.
 *
 * @param site Call site and expected native target.
 */
bool Matches(Site site) noexcept
{
    std::array<std::uint8_t, 5> instruction{};
    if (!Read(g_image + site.call, instruction) || instruction[0] != 0xE8)
    {
        return false;
    }
    std::int32_t displacement = 0;
    std::memcpy(&displacement, instruction.data() + 1, sizeof(displacement));
    return static_cast<std::int64_t>(site.call + instruction.size()) + displacement ==
           static_cast<std::int64_t>(site.original);
}

/**
 * @brief Compare the instruction bytes at a relative address with the expected sequence.
 *
 * @param rva Instruction offset from the game image base.
 * @param expected Expected instruction bytes.
 */
template <std::size_t N> bool Matches(std::uintptr_t rva, const std::array<std::uint8_t, N> &expected) noexcept
{
    std::array<std::uint8_t, N> actual{};
    return Read(g_image + rva, actual) && actual == expected;
}

/**
 * @brief Read and validate native vertex and triangle array descriptors.
 *
 * @param mesh Navigation mesh address.
 * @param published Select the published layout instead of the construction layout.
 * @param[out] a Validated array addresses and counts.
 */
bool ReadArrays(std::uintptr_t mesh, bool published, MeshArrays &a) noexcept
{
    if (!mesh)
    {
        return false;
    }
    const auto &layout = AL::runtime.layout;
    const auto view = mesh + (published ? 0 : 0x40);
    if (published)
    {
        if (!Read(mesh + 0x10, a.vertexCount) || !Read(view + layout.triangleCount, a.triangleCount))
        {
            return false;
        }
    }
    else
    {
        std::uint16_t count = 0;
        if (!Read(mesh + 0x50, count) || !Read(view + layout.triangleCount, a.triangleCount))
        {
            return false;
        }
        a.vertexCount = count;
    }
    return a.vertexCount >= 3 && a.vertexCount <= UINT16_MAX && a.triangleCount > 0 &&
           a.triangleCount <= UINT16_MAX && Read(view + layout.vertices, a.vertices) && a.vertices &&
           Read(view + layout.triangles, a.triangles) && a.triangles;
}

/**
 * @brief Interpolate the face height at a sample within the allowed tolerance.
 *
 * @param sample Position to project onto the wall face.
 * @param a First triangle vertex.
 * @param b Second triangle vertex.
 * @param c Third triangle vertex.
 * @param heightTolerance Maximum allowed height difference in meters.
 */
std::optional<float> WallFaceHeight(const Position &sample, const Vertex &a, const Vertex &b, const Vertex &c,
                                    float heightTolerance = kWallHeightTolerance) noexcept
{
    const auto cross = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
    if (!std::isfinite(cross) || std::abs(cross) < 1e-7F)
    {
        return std::nullopt;
    }
    const auto x = sample[0] - a.x, y = sample[1] - a.y;
    const auto u = (x * (c.y - a.y) - y * (c.x - a.x)) / cross;
    const auto v = ((b.x - a.x) * y - (b.y - a.y) * x) / cross;
    if (std::min({u, v, 1.0F - u - v}) < -0.0001F)
    {
        return std::nullopt;
    }
    const auto z = a.z + u * (b.z - a.z) + v * (c.z - a.z);
    return std::isfinite(z) && std::abs(z - sample[2]) <= heightTolerance ? std::optional<float>(z) : std::nullopt;
}

/**
 * @brief Collect the mesh views referenced by the component builder.
 *
 * @param array Native array of built components.
 * @param[in,out] batch Batch receiving matching mesh views.
 */
void CollectComponents(const void *array, WeldedBatch &batch)
{
    const auto header = reinterpret_cast<std::uintptr_t>(array);
    std::uint32_t count = 0;
    std::uintptr_t entries = 0;
    if (!Read(header, count) || count > kMaxMeshCount || !Read(header + 0x10, entries) || !entries)
    {
        return;
    }
    for (std::uint32_t i = 0; i < count; ++i)
    {
        std::uintptr_t mesh = 0;
        if (Read(entries + i * sizeof(mesh), mesh) && mesh)
        {
            if (g_repairReciprocalLinks || g_filterCutHeight || g_includeStaticPanels)
            {
                batch.views.push_back(mesh + 0x40);
            }
        }
    }
}

/**
 * @brief Resolve the live mesh from its assembly context.
 *
 * @param context Native mesh assembly context.
 * @param matches Predicate that accepts the desired mesh address.
 */
template <class Predicate> bool FindBuildMesh(const void *context, Predicate &&matches)
{
    std::uintptr_t job = 0, entries = 0;
    std::uint32_t count = 0;
    if (!Read(reinterpret_cast<std::uintptr_t>(context) + 8, job) || !job || !Read(job + 8, count) ||
        count > kMaxMeshCount || !Read(job + 0x10, entries) || !entries)
    {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i)
    {
        std::uintptr_t record = 0, mesh = 0;
        if (Read(entries + 0x98 * i + 0x60, record) && record && Read(record + 0x30, mesh) && mesh &&
            matches(mesh))
        {
            return true;
        }
    }
    return false;
}
#include "physics/cut-boxes.inl"
