namespace RescueWorld
{
using namespace Rescue;

/** @brief Native address used to resolve physical bodies. */
using Addr = uintptr_t;

/** @brief Captured collision data for a local landing search. */
struct World
{
    std::vector<Shape> shapes;
    unsigned considered{}, skipped{}, unstable{};
    bool valid{};
    unsigned nearUnknown{};
    float cutoff = 12.f;
};

/**
 * @brief Resolve the physics world for a reference.
 *
 * @param cell Address of the current interior cell.
 */
Addr worldOf(Addr cell)
{
    auto head = Ptr(Ptr(cell + AL::abi.OffsetCellExtras) + 8);
    for (unsigned i = 0; head && i < 128; i++, head = Ptr(head + 8))
    {
        if (Ptr(head) != g_base + AL::at<398628>)
            continue;
        for (auto off : {0x18, 0x20, 0x28})
        {
            auto w = Ptr(head + off);
            if (w && Ptr(w) == g_base + AL::at<471072>)
                return w;
        }
        break;
    }
    return 0;
}

/**
 * @brief Collect the nearby physical shapes needed by the recovery test.
 *
 * @param cell Address of the current interior cell.
 * @param actor Actor position used to bound the physics query.
 */
World capture(Addr cell, P actor)
{
    World w;
    auto world = worldOf(cell);
    if (!world)
        return w;
    auto phys = Ptr(world + 0x50), iface = phys + 0x20;
    if (!phys || (Ptr(iface) != g_base + AL::at<299530> && Ptr(iface) != g_base + AL::at<471048>))
        return w;
    auto table = Ptr(iface + 0x18);
    unsigned count{};
    if (!table || !Read(iface + 0x20, count) || !count || count > 131072)
        return w;
    auto copy = [](Addr ptr, void *out, size_t size) {
        SIZE_T got{};
        return ptr && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(ptr), out, size, &got) &&
               got == size;
    };
    auto field = []<class U>(const unsigned char *src, U) {
        U value{};
        std::memcpy(&value, src, sizeof(value));
        return value;
    };
    std::vector<unsigned char> data(size_t(count) * 0xb0);
    if (!copy(table, data.data(), data.size()))
        return w;
    std::vector<std::pair<float, unsigned>> order;
    for (unsigned i = 0; i < count; i++)
    {
        auto r = data.data() + size_t(i) * 0xb0;
        if (!(r[0x54] & 3))
            continue;
        auto layer = field(r + 0x8c, 0u) & 127;
        if (layer != 1 && layer != 2 && layer != 3 && layer != 10 && layer != 13 && layer != 17 && layer != 26 &&
            layer != 27 && layer != 35)
            continue;
        auto m = field(r, HavokTransform::Matrix{});
        P origin{m[12], m[13], m[14]};
        float gap = (origin - actor).sq();
        if (!(gap <= 144.f))
        {

            continue;
        }
        order.emplace_back(gap, i);
    }
    std::sort(order.begin(), order.end());
    auto start = GetTickCount64();
    for (auto [gap, i] : order)
    {
        if (w.considered >= 1536 || w.shapes.size() >= 16000 || GetTickCount64() - start > 90)
        {

            w.cutoff = std::sqrt(gap);
            break;
        }
        ++w.considered;
        auto row = data.data() + size_t(i) * 0xb0;
        auto m = field(row, HavokTransform::Matrix{});
        m[15] = 1;
        auto body = field(row + 0x50, 0u), layer = field(row + 0x8c, 0u) & 127;
        auto shape = field(row + 0x78, Addr{});
        if ((body & 0xffffff) != i || !shape || !HavokTransform::valid(m))
        {
            ++w.skipped;
            continue;
        }
        Geometry::Geometry g;
        g.recovery = true;
        auto why = Geometry::decode(g, copy, g_base, shape);
        if (std::string_view(why) != "ok" || (g.mesh.tris.empty() && g.hulls.empty()))
        {
            if (gap <= 36.f)
                ++w.nearUnknown;

            continue;
        }
        std::array<unsigned char, 0xb0> after{};
        if (!copy(table + size_t(i) * 0xb0, after.data(), after.size()) || std::memcmp(row, after.data(), 60) ||
            !(after[0x54] & 3) || field(after.data() + 0x50, 0u) != body ||
            field(after.data() + 0x78, Addr{}) != shape || field(after.data() + 0x8c, 0u) != field(row + 0x8c, 0u))
        {
            ++w.unstable;
            continue;
        }

        auto add = [&](const auto &points, float radius, bool boundsOnly = false) {
            if (points.size() < 3 || !(radius >= 0 && radius < 1))
            {
                ++w.skipped;
                return;
            }
            Shape s{};
            s.body = body;
            s.boundsOnly = boundsOnly;
            s.layer = layer;
            s.radius = radius;
            s.lo = {1e8f, 1e8f, 1e8f};
            s.hi = {-1e8f, -1e8f, -1e8f};
            for (auto p : points)
            {
                auto val = [&](int n) { return m[12 + n] + m[n] * p[0] + m[4 + n] * p[1] + m[8 + n] * p[2]; };
                P q{val(0), val(1), val(2)};
                if (!std::isfinite(q.sq()))
                {
                    ++w.skipped;
                    return;
                }
                s.lo = {std::min(s.lo.x, q.x), std::min(s.lo.y, q.y), std::min(s.lo.z, q.z)};
                s.hi = {std::max(s.hi.x, q.x), std::max(s.hi.y, q.y), std::max(s.hi.z, q.z)};
                s.pts.push_back(q);
            }
            float bound = radiusMeters + .5f + radius;
            if (s.hi.x < actor.x - bound || s.lo.x > actor.x + bound || s.hi.y < actor.y - bound ||
                s.lo.y > actor.y + bound || s.hi.z < actor.z - 1.75f - radius || s.lo.z > actor.z + 3.4f + radius)
                return;

            w.shapes.push_back(std::move(s));
        };
        for (auto &tri : g.mesh.tris)
            add(tri, 0);
        for (auto &h : g.hulls)
            add(h.points, h.radius, h.boundsOnly);
    }
    unsigned current{};
    w.valid = cell && worldOf(cell) == world && Ptr(world + 0x50) == phys && Ptr(iface + 0x18) == table &&
              Read(iface + 0x20, current) && current == count;
    return w;
}

