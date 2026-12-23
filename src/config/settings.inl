// Run once before installing hooks. No INI access on the pathfinding threads.
namespace PluginSettings
{
/** @brief Locate the INI beside the loaded plugin DLL. */
std::filesystem::path PluginIni()
{
    HMODULE module = nullptr;
    constexpr auto flags = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    std::wstring name(32768, L'\0');
    const auto length = GetModuleHandleExW(flags, reinterpret_cast<LPCWSTR>(&kEdgeWidthCompare), &module)
                            ? GetModuleFileNameW(module, name.data(), static_cast<DWORD>(name.size()))
                            : 0;
    if (!length || length >= name.size())
    {
        return {};
    }
    name.resize(length);
    return std::filesystem::path(name).replace_filename(L"Mosher_ShipCrewNavFixes.ini");
}

/**
 * @brief Read the edge width cap in meters and reject invalid floating point input.
 *
 * @param ini Path to the INI beside the plugin DLL.
 */
float ReadWidthCap(const std::filesystem::path &ini)
{
    if (ini.empty())
    {
        return .20F;
    }
    std::array<wchar_t, 64> setting{};
    const auto count = GetPrivateProfileStringW(L"Navigation", L"MaxMinimumEdgeWidthMeters", L"", setting.data(),
                                                static_cast<DWORD>(setting.size()), ini.c_str());
    if (!count)
    {
        return .20F;
    }
    if (count >= setting.size() - 1 ||
        std::any_of(setting.begin(), setting.begin() + count, [](wchar_t c) { return c > 127; }))
    {
        return .20F;
    }
    std::array<char, 64> input{};
    std::transform(setting.begin(), setting.begin() + count, input.begin(),
                   [](wchar_t c) { return static_cast<char>(c); });
    float cap = 0.0F;
    const auto end = input.data() + count;
    const auto result = std::from_chars(input.data(), end, cap);
    const float squared = cap * cap;
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(cap) || cap < 0.0F ||
        !std::isfinite(squared) || (cap > 0.0F && squared == 0.0F))
    {
        return .20F;
    }
    return cap;
}

/**
 * @brief Parse a bounded positive Wander height or return zero.
 *
 * @param first First character of the height setting.
 * @param last One past the last character to parse.
 */
float Parse(const char *first, const char *last) noexcept
{
    float value{};
    auto r = std::from_chars(first, last, value);
    return r.ec == std::errc{} && r.ptr == last && std::isfinite(value) && value > 0.f && value <= 100.f ? value
                                                                                                         : 0.f;
}

/**
 * @brief Apply shared navigation and Sandbox options before installing hooks.
 *
 * @param path Path to the INI beside the plugin DLL.
 */
void apply(const std::filesystem::path &path)
{
    if (path.empty())
        return;
    auto on = [&](const wchar_t *key) { return GetPrivateProfileIntW(L"Navigation", key, 1, path.c_str()) == 1; };
    auto f = CrewConfig::expand(on(L"RepairWalkableSurfaces"), on(L"ProtectRoutes"));
#ifdef CREW_DEV
    f = CrewConfig::overrides(
        f, [&](const wchar_t *key) { return GetPrivateProfileIntW(L"Features", key, 1, path.c_str()) == 1; });
    RetryPolicy::independent =
        GetPrivateProfileIntW(L"Experimental", L"IndependentPortalRetry", 0, path.c_str()) == 1;
    RetryPolicy::preserve =
        GetPrivateProfileIntW(L"Experimental", L"PreserveFullChainForProgressive", 0, path.c_str()) == 1;
#endif
    approachEnabled = true;
    FloorOverlap::rotate = true;
    FloorOverlap::stepCm = 12;
    Geometry::filterByShape = on(L"FilterLowObstacles");
    Geometry::repairSurfaces = f.repair;
    Geometry::repairBeforeComponents = f.beforeComponents;
    PhysicalSupport::enabled = Geometry::enabled = Geometry::filterByShape || Geometry::repairSurfaces;
    taskEnabled = f.protect;
    relaxedTaskIdentity = f.protect;
#if defined(CREW_DEV) || defined(CREW_PROBE)
    relaxedTaskIdentity = relaxedTaskIdentity &&
                          GetPrivateProfileIntW(L"Experimental", L"RelaxedTaskIdentity", 1, path.c_str()) == 1;
    // Opt in only through the experimental profile. Old INIs retain their previous behavior.
    auto experiment = [&](const wchar_t *key) {
        return f.protect && GetPrivateProfileIntW(L"Experimental", key, 0, path.c_str()) == 1;
    };
    TravelBinding::bindCurrent = experiment(L"BindCurrentTask");
    TravelBinding::allowDrift = experiment(L"AllowPendingStartDrift");
    TravelBinding::protectRecovered = experiment(L"ProtectRecoveredRoute");
#else
    // Keep the full chain together in Release. A disabled guard cannot recover or retain copies.
    TravelBinding::bindCurrent = f.protect;
    TravelBinding::allowDrift = f.protect;
    TravelBinding::protectRecovered = f.protect;
#endif
    partialEnabled = f.partial;
    RouteOptions::renew = f.renew;
    RouteOptions::rejoin = f.rejoin;
    RouteOptions::revalidate = f.revalidate;
    RouteOptions::activeOnly = false;
    StartDistance::limitCm = 0;
    branchProgress = adaptiveEdges = globalPortalRetry = true;
    RetryHistory::sequential = f.sequential;
    sameDeckEnabled = bridgeEnabled = projectedEnabled = wideApproach = true;
    frontierTrials = 8;
    frontierEnabled = sequentialEnabled = directEnabled = true;
    earlyEnabled = retryEarly = true;
    ProgressiveSmoothing::enabled = f.progressive;
    ShipWander::Height::avoidSlope = f.avoidSlope;
    ShipWander::Restart::extendProgress = f.extendWander;
    auto angle = GetPrivateProfileIntW(L"Sandbox", L"WanderSlopeDegrees", 30, path.c_str());
    ShipWander::Height::slopeDegrees = angle >= 1 && angle <= 90 ? float(angle) : 30.f;
    ShipWander::Height::meters = 10.f;
    std::array<wchar_t, 64> raw{};
    auto n = GetPrivateProfileStringW(L"Sandbox", L"WanderHeightMeters", L"10", raw.data(),
                                      static_cast<DWORD>(raw.size()), path.c_str());
    std::array<char, 64> text{};
    if (n && n < raw.size() - 1)
    {
        for (unsigned i = 0; i < n; ++i)
            text[i] = raw[i] <= 127 ? static_cast<char>(raw[i]) : '?';
        ShipWander::Height::meters = Parse(text.data(), text.data() + n);
    }
}

