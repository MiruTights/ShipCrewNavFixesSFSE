// v79 private recorder. Hooks only enqueue. No engine calls on the writer thread.
namespace Flight
{
/** @brief Unsigned representation of addresses and counters in trace messages. */
using U = unsigned long long;

/** @brief Three coordinates sampled in the current cell. */
using V = std::array<float, 3>;

/** @brief Actor identity and request retained for periodic sampling. */
struct Watch
{
    uintptr_t actor, cell, player;
    unsigned id;
    U serial, tick;
    V goal;
};

/** @brief Position observation used to measure movement between samples. */
struct Sample
{
    uintptr_t actor, cell;
    unsigned id;
    U tick, report;
    V pos;
};

/** @brief One formatted event in the bounded writer queue. */
struct Line
{
    DWORD n;
    char bytes[768];
};
static Watch actors[128]{};
/** @brief Cell observed on any ship request, even for another actor. Protected by the recorder lock. */
struct Interior
{
    uintptr_t actor{}, player{}, cell{};
    unsigned cabin{}, ship{};
};
static Interior interior{};
static Line queue[8192]{};
static SRWLOCK lock = SRWLOCK_INIT;
static unsigned next{}, head{}, tail{}, lost{};
static HANDLE file = INVALID_HANDLE_VALUE;
static std::atomic_bool enabled{};
static bool meshOn, cutOn, warpOn, smoothOn, frontierOn, globalOn, protectOn, snapOn, widthOn;
static std::filesystem::path session;

/**
 * @brief Check whether the INI permits this event category.
 *
 * @param tag Trace category name.
 */
bool category(std::string_view tag) noexcept
{
    if (tag.starts_with("WARP") || tag.starts_with("RESCUE") || tag == "LOCAL" || tag == "SCOPE")
        return warpOn;
    if (tag == "FRONTIER" || tag.starts_with("DIRECT") || tag.starts_with("PROGRESSIVE"))
        return frontierOn;
    if (tag.starts_with("GLOBAL") || tag == "INDEPENDENT")
        return globalOn;
    if (tag == "EDGE" || tag == "SMOOTH" || tag == "SECTION_GRAPH" || tag == "PORTAL")
        return smoothOn;
    if (tag == "KEEP" || tag == "REJECT" || tag == "GUARD")
        return protectOn;
    return true;
}

/**
 * @brief Enqueue a formatted event without waiting for disk I/O.
 *
 * @param id Actor form ID or zero for session events.
 * @param serial Request sequence number.
 * @param tag Event category.
 * @param fmt Printf format for the event payload.
 * @param args Values consumed by the format string.
 *
 * @note The queue is bounded. A dropped record does not imply that the corresponding game event was
 *     skipped.
 */
template <class... Args> void log(unsigned id, U serial, const char *tag, const char *fmt, Args... args) noexcept
{
    if (!enabled.load() || !category(tag))
        return;
    Autonomy::ErrorScope save;
    Line l;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    int k = snprintf(l.bytes, sizeof l.bytes, "%02u:%02u:%02u.%03u t=%llu tid=%lu actor=%08X seq=%llu %s ",
                     unsigned(st.wHour), unsigned(st.wMinute), unsigned(st.wSecond), unsigned(st.wMilliseconds),
                     GetTickCount64(), GetCurrentThreadId(), id, serial, tag);
    if (k < 0 || k >= int(sizeof l.bytes) - 2)
        return;
    int n = snprintf(l.bytes + k, sizeof l.bytes - k - 1, fmt, args...);
    if (n < 0)
        return;
    l.n = std::min<unsigned>(k + n, sizeof l.bytes - 2);
    l.bytes[l.n++] = '\n';
    AcquireSRWLockExclusive(&lock);
    if (head - tail < std::size(queue))
    {
        auto &dst = queue[head++ % std::size(queue)];
        dst.n = l.n;
        memcpy(dst.bytes, l.bytes, l.n);
    }
    else
        ++lost;
    ReleaseSRWLockExclusive(&lock);
}

/**
 * @brief Associate a pending request with an actor to sample.
 *
 * @param p Captured request and actor context.
 * @param player Player reference used to identify the current cell.
 */
void track(const Pending &p, uintptr_t player) noexcept
{
    Autonomy::ErrorScope save;
    AcquireSRWLockExclusive(&lock);
    interior = {p.actor, player, p.actorCell, unsigned(p.retry.cabin), unsigned(p.retry.ship)};
    Watch *slot = nullptr;
    for (auto &a : actors)
        if (a.actor == p.actor)
        {
            slot = &a;
            break;
        }
    if (!slot)
        slot = &actors[next++ % std::size(actors)];
    if (slot->actor != p.actor || slot->serial < p.serial)
        *slot = {
            p.actor, p.actorCell, player, p.actorID, p.serial, GetTickCount64(), {p.goal.x, p.goal.y, p.goal.z}};
    ReleaseSRWLockExclusive(&lock);
    log(p.actorID, p.serial, "REQUEST",
        "req=%llX type=%llX ship=%08X package=%08X flags=%X start=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f",
        U(p.request), U(Autonomy::Rva(p.vtable)), unsigned(p.retry.ship), unsigned(p.task.packageId),
        p.requestFlags, p.start.x, p.start.y, p.start.z, p.goal.x, p.goal.y, p.goal.z);
}

/**
 * @brief Measure displacement between two recorded positions.
 *
 * @param a First sampled position.
 * @param b Second sampled position.
 */
float gap(V a, V b) noexcept
{
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

/**
 * @brief Read coordinates only while the reference still matches the expected actor and cell.
 *
 * @param ref Actor reference to sample.
 * @param id Expected form ID.
 * @param cell Expected cell address.
 * @param[out] v Observed coordinates on success.
 */
bool position(uintptr_t ref, unsigned id, uintptr_t cell, V &v) noexcept
{
    return ref && Autonomy::Form(ref) == id && Ptr(ref + 0xb0) == cell && Read(ref + 0x8c, v) &&
           std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) && Autonomy::Form(ref) == id &&
           Ptr(ref + 0xb0) == cell;
}

/** @brief Compare watched positions with their previous observations. */
void sample() noexcept
{
    static Sample prev[128]{};
    Watch list[128];
    AcquireSRWLockShared(&lock);
    memcpy(list, actors, sizeof list);
    ReleaseSRWLockShared(&lock);
    auto now = GetTickCount64();
    for (unsigned i = 0; i < std::size(list); ++i)
    {
        auto &a = list[i];
        auto &s = prev[i];
        V pos{}, player{};
        if (!a.id || now - a.tick > 180000 || !position(a.actor, a.id, a.cell, pos))
        {
            s = {};
            continue;
        }
        bool same = s.actor == a.actor && s.id == a.id && s.cell == a.cell;
        auto step = same ? gap(pos, s.pos) : 0.f;
        auto dt = same ? now - s.tick : 0;
        if (!same || step >= 1.25f || now - s.report >= 1000)
        {
            bool ok = position(a.player, 0x14, a.cell, player);
            log(a.id, a.serial, step >= 1.25f ? "STEP" : "POS",
                "dt=%llu step=%.3f prev=%.3f,%.3f,%.3f pos=%.3f,%.3f,%.3f goalGap=%.3f playerKnown=%d "
                "player=%.3f,%.3f,%.3f playerGap=%.3f",
                dt, step, s.pos[0], s.pos[1], s.pos[2], pos[0], pos[1], pos[2], gap(pos, a.goal), int(ok),
                player[0], player[1], player[2], ok ? gap(pos, player) : -1.f);
            s.report = now;
        }
        s = {a.actor, a.cell, a.id, now, s.report, pos};
    }
}

/**
 * @brief Drain queued events and report dropped records to the session file.
 *
 * @par Parameters in declaration order
 * 1. Unused thread argument supplied by Windows.
 */
DWORD WINAPI writer(void *) noexcept
{
    char buf[65536];
    for (;;)
    {
        sample();
        for (int pass = 0; pass < 100; ++pass)
        {
            DWORD n = 0, w = 0;
            AcquireSRWLockExclusive(&lock);
            if (lost)
            {
                n = snprintf(buf, sizeof buf, "DROPPED count=%u\n", lost);
                lost = 0;
            }
            while (head != tail)
            {
                auto &l = queue[tail % std::size(queue)];
                if (n + l.n > sizeof buf)
                    break;
                memcpy(buf + n, l.bytes, l.n);
                n += l.n;
                ++tail;
            }
            ReleaseSRWLockExclusive(&lock);
            if (!n)
                break;
            if (!WriteFile(file, buf, n, &w, nullptr) || w != n)
            {
                enabled = false;
                return 0;
            }
        }
        Sleep(125);
    }
}

/**
 * @brief Load trace switches and initialize the session writer.
 *
 * @param ini Path to the INI beside the plugin DLL.
 */
void start(const std::filesystem::path &ini) noexcept
{
    Autonomy::ErrorScope save;
    try
    {
        auto opt = [&](const wchar_t *key) {
            return GetPrivateProfileIntW(L"Diagnostics", key, 1, ini.c_str()) != 0;
        };
        meshOn = opt(L"TraceMeshAssembly");
        cutOn = opt(L"TraceObstacleGeometry");
        warpOn = opt(L"TraceWarp");
        smoothOn = opt(L"TraceSmoothing");
        frontierOn = opt(L"TraceFrontier");
        globalOn = opt(L"TraceGlobalRetry");
        protectOn = opt(L"TraceRouteProtection");
        snapOn = opt(L"SaveMeshSnapshots");
        widthOn = opt(L"TraceAdaptiveWidth");
        wchar_t docs[MAX_PATH]{};
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs)))
            return;
        auto dir = std::filesystem::path(docs) / L"My Games/Starfield/SFSE/Logs/CrewNav79";
        std::filesystem::create_directories(dir);
        SYSTEMTIME st{};
        GetLocalTime(&st);
        wchar_t name[100]{};
        swprintf_s(name, L"v79-%04d%02d%02d-%02d%02d%02d-%lu.log", st.wYear, st.wMonth, st.wDay, st.wHour,
                   st.wMinute, st.wSecond, GetCurrentProcessId());
        session = dir / name;
        session.replace_extension();
        file = CreateFileW((dir / name).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return;
        HMODULE self{};
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                reinterpret_cast<LPCWSTR>(&writer), &self))
        {
            CloseHandle(file);
            return;
        }
        auto h = CreateThread(nullptr, 0, writer, nullptr, 0, nullptr);
        if (!h)
        {
            CloseHandle(file);
            return;
        }
        CloseHandle(h);
        enabled = true;
    }
    catch (...)
    {
    }
}

