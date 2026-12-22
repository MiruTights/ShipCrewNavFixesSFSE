/**
 * @file revalidate-tail.inl
 * @brief Revalidate the remaining route against a newer mesh inside PreserveTask.
 */
// Included inside PreserveTask. Recheck the remaining corridor when a new mesh generation invalidates the
// original identity.
// Avoid retaining a native mesh pointer after a rebuild. Require the newest
// same-task observation and compare the remaining legs twice against the baseline.
if (!refreshedMesh)
{
    auto prior = saved.mesh.stamp;
    if (!RouteOptions::revalidate || partial || !installed || std::string_view(why) != "identity")
        return reportDecision(false, why);
    ProgressMesh fresh{};
    bool witness = false;
    {
        std::lock_guard lock(g_guardLock);
        for (const auto &q : progressMeshes.For(p.actorID))
        {
            if (q.tick >= saved.created && q.tick <= now && now - q.tick <= 5000 && q.key.matches(p.task) &&
                (q.tick > fresh.tick || (q.tick == fresh.tick && q.serial > fresh.serial)))
                fresh = q;
        }
        if (p.retry.cabin && p.retry.ship)
        {
            for (const auto &c : cabinRecords)
            {
                if (c.cell != p.retry.cabin || c.ship != p.retry.ship || !c.serial || c.tick < saved.created ||
                    c.tick > now || now - c.tick > 5000 || c.tick <= fresh.tick)
                    continue;
                fresh.tick = c.tick;
                fresh.serial = c.serial;
                fresh.mesh = {};
                fresh.mesh.stamp = c.stamp;
                witness = true;
            }
        }
    }
    auto readCurrentMesh = [](uintptr_t a, void *dst, size_t bytes) {
        SIZE_T n = 0;
        return a && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(a), dst, bytes, &n) &&
               n == bytes;
    };
    const char *verdict = "no_fresh_mesh";
    bool accepted = false;
    if (fresh.serial)
    {
        auto &current = fresh.mesh.stamp;
        auto same = current.hash == prior.hash && current.vertexCount == prior.vertexCount &&
                    current.faceCount == prior.faceCount;
        if (witness && !same && current.meshId != prior.meshId)
            verdict = "different_component";
        else if (!same && (saved.area.empty() || result.offset > .32f))
            verdict = "no_safe_baseline";
        else if (RouteArea::Refresh(current, saved.path, same ? empty : saved.area, result.edge, readCurrentMesh,
                                    verdict))
        {
            // Reject recycled pointers and a second change during the comparison.
            auto currentStamp =
                CorridorMemory::Capture<false>(CorridorFeedback::Portal{current.mesh}, readCurrentMesh);
            if (currentStamp && *currentStamp == current)
                accepted = true;
            else
                verdict = "changed_again";
        }
    }
    if (!accepted)
    {
        // Permit a brief mesh handoff only after a recent successful live validation.
        // Never renew that timestamp from grace or override a known geometry change.
        bool conflictingProof = fresh.serial != 0;
        {
            std::lock_guard lock(g_guardLock);
            for (auto &c : cabinRecords)
                if (c.cell == p.task.cell && c.ship == p.task.ship && c.tick >= saved.verifiedAt && c.serial &&
                    c.stamp != prior)
                    conflictingProof = true;
        }
        recentSuffix = inheritedSuffix &&
                       RetryHistory::recent(now, saved.verifiedAt, saved.verifiedDistance, result.along,
                                            result.offset, saved.goal, XYZ(next.last), tail, conflictingProof);
        // Never combine a procedure transition with a stale geometry grace period.
        if (!recentSuffix || relaxed)
            return reportDecision(false, verdict);
        why = "recent_suffix";
    }
    else
    {
        saved.mesh.stamp = fresh.mesh.stamp;
        why = "revalidated";
        reboundToMesh = true;
    }
}
