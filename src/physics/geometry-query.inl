// Read shape geometry only while the owning physics world and object identity can be verified.
#include "runtime/addresses.h"
// Spatial index of static-layer body origins, valid for one copied table only.
// The layer and geometric matches are evidence, never permission to modify the mesh.
/**
 * @brief Collect physical geometry for the current assembly batch.
 *
 * @param[in,out] batch Active geometry batch.
 * @param iface Havok world interface.
 * @param table Native body table address.
 * @param count Number of entries in the body table.
 * @param bytes Copied body table bytes.
 * @param permit Allow verified geometry to influence navigation.
 */
void query61(Batch &batch, uintptr_t iface, uintptr_t table, unsigned count,
             const std::vector<unsigned char> &bytes, bool permit)
{
    if (!Geometry::enabled || !batch.scene)
        return;
    const auto &scene = *batch.scene;

    /** @brief Identity used to reuse decoded geometry during the query. */
    using Key = std::pair<int, int>;
    std::map<Key, std::vector<Body>> bins;
    auto key = [](P p) { return Key{int(std::floor(p[0])), int(std::floor(p[1]))}; };
    unsigned indexed = 0, checks = 0, failures = 0;
    for (unsigned i = 0; i < count; i++)
    {
        auto row = bytes.data() + size_t(i) * 0xb0;
        if (!(row[0x54] & 3) || (copy<unsigned>(row + 0x8c) & 127) != 1)
            continue;
        Body b{copy<HavokTransform::Matrix>(row), copy<unsigned>(row + 0x50), copy<unsigned>(row + 0x8c),
               copy<uintptr_t>(row + 0x78), copy<uintptr_t>(row + 0x98)};
        b.matrix[15] = 1;
        auto p = HavokTransform::axis(b.matrix, 3);
        if ((b.id & 0xffffff) != i || !b.shape || !HavokTransform::valid(b.matrix) ||
            !(std::abs(p[0]) < 10000 && std::abs(p[1]) < 10000))
            continue;
        bins[key(p)].push_back(b);
        ++indexed;
    }

    /** @brief Decoded data retained for repeated body lookups. */
    struct Cached
    {
        Geometry::Geometry g;
        const char *why{};
    };
    std::map<unsigned, Cached> cache;
    std::vector<Geometry::SurfaceProof> proofs;
    auto search = [&](P pos, float half, const Geometry::Site *site) {
        if (!(std::abs(pos[0]) < 10000 && std::abs(pos[1]) < 10000 && std::abs(pos[2]) < 10000))
            return;
        auto [x, y] = key(pos);
        unsigned candidates = 0, passes = 0;
        bool supported = false;
        auto failStart = failures;
        Geometry::BodyIdentity selected{}, proofBody{};
        for (int i = x - 1; i <= x + 1; i++)
            for (int j = y - 1; j <= y + 1; j++)
            {
                auto bin = bins.find({i, j});
                if (bin == bins.end())
                    continue;
                for (auto &b : bin->second)
                {
                    auto origin = HavokTransform::axis(b.matrix, 3);
                    if (std::abs(origin[0] - pos[0]) > .12 || std::abs(origin[1] - pos[1]) > .12 ||
                        std::abs(origin[2] - pos[2]) > (half ? .45 : .05))
                        continue;
                    ++candidates;
                    ++checks;
                    auto address = table + size_t(b.id & 0xffffff) * 0xb0;
                    auto same = [&]() {
                        std::array<unsigned char, 0xb0> r{};
                        return ptr(iface, 0x18) == table && field<unsigned>(iface, 0x20) == count &&
                               Read(address, r) && !memcmp(r.data(), bytes.data() + (address - table), 60) &&
                               copy<unsigned>(r.data() + 0x50) == b.id && (r[0x54] & 3) &&
                               copy<uintptr_t>(r.data() + 0x78) == b.shape &&
                               copy<unsigned>(r.data() + 0x8c) == b.flags;
                    };
                    if (!same())
                    {
                        ++failures;
                        continue;
                    }
                    selected = {b.shape, b.id, b.flags, b.matrix};
                    auto [it, fresh] = cache.try_emplace(b.id);
                    auto &entry = it->second;
                    if (fresh)
                        entry.why = Geometry::decode(entry.g, ReadBytes, g_image, b.shape);
                    const auto &g = entry.g;
                    auto why = entry.why;
                    if (!same())
                    {
                        ++failures;
                        continue;
                    }
                    FloorOverlap::Report report{};
                    const char *result = why;
                    PhysicalSupport::Grid best{};
                    bool basis = site &&
                                 HavokTransform::nearPoint(site->x, HavokTransform::axis(b.matrix, 0), .005f) &&
                                 HavokTransform::nearPoint(site->y, HavokTransform::axis(b.matrix, 1), .005f);
                    if (std::string_view(why) == "ok")
                    {
                        if (site)
                        {
                            result =
                                !basis             ? "basis"
                                : !g.hulls.empty() ? "mixed"
                                : !HavokTransform::closed(g.mesh.tris)
                                    ? "open"
                                    : FloorOverlap::inspect({&g.mesh, 1}, origin, site->x, site->y, scene.verts,
                                                            scene.faces, FloorOverlap::stepCm, report);
                            if (std::string_view(result) == "low")
                                ++passes;
                        }
                        else
                        {
                            for (auto &h : g.hulls)
                            {
                                auto hit = PhysicalSupport::convex(h.points, h.radius, b.matrix, pos, half);
                                if (hit.hits > best.hits)
                                    best = hit;
                            }
                            if (!g.mesh.tris.empty())
                            {
                                auto faces = g.mesh.tris;
                                for (auto &tri : faces)
                                    for (auto &p : tri)
                                    {
                                        auto q = p;
                                        for (int a = 0; a < 3; a++)
                                            p[a] = origin[a] + b.matrix[a] * q[0] + b.matrix[4 + a] * q[1] +
                                                   b.matrix[8 + a] * q[2];
                                    }
                                auto hit = PhysicalSupport::grid(faces, pos, half);
                                if (hit.hits > best.hits)
                                    best = hit;
                            }
                            bool full = best.hits == 25 && best.zMin >= -.012 && best.zMax <= .012;
                            result = full ? "level" : "partial_or_missing";
                            if (full)
                            {
                                ++passes;
                                proofBody = selected;
                                supported = tag(b.shape) == AL::at<299459> && g.hulls.size() == 1 &&
                                            g.nodes == 1 &&
                                            Geometry::supportsOpening(g.hulls[0].points, g.hulls[0].radius,
                                                                      b.matrix, pos, half) &&
                                            same();
                            }
                        }
                    }
#ifdef CREW_PROBE
                    if (half)
                        ReleaseProbe::note("GLASS_BODY id=%08X shape=%llX result=%s samples=%u z=%.4f..%.4f "
                                           "nodes=%u hulls=%zu",
                                           b.id, tag(b.shape), result, unsigned(best.hits), best.zMin, best.zMax,
                                           unsigned(g.nodes), g.hulls.size());
#endif
                }
            }
#ifdef CREW_PROBE
        if (half)
            ReleaseProbe::note("GLASS_SUPPORT pos=%.3f,%.3f,%.3f half=%.3f candidates=%u failures=%u "
                               "full=%u supported=%d body=%08X permit=%d",
                               pos[0], pos[1], pos[2], half, candidates, failures - failStart, passes,
                               int(supported), proofBody.id, int(permit));
#endif
        if (site && permit && Geometry::filterByShape && candidates == 1 && failures == failStart &&
            selected.shape)
            batch.cutBodies.emplace(site->box, selected);
        if (half && permit && Geometry::repairSurfaces)
        {
            bool ok = Geometry::useLocalShape(failStart, failures, passes, supported);
            if (ok)
                proofs.push_back({pos, half, proofBody});
        }
    };
    for (auto &t : batch.points)
        if (t.half)
            search(t.origin, t.half, nullptr);
    for (auto &s : scene.cuts)
        search(s.pos, 0, &s);
    if (permit)
    {
#ifdef CREW_PROBE
        if (!batch.points.empty())
            ReleaseProbe::note("GLASS_EVIDENCE approved=%zu tableStable=%d", proofs.size(),
                               int(ptr(iface, 0x18) == table && field<unsigned>(iface, 0x20) == count));
#endif
        if (ptr(iface, 0x18) == table && field<unsigned>(iface, 0x20) == count)
            batch.approved = std::move(proofs);
        else
            batch.cutBodies.clear();
    }
}