/**
 * @brief Evaluate mesh candidates against the captured world.
 *
 * @param m Connectivity analysis for the current mesh.
 * @param v Mesh vertices indexed by the faces.
 * @param t Mesh triangles and their neighbor links.
 * @param pos Current actor position.
 */
RescuePoint::Hit run(const ShipFloor::Mesh &m, const std::vector<V> &v, const std::vector<T> &t, P pos)
{
    bool reused = false;
    auto begin = GetTickCount64();
    auto map = analyze(m.mesh, v, t, g_edgeWidthCap, reused);
    auto &x = *map;
    auto options = candidates(x, pos);
    if (options.choices.empty())
        return {};
    auto w = capture(m.cell, pos);

    bool coverage = w.valid && !w.skipped && !w.nearUnknown && !w.unstable && w.cutoff >= 6.f;

    if (!coverage || w.shapes.empty() || !m.live())
        return {};

    int tier = 99;
    RescuePoint::Hit best{};
    for (auto c : options.choices)
    {
        auto result = check(w.shapes, pos, c.point);

        if (result.viable() && (result.rank() < tier || (result.rank() == tier && c.dist < best.dist)))
        {
            tier = result.rank();
            best = {c.face, c.point, c.dist, c.gap, c.normal};
        }
        if (GetTickCount64() - begin > 135)
            break;
    }

    if (!coverage || !m.live())
        return {};
    return best;
}
} // namespace RescueWorld
