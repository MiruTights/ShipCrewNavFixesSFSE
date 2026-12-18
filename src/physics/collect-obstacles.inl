// Preserve native collision decisions while collecting geometry for separate panel and PackIn cuts.
bool HookObstacleRequest(void *manager, void *reference, void *navSlot, std::uint8_t type, std::uint8_t mode,
                         std::uint8_t flags, void *options)
{
    using Fn = bool (*)(void *, void *, void *, std::uint8_t, std::uint8_t, std::uint8_t, void *);
    const auto original = reinterpret_cast<Fn>(g_image + AL::at<49578>);
    ObstacleContext obstacle;
    bool observe = false;
    const auto error = GetLastError();
    if (auto ref = ObstacleAdapter::Capture(reinterpret_cast<std::uintptr_t>(reference),
                                            [](auto p, auto &x) { return Read(p, x); }))
    {
        obstacle.reference = *ref;
        observe = true;
    }
    SetLastError(error);
    AdapterScope scope(observe ? &obstacle : nullptr);

    return original(manager, reference, navSlot, type, mode, flags, options);
}
bool HookObstacleEligibility(void *reference)
{
    const auto original = reinterpret_cast<bool (*)(void *)>(g_image + kObstacleEligibility.original);
    return NativeAdapter::Forward(
        original, [] {},
        [&](bool result) {
            if (g_obstacle && g_obstacle->reference.address == reinterpret_cast<std::uintptr_t>(reference))
            {
                g_obstacle->decision.eligible = result;
            }
        },
        reference);
}
bool HookObstacleCellGate(void *cell)
{
    const auto original = reinterpret_cast<bool (*)(void *)>(g_image + kObstacleCellGate.original);
    return NativeAdapter::Forward(
        original, [] {},
        [&](bool result) {
            if (g_obstacle)
            {
                g_obstacle->decision.cellAllowed = result;
            }
        },
        cell);
}
bool HookObstacleObjectGate(void *unused, void *reference)
{
    const auto original = reinterpret_cast<bool (*)(void *, void *)>(g_image + kObstacleObjectGate.original);
    return NativeAdapter::Forward(
        original, [] {},
        [&](bool result) {
            if (g_obstacle && g_obstacle->reference.address == reinterpret_cast<std::uintptr_t>(reference))
            {
                g_obstacle->decision.objectAllowed = result;
            }
        },
        unused, reference);
}
// Keep the native decision and optionally admit an independently verified panel.
// Recursive collector calls carry the exact scene node; no search by model or coordinate.
using CollisionPredicate = bool (*)(void *);
struct CollisionCollection
{
    std::uintptr_t node = 0;
    CollisionPredicate predicate = nullptr;
};
thread_local CollisionCollection *g_collisionCollection = nullptr;
struct CollisionCollectionScope
{
    CollisionCollection *previous;
    explicit CollisionCollectionScope(CollisionCollection *value)
        : previous(std::exchange(g_collisionCollection, value))
    {
    }
    ~CollisionCollectionScope()
    {
        g_collisionCollection = previous;
    }
};
bool HookCollisionPredicate(void *body)
{
    // The collector only installs this wrapper inside a validated reference scope.
    // Copy the context before the native call, so nested native collection cannot replace it.
    const auto context = *g_collisionCollection;
    bool extra = false;
    const auto native = NativeAdapter::Forward(
        context.predicate, [] {},
        [&](bool accepted) {
            if (!g_obstacle)
                return;
            if (accepted)
                ++g_obstacle->bodiesAccepted;
            else
                ++g_obstacle->bodiesRejected;
            const auto &r = g_obstacle->reference;
            std::uint32_t filter = UINT32_MAX, layerFlags = UINT32_MAX;
            const auto result = reinterpret_cast<const std::uint32_t *(*)(void *, std::uint32_t *)>(
                g_image + kBodyFilterGetter)(body, &filter);
            const bool filterRead = result == &filter && filter != UINT32_MAX;
            std::uintptr_t layerRecord = 0;
            if (filterRead)
                layerRecord = reinterpret_cast<std::uintptr_t (*)(std::uint32_t)>(g_image + kCollisionLayerLookup)(
                    filter & 0x7F);
            const bool layerRead = layerRecord && Read(layerRecord + 0x40, layerFlags);
            std::uintptr_t descriptor = 0, embedded = 0;
            std::uint8_t interiorKind = 255;
            if ((r.cellFlags & 1) && Read(r.cell + 0x58, descriptor) && descriptor)
                Read(descriptor + 0x68, interiorKind);
            const auto &gates = g_obstacle->decision;
            float scale = 0;
            Position origin{};
            if (g_includeStaticPanels && !accepted && context.node && filterRead && layerRead &&
                context.predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionPredicate) &&
                gates.eligible && gates.cellAllowed && gates.objectAllowed && r.baseType == 0x29 &&
                Read(r.base + 0x130, embedded) && Read(context.node + 0xB0, origin) &&
                Read(context.node + 0xBC, scale))
            {
                auto bounds = r;
                extra =
                    Read(r.base + 0x50, bounds.minimum) && Read(r.base + 0x5C, bounds.maximum) &&
                    Read(r.address + 0x80, bounds.angles) && Read(r.address + 0x8C, bounds.position) &&
                    StaticPanel::Eligible(bounds, interiorKind, filter, layerFlags, embedded != 0, origin, scale);
            }
            if (g_packGeometry && !accepted && r.baseType == 0x2B && interiorKind == 1 && filterRead &&
                (filter & 127) == 1 && layerRead && layerFlags == 0 && gates.eligible && gates.cellAllowed &&
                gates.objectAllowed &&
                context.predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionPredicate) &&
                g_obstacle->packs.size() < (g_packYaw ? 8u : 4u))
            {
                PackGeometry::Mesh pack;
                const auto why = PackGeometry::Decode(pack, ReadBytes, reinterpret_cast<std::uintptr_t>(body),
                                                      context.node, g_image, false, g_packYaw);
                const auto sameClass = std::count_if(g_obstacle->packs.begin(), g_obstacle->packs.end(),
                                                     [&](const auto &v) { return v.rotated == pack.rotated; });
                pack.probeNode = context.node;
                if (std::string_view(why) == "ok" && sameClass < 4)
                    g_obstacle->packs.push_back(std::move(pack));
            }
            if (extra && g_splitPanels)
            {
                auto &obstacle = *g_obstacle;
                obstacle.panelYaw = r.angles[2];
                // Fail closed on unreadable data. Never admit an entire body just because decoding failed.
                extra = false;
                PackGeometry::Mesh mesh;
                auto reason = PackGeometry::Decode(mesh, ReadBytes, reinterpret_cast<std::uintptr_t>(body),
                                                   context.node, g_image, true);
                if (std::string_view(reason) == "ok")
                    reason = PanelParts::Analyze(mesh, obstacle.runtimeProfile, obstacle.panelYaw);
                if (std::string_view(reason) == "ok")
                {
                    obstacle.hasProfile = true;
                    extra = true;
                }
            }
            if (extra)
            {
                ++g_obstacle->panelsAdded;
                g_obstacle->panelBody = reinterpret_cast<std::uintptr_t>(body);
            }
        },
        body);
    return native || extra;
}
void HookCollisionCollection(void *nodeSlot, CollisionPredicate predicate, void *output)
{
    using Fn = void (*)(void *, CollisionPredicate, void *);
    const auto original = reinterpret_cast<Fn>(g_image + kCollisionCollector.original);
    const bool inherited = predicate == HookCollisionPredicate && g_collisionCollection;
    const bool known = predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionPredicate) ||
                       predicate == reinterpret_cast<CollisionPredicate>(g_image + kCollisionAlwaysPredicate);
    CollisionCollection context{};
    const auto error = GetLastError();
    const bool observe = g_obstacle && (inherited || known);
    if (observe)
    {
        Read(reinterpret_cast<std::uintptr_t>(nodeSlot), context.node);
        context.predicate = inherited ? g_collisionCollection->predicate : predicate;
    }
    const auto forwarded = observe     ? HookCollisionPredicate
                           : inherited ? g_collisionCollection->predicate
                                       : predicate;
    CollisionCollectionScope scope(observe ? &context : nullptr);
    SetLastError(error);
    NativeAdapter::Forward(original, [] {}, [] {}, nodeSlot, forwarded, output);
}
constexpr Site kPanelBoxMaker{AL::at<49594, 0x659>, AL::at<49599>};
bool g_panelBoxes = false;
