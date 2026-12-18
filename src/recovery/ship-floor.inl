// Lack of a fresh mesh witness is inconclusive. Keep this distinct from a confirmed supporting triangle in
// the trace.
namespace ShipFloor
{
using Addr = uintptr_t;
struct Mesh
{
    Addr cell{}, mesh{}, info{}, vp{}, tp{};
    unsigned nv{}, nt{};
    uint64_t tick{};
    bool live() const noexcept
    {
        unsigned a{}, b{};
        return mesh && info && vp && tp && nv && nt && nv <= 65535 && nt <= 65535 && Ptr(mesh + 0x198) == info &&
               Ptr(mesh + 0x18) == vp && Ptr(mesh + 0x28) == tp && Read(mesh + 0x10, a) && Read(mesh + 0x20, b) &&
               a == nv && b == nt;
    }
};
inline Mesh latest{};
inline std::mutex guard;
void witness(Addr cell, Addr mesh, Addr info) noexcept
{
    if (!cell || !mesh || !info)
        return;
    Autonomy::ErrorScope save;
    Mesh m{cell, mesh, info, Ptr(mesh + 0x18), Ptr(mesh + 0x28)};
    if (!Read(mesh + 0x10, m.nv) || !Read(mesh + 0x20, m.nt) || !m.live())
        return;
    m.tick = GetTickCount64();
    std::lock_guard lock(guard);
    latest = m;
}
bool supported(Addr cell, const Location &pos, const char *&reason, ULONGLONG &age) noexcept
{
    Mesh m;
    {
        std::lock_guard lock(guard);
        m = latest;
    }
    age = GetTickCount64() - m.tick;
    reason = !Valid(pos)               ? "invalid"
             : !cell || m.cell != cell ? "no_cell_mesh"
             : age > 30000             ? "stale"
             : !m.live()               ? "changed"
                                       : nullptr;
    if (reason)
        return false;
    reason = "copy_failed";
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
        reason = "off_mesh";
        for (auto &f : t)
        {
            auto [a, b, c] = f.vertices;
            if ((f.flags & 0x28) || a >= v.size() || b >= v.size() || c >= v.size())
                continue;
            if (RecoveryPolicy::floor(pos, v[a], v[b], v[c]))
            {
                reason = "supported";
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
