#include "runtime/runtime-provider.h"
#include <algorithm>
#include <cstring>
#include <type_traits>
namespace CrewRuntime
{
namespace
{
/** @brief Validate a fixed instruction window and its relative destination without decoding.
 * @param env Mapped image and validated relocation table.
 * @param rva Approved instruction RVA.
 * @param before Bytes preceding the instruction in the fixed window.
 * @param bytes Exact, lowercase hexadecimal window from the approved Steam image.
 * @param field Offset of the relative operand, or zero for no expected target.
 * @param length Instruction length in bytes.
 * @param key Index of the contract entry.
 */
AL::Match fixedSite(const Environment &env, size_t rva, size_t before, std::string_view bytes, unsigned field,
                    unsigned length, AL::Key key = AL::Key::Entry) noexcept
{
    static constexpr unsigned targets[] = {
#define SITE(name, parent, target, ...) target,
#include "runtime/site-catalog.inc"
#undef SITE
    };
    AL::Match result{};
    if (rva < before || rva >= env.size || bytes.size() % 2 || bytes.size() / 2 > env.size - (rva - before) ||
        length > bytes.size() / 2 || before > bytes.size() / 2 - length)
        return result;
    const auto *site = env.base + rva;
    constexpr std::string_view hex = "0123456789abcdef";
    for (size_t i = 0; i < bytes.size() / 2; ++i)
    {
        auto byte = (site - before)[i];
        if (bytes[2 * i] != hex[byte >> 4] || bytes[2 * i + 1] != hex[byte & 15])
            return result;
    }
    const auto target = key == AL::Key::Entry ? 0 : targets[static_cast<unsigned>(key)];
    if (target)
    {
        auto it = std::ranges::find(AL::ids, target);
        if (it == AL::ids.end() || !field || field + 4 > length)
            return result;
        std::int32_t rel{};
        std::memcpy(&rel, site + field, 4);
        if (std::int64_t(rva + length) + rel != std::int64_t(env.entries[it - AL::ids.begin()]))
            return result;
    }
    result.rva = rva;
    result.candidates = 1;
    result.size = (std::min)(env.size - rva, result.bytes.size());
    std::memcpy(result.bytes.data(), site, result.size);
    return result;
}

/** @brief Approved Steam 1.16.244.0 profile. Missing rows leave the class abstract. */
class Runtime_1_16_244 final : public IRuntimeProvider
{
    Environment env;

  public:
    /** @brief Bind the approved profile.
     * @param input Image and checked library entries, borrowed for startup only.
     */
    explicit Runtime_1_16_244(const Environment &input) : env(input) {}
    bool Initialize() override
    {
        if (env.game != CrewVersion::game || !env.base)
            return false;
        // Verify mesh layout instructions at approved locations, including both array pointers.
        const auto bounds = env.entries[AL::at<133990>.slot];
        return fixedSite(env, bounds + 12, 0, "663b5120", 0, 4).rva &&
               fixedSite(env, bounds + 22, 0, "448b99a0000000", 0, 7).rva &&
               fixedSite(env, bounds + 56, 0, "4d8b4218488b4928", 0, 4).rva;
    }
    CrewABI::Findings Observations() const noexcept override
    {
        return {};
    }
#define ABI_FIELD(kind, name, expected, group)                                                                    \
    unsigned Get##kind##name() const noexcept override                                                            \
    {                                                                                                             \
        return CrewABI::profile.kind##name;                                                                       \
    }
#include "../abi-fields.inc"
#undef ABI_FIELD
#define APPROVED_ENTRY(name, id, rva)                                                                             \
    std::uintptr_t Get##name() const noexcept override                                                            \
    {                                                                                                             \
        return env.entries[AL::at<id>.slot] == rva ? rva : 0;                                                     \
    }
#define APPROVED_SITE(name, id, delta, pre, bytes, field, length)                                                 \
    AL::Match Get##name() const noexcept override                                                                 \
    {                                                                                                             \
        static_assert(AL::Sites::name.slot == AL::at<id>.slot);                                                   \
        return fixedSite(env, env.entries[AL::at<id>.slot] + delta, pre, bytes, field, length, AL::Key::name);    \
    }
#include "runtime-1-16-244.inc"
#undef APPROVED_ENTRY
#undef APPROVED_SITE
    unsigned GetOffsetTriangleCount() const noexcept override
    {
        return 0x20;
    }
    unsigned GetOffsetSpatialGrid() const noexcept override
    {
        return 0xA0;
    }
    unsigned GetOffsetVertices() const noexcept override
    {
        return 0x18;
    }
    unsigned GetOffsetTriangles() const noexcept override
    {
        return 0x28;
    }
};
static_assert(!std::is_abstract_v<Runtime_1_16_244>);

/** @brief Decode every parent on every dynamic run, including approved builds. */
class DynamicRuntime final : public IRuntimeProvider
{
    Environment env;
    AL::Registry hits{};
    AL::Layout layout{};
    CrewABI::Findings findings{};
    CrewABI::Audit audit{};

  public:
    /** @brief Bind a dynamic scan.
     * @param input Image and checked library entries, borrowed for startup only.
     */
    explicit DynamicRuntime(const Environment &input) : env(input) {}
    bool Initialize() override
    {
        if (!AL::resolve(env.base, env.size, hits, env.entries, &layout, &findings))
            return false;
        audit = CrewABI::summarize(findings);
        return true;
    }
    CrewABI::Findings Observations() const noexcept override
    {
        return findings;
    }
    // Profile-only values stay visible as such. An incomplete witness set cannot vote for a new layout.
#define ABI_FIELD(kind, name, expected, group)                                                                    \
    unsigned Get##kind##name() const noexcept override                                                            \
    {                                                                                                             \
        const auto &a = audit[static_cast<unsigned>(CrewABI::Key::kind##name)];                                   \
        return a.matched && !a.conflict && a.matched == a.rules ? a.value : CrewABI::profile.kind##name;          \
    }
#include "../abi-fields.inc"
#undef ABI_FIELD
#define DISCOVERED_ENTRY(name, id)                                                                                \
    std::uintptr_t Get##name() const noexcept override                                                            \
    {                                                                                                             \
        return env.entries[AL::at<id>.slot];                                                                      \
    }
#define DISCOVERED_SITE(name)                                                                                     \
    AL::Match Get##name() const noexcept override                                                                 \
    {                                                                                                             \
        return hits[static_cast<unsigned>(AL::Key::name)];                                                        \
    }
#include "dynamic.inc"
#undef DISCOVERED_ENTRY
#undef DISCOVERED_SITE
    unsigned GetOffsetTriangleCount() const noexcept override
    {
        return layout.triangleCount;
    }
    unsigned GetOffsetSpatialGrid() const noexcept override
    {
        return layout.spatialGrid;
    }
    unsigned GetOffsetVertices() const noexcept override
    {
        return layout.vertices;
    }
    unsigned GetOffsetTriangles() const noexcept override
    {
        return layout.triangles;
    }
};
static_assert(!std::is_abstract_v<DynamicRuntime>);
} // namespace

bool Approved(CrewVersion::Version version) noexcept
{
    return version == CrewVersion::game;
}
std::unique_ptr<IRuntimeProvider> Create(Mode mode, const Environment &env)
{
    if (mode == Mode::Dynamic)
        return std::make_unique<DynamicRuntime>(env);
    if (mode == Mode::Static && Approved(env.game))
        return std::make_unique<Runtime_1_16_244>(env);
    return {};
}
} // namespace CrewRuntime
