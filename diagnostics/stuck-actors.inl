// Dev-only observer. All game data are copied, never call movement or warp procedures here.
namespace StuckTrace
{
using namespace Rescue;
using Addr = uintptr_t;
using Flight::log;
using Flight::U;

/** @brief Read-only view of TESObjectCELL::references for the supported runtime. */
struct References
{
    unsigned size, capacity;
    Addr data;
};

/** @brief Last stationary anchor and most recent inspection for a loaded actor. */
struct History
{
    Addr actor{}, cell{};
    unsigned form{};
    U seen{}, since{}, inspected{}, report{};
    P anchor{};
};

/** @brief Per-scan evidence. A missing request is legitimate for idle actors. */
struct Subject
{
    Addr actor{};
    unsigned form{};
    P pos{};
    Flight::Watch request{};
    U stationary{};
};

/** @brief Worker-owned state. Never share the gameplay recovery cache. */
struct Observer
{
    std::array<History, 256> history{};
    Map map{};
    Addr cell{}, player{};
    unsigned cabin{}, ship{};
    U lastRoster{};
    std::vector<Addr> roster;
    std::array<Flight::Watch, 128> watches{};

    /**
     * @brief Check cell identity after asynchronous reads.
     * @return True while the player remains in the sampled interior.
     */
    bool current() const
    {
        return player && cell && Autonomy::Form(player) == 0x14 && Ptr(player + 0xb0) == cell &&
               Autonomy::Form(cell) == cabin && (cabin >> 24) == 0xff;
    }

    /**
     * @brief Capture a stable reference list plus active request owners.
     * @param now Monotonic sample time in milliseconds.
     */
    void enumerate(U now)
    {
        roster.clear();
        References before{}, after{};
        bool ok = Read(cell + 0x80, before) && before.size && before.data && before.size <= before.capacity &&
                  before.size <= 65536;
        if (ok)
        {
            roster.resize(before.size);
            SIZE_T bytes{};
            const auto size = roster.size() * sizeof(Addr);
            ok = ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(before.data), roster.data(), size,
                                   &bytes) &&
                 bytes == size && Read(cell + 0x80, after) && before.size == after.size &&
                 before.data == after.data;
            if (!ok)
                roster.clear();
        }
        std::erase_if(roster, [&](Addr a) {
            unsigned char type{};
            return !a || a == player || !Read(a + 0x2e, type) || type != 0x4b || Ptr(a + 0xb0) != cell;
        });
        auto loaded = roster.size();
        for (const auto &w : watches)
            if (w.actor && w.actor != player && w.cell == cell && w.id && Autonomy::Form(w.actor) == w.id)
                roster.push_back(w.actor);
        std::sort(roster.begin(), roster.end());
        roster.erase(std::unique(roster.begin(), roster.end()), roster.end());
        log(0, 0, "STUCK_ROSTER", "cell=%08X ship=%08X arrayOK=%d refs=%u loaded=%u union=%u", cabin, ship,
            int(ok), before.size, unsigned(loaded), unsigned(roster.size()));
        lastRoster = now;
    }