/**
 * @brief Record a solution and its request at a controller transition.
 *
 * @param p Captured request and actor context.
 * @param sol Native solution to inspect.
 * @param tag Controller transition label.
 * @param request Request associated with the solution.
 */
void path(const Pending &p, uintptr_t sol, const char *tag, uintptr_t request) noexcept
{
    Autonomy::ErrorScope save;
    unsigned n{}, cap{};
    unsigned char flag = 255;
    Location end{};
    auto data = Ptr(sol + 0x98);
    bool ok = sol && data && Read(sol + 0x90, n) && n && Read(sol + 0x94, cap) && n <= cap && n <= 16384 &&
              Read(sol + 0xA4, flag) && Read(data + (n - 1) * 0x58, end) && Valid(end);
    if (!p.serial && !request)
        return;
    log(p.actorID, p.serial, tag, "req=%llX sol=%llX known=%d count=%u flag=%u end=%.3f,%.3f,%.3f gap=%.3f",
        U(request), U(sol), int(ok), n, unsigned(flag), end.x, end.y, end.z,
        ok && p.serial ? gap({end.x, end.y, end.z}, {p.goal.x, p.goal.y, p.goal.z}) : -1.f);
    if (ok && p.serial && tag[0] == 'I')
    {
        for (unsigned i = 0; i < std::min(n, 256u); i += 12)
        {
            char points[600]{};
            size_t k = 0;
            for (unsigned j = i; j < std::min(n, i + 12); ++j)
            {
                Location q{};
                if (!Read(data + j * 0x58, q) || !Valid(q))
                    break;
                int wrote = snprintf(points + k, sizeof points - k, " %.3f,%.3f,%.3f", q.x, q.y, q.z);
                if (wrote < 0 || size_t(wrote) >= sizeof points - k)
                    break;
                k += wrote;
            }
            log(p.actorID, p.serial, "POINTS", "sol=%llX from=%u%s", U(sol), i, points);
        }
    }
}
} // namespace Flight