/**
 * @brief Read the overlap tolerance as a double so 0.05 stays within the geometry guard.
 * @param ini Configuration beside the loaded DLL.
 * @return Meters from zero through five centimeters. Invalid overrides disable overlap repair.
 */
double ReadSeamOverlap(const std::filesystem::path &ini)
{
    wchar_t raw[32]{};
    const auto size =
        GetPrivateProfileStringW(L"Navigation", L"MaxSeamOverlapMeters", L"0.05", raw, 32, ini.c_str());
    if (!size || size >= 31)
        return 0;
    char text[32]{};
    for (unsigned i = 0; i < size; ++i)
        text[i] = raw[i] <= 127 ? char(raw[i]) : '?';
    double value = 0;
    const auto parsed = std::from_chars(text, text + size, value);
    return parsed.ec == std::errc{} && parsed.ptr == text + size && value >= 0 && value <= .05 ? value : 0;
}

/** @brief Startup values passed to the mesh, width and recovery installers. */
struct HookSettings
{
    float width = .20f;
    double seamOverlap = .05;
    int limit = -1;
    bool local = false;
    bool embedded = false;
    float radius = 2.f;
};

/**
 * @brief Load the feature groups and return the remaining hook parameters.
 *
 * @param ini Path to the INI beside the plugin DLL.
 */
HookSettings load(const std::filesystem::path &ini)
{
    HookSettings result;
    if (ini.empty())
        return result;
    apply(ini);
#ifdef CREW_PROBE
    // Stage A compares unmodified native meshes. Never infer mesh ownership from the player's cell.
    ScopeAudit::shipFixes = GetPrivateProfileIntW(L"Scope", L"ShipFixes", 1, ini.c_str()) == 1;
    ScopeAudit::outpostRequested = GetPrivateProfileIntW(L"Scope", L"OutpostFixes", 0, ini.c_str()) == 1;
    PhysicalSupport::enabled = Geometry::enabled = Geometry::filterByShape = false;
    Geometry::repairSurfaces = Geometry::repairBeforeComponents = false;
    if (!ScopeAudit::shipFixes)
        ShipWander::Height::meters = 0;
#endif
    result.width = ReadWidthCap(ini);
    result.seamOverlap = ReadSeamOverlap(ini);
    wchar_t raw[32]{};
    auto len = GetPrivateProfileStringW(L"Navigation", L"WarpFailureLimit", L"-1", raw, 32, ini.c_str());
    char value[32]{};
    for (unsigned i = 0; i < len; ++i)
        value[i] = raw[i] < 128 ? char(raw[i]) : '?';
    result.limit = len < 31 ? WarpPolicy::parse({value, len}) : -1;
    result.local = result.limit >= 0 && GetPrivateProfileIntW(L"Navigation", L"LocalWarpRecovery", 0, ini.c_str());
    result.embedded =
        result.local && GetPrivateProfileIntW(L"Navigation", L"RecoverEmbeddedActors", 0, ini.c_str()) == 1;
    wchar_t text[64]{};
    GetPrivateProfileStringW(L"Navigation", L"LocalWarpRecoveryRadius", L"2.0", text, 64, ini.c_str());
    result.radius = Rescue::parseRadius(text);
    return result;
}
} // namespace PluginSettings