    /**
     * @brief Build a private connectivity index from two matching mesh copies.
     * @param mesh Last mesh observed by navigation for this cell.
     */
    bool index(const ShipFloor::Mesh &mesh)
    {
        if (mesh.cell != cell || !mesh.live() || !current())
            return false;
        auto copy = [](Addr p, auto &out) {
            SIZE_T bytes{};
            auto size = out.size() * sizeof(out[0]);
            return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(p), out.data(), size, &bytes) &&
                   bytes == size;
        };
        std::vector<V> vertices(mesh.nv);
        std::vector<T> faces(mesh.nt);
        if (!copy(mesh.vp, vertices) || !copy(mesh.tp, faces) || !mesh.live())
            return false;
        auto same = [&](const Map &m) {
            return m.mesh == mesh.mesh && m.v.size() == vertices.size() && m.t.size() == faces.size() &&
                   !std::memcmp(m.v.data(), vertices.data(), vertices.size() * sizeof(V)) &&
                   !std::memcmp(m.t.data(), faces.data(), faces.size() * sizeof(T));
        };
        if (same(map))
            return true;
        Map m{};
        m.mesh = mesh.mesh;
        m.v = vertices;
        m.t = faces;
        m.width = g_edgeWidthCap;
        if (!copy(mesh.vp, vertices) || !copy(mesh.tp, faces) || !same(m) || !mesh.live())
            return false;
        m.raw = components(vertices, faces, 0);
        m.normal = components(vertices, faces, m.width);
        m.adaptive = components(vertices, faces, std::min(.05f, m.width));
        for (auto *g : {&m.normal, &m.adaptive})
        {
            g->main = 0;
            for (size_t i = 0; i < faces.size(); ++i)
                if (m.raw.label[i] == m.raw.main && g->parts[g->label[i]].area > g->parts[g->main].area)
                    g->main = g->label[i];
        }
        map = std::move(m);
        return true;
    }

    /**
     * @brief Compare floor support, static occupancy and possible local landings without arming recovery.
     * @param s Actor snapshot from the current scan.
     */
    void inspect(const Subject &s)
    {
        auto start = GetTickCount64();
        ShipFloor::Mesh mesh;
        {
            std::lock_guard lk(ShipFloor::guard);
            mesh = ShipFloor::latest;
        }
        auto id = s.form;
        auto seq = s.request.serial;
        bool known = index(mesh);
        auto age = mesh.cell == cell && start >= mesh.tick ? start - mesh.tick : UINT64_MAX;
        unsigned face = UINT32_MAX, hits = 0, raw = 0, normal = 0, adaptive = 0;
        float best = 1.e8f;
        P pos = s.pos;
        if (known)
            for (unsigned i = 0; i < map.t.size(); ++i)
            {
                auto &f = map.t[i];
                if (!map.raw.label[i])
                    continue;
                auto [a, b, c] = f.vertices;
                if (!RecoveryPolicy::floor(pos, map.v[a], map.v[b], map.v[c]))
                    continue;
                ++hits;
                float d = (closest(pos, vertex(map.v[a]), vertex(map.v[b]), vertex(map.v[c])) - pos).sq();
                if (d >= best)
                    continue;
                best = d;
                face = i;
                raw = map.raw.label[i];
                normal = map.normal.label[i];
                adaptive = map.adaptive.label[i];
            }
        log(id, seq, "STUCK_FLOOR",
            "pos=%.3f,%.3f,%.3f stillMs=%llu known=%d ageMs=%llu fresh=%d face=%u overlaps=%u raw=%u main=%u "
            "count=%u area=%.2f widthGroup=%u widthMain=%u adaptive=%u adaptiveMain=%u",
            pos.x, pos.y, pos.z, s.stationary, int(known), age, int(known && age <= 30000), face, hits, raw,
            known ? map.raw.main : 0, known ? map.raw.parts[raw].count : 0, known ? map.raw.parts[raw].area : 0.,
            normal, known ? map.normal.main : 0, adaptive, known ? map.adaptive.main : 0);
        if (!current())
            return;
        auto w = RescueWorld::capture(cell, pos);
        bool coverage =
            w.valid && !w.skipped && !w.nearUnknown && !w.unstable && w.cutoff >= 6.f && !w.shapes.empty();
        auto here = check(w.shapes, pos, pos);
        std::array<P, 2> axis{pos + P{0, 0, .441f}, pos + P{0, 0, 1.43f}};
        std::array<unsigned, 8> bodies{};
        unsigned used = 0;
        for (auto &shape : w.shapes)
        {
            if (used >= bodies.size())
                break;
            if (std::find(bodies.begin(), bodies.begin() + used, shape.body) != bodies.begin() + used)
                continue;
            if (contact(shape, axis, .381f) != Test::hit)
                continue;
            bodies[used++] = shape.body;
            log(id, seq, "STUCK_CONTACT",
                "body=%08X layer=%u boundsOnly=%d lo=%.3f,%.3f,%.3f hi=%.3f,%.3f,%.3f radius=%.3f", shape.body,
                shape.layer, int(shape.boundsOnly), shape.lo.x, shape.lo.y, shape.lo.z, shape.hi.x, shape.hi.y,
                shape.hi.z, shape.radius);
        }
        Candidate pick{};
        unsigned tried = 0, total = 0;
        int tier = 99;
        if (known && w.valid && !w.shapes.empty())
        {
            auto choices = candidates(map, pos);
            total = unsigned(choices.choices.size());
            for (auto c : choices.choices)
            {
                if (GetTickCount64() - start > 250)
                    break;
                ++tried;
                auto test = check(w.shapes, pos, c.point);
                if (test.viable() && (test.rank() < tier || (test.rank() == tier && c.dist < pick.dist)))
                {
                    pick = c;
                    tier = test.rank();
                }
            }
        }
        Flight::V after{};
        bool stable = current() && Flight::position(s.actor, id, cell, after) &&
                      (pos - P{after[0], after[1], after[2]}).sq() < .01f;
        log(id, seq, "STUCK_PROBE",
            "stable=%d world=%d coverage=%d shapes=%u skipped=%u unknownNear=%u unstable=%u cutoff=%.2f "
            "support=%u block=%08X bounds=%08X uncertain=%u contacts=%u options=%u tried=%u tier=%d "
            "candidateFace=%u candidate=%.3f,%.3f,%.3f distance=%.3f ms=%llu",
            int(stable), int(w.valid), int(coverage), unsigned(w.shapes.size()), w.skipped, w.nearUnknown,
            w.unstable, w.cutoff, here.support, here.block, here.boundBlock, here.unknown, used, total, tried,
            tier, tier == 99 ? UINT32_MAX : pick.face, pick.point.x, pick.point.y, pick.point.z, pick.dist,
            GetTickCount64() - start);
    }

    /** @brief Sample all actors and rotate one physical probe per interval. */
    void scan()
    {
        AcquireSRWLockShared(&Flight::lock);
        watches = std::to_array(Flight::actors);
        auto anchor = Flight::interior;
        ReleaseSRWLockShared(&Flight::lock);
        U now = GetTickCount64();
        if (!anchor.actor || Ptr(anchor.player + 0xb0) != anchor.cell ||
            Autonomy::Form(anchor.cell) != anchor.cabin)
        {
            cell = 0;
            return;
        }
        if (cell != anchor.cell || cabin != anchor.cabin || player != anchor.player || ship != anchor.ship)
        {
            cell = anchor.cell;
            player = anchor.player;
            cabin = anchor.cabin;
            ship = anchor.ship;
            history = {};
            map = {};
            lastRoster = 0;
        }
        if (!current())
            return;
        if (!lastRoster || now - lastRoster >= 3000)
            enumerate(now);
        Subject chosen{};
        History *oldest = nullptr;
        for (Addr a : roster)
        {
            unsigned id = Autonomy::Form(a);
            Flight::V v{};
            unsigned char type{};
            if (!id || id == 0x14 || !Read(a + 0x2e, type) || type != 0x4b || !Flight::position(a, id, cell, v))
                continue;
            Subject s{a, id, {v[0], v[1], v[2]}};
            for (auto &w : watches)
                if (w.id == id && w.actor == a && w.cell == cell)
                    s.request = w;
            auto it = std::find_if(history.begin(), history.end(),
                                   [&](auto &h) { return h.actor == a && h.form == id; });
            if (it == history.end())
                it = std::min_element(history.begin(), history.end(),
                                      [](auto &a1, auto &b) { return a1.seen < b.seen; });
            auto &h = *it;
            if (h.actor != a || h.form != id || now - h.seen > 4500)
                h = {a, cell, id, now, now, 0, 0, s.pos};
            if ((h.anchor - s.pos).sq() > .04f)
            {
                h.anchor = s.pos;
                h.since = now;
            }
            h.seen = now;
            s.stationary = now - h.since;
            if (now - h.report >= 2000)
            {
                Pending p{};
                p.actor = a;
                p.actorID = id;
                p.retry.ship = ship;
                p.retry.cabin = cabin;
                auto task = CurrentTask(p);
                log(id, s.request.serial, "STUCK_STATE",
                    "base=%08X package=%08X once=%d procedure=%d target=%08X pos=%.3f,%.3f,%.3f stillMs=%llu "
                    "hasRequest=%d requestAgeMs=%llu lastGoalGap=%.3f",
                    Autonomy::Form(Ptr(a + 0x98)), task.packageId, int(task.once), int(task.procedure),
                    unsigned(task.target), v[0], v[1], v[2], s.stationary, int(s.request.id != 0),
                    s.request.id ? now - s.request.tick : 0, s.request.id ? Flight::gap(v, s.request.goal) : -1.f);
                h.report = now;
            }
            if (s.stationary >= 2500 && now - h.inspected >= 6000 && (!oldest || h.inspected < oldest->inspected))
            {
                oldest = &h;
                chosen = s;
            }
        }
        if (oldest && current())
        {
            oldest->inspected = now;
            inspect(chosen);
        }
    }
};

