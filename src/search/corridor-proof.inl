// Check the native triangle chain and build the evidence needed for cross-deck retries.
#ifdef CREW_TRACE
/**
 * @brief Resolve a smoothing identifier for corridor comparison.
 *
 * @par Parameters in declaration order
 * 1. Native address to convert into a smoothing key.
 */
RejectedEdge SmoothKey(std::uintptr_t);
#endif

/**
 * @brief Copy validated search data out of native storage.
 *
 * @param address Source address in game memory.
 * @param[out] data Buffer receiving a complete copy.
 * @param size Number of bytes to read.
 */
bool CopySearchBytes(std::uintptr_t address, void *data, std::size_t size) noexcept
{
    SIZE_T read = 0;
    return address &&
           ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), data, size, &read) &&
           read == size;
}

namespace SectionInput
{
/** @brief Native link representation used in the corridor audit. */
using Link = TrialInput::Key;
} // namespace SectionInput

/**
 * @brief Check that the graph result describes a coherent ship corridor.
 *
 * @param data Address of the corridor entries.
 * @param count Number of corridor entries.
 * @param start Native start descriptor.
 * @param goal Native destination descriptor.
 */
ShipCorridor::Proof AuditShipCorridor(std::uintptr_t data, unsigned count, const void *start,
                                      const void *goal) noexcept
{
    using namespace ShipCorridor;
    Proof proof;
    try
    {
        if (!data || !count || count > 16384)
        {
            proof.status = Status::invalid_array;
            return proof;
        }
        std::uintptr_t fromInfo = 0, toInfo = 0, mesh = 0, info = 0, vp = 0, tp = 0;
        unsigned nv = 0, nt = 0;
        std::uint16_t first = UINT16_MAX, last = UINT16_MAX;
        const auto a = reinterpret_cast<std::uintptr_t>(start), b = reinterpret_cast<std::uintptr_t>(goal);
        if (!Read(a + 0x10, fromInfo) || !Read(b + 0x10, toInfo) || !fromInfo || fromInfo != toInfo)
        {
            proof.status = Status::different_mesh;
            return proof;
        }
        if (!Read(data, mesh) || !mesh || !Read(mesh + AL::abi.OffsetViewInfo, info) || info != fromInfo)
        {
            proof.status = Status::different_mesh;
            return proof;
        }
        if (!Read(a + 0x20, first) || !Read(b + 0x20, last) || !Read(mesh + AL::abi.OffsetViewVertexCount, nv) ||
            !nv || nv > 65535 || !Read(mesh + AL::abi.OffsetViewFaceCount, nt) || !nt || nt > 65535 ||
            !Read(mesh + AL::abi.OffsetViewVertices, vp) || !Read(mesh + AL::abi.OffsetViewFaces, tp))
        {
            proof.status = Status::unreadable;
            return proof;
        }
        std::vector<std::array<std::byte, 0x20>> entries(count);
        std::vector<SeamWeld::Vertex> vertices(nv);
        std::vector<SeamWeld::Triangle> faces(nt);
        const auto copy = [](std::uintptr_t address, void *out, std::size_t bytes) {
            SIZE_T n = 0;
            return address &&
                   ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), out, bytes,
                                     &n) &&
                   n == bytes;
        };
        if (!copy(data, entries.data(), count * 0x20u) || !copy(vp, vertices.data(), nv * sizeof(vertices[0])) ||
            !copy(tp, faces.data(), nt * sizeof(faces[0])))
        {
            proof.status = Status::unreadable;
            return proof;
        }
        std::vector<unsigned> path;
        path.reserve(count);
        for (unsigned i = 0; i < count; ++i)
        {
            std::uintptr_t owner = 0;
            std::uint16_t triangle = UINT16_MAX;
            std::memcpy(&owner, entries[i].data(), 8);
            std::memcpy(&triangle, entries[i].data() + 8, 2);
            if (owner != mesh)
            {
                proof.status = Status::different_mesh;
                proof.failedIndex = i;
                return proof;
            }
            path.push_back(triangle);
        }
        auto checked = Validate(path, faces, vertices, first, last);
        if (checked && (approachEnabled || taskEnabled || partialEnabled))
        {
            for (unsigned i = 1; i < count; ++i)
            {
                auto u = path[i - 1], v = path[i];
                if (u == v)
                    continue;
                for (unsigned j = 0; j < 3; ++j)
                    for (unsigned k = 0; k < 3; ++k)
                    {
                        if (faces[u].neighbors[j] != v || faces[v].neighbors[k] != u)
                            continue;
                        CorridorFeedback::Portal portal{mesh, u, j, v, k};
                        auto stamp = CaptureFeedbackMesh(portal);
                        if (stamp)
                            g_segmentState.routeMesh =
                                CorridorMemory::Verified{portal, *stamp, GetTickCount64(), g_segmentState.serial};
                    }
                break;
            }
        }
        if (checked && ((approachEnabled && g_segmentState.routeMesh) || checked.maxZ - checked.minZ >= .70f) &&
            (checked.maxZ - checked.minZ < .70f || (g_segmentState.retryRequest && g_segmentState.attempt <= 2)))
        {
            try
            {
                auto snap = std::make_shared<DeckSnapshot>();
                snap->mesh = mesh;
                snap->path = std::move(path);
                snap->faces = std::move(faces);
                snap->vertices = std::move(vertices);
                g_segmentState.local = std::move(snap);
            }
            catch (...)
            {
            }
        }
        return checked;
    }
    catch (...)
    {
        proof.status = Status::allocation_failed;
        return proof;
    }
}
namespace Filter
{
/** @brief Counts and outcomes of native corridor checks. */
struct Audit
{
    unsigned nativeRejects{};
};
inline thread_local Audit *active = nullptr;
} // namespace Filter
