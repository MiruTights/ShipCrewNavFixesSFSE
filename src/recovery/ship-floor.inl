// Lack of a fresh mesh witness is inconclusive. Keep this distinct from a confirmed supporting triangle in
// the trace.
namespace ShipFloor
{
/** @brief Native address identifying mesh storage. */
using Addr = uintptr_t;

/** @brief Live mesh descriptor and capture time for floor checks. */
struct Mesh
{
    Addr cell{}, mesh{}, info{}, vp{}, tp{};
    unsigned nv{}, nt{};
    uint64_t tick{};

    /** @brief Verify that the backing arrays still match the captured mesh. */
    bool live() const noexcept
    {
        unsigned a{}, b{};
        return mesh && info && vp && tp && nv && nt && nv <= 65535 && nt <= 65535 &&
               Ptr(mesh + AL::abi.OffsetViewInfo) == info && Ptr(mesh + AL::abi.OffsetViewVertices) == vp &&
               Ptr(mesh + AL::abi.OffsetViewFaces) == tp && Read(mesh + AL::abi.OffsetViewVertexCount, a) &&
               Read(mesh + AL::abi.OffsetViewFaceCount, b) && a == nv && b == nt;
    }
};
inline Mesh latest{};
inline std::mutex guard;

/**
 * @brief Retain the current mesh for subsequent off-mesh checks.
 *
 * @param cell Address of the current interior cell.
 * @param mesh Navigation mesh address.
 * @param info Native mesh metadata used to capture the array layout.
 */
void witness(Addr cell, Addr mesh, Addr info) noexcept
{
    if (!cell || !mesh || !info)
        return;
    Autonomy::ErrorScope save;
    Mesh m{cell, mesh, info, Ptr(mesh + AL::abi.OffsetViewVertices), Ptr(mesh + AL::abi.OffsetViewFaces)};
    if (!Read(mesh + AL::abi.OffsetViewVertexCount, m.nv) || !Read(mesh + AL::abi.OffsetViewFaceCount, m.nt) ||
        !m.live())
        return;
    m.tick = GetTickCount64();
    std::lock_guard lock(guard);
    latest = m;
}

/** @brief Optional Dev evidence explaining the floor check. */
struct SupportCheck
{
#ifdef CREW_TRACE
    const char *reason = "not_checked";
    ULONGLONG age = 0;
#endif
};

/**
 * @brief Check for supporting geometry using a fresh copy of the actor's cell mesh.
 *
 * @param cell Address of the current interior cell.
 * @param pos Position at which to test support.
 * @param[out] check Optional diagnostic outcome and mesh age.
 *
 * @return False when support cannot be verified, including stale or unreadable geometry.
 */
bool supported(Addr cell, const Location &pos, [[maybe_unused]] SupportCheck &check) noexcept
{
    Mesh m;
    {
        std::lock_guard lock(guard);
        m = latest;
    }
    const auto age = GetTickCount64() - m.tick;
#ifdef CREW_TRACE
    check.age = age;
#endif
    auto reject = [&](const char *message) {
#ifdef CREW_TRACE
        check.reason = message;
#else
        (void)message;
#endif
        return false;
    };
    if (!Valid(pos))
        return reject("invalid");
    if (!cell || m.cell != cell)
        return reject("no_cell_mesh");
    if (age > 30000)
        return reject("stale");
    if (!m.live())
        return reject("changed");
#ifdef CREW_TRACE
    check.reason = "copy_failed";
#endif
    try
    {
        std::vector<SeamWeld::Vertex> v(m.nv);
        std::vector<SeamWeld::Triangle> t(m.nt);
        auto copy = [](Addr ptr, auto &out) {
            SIZE_T n{};
            auto sz = out.size() * sizeof(out[0]);
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(ptr), out.data(), sz, &n) &&
                   n == sz;
        };
        if (!copy(m.vp, v) || !copy(m.tp, t) || !m.live())
            return false;
#ifdef CREW_TRACE
        check.reason = "off_mesh";
#endif
        for (auto &f : t)
        {
            auto [a, b, c] = f.vertices;
            if ((f.flags & 0x28) || a >= v.size() || b >= v.size() || c >= v.size())
                continue;
            if (RecoveryPolicy::floor(pos, v[a], v[b], v[c]))
            {
#ifdef CREW_TRACE
                check.reason = "supported";
#endif
                return true;
            }
        }
    }
    catch (...)
    {
    }
    return false;
}
} // namespace ShipFloor
