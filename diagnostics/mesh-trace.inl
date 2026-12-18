// Write a little-endian version and two counts followed by packed vertex and triangle arrays. The index in
// the session log identifies the stage.
/**
 * @brief Report which mesh hooks passed installation checks.
 *
 * @param weld Seam welding installed.
 * @param links Reciprocal link repair installed.
 * @param height Height filtering installed.
 * @param panels Panel processing installed.
 * @param pack PackIn processing installed.
 * @param yaw Yaw handling installed.
 */
void TraceMeshHooks(bool weld, bool links, bool height, bool panels, bool pack, bool yaw) noexcept
{
    Flight::log(0, 0, "MESH_READY", "weld=%d links=%d height=%d panels=%d pack=%d yaw=%d", int(weld), int(links),
                int(height), int(panels), int(pack), int(yaw));
}

/**
 * @brief Log the obstacle bounds in mesh coordinates.
 *
 * @param view Mesh view receiving the cut.
 * @param box Native obstacle box address.
 * @param status Result reported by the cut routine.
 * @param a Lower corner in mesh coordinates.
 * @param b Upper corner in mesh coordinates.
 */
void TraceObstacle(uintptr_t view, uintptr_t box, unsigned status, const float *a, const float *b) noexcept
{
    if (Flight::cutOn)
        Flight::log(0, 0, "PANEL_CUT", "mesh=%llX box=%llX status=%u min=%.4f,%.4f,%.4f max=%.4f,%.4f,%.4f",
                    view - 64, box, status, a[0], a[1], a[2], b[0], b[1], b[2]);
}

/**
 * @brief Write bounded vertex and triangle arrays for offline comparison.
 *
 * @param stage Assembly stage used to label the dump.
 * @param mesh Navigation mesh address.
 * @param vp Address of the first vertex.
 * @param tp Address of the first triangle.
 * @param nv Vertex count.
 * @param nt Triangle count.
 */
void TraceMesh(const char *stage, uintptr_t mesh, uintptr_t vp, uintptr_t tp, unsigned nv, unsigned nt) noexcept
{
    Autonomy::ErrorScope save;
    if (Flight::meshOn)
        Flight::log(0, 0, "MESH", "stage=%s mesh=%llX nv=%u nt=%u", stage, mesh, nv, nt);
    if (!Flight::enabled || !Flight::snapOn || !nv || !nt || nv > 65535 || nt > 65535)
        return;
    try
    {
        static std::atomic_uint counter{};
        auto index = counter++;
        if (index >= 96)
            return;
        unsigned header[]{79, nv, nt};
        std::vector<unsigned char> bytes(sizeof header + nv * 16 + nt * 24);
        static_assert(sizeof(SeamWeld::Vertex) == 16 && sizeof(SeamWeld::Triangle) == 24);
        memcpy(bytes.data(), header, sizeof header);
        if (!CopySearchBytes(vp, bytes.data() + sizeof header, nv * 16) ||
            !CopySearchBytes(tp, bytes.data() + sizeof header + nv * 16, nt * 24))
            return;
        auto name = Flight::session.string() + "-" + std::to_string(index) + "-" + stage + ".bin";
        auto h = CreateFileW(std::filesystem::path(name).c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                             CREATE_NEW, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE)
            return;
        DWORD wrote{};
        WriteFile(h, bytes.data(), DWORD(bytes.size()), &wrote, nullptr);
        CloseHandle(h);
        Flight::log(0, 0, "SNAPSHOT", "index=%u stage=%s mesh=%llX written=%lu expected=%zu", index, stage, mesh,
                    wrote, bytes.size());
    }
    catch (...)
    {
    }
}

/**
 * @brief Record one assembly-wide summary or an individual overlap.
 * @param message Preformatted seam diagnostics from the mesh installer.
 */
void TraceWeld(const char *message) noexcept
{
    Flight::log(0, 0, "MESH_SEAM", "%s", message);
}
