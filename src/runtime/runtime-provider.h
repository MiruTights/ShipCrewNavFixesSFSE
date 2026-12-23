#pragma once
#include "runtime/addresses.h"
#include "runtime/version.h"
#include <memory>
#include <string_view>

namespace CrewRuntime
{
enum class Mode
{
    Static,
    Dynamic
};
/** @brief Non-owning inputs kept alive until the selected provider is destroyed. */
struct Environment
{
    CrewVersion::Version game;
    const std::uint8_t *base;
    std::size_t size;
    const AL::Offsets &entries;
};

/** @brief One required getter per entry, instruction and layout witness.
 * Getters return RVAs, verified matches or byte offsets respectively.
 * Unavailable optional instructions return an empty match for the installer to handle.
 */
class IRuntimeProvider
{
  public:
    virtual ~IRuntimeProvider() = default;
    /** @brief Resolve all inputs without writing to the game or publishing partial results. */
    virtual bool Initialize() = 0;
    /** @brief Return evidence by value so it survives the provider. Static loads do not decode. */
    virtual CrewABI::Findings Observations() const noexcept = 0;
#define ABI_FIELD(kind, name, value, group) virtual unsigned Get##kind##name() const noexcept = 0;
#include "abi-fields.inc"
#undef ABI_FIELD
#define CREW_ENTRY(name, id, section) virtual std::uintptr_t Get##name() const noexcept = 0;
#define CREW_SITE(name, parent, target, role) virtual AL::Match Get##name() const noexcept = 0;
#define CREW_LAYOUT(name, field, expected) virtual unsigned GetOffset##name() const noexcept = 0;
#include "runtime-fields.inc"
#undef CREW_ENTRY
#undef CREW_SITE
#undef CREW_LAYOUT
};

/** @brief Select one strategy. Static admission requires an exact registered version.
 * @param mode Explicit INI selection.
 * @param env Executable image and versioned relocation table.
 */
std::unique_ptr<IRuntimeProvider> Create(Mode mode, const Environment &env);
/** @brief Materialize a verified value snapshot before releasing the provider.
 * @param provider Initialized address source.
 * @param env Image bounds and original Address Library table.
 * @param[out] result Candidate snapshot. Only publish after a successful return.
 * @return Null on success or the failed contract field.
 */
const char *Populate(const IRuntimeProvider &provider, const Environment &env,
                     AL::RuntimeAddresses &result) noexcept;
/** @brief Mask entries outside their required PE sections for diagnostic scans.
 * @param env Unmodified image and input table.
 * @param[out] clean Validated RVAs, with absent or invalid entries set to zero.
 */
void FilterEntries(const Environment &env, AL::Offsets &clean) noexcept;
/** @brief Check ID sections before decoding a parent function.
 * @param env Loaded PE image and V5 relocation table.
 * @return Null on success or the failed contract field.
 */
const char *ValidateEntries(const Environment &env) noexcept;
/** @brief Check static registration without instantiating a provider.
 * @param version Actual SFSE runtime tuple.
 */
bool Approved(CrewVersion::Version version) noexcept;
} // namespace CrewRuntime