/**
 * @brief Find the Havok world associated with a cell.
 *
 * @param cell Cell owning the physics world.
 */
uintptr_t lookupPhysicsWorld(uintptr_t cell)
{
    auto head = ptr(ptr(cell, 0x50), 8);
    for (unsigned i = 0; head && i < 128; i++, head = ptr(head, 8))
    {
        if (tag(head) != AL::at<398628>)
            continue;
        for (auto off : {0x18, 0x20, 0x28})
        {
            auto w = ptr(head, off);
            if (tag(w) == AL::at<471072>)
                return w;
        }
        break;
    }
    return 0;
}

// Valid only during the current thread's embedded finalization.
/**
 * @brief Verify that a recorded body still belongs to the active world.
 *
 * @param id Expected world and body identity.
 * @param b Batch whose live body table is checked.
 */
bool isBodyCurrent(const Geometry::BodyIdentity &id, const Batch *b = active)
{
    if (!b || !b->physicsCell || !id.shape || ptr(b->physicsActor, 0xb0) != b->physicsCell ||
        lookupPhysicsWorld(b->physicsCell) != b->physicsWorld ||
        ptr(b->physicsWorld, 0x50) + 0x20 != b->bodyInterface || ptr(b->bodyInterface, 0x18) != b->bodyTable ||
        field<unsigned>(b->bodyInterface, 0x20) != b->bodyCount)
        return false;
    unsigned i = id.id & 0xffffff;
    std::array<unsigned char, 0xb0> r{};
    return i < b->bodyCount && Read(b->bodyTable + size_t(i) * 0xb0, r) &&
           copy<unsigned>(r.data() + 0x50) == id.id && (r[0x54] & 3) &&
           copy<unsigned>(r.data() + 0x8c) == id.flags && copy<uintptr_t>(r.data() + 0x78) == id.shape &&
           !memcmp(r.data(), id.matrix.data(), 60);
}