/**
 * @brief Separate, bounded polling loop so Havok decoding never blocks the recorder or AI.
 * @param context Unused thread parameter.
 */
DWORD WINAPI worker(void * /*context*/) noexcept
{
    try
    {
        Observer monitor;
        while (Flight::enabled.load())
        {
            Sleep(400);
            try
            {
#ifdef CREW_DEV
                LocalRecovery::Escape::audit();
#endif
                monitor.scan();
            }
            catch (...)
            {
                log(0, 0, "STUCK_ERROR", "scan failed");
                Sleep(3000);
            }
        }
    }
    catch (...)
    {
        log(0, 0, "STUCK_ERROR", "worker failed");
    }
    return 0;
}

/**
 * @brief Start after all gameplay switches have been set and the recorder has pinned this DLL.
 * @param ini Dev profile next to the loaded module.
 */
void start(const std::filesystem::path &ini) noexcept
{
    if (!Flight::enabled.load() || !GetPrivateProfileIntW(L"Diagnostics", L"TraceStuckActors", 0, ini.c_str()))
        return;
    HANDLE thread = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr);
    log(0, 0, "STUCK_START", "worker=%d anchor=any_ship_request intervalMs=400 stationaryMs=2500 probeRadius=%.3f",
        int(thread != nullptr), radiusMeters);
    if (thread)
        CloseHandle(thread);
}
} // namespace StuckTrace
