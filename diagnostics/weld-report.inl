/** @brief Summarize all seam plans for one combined mesh, including aborted publication. */
struct WeldReport
{
    uintptr_t mesh;
    const std::vector<Vertex> &vertices;
    const std::vector<Triangle> &source;
    const SeamWeld::Result &result;
    bool enabled;
    bool published = false;

    /**
     * @brief Send one diagnostic line through the selected profile's existing recorder.
     * @param message Formatted summary or join detail.
     */
    static void emit(const char *message) noexcept
    {
#ifdef CREW_PROBE
        ReleaseProbe::note("%s", message);
#else
        TraceWeld(message);
#endif
    }

    /** @brief Count the whole mesh once. A planned join is not evidence that publication succeeded. */
    ~WeldReport()
    {
        if (!enabled)
            return;
        const auto savedError = GetLastError();
        char line[448]{};
        size_t overlaps = 0, links = 0, open = 0;
        double deepest = 0;
        for (const auto &face : source)
            if (!(face.flags & 0x28))
                open += std::count(face.neighbors.begin(), face.neighbors.end(), UINT16_MAX);
        for (const auto &join : result.joins)
        {
            if (!join.overlapMeters)
                continue;
            ++overlaps;
            links += join.parts;
            deepest = std::max(deepest, join.overlapMeters);
            const auto &a = vertices[join.from], &b = vertices[join.to];
            snprintf(line, sizeof line,
                     "OVERLAP mesh=%llX face=%u parts=%u pass=%zu depth=%.5f "
                     "a=%.4f,%.4f,%.4f b=%.4f,%.4f,%.4f published=%d",
                     mesh, unsigned(join.triangle), unsigned(join.parts), join.pass, join.overlapMeters, a.x, a.y,
                     a.z, b.x, b.y, b.z, int(published));
            emit(line);
        }
        snprintf(line, sizeof line,
                 "WELD mesh=%llX tolerance=%.5f input=%zu open=%zu passes=%zu deferred=%zu "
                 "straight=%zu overlaps=%zu maxDepth=%.5f published=%zu overlapLinks=%zu output=%zu",
                 mesh, g_maxSeamOverlapMeters, source.size(), open, result.passes, result.deferredConflicts,
                 result.joins.size() - overlaps, overlaps, deepest, published ? result.joins.size() : size_t{},
                 published ? links : size_t{}, published ? result.triangles.size() : source.size());
        emit(line);
        SetLastError(savedError);
    }
};
