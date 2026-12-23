// Included after the controller snapshot helpers in the probe translation unit.
/**
 * @brief Record the actual route held by a ship follower, including turns before the destination.
 * @param pending Request associated with the controller transition.
 * @param path Snapshot read from the controller after installation or retention.
 * @param kept True when route protection prevented the incoming replacement.
 */
void ProbeInstalledRoute(const Pending &pending, const SwapSnapshot &path, bool kept) noexcept
{
    if (!pending.serial || !pending.retry.ship || !pending.actorID || pending.request != path.request)
        return;

    Autonomy::ErrorScope preserve;
    // The same solution can be forwarded every frame. Suppress only consecutive identical installs.
    /** @brief Last route identity and endpoint observed on this controller thread. */
    struct LastInstall
    {
        std::uint64_t serial;
        uintptr_t solution;
        unsigned count;
        Location end;
    };
    static thread_local LastInstall cache[64]{};
    auto &last = cache[pending.actorID % 64];
    if (!kept && last.serial == pending.serial && last.solution == path.solution && last.count == path.count &&
        last.end.x == path.last.x && last.end.y == path.last.y && last.end.z == path.last.z)
        return;
    last = {pending.serial, path.solution, path.count, path.last};
    // Sample actual actor position at the same instant as the selected route.
    // Request starts can be projected to another triangle during a replan.
    std::array<float, 3> live{};
    unsigned owner{};
    if (pending.actor && Read(pending.actor + 0x28, owner) && owner == pending.actorID &&
        Read(pending.actor + 0x8C, live))
        ReleaseProbe::record("ROUTE_POSITION actor=%08X seq=%llu pos=%.3f,%.3f,%.3f", owner,
                             static_cast<unsigned long long>(pending.serial), live[0], live[1], live[2]);
    ReleaseProbe::record("ROUTE actor=%08X seq=%llu action=%s solution=%llX valid=%d count=%u flag=%u "
                         "start=%.3f,%.3f,%.3f goal=%.3f,%.3f,%.3f end=%.3f,%.3f,%.3f",
                         pending.actorID, pending.serial, kept ? "keep" : "install", path.solution,
                         int(path.pathKnown), path.count, unsigned(path.flag), pending.start.x, pending.start.y,
                         pending.start.z, pending.goal.x, pending.goal.y, pending.goal.z, path.last.x, path.last.y,
                         path.last.z);
    if (path.pathKnown)
    {
        const auto data = Ptr(path.solution + 0x98);
        // Read small runs of native points, never pass engine pointers to the writer.
        for (unsigned i = 0; data && i < std::min(path.count, 128u); i += 8)
        {
            constexpr unsigned stride = 0x58;
            unsigned char bytes[stride * 8]{};
            const auto n = std::min(8u, path.count - i);
            if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(data + i * stride), bytes,
                                   n * stride, nullptr))
                break;
            char text[336]{};
            size_t used = 0;
            for (unsigned j = 0; j < n; ++j)
            {
                Location q{};
                memcpy(&q, bytes + j * stride, sizeof(q));
                if (!Valid(q))
                    break;
                const int size = snprintf(text + used, sizeof(text) - used, " %.3f,%.3f,%.3f", q.x, q.y, q.z);
                if (size < 0 || size_t(size) >= sizeof(text) - used)
                    break;
                used += size;
            }
            ReleaseProbe::record("POINTS actor=%08X seq=%llu solution=%llX from=%u%s", pending.actorID,
                                 pending.serial, path.solution, i, text);
        }
    }
    ReleaseProbe::flush();
}