/**
 * @brief Validate a support proof against the supplied physics batch.
 *
 * @param proof Captured support evidence.
 * @param batch Physics batch used for revalidation.
 */
bool verifySurfaceSupport(const Geometry::SurfaceProof &proof, const Batch *batch)
{
    auto &b = proof.body;
    if (!isBodyCurrent(b, batch) || tag(b.shape) != AL::at<299459>)
        return false;
    Geometry::Geometry g;
    if (std::string_view(Geometry::decode(g, ReadBytes, g_image, b.shape)) != "ok" || g.nodes != 1 ||
        g.hulls.size() != 1)
        return false;
    auto &h = g.hulls.front();
    return Geometry::supportsOpening(h.points, h.radius, b.matrix, proof.center, proof.half) &&
           isBodyCurrent(b, batch);
}

/**
 * @brief Validate a support proof against the active physics batch.
 *
 * @param proof Captured support evidence for the floor opening.
 */
bool verifySurfaceSupport(const Geometry::SurfaceProof &proof)
{
    return verifySurfaceSupport(proof, active);
}

/**
 * @brief Classify the obstacle using its current collision geometry and cut footprint.
 *
 * @param b Collision body being evaluated.
 * @param volume Cut bounds in mesh space.
 * @param fp Projected cut footprint.
 * @param v Mesh vertices indexed by the faces.
 * @param f Mesh triangles and their neighbor links.
 * @param[out] report Measured overlap and clearance evidence.
 */
const char *evaluateObstacle(const Geometry::BodyIdentity &b, const CutVolume &volume, const CutFootprint &fp,
                             const std::vector<Vertex> &v, const std::vector<Triangle> &f,
                             FloorOverlap::Report &report)
{
    if (!FloorOverlap::rotate || !isBodyCurrent(b))
        return "stale_or_disabled";
    auto &m = b.matrix;
    if (!HavokTransform::nearPoint(volume.origin, HavokTransform::axis(m, 3), .005f) ||
        !HavokTransform::nearPoint(fp.axes[0], HavokTransform::axis(m, 0), .002f) ||
        !HavokTransform::nearPoint(fp.axes[1], HavokTransform::axis(m, 1), .002f))
        return "transform";
    Geometry::Geometry g;
    auto why = Geometry::decode(g, ReadBytes, g_image, b.shape);
    if (std::string_view(why) != "ok")
        return why;
    if (g.hasLod || !g.hulls.empty() || g.mesh.tris.empty() || g.mesh.tris.size() > 384 ||
        !HavokTransform::closed(g.mesh.tris))
        return "unverified_shape";
    if (!isBodyCurrent(b))
        return "changed";
    return FloorOverlap::inspect({&g.mesh, 1}, volume.origin, fp.axes[0], fp.axes[1], v, f, FloorOverlap::stepCm,
                                 report);
}
