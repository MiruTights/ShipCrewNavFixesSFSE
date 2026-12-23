// Dev-only evidence from other destination copies and the existing crew observation worker.
/** @brief Observe the other native assignments without changing either their source or result.
 * @tparam Site Copy call inside the native update function.
 * @param out Native target storage.
 * @param source Location being copied.
 */
template <AL::Location Site> Addr traceCopy(Addr out, Addr source)
{
    auto value = reinterpret_cast<Addr (*)(Addr, Addr)>(g_base + AL::at<133604>)(out, source);
    auto agent = out - 0x38;
    if (!enabled || Ptr(agent) != Warp::table)
        return value;
    auto actor = Ptr(agent + 0x70);
    Record r{};
    auto now = GetTickCount64();
    {
        std::lock_guard lock(gate);
        auto *s = findSession(actor, now);
        if (!s || s->audit.actor != actor || s->audit.agent != agent || !actor || now - s->audit.tick > 9000)
            return value;
        r = s->audit;
        ++s->copies;
    }
    Location dest{};
    unsigned state{};
    uint16_t face{};
    if (Read(out, dest) && Read(out + 0x20, face) && Read(agent + 0x98, state))
        Flight::log(r.form, r.id, "EMBED_COPY",
                    "offset=%X age=%llu state=%u face=%u info=%llX dest=%.3f,%.3f,%.3f",
                    unsigned(std::uintptr_t(Site) - AL::at<103708>), now - r.tick, state, unsigned(face),
                    Flight::U(Ptr(out + 0x10)), dest.x, dest.y, dest.z);
    return value;
}

/** @brief Attach a read-only observer when both the call and original target match.
 * @tparam Site Named copy call in the update function.
 * @param tramp SFSE trampoline for the Dev build.
 */
template <AL::Location Site> bool attach(Startup::Plan &tramp)
{
    constexpr CallSite site{Site, AL::at<133604>};
    if (tramp.free_size() < 16 || !Matches(site))
        return false;
    tramp.write_call<5>(g_base + site.at, traceCopy<Site>);
    return true;
}

/** @brief Read controller progress on the crew worker. Never call engine AI or write to the actor here. */
void audit()
{
    if (!enabled)
        return;
    for (auto &s : sessions)
    {
        Record r{};
        unsigned phase{}, copies{}, status{};
        auto now = GetTickCount64();
        constexpr unsigned after[]{150, 1500, 5500, 8500};
        {
            std::lock_guard lock(gate);
            if (!s.audit.actor || s.phase >= std::size(after) || now < s.audit.tick + after[s.phase])
                continue;
            r = s.audit;
            phase = s.phase++;
            copies = s.copies;
            status = s.status;
        }
        Flight::V v{};
        bool loaded = Flight::position(r.actor, r.form, r.cell, v);
        bool owner = loaded && Ptr(r.agent) == Warp::table && Ptr(r.agent + 0x70) == r.actor;
        unsigned state = UINT32_MAX, failures = UINT32_MAX;
        uint8_t forced = 255;
        if (owner)
        {
            Read(r.agent + 0x98, state);
            Read(r.agent + 0x9c, failures);
            Read(r.agent + 0xa8, forced);
        }
        P pos{v[0], v[1], v[2]};
        const float gap = loaded ? dist(pos, r.candidate) : -1.f;
        float moved = -1.f;
        bool landed{};
        {
            std::lock_guard lock(gate);
            if (s.audit.tick != r.tick || s.audit.actor != r.actor)
                continue;
            if (loaded && s.status == 2 && !s.arrived && gap <= .25f)
            {
                s.arrived = true;
                s.arrival = pos;
            }
            landed = s.arrived;
            if (landed && loaded)
                moved = dist(pos, s.arrival);
        }
        Flight::log(r.form, r.id, phase == 3 && !status ? "EMBED_MISSED" : "EMBED_FOLLOW",
                    "age=%llu phase=%u target=%u otherCopies=%u loaded=%d owner=%d state=%u failures=%u forced=%u "
                    "pos=%.3f,%.3f,%.3f fromStart=%.3f gap=%.3f arrived=%d afterLanding=%.3f goalGap=%.3f",
                    now - r.tick, phase, status, copies, int(loaded), int(owner), state, failures,
                    unsigned(forced), pos.x, pos.y, pos.z, loaded ? dist(pos, r.start) : -1.f, gap, int(landed),
                    moved, loaded ? dist(pos, r.goal) : -1.f);
        if (status != 2 || !loaded || (phase != 0 && phase != 1 && phase != 3))
            continue;
        auto w = RescueWorld::capture(r.cell, pos);
        bool coverage =
            w.valid && !w.skipped && !w.nearUnknown && !w.unstable && w.cutoff >= 6.f && !w.shapes.empty();
        auto here = check(w.shapes, pos, pos);
        unsigned body = 0;
        for (auto &shape : w.shapes)
            if (Embedded::deep(shape, pos))
            {
                body = shape.body;
                break;
            }
        Flight::V fresh{};
        bool stable = Flight::position(r.actor, r.form, r.cell, fresh) && Flight::gap(fresh, v) < .1f;
        Flight::log(
            r.form, r.id, "EMBED_PHYSICS",
            "phase=%u coverage=%d stable=%d static=%08X block=%08X bounds=%08X unknown=%u support=%u clear=%d",
            phase, int(coverage), int(stable), body, here.block, here.boundBlock, here.unknown, here.support,
            int(coverage && stable && !body && !here.boundBlock && here.viable()));
    }
}
